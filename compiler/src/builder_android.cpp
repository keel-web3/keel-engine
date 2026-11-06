// The Android builder: Molten's C++, the game's own file and the NDK to an APK. native/platform/android holds what it runs.
#include <cstdlib>
#include <cstdio>
#include <filesystem>

#include "project_file.hpp"
#include "targets.hpp"

namespace fs = std::filesystem;

namespace molten {

namespace {

std::string sdk_home() {
  if (const char* env = std::getenv("ANDROID_HOME")) return env;
  const char* home = std::getenv("HOME");
  return std::string(home != nullptr ? home : "") + "/Library/Android/sdk";
}

fs::path engine_root() { return fs::path(target_list().folder).parent_path().parent_path(); }

bool android_ready(const TargetProfile&, const Pack*, std::string& why) {
  const char* home = std::getenv("HOME");
  const fs::path cache = fs::path(home != nullptr ? home : "") / ".cache/keel-toolchains";
  const char* capture = std::getenv("KEEL_MOBILE_CAPTURE_BUILD");
  const char* source = std::getenv("KEEL_SDL_SOURCE");
  const fs::path sdl = capture && std::string(capture) == "1" && source && *source ? fs::path(source) : cache / "SDL3-3.4.18";
  if (!fs::exists(sdk_home() + "/ndk/28.2.13676358/build/cmake/android.toolchain.cmake")) {
    why = "Android NDK 28.2.13676358 isn't under " + sdk_home() + ": set ANDROID_HOME";
    return false;
  }
  if (!fs::exists(sdl / "CMakeLists.txt")) {
    const std::string where = capture && std::string(capture) == "1" && source && *source ? sdl.string() : cache.string();
    why = "SDL 3.4.18 isn't in " + where + ": run native/platform/android/fetch_toolchain.sh";
    return false;
  }
  return true;
}

int android_compile(const std::string& dir, const std::string& entry, const TargetProfile&, const Pack*, Compiled& c, const Args& a) {
  const bool capture = a.opt("mobile-capture") == "1";
  fs::path game = sidecar_path(entry, ".android.cpp");
  if (const char* file = std::getenv("KEEL_ANDROID_GAME"); file != nullptr && *file != 0) game = file;
  if (capture && !fs::exists(game)) {
    const char* custom_app = std::getenv("KEEL_APP_GLUE");
    if (fs::exists(sidecar_path(entry, ".app.cpp")) || (custom_app && *custom_app))
      return tool_error(Code::MOL0601, entry, "Android capture needs an .android.cpp for a game with custom .app.cpp glue", a.json);
    game = engine_root() / "native/platform/android/src/plain_capture.android.cpp";
  }
  if (!fs::exists(game)) return tool_error(Code::MOL0601, entry, "this game has no " + game.string() + ", the file that gives the app its picture: see keel/platform/android_game.hpp", a.json);
  fs::path out = fs::absolute(dir);
  std::error_code ec;
  fs::create_directories(out / "source", ec);

  // The same files `molten step` builds natively, kept. A first step also proves they run here.
  int status = 0;
  std::string self = shell_quote(fs::canonical("/proc/self/exe", ec).string());
  if (ec) self = shell_quote((engine_root() / "compiler/build/molten").string());
  std::string output;
  if (capture) {
    setenv("MOLTEN_RUN_SOURCE", (out / "source").c_str(), 1);
    Slice slice;
    int code = build_slice(entry, a.json, slice, false, true);
    unsetenv("MOLTEN_RUN_SOURCE");
    if (code != -1) return code;
  } else {
    output = run_shell("MOLTEN_RUN_SOURCE=" + shell_quote((out / "source").string()) + " " + self + " step " + shell_quote(entry) + " --ticks 1 --seed 1 --save " + shell_quote((out / "first.run.json").string()) + " --json 2>&1", status);
    if (status != 0) return tool_error(Code::MOL0601, entry, "this didn't run natively: " + output.substr(0, 1800), a.json);
  }

  const char* jobs = std::getenv("KEEL_JOBS");
  const std::string capture_env = capture ? "KEEL_MOBILE_CAPTURE_BUILD=1 CMAKE_BUILD_PARALLEL_LEVEL=" + shell_quote(jobs && *jobs ? jobs : "2") +
                                             " KEEL_APK_BUILD=" + shell_quote((out / "apk-capture").string()) +
                                             " KEEL_APK_DEBUG_KEY=" + shell_quote((out / "capture-debug.keystore").string()) + " " : "";
  std::string command = capture_env + "sh " + shell_quote((engine_root() / "native/platform/android/build_game.sh").string()) + " " + shell_quote(fs::absolute(game).string()) + " " + shell_quote(fs::absolute(game).parent_path().string()) + " " + shell_quote((out / "source").string()) + " " + shell_quote(out.string());
  if (!a.opt("replay").empty()) command += " " + shell_quote(fs::absolute(a.opt("replay")).string());
  output = run_shell(command + " 2>&1", status);
  if (status != 0) return tool_error(Code::MOL0601, entry, "the Android build stopped: " + (output.size() > 1800 ? output.substr(output.size() - 1800) : output), a.json);
  c.artifact = (out / "game.apk").string();
  c.rom = (long long)fs::file_size(c.artifact, ec);
  return -1;
}

}  // namespace

const Builder* android_builder() {
  static const Builder android{"Android NDK", android_ready, android_compile};
  return &android;
}

int build_app(const TargetProfile& t, const Pack* pack, const std::string& entry, const Args& a) {
  Compiled c;
  int code = builder_for(t, pack)->compile(a.out, entry, t, pack, c, a);
  if (code != -1) return code;
  JsonValue out;
  out.set("ok").kind = JsonValue::Bool;
  out.set("ok").yes = true;
  out.set("rom") = json_text(c.artifact);
  out.set("romBytes") = json_number(c.rom);
  if (a.play) out.set("tunables") = json_text((std::filesystem::absolute(a.out) / "tunables.json").string());
  if (a.json) std::puts(with_notices(write_json(out)).c_str());
  else std::printf("%s: %lld bytes\n", c.artifact.c_str(), c.rom);
  return 0;
}

}  // namespace molten
