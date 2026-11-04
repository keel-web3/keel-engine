// The desktop builder: Steam Mac (one universal .app, Apple silicon and Intel, on Metal), and Windows and Steam Windows (an .exe folder on
// Vulkan, built on the PC with MSVC). The game is molten's generated C++ and ENTRY.app.cpp, as on iOS. Its GLSL ES is read off the game on
// this Mac and compiled ahead: MSL for the Mac, SPIR-V for Windows. SDL is linked in statically, so nothing else is needed to run.
// No signing with an identity and no notarising: the Mac app is signed ad hoc, which is what the linker does for arm64 anyway.
//   KEEL_SDL_SOURCE      SDL 3.4's source. Defaults to ~/.cache/keel-toolchains/SDL3-3.4.18, from android/fetch_toolchain.sh
//   KEEL_JOBS            caps parallel compile jobs
//   KEEL_DESKTOP_BUILD   keeps one native tree across builds, so a replay's cuts rebuild only what changed
//   KEEL_PC              the PC's ssh name (windows), and KEEL_PC_DIR its folder under the user's home (work/keel-desktop). KEEL_PC=none
//                        stages the PC's tree and stops, for a build machine that can't reach the PC: tools/pc_build.sh does the rest
#include <cstdlib>
#include <filesystem>
#include <fstream>

#include "project_file.hpp"
#include "states.hpp"
#include "targets.hpp"

namespace fs = std::filesystem;

namespace molten {

namespace {

std::string env_or(const char* name, const std::string& fallback) {
  const char* v = std::getenv(name);
  return v != nullptr && *v != 0 ? v : fallback;
}
std::string home() { return env_or("HOME", "."); }
std::string sdl_source() { return env_or("KEEL_SDL_SOURCE", env_or("SDL3_SOURCE_DIR", home() + "/.cache/keel-toolchains/SDL3-3.4.18")); }
std::string pc() { return env_or("KEEL_PC", "windows"); }
std::string pc_dir() { return env_or("KEEL_PC_DIR", "work/keel-desktop"); }
// KEEL_JOBS caps the build's parallel jobs, at most the machine's cores.
std::string jobs(const char* flag) {
  const std::string n = env_or("KEEL_JOBS", "");
  return n.empty() ? "" : std::string(" ") + flag + " " + shell_quote(n);
}
bool is_mac(const TargetProfile& t) { return t.id == "steam-mac" || t.id == "mac"; }
bool is_steam(const TargetProfile& t) { return t.id.rfind("steam", 0) == 0; }

bool have(const std::string& tool) {
  int status = 0;
  run_shell("command -v " + shell_quote(tool) + " >/dev/null 2>&1", status);
  return status == 0;
}

bool desktop_ready(const TargetProfile& t, const Pack*, std::string& why) {
  for (const char* tool : {"cmake", "node", "glslc"}) {
    if (!have(tool)) return why = std::string(tool) + " isn't on the path", false;
  }
  if (!fs::exists(fs::path(sdl_source()) / "CMakeLists.txt")) return why = "SDL 3.4's source isn't at " + sdl_source() + ": set KEEL_SDL_SOURCE", false;
  int status = 0;
  if (is_mac(t)) {
    run_shell("xcrun --sdk macosx --show-sdk-path >/dev/null 2>&1", status);
    if (status != 0) return why = "Xcode's macOS SDK isn't here", false;
    for (const char* tool : {"ninja", "spirv-cross"}) {
      if (!have(tool)) return why = std::string(tool) + " isn't on the path", false;
    }
    return true;
  }
  if (pc() == "none") return true;
  run_shell("ssh -n -o ConnectTimeout=8 " + shell_quote(pc()) + " cmd /c exit 0 >/dev/null 2>&1", status);
  if (status != 0) return why = "the PC (ssh " + pc() + ") isn't answering", false;
  return true;
}

int desktop_compile(const std::string& out_dir, const std::string& entry, const TargetProfile& t, const Pack*, Compiled& c, const Args& a) {
  fs::path out = fs::absolute(out_dir);
  fs::path tree = out / "build";
  if (const char* keep = std::getenv("KEEL_DESKTOP_BUILD"); keep != nullptr && *keep != 0) tree = fs::absolute(keep);
  fs::path source = tree / "source";
  std::error_code ec;
  fs::create_directories(source, ec);
  fs::path native = fs::path(target_list().folder).parent_path().parent_path() / "native";

  // Beside the entry, or named, or the plain one: state and no picture of its own.
  fs::path glue = fs::absolute(sidecar_path(entry, ".app.cpp"));
  if (const char* env = std::getenv("KEEL_APP_GLUE"); env != nullptr && *env != 0) glue = fs::absolute(env);
  if (!fs::exists(glue)) glue = native / "platform/ios/src/plain.app.cpp";
  fs::path glue_cmake = glue;
  glue_cmake.replace_extension(".cmake");

  setenv("MOLTEN_RUN_SOURCE", source.c_str(), 1);
  Slice slice;
  slice.exts = a.exts;
  int code = build_slice(entry, a.json, slice, false, a.play);
  unsetenv("MOLTEN_RUN_SOURCE");
  if (code != -1) return code;
  // A play build lists its tunables beside the app, for the editor.
  if (a.play) {
    fs::create_directories(out, ec);
    std::ofstream(out / "tunables.json", std::ios::binary) << slice.tunables;
    std::ofstream(out / "views.json", std::ios::binary) << slice.views;
    fs::remove(out / "extensions.json", ec);
    if (!slice.extensions.empty()) std::ofstream(out / "extensions.json", std::ios::binary) << slice.extensions;
  }
  // And what it starts from: a replay's inputs at frame 0, which the host plays in at tick 0 inside the editor.
  const std::string start = a.play ? start_json(entry) : "";

  const auto step = [&](const std::string& what, const std::string& command) {
    int status = 0;
    std::string output = run_shell(command + " 2>&1", status);
    if (status == 0) return true;
    if (output.size() > 1800) output = output.substr(output.size() - 1800);
    tool_error(Code::MOL0601, entry, what + ": " + output, a.json);
    return false;
  };
  // The private companion is always passed, empty or not: it's a CMake cache path, so a tree first configured without it keeps it empty.
  const std::string glue_flags = " -DKEEL_APP_GLUE=" + shell_quote(glue.string()) + " -DKEEL_APP_SOURCE=" + shell_quote(source.string()) +
                                 " -DKEEL_PRIVATE_DIR=" + shell_quote(private_folder());

  // This Mac's half, for every desktop: each shader the game asks for, on a Gfx that draws nothing, compiled ahead.
  fs::path host = tree / "host", programs = tree / "programs.json", replay_file = tree / "capture.replay.json";
  if (!a.opt("replay").empty()) fs::copy_file(a.opt("replay"), replay_file, fs::copy_options::overwrite_existing, ec);
  else std::ofstream(replay_file, std::ios::binary) << "";
  const std::string gen = have("ninja") ? " -G Ninja" : "";
  if (!step("the shader capture wouldn't configure", "cmake -S " + shell_quote(native.string()) + " -B " + shell_quote(host.string()) + gen + " -DCMAKE_BUILD_TYPE=Release -DKEEL_BUILD_TESTS=OFF -DKEEL_BUILD_GPU=ON -DKEEL_GPU_SDL=OFF -DKEEL_APP_CAPTURE=ON" + glue_flags)) return 1;
  if (!step("the shader capture wouldn't build", "cmake --build " + shell_quote(host.string()) + " --target keel_app_capture" + jobs("--parallel"))) return 1;
  if (!step("the shader capture failed", "cd " + shell_quote(tree.string()) + " && " + shell_quote((host / "platform/ios/keel_app_capture").string()) + " " + shell_quote(replay_file.string()) + " " + shell_quote(programs.string()))) return 1;
  const std::string spirv = is_mac(t) ? "" : " --spirv";
  if (!step("a shader wouldn't compile ahead", "node " + shell_quote((native / "platform/ios/tools/ahead-shaders.mjs").string()) + " " + shell_quote(programs.string()) + " " + shell_quote((tree / "ahead.inc").string()) + spirv)) return 1;

  const std::string platform = is_steam(t) ? "steam" : "desktop";
  JsonValue replay;
  bool has_replay = !a.opt("replay").empty();
  if (has_replay) {
    if (!parse_json(read_file(a.opt("replay")), replay)) return tool_error(Code::MOL0602, a.opt("replay"), "this replay isn't JSON", a.json);
    if (!a.opt("frames").empty()) replay.set("frames") = json_number(std::atoll(a.opt("frames").c_str()));
  }

  if (is_mac(t)) {
    // One universal build: arm64 and x86_64 in each object, SDL's too. 13.3 is what std::to_chars for doubles needs.
    fs::path mac = tree / "mac";
    int status = 0;
    std::string sdk = run_shell("xcrun --sdk macosx --show-sdk-path", status);
    while (!sdk.empty() && (sdk.back() == '\n' || sdk.back() == '\r')) sdk.pop_back();
    if (!step("the app wouldn't configure", "cmake -S " + shell_quote(native.string()) + " -B " + shell_quote(mac.string()) + " -G Ninja -DCMAKE_BUILD_TYPE=Release -DKEEL_BUILD_TESTS=OFF -DKEEL_BUILD_GPU=ON -DKEEL_APP_DESKTOP=ON" + glue_flags + " -DCMAKE_OSX_SYSROOT=" + shell_quote(sdk) + " '-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64' -DCMAKE_OSX_DEPLOYMENT_TARGET=13.3 -DKEEL_SDL_SOURCE=" + shell_quote(sdl_source()) + " -DKEEL_APP_AHEAD_DIR=" + shell_quote(tree.string()) + " -DKEEL_DESKTOP_PLATFORM=" + platform)) return 1;
    if (!step("the app wouldn't build", "ninja" + jobs("-j") + " -C " + shell_quote(mac.string()) + " keel_app")) return 1;
    fs::path app = out / "KEEL.app";
    fs::remove_all(app, ec);
    fs::create_directories(out, ec);
    fs::copy(mac / "platform/desktop/KEEL.app", app, fs::copy_options::recursive, ec);
    if (ec) return tool_error(Code::MOL0601, entry, "couldn't copy the app: " + ec.message(), a.json);
    // A replay goes in the bundle, so one tree serves every cut of it.
    if (has_replay) {
      fs::create_directories(app / "Contents/Resources", ec);
      std::ofstream(app / "Contents/Resources/replay.json", std::ios::binary) << write_json(replay);
      if (!fs::exists(app / "Contents/Resources/replay.json")) return tool_error(Code::MOL0601, entry, "couldn't put the replay in the app", a.json);
    }
    if (!start.empty()) {
      fs::create_directories(app / "Contents/Resources", ec);
      std::ofstream(app / "Contents/Resources/start.json", std::ios::binary) << start;
      std::ofstream(out / "start.json", std::ios::binary) << start;
    }
    // A play build of a game with a level: the entry's folder, where `P NAME` finds NAME.level.json beside it.
    if (a.play && fs::exists(source / "molten_level_link.hpp")) {
      fs::create_directories(app / "Contents/Resources", ec);
      std::ofstream(app / "Contents/Resources/level_folder", std::ios::binary) << fs::absolute(fs::path(entry), ec).parent_path().generic_string();
    }
    if (!step("the app wouldn't sign ad hoc", "codesign --force --deep --sign - " + shell_quote(app.string()))) return 1;
    c.artifact = app.string();
  } else {
    // The PC's half: this tree, the public and private native code, and SDL go over; MSVC builds there; the .exe folder comes back.
    // rsync keeps times, so the PC rebuilds only what changed.
    fs::path pack = tree / "pc";
    for (const char* dir : {"glue", "pub", "priv"}) fs::create_directories(pack / dir, ec);
    const std::string priv = private_folder();
    const std::string sync = "rsync -a --delete --exclude=.git '--exclude=._*' --exclude=.DS_Store ";
    std::string stage = sync + shell_quote(native.string()) + "/ " + shell_quote((pack / "pub/native").string()) + "/ && " +
                        sync + shell_quote(sdl_source()) + "/ " + shell_quote((pack / "sdl").string()) + "/ && " +
                        sync + shell_quote(source.string()) + "/ " + shell_quote((pack / "source").string()) + "/ && " +
                        "rm -f " + shell_quote((pack / "glue").string()) + "/* " + shell_quote((pack / "replay.json").string()) + " && " +
                        // The glue, its .cmake, and the headers beside it that it includes (play.hpp, ENTRY.host.hpp).
                        "cp -p " + shell_quote(glue.string()) + (fs::exists(glue_cmake) ? " " + shell_quote(glue_cmake.string()) : "") + " " + shell_quote((pack / "glue").string()) + "/ && " +
                        "{ for h in " + shell_quote(glue.parent_path().string()) + "/*.hpp; do [ ! -f \"$h\" ] || cp -p \"$h\" " + shell_quote((pack / "glue").string()) + "/; done; } && " +
                        "cp -p " + shell_quote((tree / "ahead.inc").string()) + " " + shell_quote(pack.string()) + "/";
    if (!priv.empty()) stage += " && mkdir -p " + shell_quote((pack / "priv").string()) + " && cp -p " + shell_quote(priv + "/plugin.json") + " " + shell_quote((pack / "priv").string()) + "/ && " + sync + shell_quote(priv + "/native") + "/ " + shell_quote((pack / "priv/native").string()) + "/";
    // A companion's games folder: its game projects, whose host headers its native code includes.
    if (!priv.empty() && fs::is_directory(priv + "/games")) stage += " && " + sync + shell_quote(priv + "/games") + "/ " + shell_quote((pack / "priv/games").string()) + "/";
    if (!step("the PC's tree wouldn't stage", stage)) return 1;
    if (has_replay) std::ofstream(pack / "replay.json", std::ios::binary) << write_json(replay);
    if (!step("the PC's tree wouldn't pack", "COPYFILE_DISABLE=1 tar czf " + shell_quote((tree / "pc.tgz").string()) + " -C " + shell_quote(pack.string()) + " .")) return 1;
    fs::path folder = out / "KEEL";
    if (pc() == "none") {
      // This machine can't reach the PC: the staged tree waits for tools/pc_build.sh, run from one that can.
      tool_error(Code::MOL0601, entry, "staged for the PC, not built: run native/platform/desktop/tools/pc_build.sh " + shell_quote(tree.string()) + " " + shell_quote(out.string()) + " " + platform + " " + t.id + " from a machine that reaches it", a.json);
      return 3;
    }
    if (!step("MSVC on the PC stopped", "sh " + shell_quote((native / "platform/desktop/tools/pc_build.sh").string()) + " " + shell_quote(tree.string()) + " " + shell_quote(out.string()) + " " + platform + " " + t.id)) return 1;
    c.artifact = folder.string();
  }
  long long total = 0;
  for (const auto& f : fs::recursive_directory_iterator(c.artifact, ec)) {
    if (f.is_regular_file(ec)) total += (long long)f.file_size(ec);
  }
  c.rom = total;
  return -1;
}

}  // namespace

const Builder* desktop_builder() {
  static const Builder desktop{"desktop: Xcode universal on this Mac, MSVC on the PC", desktop_ready, desktop_compile};
  return &desktop;
}

}  // namespace molten
