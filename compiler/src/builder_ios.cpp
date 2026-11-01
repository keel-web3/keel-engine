// The iOS builder: an app for the Simulator, on Metal through keel_gpu. The game is molten's generated C++ and ENTRY.app.cpp, which says how
// it draws. Its GLSL ES is read off the game on the build machine and turned to MSL ahead. Metal compiles the MSL when the app starts.
// No signing here: the Simulator needs none, and a phone's build waits for the owner's account.
#include <cstdlib>
#include <filesystem>
#include <fstream>

#include "targets.hpp"

namespace fs = std::filesystem;

namespace molten {

namespace {

std::string sdl_source() {
  for (const char* name : {"KEEL_SDL_SOURCE", "SDL3_SOURCE_DIR"}) {
    if (const char* env = std::getenv(name); env != nullptr && *env != 0) return env;
  }
  return "";
}

bool have(const std::string& tool) {
  int status = 0;
  run_shell("command -v " + shell_quote(tool) + " >/dev/null 2>&1", status);
  return status == 0;
}

bool ios_ready(const TargetProfile&, const Pack*, std::string& why) {
  int status = 0;
  run_shell("xcrun --sdk iphonesimulator --show-sdk-path >/dev/null 2>&1", status);
  if (status != 0) {
    why = "Xcode's iOS Simulator SDK isn't here";
    return false;
  }
  for (const char* tool : {"cmake", "ninja", "node", "glslc", "spirv-cross"}) {
    if (!have(tool)) {
      why = std::string(tool) + " isn't on the path";
      return false;
    }
  }
  if (!fs::exists(fs::path(sdl_source()) / "CMakeLists.txt")) {
    why = "SDL 3.4's source isn't here: set KEEL_SDL_SOURCE";
    return false;
  }
  return true;
}

long long bytes_in(const fs::path& dir) {
  long long total = 0;
  std::error_code ec;
  for (const auto& f : fs::recursive_directory_iterator(dir, ec)) {
    if (f.is_regular_file(ec)) total += (long long)f.file_size(ec);
  }
  return total;
}

int ios_compile(const std::string& out_dir, const std::string& entry, const TargetProfile&, const Pack*, Compiled& c, const Args& a) {
  fs::path out = fs::absolute(out_dir);
  fs::path tree = out / "build";  // KEEL_IOS_BUILD keeps one native tree across builds.
  if (const char* keep = std::getenv("KEEL_IOS_BUILD"); keep != nullptr && *keep != 0) tree = fs::absolute(keep);
  fs::path source = tree / "source";
  std::error_code ec;
  fs::create_directories(source, ec);
  fs::path native = fs::path(target_list().folder).parent_path().parent_path() / "native";

  // Beside the entry, or named, or the plain one: state and no picture of its own.
  fs::path entry_path = fs::absolute(entry);
  fs::path glue = entry_path.parent_path() / (entry_path.stem().string() + ".app.cpp");
  if (const char* env = std::getenv("KEEL_APP_GLUE"); env != nullptr && *env != 0) glue = fs::absolute(env);
  if (!fs::exists(glue)) glue = native / "platform/ios/src/plain.app.cpp";

  setenv("MOLTEN_RUN_SOURCE", source.c_str(), 1);
  Slice slice;
  int code = build_slice(entry, a.json, slice);
  unsetenv("MOLTEN_RUN_SOURCE");
  if (code != -1) return code;

  const auto step = [&](const std::string& what, const std::string& command) {
    int status = 0;
    std::string output = run_shell(command + " 2>&1", status);
    if (status == 0) return true;
    if (output.size() > 1800) output = output.substr(output.size() - 1800);
    tool_error(Code::MOL0601, entry, what + ": " + output, a.json);
    return false;
  };
  const std::string common = " -G Ninja -DCMAKE_BUILD_TYPE=Release -DKEEL_BUILD_TESTS=OFF -DKEEL_BUILD_GPU=ON -DKEEL_APP_GLUE=" + shell_quote(glue.string()) + " -DKEEL_APP_SOURCE=" + shell_quote(source.string());

  // The build machine's half: every shader the game asks for, on a Gfx that draws nothing.
  fs::path host = tree / "host", programs = tree / "programs.json", replay_file = tree / "capture.replay.json";
  if (!a.opt("replay").empty()) fs::copy_file(a.opt("replay"), replay_file, fs::copy_options::overwrite_existing, ec);
  else std::ofstream(replay_file, std::ios::binary) << "";
  if (!step("the shader capture wouldn't configure", "cmake -S " + shell_quote(native.string()) + " -B " + shell_quote(host.string()) + common + " -DKEEL_GPU_SDL=OFF -DKEEL_APP_CAPTURE=ON")) return 1;
  if (!step("the shader capture wouldn't build", "ninja -C " + shell_quote(host.string()) + " keel_app_capture")) return 1;
  if (!step("the shader capture failed", "cd " + shell_quote(tree.string()) + " && " + shell_quote((host / "platform/ios/keel_app_capture").string()) + " " + shell_quote(replay_file.string()) + " " + shell_quote(programs.string()))) return 1;
  if (!step("a shader wouldn't compile ahead", "node " + shell_quote((native / "platform/ios/tools/ahead-shaders.mjs").string()) + " " + shell_quote(programs.string()) + " " + shell_quote((tree / "ahead.inc").string()))) return 1;

  // The Simulator's half.
  fs::path sim = tree / "sim";
  int status = 0;
  std::string sdk = run_shell("xcrun --sdk iphonesimulator --show-sdk-path", status);
  while (!sdk.empty() && (sdk.back() == '\n' || sdk.back() == '\r')) sdk.pop_back();
  if (!step("the app wouldn't configure", "cmake -S " + shell_quote(native.string()) + " -B " + shell_quote(sim.string()) + common + " -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT=" + shell_quote(sdk) + " -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=17.0 -DKEEL_SDL_SOURCE=" + shell_quote(sdl_source()) + " -DKEEL_APP_AHEAD_DIR=" + shell_quote(tree.string()))) return 1;
  if (!step("the app wouldn't build", "ninja -C " + shell_quote(sim.string()) + " keel_app")) return 1;

  fs::path app = out / "KEEL.app";
  fs::remove_all(app, ec);
  fs::create_directories(out, ec);
  fs::copy(sim / "platform/ios/keel_app.app", app, fs::copy_options::recursive, ec);
  if (ec) return tool_error(Code::MOL0601, entry, "couldn't copy the app: " + ec.message(), a.json);
  // A replay goes in the bundle, so one tree serves every cut of it.
  if (!a.opt("replay").empty()) {
    JsonValue replay;
    if (!parse_json(read_file(a.opt("replay")), replay)) return tool_error(Code::MOL0602, a.opt("replay"), "this replay isn't JSON", a.json);
    if (!a.opt("frames").empty()) replay.set("frames") = json_number(std::atoll(a.opt("frames").c_str()));
    std::ofstream(app / "replay.json", std::ios::binary) << write_json(replay);
  }
  c.artifact = app.string();
  c.rom = bytes_in(app);
  return -1;
}

}  // namespace

const Builder* ios_builder() {
  static const Builder ios{"Xcode, iOS Simulator", ios_ready, ios_compile};
  return &ios;
}

// A build with no cut. Weak so it can sit beside the Android builder's same function until they're merged.
[[gnu::weak]] int build_app(const TargetProfile& t, const Pack* pack, const std::string& entry, const Args& a) {
  Compiled c;
  int code = builder_for(t, pack)->compile(a.out, entry, t, pack, c, a);
  if (code != -1) return code;
  JsonValue out;
  out.set("ok").kind = JsonValue::Bool;
  out.set("ok").yes = true;
  out.set("rom") = json_text(c.artifact);
  out.set("romBytes") = json_number(c.rom);
  if (a.json) std::puts(write_json(out).c_str());
  else std::printf("%s: %lld bytes\n", c.artifact.c_str(), c.rom);
  return 0;
}

}  // namespace molten
