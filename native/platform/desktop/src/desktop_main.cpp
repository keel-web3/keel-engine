// The desktop app shell: SDL's window on Metal (Mac) or Vulkan (Windows, Linux) through keel_gpu, keys and pads, and a built-in replay
// when there is one. ESC, closing the window and the system's quit all keep the save and leave.
//   KEEL_SHOTS=900,1500   PNGs of those frames, 1280 by 720, in KEEL_OUT
//   KEEL_SNAPS=600,1200   molten snapshots of those frames, in KEEL_OUT
//   KEEL_SNAP_START=1     a snapshot and a PNG of the first frame, as start.json and start.png, whatever the frame's number
//   KEEL_PACE=live        a replay plays at 60 frames a second and draws each one, rather than as fast as it can
//   KEEL_QUIT=1           leaves when the replay is done
//   KEEL_NO_REPLAY=1      plays by hand, from the save, though a replay is in the build
//   KEEL_OUT=DIR          where the report, stats and pictures go. Without it, only last-run.json, beside the saves
//   KEEL_SAVE_DIR=DIR     saves here rather than in the player's own folder
//   --tape-out FILE       play a fresh session and save its tape on exit (recording is otherwise off)
//   KEEL_PRESS=escape@N   for tests: after N frames drawn, puts ESC (or `close`, the window's close button) in SDL's event queue. The OS
//                         doesn't send it, so this proves the shell's handling, not the key's path to it
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#undef near  // windows.h's, which keel::exact::Camera uses as a name
#undef far
#else
#include <sys/resource.h>
#endif
#if defined(__APPLE__)
#include <sys/sysctl.h>
#endif

#include "editor_cameras.hpp"
#include "editor_ext.hpp"
#include "editor_link.hpp"
#include "editor_scene.hpp"
#include "editor_states.hpp"
#include "editor_trace.hpp"
#include "editor_view.hpp"
#ifdef KEEL_APP_PLAY_TAPES
#include "play_tape_io.hpp"
#if !defined(_WIN32)
#include "replay_export.hpp"
#endif
#include "keel/json.hpp"
#include "keel/platform/atomic_file.hpp"
#if defined(_WIN32)
#include "molten_tune.hpp"
#endif
#endif
#include "keel/exact/raster.hpp"
#include "keel/platform/desktop.hpp"
#include "keel/platform/ios.hpp"

using namespace keel::platform;
namespace gpu = keel::gpu;
namespace fs = std::filesystem;

#ifndef KEEL_DESKTOP_PLATFORM
#define KEEL_DESKTOP_PLATFORM "desktop"
#endif
#ifndef KEEL_DESKTOP_NAME
#define KEEL_DESKTOP_NAME "KEEL"
#endif

namespace {

std::set<long long> frames_in(const char* name) {
  std::set<long long> out;
  if (const char* text = std::getenv(name)) {
    std::stringstream list(text);
    for (std::string one; std::getline(list, one, ',');) out.insert(std::atoll(one.c_str()));
  }
  return out;
}

void write_text(const fs::path& path, const std::string& text) { std::ofstream(path, std::ios::binary) << text; }

/** The most memory this process has held, in bytes. */
long long peak_bytes() {
#if defined(_WIN32)
  PROCESS_MEMORY_COUNTERS pmc{};
  return K32GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof pmc) ? (long long)pmc.PeakWorkingSetSize : 0;
#else
  rusage u{};
  getrusage(RUSAGE_SELF, &u);
#if defined(__APPLE__)
  return (long long)u.ru_maxrss;
#else
  return (long long)u.ru_maxrss * 1024;
#endif
#endif
}

/** The half of a universal build that's running, and whether Rosetta is translating it. */
std::string arch() {
#if defined(__x86_64__) || defined(_M_X64)
  std::string out = "x86_64";
#elif defined(__aarch64__) || defined(_M_ARM64)
  std::string out = "arm64";
#else
  std::string out = "other";
#endif
#if defined(__APPLE__)
  int translated = 0;
  std::size_t size = sizeof translated;
  if (sysctlbyname("sysctl.proc_translated", &translated, &size, nullptr, 0) == 0 && translated == 1) out += ", under Rosetta";
#endif
  return out;
}

double percentile(std::vector<double> v, double p) {
  if (v.empty()) return 0;
  std::sort(v.begin(), v.end());
  return v[std::min(v.size() - 1, std::size_t(p * double(v.size())))];
}

std::string quoted(const std::string& s) {
  std::string out = "\"";
  for (char c : s) out += (c == '"' || c == '\\') ? std::string("\\") + c : std::string(1, c);
  return out + "\"";
}

// Keys and pads, as the game's one pad. Arrows and the left stick steer; each of the game's buttons names its key and pad button.
struct Input {
  std::vector<TouchButton> buttons;
  std::vector<SDL_Gamepad*> pads;
  bool bound = false;   // Some button names a key or a pad button.
  bool taken = false;   // Someone pressed something: the replay hands over.
  const bool* editor_keys = nullptr;  // Playing inside the KEEL editor: its keys, not this window's.

  Pad read() const {
    Pad p;
    const bool* keys = editor_keys != nullptr ? editor_keys : SDL_GetKeyboardState(nullptr);
    p.left_x = float(keys[SDL_SCANCODE_RIGHT] - keys[SDL_SCANCODE_LEFT]);
    p.left_y = float(keys[SDL_SCANCODE_DOWN] - keys[SDL_SCANCODE_UP]);
    for (const TouchButton& b : buttons) {
      if (!b.key.empty()) {
        const SDL_Scancode code = SDL_GetScancodeFromName(b.key.c_str());
        if (code != SDL_SCANCODE_UNKNOWN && keys[code]) p.buttons |= b.bit;
      }
    }
    for (SDL_Gamepad* g : pads) {
      const auto axis = [&](SDL_GamepadAxis a) {
        const float v = float(SDL_GetGamepadAxis(g, a)) / 32767.0f;
        return std::abs(v) < 0.15f ? 0.0f : std::clamp(v, -1.0f, 1.0f);
      };
      if (p.left_x == 0) p.left_x = axis(SDL_GAMEPAD_AXIS_LEFTX);
      if (p.left_y == 0) p.left_y = axis(SDL_GAMEPAD_AXIS_LEFTY);
      p.right_x = axis(SDL_GAMEPAD_AXIS_RIGHTX), p.right_y = axis(SDL_GAMEPAD_AXIS_RIGHTY);
      for (const TouchButton& b : buttons) {
        if (b.pad.empty()) continue;
        const SDL_GamepadButton button = SDL_GetGamepadButtonFromString(b.pad.c_str());
        if (button != SDL_GAMEPAD_BUTTON_INVALID && SDL_GetGamepadButton(g, button)) p.buttons |= b.bit;
      }
    }
    return p;
  }
};

// Mac's logout and Windows' shutdown can end the process before the loop comes round again, so the save lands inside the call.
struct Shell {
  App* app = nullptr;
  DesktopPlatform* platform = nullptr;
  bool kept = false;
};

bool SDLCALL watch(void* data, SDL_Event* e) {
  Shell& s = *static_cast<Shell*>(data);
  if (e->type == SDL_EVENT_TERMINATING && s.app != nullptr) {
    s.platform->tell(Lifecycle::quitting);
    s.app->keep();
    s.kept = true;
  }
  return true;
}

}  // namespace

#if !defined(_WIN32)
// A play build (molten build --play) defines these in its molten_tune_link.hpp, and they win over these. Any other build has
// none of its numbers open, so `v` is refused. Windows has no editor link, so it needs neither.
extern "C" __attribute__((weak)) int keel_tune(const char* name, const char* value, const char** said) {
  static std::string line;
  line = std::string("Refused v ") + name + (*value != 0 ? std::string(" ") + value : std::string()) + ": this build takes no tunings: build it with --play";
  *said = line.c_str();
  return 0;
}
extern "C" __attribute__((weak)) void keel_tune_apply() {}
extern "C" __attribute__((weak)) void keel_tune_clear() {}
extern "C" __attribute__((weak)) const char* keel_tunings() { return ""; }
extern "C" __attribute__((weak)) const char* keel_tune_source() { return ""; }
// A play build of a game with a level defines this in its molten_level_link.hpp.
extern "C" __attribute__((weak)) int keel_level(const char*, const char** said) {
  *said = "Refused the level: this build takes no level: build a game with a `level` line with --play";
  return 0;
}
// And the file the next one came from, for `objects`; and `P NAME` for a level beside the entry (-1: there's none).
extern "C" __attribute__((weak)) void keel_level_file(const char*) {}
extern "C" __attribute__((weak)) int keel_level_place(const char*, const char*, const char**) { return -1; }
// And its states, in its molten_state.hpp: `S` writes a state file and `L` reads one. Any other build keeps none.
extern "C" __attribute__((weak)) const char* keel_state_save(const char*, const char*, long long, const char*, const char*, long long) { return nullptr; }
extern "C" __attribute__((weak)) int keel_state_load(const char*, const char**, const char**, const char**, long long*, long long*, const char**, const char** said) {
  *said = "this build keeps no states: build it with --play";
  return 0;
}
// A play build whose molten.json says "record": true defines this in its molten_record.hpp: Play keeps a tape from the start.
extern "C" __attribute__((weak)) int keel_record() { return 0; }
// A play build of a game whose level has a seed or generates things defines these in its molten_level_link.hpp: the seed
// its level draws from now (-1 when it has none), and a new one, with a note for each thing nothing fits at it.
extern "C" __attribute__((weak)) long long keel_level_seed() { return -1; }
extern "C" __attribute__((weak)) const char* keel_seed(long long) { return ""; }
// And its class views, in its molten_view_link.hpp: `C` draws as one class. Any other build draws only as itself.
extern "C" __attribute__((weak)) int keel_view_class(const char*, const char** said) {
  *said = "this build has no class views: build it with --play";
  return 0;
}
extern "C" __attribute__((weak)) void keel_view_size(int* width, int* height, int* depth, int* colours) { *width = 0, *height = 0, *depth = 24, *colours = 0; }
// And what each call it draws is, for `? X Y`: none, here.
extern "C" __attribute__((weak)) void keel_view_begin(int, long long, long long) {}
extern "C" __attribute__((weak)) long long keel_view_calls() { return 0; }
extern "C" __attribute__((weak)) const char* keel_view_thing(long long) { return ""; }
// And its places, for `P NAME`: the menus and scenes it declares, and whether each shows now. Any other build has only start.
extern "C" __attribute__((weak)) int keel_place_count() { return 0; }
extern "C" __attribute__((weak)) const char* keel_place_name(int) { return ""; }
extern "C" __attribute__((weak)) int keel_place_shows(int) { return 0; }
// And its Scene's objects, for `objects`, `sel` and `cam frame`: none here.
extern "C" __attribute__((weak)) const char* keel_objects() { return "{\"tick\": 0, \"count\": 0, \"objects\": [], \"why\": \"this build lists no objects: build it with --play\"}"; }
extern "C" __attribute__((weak)) int keel_object_find(const char*, int*, long long*, const char** said) {
  *said = "this build lists no objects: build it with --play";
  return 0;
}
// Only the kind and row (no JSON): `sel` finds its object again each tick a game plays.
extern "C" __attribute__((weak)) int keel_object_row(const char* id, int* kind, long long* row) {
  const char* said = "";
  return keel_object_find(id, kind, row, &said);
}
extern "C" __attribute__((weak)) void keel_view_hide(int, long long) {}
extern "C" __attribute__((weak)) void keel_view_only(int, long long) {}
// And, with a level's shapes, where the app puts a spot on the level (App::level_to_world), for their pos in `objects`.
extern "C" __attribute__((weak)) void keel_level_to_world(void (*)(void*, double, double, double*), void*) {}
namespace {
void level_to_world_of(void* app, double x, double y, double out[3]) { static_cast<App*>(app)->level_to_world(x, y, out); }
}  // namespace

// A play build of a game with `camera` lines defines these in its molten_camera_link.hpp (M16, editor_cameras.hpp): its
// cameras, for `cams` and `cam use|set|blend`. Any other build has none.
extern "C" __attribute__((weak)) int keel_cam_count() { return 0; }
extern "C" __attribute__((weak)) const char* keel_cams() { return "{\"tick\": 0, \"live\": null, \"blend\": null, \"count\": 0, \"cameras\": [], \"why\": \"this build has no cameras: a game's `camera` lines, built with --play\"}"; }
extern "C" __attribute__((weak)) int keel_cam_frame(const char*, double*, const char** said) {
  *said = "this build has no cameras: a game's `camera` lines, built with --play";
  return 0;
}
extern "C" __attribute__((weak)) void keel_cam_mix(const double* a, const double*, double, const char*, double* out) {
  for (int i = 0; i < 11; i += 1) out[i] = a[i];
}
extern "C" __attribute__((weak)) int keel_cam_set(const char*, const char*, const char*, const char** said) {
  *said = "Refused cam set: this build has no cameras";
  return 0;
}
extern "C" __attribute__((weak)) const char* keel_cam_objects() { return ""; }
// A play build defines these in its molten_ext_link.hpp (M19, editor_ext.hpp): the game's facts, the plan of the extensions
// built in with --ext, and the game's columns. A build without them refuses the feed, view, engine and ext lines.
extern "C" __attribute__((weak)) const char* keel_ext_facts() { return ""; }
extern "C" __attribute__((weak)) const char* keel_ext_plan() { return ""; }
extern "C" __attribute__((weak)) void keel_ext_want(int, int) {}
extern "C" __attribute__((weak)) void keel_ext_read() {}
extern "C" __attribute__((weak)) long long keel_ext_tick() { return 0; }
extern "C" __attribute__((weak)) long long keel_ext_rows(int) { return 0; }
extern "C" __attribute__((weak)) const char* keel_ext_cell(int, long long) { return ""; }
extern "C" __attribute__((weak)) int keel_ext_num(int, long long, double*) { return 0; }
// And its Flow trace (E5, molten_trace_link.hpp, editor_trace.hpp): a build with none says "" and refuses `trace on`.
extern "C" __attribute__((weak)) const char* keel_trace_graph() { return ""; }
extern "C" __attribute__((weak)) int keel_trace_start(const char*, long long, long long, const char** said) {
  *said = "this build has no Flow trace: build it with molten build --play";
  return 0;
}
extern "C" __attribute__((weak)) void keel_trace_stop() {}
extern "C" __attribute__((weak)) const char* keel_trace_take(int) { return "{\"samples\":[],\"dropped\":0,\"waiting\":0,\"firstSeq\":null,\"lastSeq\":null,\"seq\":0}"; }
// And its UI layer (M17: plain.app.cpp has a game's), for `ui on|off`, `? X Y`, `objects` and `sel ui:ID`: none here, so
// keel_ui_shown says -1.
extern "C" __attribute__((weak)) void keel_ui_show(int) {}
extern "C" __attribute__((weak)) int keel_ui_shown() { return -1; }
extern "C" __attribute__((weak)) const char* keel_ui_elements(int, int) { return "[]"; }
extern "C" __attribute__((weak)) const char* keel_ui_at(int, int, int, int) { return ""; }
// The game's UI kit (M18), for the link's `kit` lines: the line in, its reply out ("" for a game with no kit, "!" and why
// for a line it refuses).
extern "C" __attribute__((weak)) const char* keel_ui_kit(const char*) { return ""; }
extern "C" __attribute__((weak)) int keel_ui_find(const char*, int, int, int*, const char** said) {
  *said = "this game has no UI layer";
  return 0;
}
// `objects` with a game's UI elements in its list too, each {"id": "ui:SCREEN.PART", "what": "ui", "layer": "ui", "type",
// "screen", "rect", "focus"}, laid out at the picture's size, and its count with them.
static std::string with_ui(const std::string& objects, int width, int height) {
  if (keel_ui_shown() < 0) return objects;
  std::string ui = keel_ui_elements(width, height);
  if (ui.size() <= 2) return objects;
  ui = ui.substr(1, ui.size() - 2);
  std::string out = objects;
  const std::size_t list = out.find("\"objects\": [");
  const std::size_t end = list == std::string::npos ? list : out.rfind(']');
  if (end == std::string::npos || end < list) return out;
  out.insert(end, (end == list + 12 ? "" : ", ") + ui);
  std::size_t more = 0;
  for (std::size_t at = ui.find("\"what\": \"ui\""); at != std::string::npos; at = ui.find("\"what\": \"ui\"", at + 1)) more += 1;
  const std::size_t count = out.find("\"count\": ");
  if (count != std::string::npos && count < list) {
    std::size_t n = 0, at = count + 9;
    while (at < out.size() && out[at] >= '0' && out[at] <= '9') n = n * 10 + std::size_t(out[at] - '0'), at += 1;
    out.replace(count + 9, at - count - 9, std::to_string(n + more));
  }
  return out;
}
#endif

int main(int argc, char** argv) {
  SDL_SetHint(SDL_HINT_APP_NAME, KEEL_DESKTOP_NAME);
  if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
    std::fprintf(stderr, "keel: %s\n", SDL_GetError());
    return 1;
  }
  const std::string base = SDL_GetBasePath() != nullptr ? SDL_GetBasePath() : "";
  // A play build of a game with a level: the entry's folder, for `P NAME` (the builder's level_folder, or KEEL_LEVEL_FOLDER).
  std::string level_folder;
  if (std::getenv("KEEL_LEVEL_FOLDER") != nullptr) {
    level_folder = std::getenv("KEEL_LEVEL_FOLDER");
  } else if (std::ifstream in(fs::path(base) / "level_folder", std::ios::binary); in) {
    std::getline(in, level_folder);
  }
  std::string folder = std::getenv("KEEL_SAVE_DIR") != nullptr ? std::getenv("KEEL_SAVE_DIR") : desktop_save_folder("KEEL", KEEL_DESKTOP_NAME);
  if (folder.empty()) folder = (fs::path(base) / "saves").string();
  const fs::path out = std::getenv("KEEL_OUT") != nullptr ? fs::path(std::getenv("KEEL_OUT")) : fs::path();
  const fs::path log_file = fs::path(folder).parent_path() / "last-run.json";
  std::error_code ec;
  fs::create_directories(folder, ec);
  if (!out.empty()) fs::create_directories(out, ec);
  const auto fail = [&](const std::string& why) {
    std::fprintf(stderr, "keel: %s\n", why.c_str());
    if (!out.empty()) write_text(out / "report.json", "{\"type\":\"done\",\"bad\":" + quoted(why) + "}\n");
    write_text(log_file, "{\"bad\":" + quoted(why) + "}\n");
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, KEEL_DESKTOP_NAME, why.c_str(), nullptr);
    return 1;
  };

#if defined(__APPLE__)
  const SDL_GPUShaderFormat format = SDL_GPU_SHADERFORMAT_MSL;
  const char* driver = "metal";
  const SDL_WindowFlags api = SDL_WINDOW_METAL;
#else
  const SDL_GPUShaderFormat format = SDL_GPU_SHADERFORMAT_SPIRV;
  const char* driver = "vulkan";
  const SDL_WindowFlags api = SDL_WINDOW_VULKAN;
#endif
#ifdef KEEL_APP_PLAY_TAPES
  std::string tape_out;
  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], "--tape-out") == 0) {
      if (i + 1 >= argc || *argv[i + 1] == 0) return fail("--tape-out needs a file path");
      tape_out = argv[++i];
    }
  }
#endif
  keel_editor::Link* editor = keel_editor::Link::from_env();
  SDL_Window* window = SDL_CreateWindow(KEEL_DESKTOP_NAME, 1280, 720, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | api | (editor != nullptr ? SDL_WINDOW_HIDDEN : 0));
  if (window == nullptr) return fail(SDL_GetError());
  SDL_GPUDevice* device = SDL_CreateGPUDevice(format, false, driver);
  if (device == nullptr) return fail(std::string("no ") + driver + " device: " + SDL_GetError());
  if (!SDL_ClaimWindowForGPUDevice(device, window)) return fail(SDL_GetError());
  auto gfx = gpu::make_sdl_gfx(device);
  gpu::sdl_use_ahead_shaders(*gfx, ahead_finder());

  std::string replay;
  // Replay previews keep start.json's frame-zero inputs. Manual Play starts as the standalone game does, without
  // importing the replay's controls; its own input then goes on the tape.
  std::string start_inputs = "[]";
  if (std::getenv("KEEL_NO_REPLAY") == nullptr) {
    std::ifstream in(fs::path(base) / "start.json", std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const std::size_t from = text.find("\"inputs\":"), end = text.rfind('}');
    if (from != std::string::npos && end != std::string::npos && end > from + 9) start_inputs = text.substr(from + 9, end - from - 9);
  }
#ifdef KEEL_APP_PLAY_TAPES
  const std::string built_start_inputs = start_inputs;
#endif
  // The scene seed (`seed N`): `event begin` gets it, and the level's generators draw from it. Unset, it's the level's own seed,
  // else KEEL_EDITOR_SEED, else 1, as before.
  long long scene_seed = -1;
#if !defined(_WIN32)
  scene_seed = keel_level_seed();
#endif
  const auto run_seed = [&]() -> std::string {
    if (scene_seed >= 0) return std::to_string(scene_seed);
    return std::getenv("KEEL_EDITOR_SEED") != nullptr ? std::getenv("KEEL_EDITOR_SEED") : "1";
  };
  const auto fresh = [&] { return std::string("{\"seed\":") + run_seed() + ",\"frames\":0,\"inputs\":" + start_inputs + "}"; };
#ifdef KEEL_APP_PLAY_TAPES
  if (editor != nullptr || !tape_out.empty()) replay = fresh();
#else
  if (editor != nullptr) replay = fresh();
#endif
  else if (std::getenv("KEEL_NO_REPLAY") == nullptr) {
    std::ifstream in(fs::path(base) / "replay.json", std::ios::binary);
    replay.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
  }
  DesktopPlatform platform(KEEL_DESKTOP_PLATFORM, folder);
  if (SteamCloud* cloud = platform.cloud()) std::fprintf(stderr, "keel: %s\n", cloud->why().c_str());
  Shell shell;
  shell.platform = &platform;
  SDL_AddEventWatch(watch, &shell);
  std::unique_ptr<App> app = make_app(*gfx, platform, replay);
  if (!app->error().empty()) return fail(app->error());
#ifdef KEEL_APP_PLAY_TAPES
  std::string built_level;
  const bool built_level_available = app->level_bytes(built_level);
#endif
#if !defined(_WIN32)
  keel_level_to_world(&level_to_world_of, app.get());
#endif
  // Inside the editor, the class it draws as (editor_view.hpp): KEEL_EDITOR_CLASS, or --class C. Only the picture changes.
  std::string drawn_as;
  for (int i = 1; i + 1 < argc; i += 1) {
    if (std::strcmp(argv[i], "--class") == 0) drawn_as = argv[i + 1];
  }
  if (drawn_as.empty() && std::getenv("KEEL_EDITOR_CLASS") != nullptr) drawn_as = std::getenv("KEEL_EDITOR_CLASS");
  std::string class_said;  // The class line, as `C` alone says it again.
  const auto draw_as = [&](const std::string& name) {
#if !defined(_WIN32)
    const char* said = "";
    if (keel_view_class(name.c_str(), &said) != 0) class_said = said, drawn_as = name, std::printf("class %s\n", said);
    else std::printf("Refused the class %s: %s\n", name.c_str(), said);
#else
    std::printf("Refused the class %s: Windows has no editor link\n", name.c_str());
#endif
    std::fflush(stdout);
  };
  if (editor != nullptr && !drawn_as.empty()) {
    const std::string name = drawn_as;
    drawn_as.clear();
    draw_as(name);
  }
  // The picture a frame is drawn at: the class's own size, else the editor's; and the colours it keeps.
  const auto view_size = [&](int& w, int& h, int& depth, int& colours) {
    w = 0, h = 0, depth = 24, colours = 0;
#if !defined(_WIN32)
    keel_view_size(&w, &h, &depth, &colours);
#endif
    if (w <= 0 || h <= 0) w = editor->width(), h = editor->height();
  };
  shell.app = app.get();
  const int loaded = platform.reads();

  Input input;
  input.buttons = app->buttons();
  if (editor != nullptr) input.editor_keys = editor->keys();
  for (const TouchButton& b : input.buttons) input.bound = input.bound || !b.key.empty() || !b.pad.empty();
  // A game that names no keys gets its touch buttons drawn, and the mouse as a finger.
  TouchPad touch;
  std::unique_ptr<TouchOverlay> overlay;
  if (!input.bound && !input.buttons.empty()) {
    SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS, "1");
    touch.set_buttons(input.buttons);
    overlay = std::make_unique<TouchOverlay>(*gfx);
    if (!overlay->error.empty()) return fail(overlay->error);
  }

  const std::set<long long> shots = frames_in("KEEL_SHOTS"), snaps = frames_in("KEEL_SNAPS");
  const bool live = std::getenv("KEEL_PACE") != nullptr && std::string(std::getenv("KEEL_PACE")) == "live";
  const bool quit_when_done = std::getenv("KEEL_QUIT") != nullptr;
  const auto picture_to = [&](const fs::path& file) {
    const gpu::Texture picture = app->draw(1280, 720, true);
    gfx->finish();
    std::vector<std::uint8_t> rgba;
    if (gfx->read_rgba8(picture, rgba, true)) {
      const std::vector<std::uint8_t> png = keel::exact::png_of(rgba, 1280, 720);
      std::ofstream(file, std::ios::binary).write(reinterpret_cast<const char*>(png.data()), std::streamsize(png.size()));
    }
  };
  const auto stops = [&] {
    if (out.empty()) return;
    const long long f = app->frame();
    if (snaps.count(f) != 0) write_text(out / ("snap-" + std::to_string(f) + ".json"), app->snapshot());
    if (shots.count(f) != 0) picture_to(out / ("game-" + std::to_string(f) + ".png"));
  };
  if (!out.empty() && std::getenv("KEEL_SNAP_START") != nullptr) {
    write_text(out / "start.json", app->snapshot());
    picture_to(out / "start.png");
  }

  using Clock = std::chrono::steady_clock;
  const bool has_script = app->scripted();
  bool reported = !has_script, running = true;
  std::string quit_by = "replay done";
  double debt = 0;
  std::vector<double> frame_ms, draw_ms;
  frame_ms.reserve(1 << 16), draw_ms.reserve(1 << 16);
  // KEEL_EDITOR_TIMES=FILE: each editor frame's number, the milliseconds its drawing took and those of them the selection's
  // ring took (finding it, tracing or drawing it, painting it), a line each, for timings.
  FILE* times = std::getenv("KEEL_EDITOR_TIMES") != nullptr ? std::fopen(std::getenv("KEEL_EDITOR_TIMES"), "w") : nullptr;
  auto then = Clock::now(), last_frame = Clock::now();
  const auto stats = [&] {
    std::ostringstream s;
    double total = 0, worst = 0;
    for (double ms : draw_ms) total += ms, worst = std::max(worst, ms);
    s << "{\"renderer\":" << quoted(gfx->renderer()) << ",\"platform\":" << quoted(platform.name()) << ",\"framesDrawn\":" << draw_ms.size()
      << ",\"drawMeanMs\":" << (draw_ms.empty() ? 0 : total / double(draw_ms.size())) << ",\"drawP50Ms\":" << percentile(draw_ms, 0.5) << ",\"drawP95Ms\":" << percentile(draw_ms, 0.95)
      << ",\"drawWorstMs\":" << worst << ",\"frameP50Ms\":" << percentile(frame_ms, 0.5) << ",\"frameP95Ms\":" << percentile(frame_ms, 0.95) << ",\"frameWorstMs\":" << percentile(frame_ms, 1.0)
      << ",\"over16ms\":" << std::count_if(frame_ms.begin(), frame_ms.end(), [](double ms) { return ms > 16.7; })
      << ",\"over33ms\":" << std::count_if(frame_ms.begin(), frame_ms.end(), [](double ms) { return ms > 33.3; }) << ",\"peakBytes\":" << peak_bytes() << "}\n";
    return s.str();
  };
  const auto report = [&] {
    reported = true;
    if (out.empty()) return;
    write_text(out / "report.json", app->done_line() + "\n");
    write_text(out / "stats.json", stats());
  };
  if (has_script) stops();
  // Recording: off unless the game's molten.json says "record": true, the app is started with --record (for agents and tests),
  // or the editor says `record on`. With it on, inside the editor, every tick played goes on a tape with the taps between them,
  // so it can go back to any tick and on from there. Going on from an earlier tick by hand cuts the tape there: what's played
  // next is the new story. With it off, nothing is kept: no tape, no held states, nothing to save as a tape or a moment.
#ifdef KEEL_APP_PLAY_TAPES
  bool recording = !tape_out.empty();
#if !defined(_WIN32)
  recording = recording || keel_record() != 0;
#endif
#else
  bool recording = false;
#if !defined(_WIN32)
  recording = keel_record() != 0;
#endif
#endif
  for (int i = 1; i < argc; i += 1) recording = recording || std::strcmp(argv[i], "--record") == 0;
  std::vector<Pad> tape;
#ifdef KEEL_APP_PLAY_TAPES
  std::map<long long, std::vector<keel_tape::Tap>> tape_taps;
  std::string level_edit;
  bool has_level_edit = false;
  bool history_proof = true;
  std::vector<std::pair<std::string, std::string>> history_tunings;
  std::string level_edit_error;
#else
  std::map<long long, std::vector<std::pair<int, int>>> tape_taps;
#endif
  long long at = 0;
  // Each new world the game plays (a fresh start, a state loaded, a held state put back) counts here, and stops the Flow
  // trace at once: its subscription ends with the old world (editor_trace.hpp).
  long long world_serial = 0;
  std::string world_why;
  const auto new_world = [&](const char* why) {
    world_serial += 1, world_why = why;
    keel_trace_stop();
  };
  // A tape starts at tick 0 of a fresh start, or at the tick recording came on, when it came on mid-play: `tape_base` is the game
  // then, and nothing before it can be reached.
  long long tape_from = 0;
  std::unique_ptr<AppState> tape_base;
  const auto tape_end = [&] { return tape_from + (long long)tape.size(); };
  // A play build's tunings: `v` keeps a value, and it's played from tick 0 at the next fresh start. `played` is what the tape
  // was played with: KEY VALUE lines, empty for the source's own values.
  bool retune = false;
  std::string played;
  // A play build's saved states (editor_states.hpp): one held every K ticks, before that tick's taps, so `g` puts back the
  // nearest and steps on. An app with no state() holds none, and `g` back plays from tick 0 as it always has. Only with recording.
  keel_editor::States<AppState> states;
  const auto hold_state = [&] {
    if (editor != nullptr && recording && states.due(at)) states.hold(at, [&] { return app->state(); });
  };
  std::vector<std::string> place_replies;  // `P NAME`'s, said with the frame that shows it.
  // The Scene (editor_scene.hpp): held at tick 0 and drawn from the editor camera while `editing`.
  bool editing = false, scene_cam_set = false;
  keel_editor::SceneCamera scene_cam;
  int sel_kind = -1;
  long long sel_row = 0, sel_at = 0;
  std::string sel_said, sel_id;
  long long sel_said_at = -1;  // The tick sel_said is from.
  std::string ui_sel;  // `sel ui:ID`: a UI element, outlined by its rect wherever it's shown, held or playing.
  // The selection's ring, kept while what the picture shows is the same: the camera it's drawn from, the selection, the
  // tick, the view's size and colours, and `changed`, counted up by each line that changes the game where it stands (a
  // tuning, a level, a seed, a class, a place, a state or a tape opened, a tap). keel_editor::OutlinePace says when it's
  // drawn again: whole for a new selection and once things stay put, quick every 250 ms while they move (an orbit, the game
  // playing under a chase camera), so a moving selection keeps its ring. `sel` replies wait for the frame that draws it.
  keel_editor::Ring sel_ring;
  keel_editor::OutlinePace sel_pace;
  double sel_ms = 0;  // What the selection's ring took this frame, for KEEL_EDITOR_TIMES.
  // Whether the app traced the selection's triangles (App::drawn_screen) for this ident, and their pixels.
  bool sel_traced = false;
  std::vector<std::uint8_t> sel_tmask;  // The traced mask, kept: each frame clears only the box it was last made in.
  int sel_tbox[4] = {0, 0, -1, -1}, sel_twas[4] = {0, 0, -1, -1};
  std::string sel_traced_for;
  std::vector<float> sel_xy;
  const auto sel_clock = Clock::now();
  int sel_waiting = 0;
  long long changed = 0;
  struct SceneAsk {
    std::string what, line;
    int kind;
    long long row;
    std::string said;  // A frame's reply, worked out when the line came.
  };
  std::vector<SceneAsk> scene_asks;  // Answered in the frame: objects, sel and cam frame.
#if !defined(_WIN32)
  keel_editor::GameCams game_cams;  // The game's own cameras (M16): which one the view draws from.
#endif
  bool cam_driven = false;  // The last frame was drawn from one of the game's cameras.
  bool scene_view_applied = false, camera_view_applied = true, scene_input_release = false;
  EditorCamera cam_seen;    // Which, when it was.
  const auto scene_view = [&] {
#if !defined(_WIN32)
    return editor != nullptr && game_cams.editor_view(editing);
#else
    return editor != nullptr && editing;
#endif
  };
#if !defined(_WIN32)
  keel_editor::Ext ext;  // The editor's extensions this build carries (M19): feeds, views and engine.* commands.
#endif
  const auto editor_camera = [&] {
    EditorCamera c;
    double f[3], r[3], u[3];
    scene_cam.eye(c.eye);
    scene_cam.axes(f, r, u);
    for (int i = 0; i < 3; i += 1) c.target[i] = scene_cam.target[i], c.up[i] = u[i];
    c.fov = scene_cam.fov;
    return c;
  };
  const auto branch = [&] {
    if (!recording || at >= tape_end()) return;
    tape.resize(std::size_t(at - tape_from));
    tape_taps.erase(tape_taps.lower_bound(at), tape_taps.end());
    states.drop_after(at);
  };
  const auto record = [&](const Pad& p) {
    branch();
    if (recording) tape.push_back(p);
    app->step_player(p);
    at += 1;
    hold_state();
  };
#ifdef KEEL_APP_PLAY_TAPES
  std::string replay_error;
  const auto apply_tape_taps = [&](long long tick) {
    replay_error.clear();
    const auto it = tape_taps.find(tick);
    if (it == tape_taps.end()) return true;
    for (const auto& tap : it->second) {
      if (tap.width && tap.height) {
        app->view_from(nullptr);
        if (!app->draw(tap.width, tap.height, true) || !app->error().empty()) {
          replay_error = "could not prepare the recorded tap picture: " + app->error();
          return false;
        }
      }
      app->tap(tap.x, tap.y);
    }
    return true;
  };
  const auto again = [&] {
    if (!apply_tape_taps(at)) return false;
    app->step_player(tape[std::size_t(at - tape_from)]);
    at += 1;
    hold_state();
    return true;
  };
#else
  const auto again = [&] {
    if (auto it = tape_taps.find(at); it != tape_taps.end()) for (const auto& [x, y] : it->second) app->tap(x, y);
    app->step_player(tape[std::size_t(at - tape_from)]);
    at += 1;
    hold_state();
  };
#endif
  // Lets the tape go: recording off, or a new world.
  const auto drop_tape = [&] {
    tape.clear(), tape_taps.clear();
    tape_from = 0, tape_base.reset();
    states.clear();
  };
  const auto restart = [&] {
    new_world("a fresh start from tick 0");
    shell.app = nullptr;
    app.reset();
#if !defined(_WIN32)
    keel_tune_apply();
    played = keel_tunings();
#endif
    retune = false;
    app = make_app(*gfx, platform, fresh());
    shell.app = app.get();
#if !defined(_WIN32)
    keel_level_to_world(&level_to_world_of, app.get());
#endif
    input.buttons = app->buttons();
    at = 0;
    if (editing) {
      // Edit mode stays on across a fresh start (a seed, a level, a tuning): the new app draws from the editor camera too.
      const EditorCamera c = editor_camera();
      app->view_from(&c);
      sel_at = -1, sel_said_at = -1;
    }
    // A fresh start plays something new: other tunings, or another tape. A tape that started mid-play can't be played from 0.
    if (tape_from > 0) drop_tape();
    states.clear();
    hold_state();
  };
  // To a tick: from the nearest held state at or before it, when that's back or ahead of here, else from a fresh start (or the
  // tape's start, when recording came on mid-play). Empty when it's there, else why not: with recording off there's no tape.
  const auto go_to = [&](long long to) -> std::string {
    if (!recording) {
      if (to == at && !retune) return "";
      if (to == 0 || retune) restart();
      if (to == at) return "";
      return "recording is off, so there's no tape to play to it, and it's at tick " + std::to_string(at) + ": `record on` keeps one from here";
    }
    if (to == 0 && tape_from > 0) {
      restart();
      return "";
    }
    if (to < tape_from) return "the tape starts at tick " + std::to_string(tape_from) + ", where recording came on: nothing before it was kept";
    to = std::min(to, tape_end());
    long long from = 0;
    const AppState* held = retune ? nullptr : states.nearest(to, from);
    if (held != nullptr && from < tape_from) held = nullptr;
    if (held != nullptr && (to < at || from > at)) app->restore(*held), at = from, new_world("a held state put back to go to a tick");
    else if (retune) restart();
    else if (to < at && tape_from > 0) app->restore(*tape_base), at = tape_from, new_world("the tape's start put back to go to a tick");
    else if (to < at) restart();
    if (to > tape_end()) to = tape_end();
#ifdef KEEL_APP_PLAY_TAPES
    while (at < to) if (!again()) return replay_error;
#else
    while (at < to) again();
#endif
    return "";
  };
  // `record on`: a tape from here. At tick 0 it's the whole play; later, the game now is where it starts.
  const auto record_on = [&]() -> std::string {
    if (recording) return "Recording on already: the tape holds ticks " + std::to_string(tape_from) + " to " + std::to_string(tape_end());
    recording = true;
    drop_tape();
    tape_from = at;
    if (at > 0) {
      tape_base = app->state();
      if (tape_base == nullptr) {
        recording = false;
        tape_from = 0;
        return "Recording stays off: this game's app can't hold its state mid-play, so a tape starts at tick 0: g 0, then record on";
      }
    }
    hold_state();
    return "Recording on: the tape starts at tick " + std::to_string(at);
  };
  const auto record_off = [&]() -> std::string {
    if (!recording) return "Recording off already: nothing is kept";
    const std::string had = std::to_string(tape_end() - tape_from);
    recording = false;
    drop_tape();
    return "Recording off: the tape of " + had + " ticks is let go, and nothing is kept until record on";
  };
  // One Scene line: edit, cam, objects or sel. What's said goes out with the frame.
  const auto scene_line = [&](const std::string& line) {
    std::istringstream words(line);
    std::string verb, how;
    words >> verb >> how;
    const auto refuse = [&](const std::string& why) { place_replies.push_back("Refused " + line + ": " + why); };
#if !defined(_WIN32)
    // The game's cameras: `cams` is answered in the frame, at its tick; `cam use|set|blend` now, said in the frame.
    if (verb == "cams") return scene_asks.push_back({"cams", line, -1, 0});
    const bool was_scene = scene_view();
    if (std::string said; game_cams.line(line, editing, said)) {
      if (scene_view() != was_scene) scene_input_release = true;
      if (scene_view() && !scene_cam_set) {
        EditorCamera g;
        if (app->game_camera(g)) scene_cam.look(g.eye, g.target), scene_cam.fov = g.fov;
        scene_cam_set = true;
      }
      return scene_asks.push_back({"cam", line, -1, 0, said});
    }
#endif
    const auto find = [&](const std::string& id, int& kind, long long& row, std::string& said) {
      const char* text = "";
#if !defined(_WIN32)
      const int found = keel_object_find(id.c_str(), &kind, &row, &text);
#else
      const int found = 0;
      text = "this build lists no objects";
#endif
      said = text;
      return found != 0;
    };
    if (verb == "edit" && how == "on") {
      if (!scene_cam_set) {
        EditorCamera g;
        if (app->game_camera(g)) scene_cam.look(g.eye, g.target), scene_cam.fov = g.fov;
        scene_cam_set = true;
      }
      editing = true;
      scene_input_release = true;
#if !defined(_WIN32)
      game_cams.editing(true);
#endif
      go_to(0);
      editor->pause();
      sel_at = -1, sel_said_at = -1;  // Found again at tick 0, as the frame is drawn.
      const EditorCamera c = editor_camera();
      const bool own = app->view_from(&c);
      place_replies.push_back("edit {\"on\": true, \"tick\": " + std::to_string(at) + ", \"camera\": \"" + (own ? "editor" : "game") + "\"" +
                              (own ? std::string() : std::string(", \"why\": \"this app draws only from its own camera: the Scene is its own view held at tick 0, and cam moves only the editor's\"")) +
                              ", \"cam\": " + scene_cam.json() + "}");
    } else if (verb == "edit" && how == "off") {
      editing = false;
      scene_input_release = true;
#if !defined(_WIN32)
      game_cams.editing(false);
#endif
      app->view_from(nullptr), cam_driven = false;
      editor->run();
      place_replies.push_back("edit {\"on\": false, \"tick\": " + std::to_string(at) + "}");
    } else if (verb == "edit") {
      refuse("edit takes on or off");
    } else if (verb == "cam") {
      if (how == "frame") {
        std::string id, said;
        words >> id;
        int kind = -1;
        long long row = 0;
        if (!find(id, kind, row, said)) return refuse(said);
        // The box around the triangles the object's own draw lines emit, in world units: no picture, no HUD, nothing shared.
        // Along the view's axes to fit it (a box that hugs what's seen), and along the world's to say it.
        static const double world[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
        double axes[9], lo[3], hi[3], at[3], to[3], p[3];
        keel_editor::view_axes(scene_cam, axes);
        int ew = 0, eh = 0, depth = 24, colours = 0;
        view_size(ew, eh, depth, colours);
#if !defined(_WIN32)
        keel_view_only(kind, row);
        const bool boxed = app->drawn_box(axes, lo, hi) && app->drawn_box(world, at, to);
        keel_view_only(-1, 0);
#else
        const bool boxed = false;  // No object is found here, so this isn't reached.
#endif
        std::string from = "triangles", why;
        if (!boxed || !keel_editor::fit_box(scene_cam, lo, hi, ew, eh)) {
          const std::size_t pos = said.find("\"pos\": ");
          if (pos == std::string::npos || !keel_editor::three_of(said.substr(pos + 7), p)) return refuse(id + " draws no triangles and has no pos to frame");
          const double r = keel_editor::radius_of(said);
          for (int k = 0; k < 3; k += 1) {
            const double along = axes[k * 3] * p[0] + axes[k * 3 + 1] * p[1] + axes[k * 3 + 2] * p[2];
            lo[k] = along - r, hi[k] = along + r, at[k] = p[k] - r, to[k] = p[k] + r;
          }
          keel_editor::fit_box(scene_cam, lo, hi, ew, eh);
          from = "pos", why = id + (boxed ? "'s triangles have no size" : " draws no triangles here") + ": its pos with a radius of its scale, else 1";
        }
        const auto v = [](const double* x) {
          std::ostringstream o;
          o.precision(9);
          o << "[" << x[0] + 0.0 << ", " << x[1] + 0.0 << ", " << x[2] + 0.0 << "]";
          return o.str();
        };
        scene_asks.push_back({"frame", line, kind, row, "\"framed\": " + ::quoted(id) + ", \"from\": \"" + from + "\", \"box\": {\"min\": " + v(at) + ", \"max\": " + v(to) + "}, " + (why.empty() ? "" : "\"why\": " + ::quoted(why) + ", ")});
      } else if (!how.empty()) {
        std::vector<double> n;
        for (double x; words >> x;) n.push_back(x);
        if (const std::string why = keel_editor::move_camera(scene_cam, how, n); !why.empty()) return refuse(why);
        place_replies.push_back("cam " + scene_cam.json());
      } else {
        place_replies.push_back("cam " + scene_cam.json());
      }
      scene_cam_set = true;
      if (scene_view()) {
        const EditorCamera c = editor_camera();
        app->view_from(&c);
      }
    } else if (verb == "objects") {
      scene_asks.push_back({"objects", line, -1, 0});
    } else if (verb == "ui") {
      // The UI layer drawn or not (M17). It's never the game's state, so nothing it holds or routes changes.
#if !defined(_WIN32)
      if (keel_ui_shown() < 0) return refuse("this game has no UI layer: a theme, or a screen on screen, world or panel, puts it on one");
      if (how == "on" || how == "off") keel_ui_show(how == "on" ? 1 : 0), changed += 1;
      else if (!how.empty()) return refuse("ui takes on or off");
      place_replies.push_back(std::string("ui {\"on\": ") + (keel_ui_shown() == 1 ? "true" : "false") + "}");
#else
      refuse("this build has no UI layer");
#endif
    } else if (verb == "kit") {
      // The UI kit (M18): `kit` says it, `kit reroll`, `kit seed N` and `kit family F` preview another, `kit game` goes back to
      // the theme's. Like `ui`, it's never the game's state: its tables and digest don't see it.
#if !defined(_WIN32)
      const std::string said = keel_ui_kit(line.c_str());
      if (said.empty()) return refuse("this game's theme names no UI kit: `kit = clean` (or scifi, fantasy, pixel) and `seed = N` in it make one");
      if (said[0] == '!') return refuse(said.substr(1));
      if (!how.empty()) changed += 1;
      place_replies.push_back("kit " + said);
#else
      refuse("this build has no UI layer");
#endif
    } else if (verb == "sel" && how.empty()) {
      sel_kind = -1, sel_said.clear(), sel_id.clear(), ui_sel.clear();
      place_replies.push_back("sel null");
    } else if (verb == "sel" && how.rfind("ui:", 0) == 0) {
      sel_kind = -1, sel_said.clear(), sel_id.clear(), ui_sel = how;
      scene_asks.push_back({"uisel", line, -1, 0});
    } else if (verb == "sel") {
      ui_sel.clear();
      int kind = -1;
      long long row = 0;
      std::string said;
      if (!find(how, kind, row, said)) return refuse(said);
      sel_kind = kind, sel_row = row, sel_said = said, sel_id = how, sel_at = at, sel_said_at = at;
      scene_asks.push_back({"sel", line, kind, row});
    }
  };
#ifdef KEEL_APP_PLAY_TAPES
  // The same reader and writer are used by headless capture. A tape carries frame-zero inputs and any live level bytes.
  const auto tape_text = [&](long long upto, bool metadata, bool force_level = false) {
    keel_tape::Tape saved;
    const std::string seed = run_seed();
    if (seed.empty() || !std::all_of(seed.begin(), seed.end(), [](char c) { return c >= '0' && c <= '9'; })) return std::string();
    try {
      const unsigned long long n = std::stoull(seed);
      if (n > UINT32_MAX) return std::string();
      saved.seed = static_cast<std::uint32_t>(n);
    } catch (...) { return std::string(); }
    const std::size_t end = std::size_t(std::min(upto, (long long)tape.size()));
    saved.pads.assign(tape.begin(), tape.begin() + end);
    for (const auto& [t, list] : tape_taps) if (t <= upto) saved.taps[t] = list;
    if (metadata) {
#if !defined(_WIN32)
      std::istringstream tunes(played);
      for (std::string key, value; tunes >> key >> value;) saved.tunes.emplace_back(key, value);
      saved.source = keel_tune_source();
#else
      saved.source = mol_tune::source;
#endif
      saved.render = KEEL_CAPTURE_RENDER_IDENTITY;
    }
    if (!history_proof && !history_tunings.empty()) saved.tunes = history_tunings;
    saved.start = start_inputs; saved.has_start = true;
    saved.proof = history_proof;
    saved.level = level_edit; saved.has_level = has_level_edit;
    if (force_level && !saved.has_level && built_level_available) { saved.level = built_level; saved.has_level = true; }
    return keel_tape::write(saved, metadata);
  };
  const auto input_contract = [&]() {
    std::string bytes = "keel-physical-pad@1\n";
    bytes += std::getenv("KEEL_NO_REPLAY") != nullptr ? "manual\n" : "replay\n";
    for (const TouchButton& b : input.buttons)
      bytes += std::to_string(b.bit) + " " + keel_tape::hex(b.key) + " " + keel_tape::hex(b.pad) + " " + keel_tape::hex(b.label) + "\n";
    return keel::sha256_hex(bytes);
  };
  const auto save_tape = [&](const std::string& file) -> std::string {
    if (!recording) return "recording is off, so there's no tape: `record on` keeps one";
    if (tape_from > 0) return "it starts at tick " + std::to_string(tape_from) + ", where recording came on, and a tape plays from tick 0: g 0 with recording on records one";
    if (retune) return "a tuning or level edit has not started yet: go to tick 0 before saving";
    if (!level_edit_error.empty()) return level_edit_error;
    const std::string text = tape_text((long long)tape.size(), true);
    return keel_tape::save(file, text);
  };
#else
  // A tape on disk is text: the start, then each run of ticks with the same pad, then the taps. A play build adds the sources
  // it came from and each tuning it was played with. A tuned tape is a smoke run, not a proof, until the source says the same.
  //   keel-tape 1 <seed>
  //   r <ticks> <buttons> <left x> <left y> <right x> <right y>
  //   c <tick> <x> <y>
  //   v <key> <value>
  //   source <sha256>
  //   proof false
  // The ticks before `upto` and the taps up to it; `tuned` adds the v, source and proof lines. A state keeps its tunings itself.
  // The seed is the one `event begin` was given, and a scene seed set by `seed N` is played again from it.
  const auto tape_text = [&](long long upto, bool tuned) {
    std::ostringstream o;
    o << "keel-tape 1 " << run_seed() << "\n";
    o.precision(9);
    const auto same = [](const Pad& a, const Pad& b) { return a.buttons == b.buttons && a.left_x == b.left_x && a.left_y == b.left_y && a.right_x == b.right_x && a.right_y == b.right_y; };
    const std::size_t end = std::size_t(std::min(upto, (long long)tape.size()));
    for (std::size_t i = 0; i < end;) {
      std::size_t n = 1;
      while (i + n < end && same(tape[i], tape[i + n])) n += 1;
      const Pad& p = tape[i];
      o << "r " << n << ' ' << p.buttons << ' ' << p.left_x << ' ' << p.left_y << ' ' << p.right_x << ' ' << p.right_y << "\n";
      i += n;
    }
    for (const auto& [t, list] : tape_taps) for (const auto& [x, y] : list) if (t <= upto) o << "c " << t << ' ' << x << ' ' << y << "\n";
#if !defined(_WIN32)
    if (tuned) {
      std::istringstream tunings(played);
      for (std::string line; std::getline(tunings, line);) o << "v " << line << "\n";
      if (*keel_tune_source() != 0) o << "source " << keel_tune_source() << "\n";
      if (!played.empty()) o << "proof false\n";
    }
#else
    (void)tuned;
#endif
    return o.str();
  };
  // Empty when it's saved, else why not.
  const auto save_tape = [&](const std::string& file) -> std::string {
    if (!recording) return "recording is off, so there's no tape: `record on` keeps one";
    if (tape_from > 0) return "it starts at tick " + std::to_string(tape_from) + ", where recording came on, and a tape plays from tick 0: g 0 with recording on records one";
    std::ofstream o(file, std::ios::binary);
    o << tape_text((long long)tape.size(), true);
    return o ? "" : "it couldn't be written there";
  };
#endif
  // A new scene seed, from tick 0. With a level, its generators draw from it; the notes say what has no spot at it.
  const auto set_seed = [&](long long seed) -> std::string {
    std::string notes;
#if !defined(_WIN32)
    notes = keel_seed(seed);
#endif
    scene_seed = seed;
#ifdef KEEL_APP_PLAY_TAPES
    history_proof = true;
    history_tunings.clear();
#endif
    drop_tape();
    restart();
    return notes;
  };
  // Empty when it's open, else why not.
#ifdef KEEL_APP_PLAY_TAPES
  const auto read_tape = [&](std::istream& in, bool require_source) -> std::string {
    keel_tape::Tape got;
    if (const std::string why = keel_tape::read(in, got, require_source); !why.empty()) return why;
#if !defined(_WIN32)
    const std::string source = keel_tune_source();
#else
    const std::string source = mol_tune::source;
#endif
    if (!got.source.empty() && (source.empty() || got.source != source)) return "the tape's source digest does not match this build (including its built level)";
    if (!got.render.empty() && got.render != KEEL_CAPTURE_RENDER_IDENTITY) return "the tape's render source digest does not match this build";
#if !defined(_WIN32)
    const bool restore_built = !got.has_level && has_level_edit;
    if (restore_built && !built_level_available) return "the current level has been edited and this app cannot restore the built level";
    // Validate all tunings before accepting the level or replacing the current tape.
    const std::string pending_tunings = keel_tunings();
    keel_tune_clear();
    const char* said = "";
    for (const auto& [key, value] : got.tunes) {
      if (keel_tune(key.c_str(), value.c_str(), &said) == 0) {
        const std::string why = said;
        keel_tune_clear();
        std::istringstream before(pending_tunings);
        for (std::string k, v; before >> k >> v;) keel_tune(k.c_str(), v.c_str(), &said);
        return why;
      }
    }
    if (got.has_level) keel_level_file("");
    if (got.has_level && !keel_level(got.level.c_str(), &said)) {
      const std::string why = said;
      keel_tune_clear();
      std::istringstream before(pending_tunings);
      for (std::string k, v; before >> k >> v;) keel_tune(k.c_str(), v.c_str(), &said);
      return "the tape's level was refused: " + why;
    }
    if (restore_built && !app->restore_level_bytes(built_level)) {
      keel_tune_clear();
      std::istringstream before(pending_tunings);
      for (std::string k, v; before >> k >> v;) keel_tune(k.c_str(), v.c_str(), &said);
      return "the app could not restore the built level";
    }
    if (std::to_string(got.seed) != run_seed()) keel_seed(got.seed), scene_seed = got.seed;
    if (require_source) start_inputs = got.has_start ? got.start : built_start_inputs;
    else if (got.has_start) start_inputs = got.start;
    if (got.has_level) { level_edit = got.level; has_level_edit = true; level_edit_error.clear(); }
    else if (restore_built) { level_edit.clear(); has_level_edit = false; level_edit_error.clear(); }
#else
    if (!got.tunes.empty() || got.has_level) return "this Windows build cannot replay tunings or a live level";
    if (require_source) start_inputs = got.has_start ? got.start : built_start_inputs;
    else if (got.has_start) start_inputs = got.start;
    scene_seed = got.seed;
#endif
    drop_tape();
    tape = std::move(got.pads); tape_taps = std::move(got.taps);
    history_proof = got.proof;
    history_tunings = got.proof ? std::vector<std::pair<std::string, std::string>>{} : got.tunes;
    restart();
    return "";
  };
  const auto open_tape = [&](const std::string& file) -> std::string {
    if (!recording) return "recording is off: `record on`, then open it";
    std::error_code ec;
    const auto size = fs::file_size(file, ec);
    if (ec) return "it can't be read";
    if (size > keel_tape::max_bytes * 3) return "the tape exceeds the size limit";
    std::ifstream in(file, std::ios::binary);
    if (!in) return "it can't be read";
    std::string text(std::size_t(size), '\0');
    if (size && !in.read(text.data(), std::streamsize(size))) return "the tape changed while reading";
    if (in.peek() != std::char_traits<char>::eof() || in.bad()) return "the tape changed while reading";
    std::istringstream lines(text);
    return read_tape(lines, true);
  };
#else
  const auto read_tape = [&](std::istream& in) -> std::string {
    const std::string not_a_tape = "it isn't a KEEL tape";
    std::string magic, kind;
    int version = 0;
    long long seed = -1;
    if (!(in >> magic >> version) || magic != "keel-tape" || version != 1) return not_a_tape;
    std::getline(in, kind);
    std::istringstream(kind) >> seed;
    std::vector<Pad> got;
    std::map<long long, std::vector<std::pair<int, int>>> got_taps;
    std::vector<std::pair<std::string, std::string>> tunings;
    while (in >> kind) {
      if (kind == "r") {
        std::size_t n = 0;
        Pad p;
        if (!(in >> n >> p.buttons >> p.left_x >> p.left_y >> p.right_x >> p.right_y)) return not_a_tape;
        got.insert(got.end(), n, p);
      } else if (kind == "c") {
        long long t = 0;
        int x = 0, y = 0;
        if (!(in >> t >> x >> y)) return not_a_tape;
        got_taps[t].emplace_back(x, y);
      } else if (kind == "v") {
        std::string key, value;
        if (!(in >> key >> value)) return not_a_tape;
        tunings.emplace_back(key, value);
      } else if (kind == "source" || kind == "proof") {
        std::getline(in, kind);  // What it was played from, and whether it proves anything: this build plays it either way.
      } else {
        return not_a_tape;
      }
    }
#if !defined(_WIN32)
    // It plays with its own tunings, and only those.
    keel_tune_clear();
    for (const auto& [key, value] : tunings) {
      const char* said = "";
      if (keel_tune(key.c_str(), value.c_str(), &said) == 0) {
        const std::string why = std::string(said).substr(std::strlen("Refused "));
        // The game goes on as it was played.
        keel_tune_clear();
        std::istringstream before(played);
        for (std::string k, v; before >> k >> v;) keel_tune(k.c_str(), v.c_str(), &said);
        retune = false;
        return why;
      }
    }
    // And from the seed it was played from, when that's another scene seed.
    if (seed >= 0 && std::to_string(seed) != run_seed()) keel_seed(seed), scene_seed = seed;
#else
    if (!tunings.empty()) return "it's tuned, and only a play build takes tunings";
#endif
    drop_tape();
    tape = std::move(got), tape_taps = std::move(got_taps);
    restart();
    return "";
  };
  const auto open_tape = [&](const std::string& file) -> std::string {
    if (!recording) return "recording is off: `record on`, then open it";
    std::ifstream in(file, std::ios::binary);
    return read_tape(in);
  };
#endif
  // A state file: its held game is put back when it has one and the app can read it; else its tape and tunings are opened as a
  // tape is, played to its tick, and its taps there put in, as when it was saved. Its digest must be what that gives. With
  // recording on, a state with a tape keeps it, so going back works; one without starts a tape at its tick. Empty when it's
  // loaded, else why not; refused, what was playing stays.
  const auto load_state = [&](const std::string& file) -> std::string {
    std::ifstream in(file, std::ios::binary);
    if (!in) return "it can't be read";
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const char *state_tape = nullptr, *held_text = nullptr, *tunings = "", *digest = "", *said = "";
    long long tick = 0, seed = -1;
#if !defined(_WIN32)
    if (keel_state_load(text.c_str(), &state_tape, &held_text, &tunings, &tick, &seed, &digest, &said) == 0) return said;
#else
    return "only a play build keeps states";
#endif
#ifdef KEEL_APP_PLAY_TAPES
    keel_tape::Tape state_info;
    if (state_tape != nullptr) {
      std::istringstream check(state_tape);
      if (const std::string why = keel_tape::read(check, state_info, false); !why.empty()) return why;
    }
    const bool tape_reaches_tick = state_tape != nullptr && tick <= (long long)state_info.pads.size();
    std::string kept_level_bytes;
    const bool kept_level_available = app->level_bytes(kept_level_bytes);
    if (state_tape != nullptr && (state_info.has_level || has_level_edit) && !kept_level_available)
      return "this app cannot preserve the current level if the state load is refused";
    if (state_tape == nullptr && has_level_edit)
      return "this held state does not identify its level while the current level is edited";
    const std::string kept_start_inputs = start_inputs, kept_level_edit = level_edit, kept_level_error = level_edit_error;
    const bool kept_has_level = has_level_edit, kept_retune = retune, kept_history_proof = history_proof;
    const auto kept_history_tunings = history_tunings;
#if !defined(_WIN32)
    const std::string kept_pending = keel_tunings();
#endif
    auto kept_states = std::move(states);
    states = keel_editor::States<AppState>{};
#endif
    // What's playing, to put back on a refusal.
    std::unique_ptr<AppState> before = app->state();
    auto kept_tape = std::move(tape);
    auto kept_taps = std::move(tape_taps);
    auto kept_base = std::move(tape_base);
    const long long kept_at = at, kept_from = tape_from, kept_seed = scene_seed;
    const bool kept_recording = recording;
    const std::string kept_played = played;
    tape.clear(), tape_taps.clear(), tape_from = 0;
    const auto digest_now = [&] {
      const std::string line = app->done_line();
      const std::size_t d = line.find("\"digest\":\"");
      return d == std::string::npos ? std::string() : line.substr(d + 10, 16);
    };
    std::unique_ptr<AppState> put = held_text != nullptr ? app->state_from(held_text) : nullptr;
    std::string why;
    if (put != nullptr && !(recording && state_tape != nullptr
#ifdef KEEL_APP_PLAY_TAPES
                            && tape_reaches_tick
#endif
                            )) {
      // The held game, with its tunings and seed: no tape is played. With recording on, the tape starts here.
#ifdef KEEL_APP_PLAY_TAPES
      if (state_tape != nullptr) {
        std::istringstream lines(state_tape);
        why = read_tape(lines, false);
      }
#endif
#if !defined(_WIN32)
#ifdef KEEL_APP_PLAY_TAPES
      if (why.empty()) {
#endif
      keel_tune_clear();
      std::istringstream lines(tunings);
      for (std::string k, v; lines >> k >> v;) {
        if (keel_tune(k.c_str(), v.c_str(), &said) == 0 && why.empty()) why = std::string(said).substr(std::strlen("Refused "));
      }
#ifdef KEEL_APP_PLAY_TAPES
      }
#endif
      if (why.empty()) {
        keel_tune_apply();
        played = keel_tunings();
        retune = false;
        if (seed >= 0) keel_seed(seed), scene_seed = seed;
      }
#endif
      if (why.empty()) {
        states.clear();
        app->restore(*put);
        new_world("a state loaded");
        at = tick;
        if (recording) {
          tape_from = at;
          tape_base = app->state();
          hold_state();
        }
        if (digest_now() != digest) why = "its held game isn't what it says: the file says digest " + std::string(digest) + ", and its game gives " + digest_now();
      }
    } else if (state_tape == nullptr) {
      why = held_text == nullptr ? "it has neither a tape nor a held game" : "its held game isn't one this build reads";
    } else {
      // Its tape, played to its tick. With recording off it's let go once it's there.
      recording = true;
      std::istringstream lines(state_tape);
#ifdef KEEL_APP_PLAY_TAPES
      why = read_tape(lines, false);
#else
      why = read_tape(lines);
#endif
      if (why.empty() && tick > (long long)tape.size()) {
        why = "its tape is " + std::to_string(tape.size()) + " ticks, short of tick " + std::to_string(tick);
      } else if (why.empty()) {
#ifdef KEEL_APP_PLAY_TAPES
        why = go_to(tick);
        if (why.empty() && !apply_tape_taps(at)) why = replay_error;
        if (why.empty() && digest_now() != digest) why =
#else
        go_to(tick);
        if (auto it = tape_taps.find(at); it != tape_taps.end()) for (const auto& [x, y] : it->second) app->tap(x, y);
        if (digest_now() != digest) why =
#endif
        "its tables aren't what its tape plays to: the file says digest " + std::string(digest) + ", and its tape gives " + digest_now();
      }
      recording = kept_recording;
      if (why.empty() && !recording) drop_tape();
    }
    if (why.empty()) {
#ifdef KEEL_APP_PLAY_TAPES
      history_proof = false; // A held state is a starting point, never a proof.
      if (state_tape == nullptr) history_tunings.clear();
#endif
      return "";
    }
    // Back to what was playing, as it was played.
#if !defined(_WIN32)
    keel_tune_clear();
    std::istringstream again_tuned(kept_played);
    for (std::string k, v; again_tuned >> k >> v;) keel_tune(k.c_str(), v.c_str(), &said);
#ifdef KEEL_APP_PLAY_TAPES
    keel_tune_apply();
    keel_tune_clear();
    std::istringstream pending(kept_pending);
    for (std::string k, v; pending >> k >> v;) keel_tune(k.c_str(), v.c_str(), &said);
    if (kept_level_available) app->restore_level_bytes(kept_level_bytes);
    start_inputs = kept_start_inputs; level_edit = kept_level_edit; level_edit_error = kept_level_error; has_level_edit = kept_has_level; history_proof = kept_history_proof; history_tunings = kept_history_tunings;
#endif
    if (kept_seed >= 0 && kept_seed != scene_seed) keel_seed(kept_seed);
#endif
    scene_seed = kept_seed;
    recording = kept_recording;
    drop_tape();
    tape = std::move(kept_tape), tape_taps = std::move(kept_taps), tape_from = kept_from, tape_base = std::move(kept_base);
    if (before != nullptr) {
#if !defined(_WIN32)
#ifndef KEEL_APP_PLAY_TAPES
      keel_tune_apply();
#endif
#endif
      played = kept_played;
#ifdef KEEL_APP_PLAY_TAPES
      retune = kept_retune;
#else
      retune = false;
#endif
      app->restore(*before);
      new_world("the game put back after a state was refused");
      at = kept_at;
      hold_state();
    } else {
      restart();
      if (recording) go_to(kept_at);
    }
#ifdef KEEL_APP_PLAY_TAPES
    states = std::move(kept_states);
#endif
    return why;
  };
#if !defined(_WIN32)
  keel_editor::Trace trace;  // The Flow trace's App and world identity and its subscription (editor_trace.hpp).
  long long trace_serial = world_serial;
#endif
  std::string press;
  long long press_at = -1;
  bool injected = false;
  if (const char* text = std::getenv("KEEL_PRESS"); text != nullptr && std::strchr(text, '@') != nullptr) {
    press = std::string(text, std::strchr(text, '@')), press_at = std::atoll(std::strchr(text, '@') + 1);
  }
  while (running) {
    if (press_at >= 0 && (long long)draw_ms.size() == press_at) {
      SDL_Event fake{};
      if (press == "close") {
        fake.type = SDL_EVENT_WINDOW_CLOSE_REQUESTED;
        fake.window.windowID = SDL_GetWindowID(window);
      } else {
        fake.type = SDL_EVENT_KEY_DOWN;
        fake.key.windowID = SDL_GetWindowID(window), fake.key.scancode = SDL_SCANCODE_ESCAPE, fake.key.key = SDLK_ESCAPE, fake.key.down = true;
      }
      injected = SDL_PushEvent(&fake);
      press_at = -1;
    }
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
      if (e.type == SDL_EVENT_QUIT) running = false, quit_by = quit_by == "replay done" ? "quit" : quit_by;
      else if (e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) running = false, quit_by = "window closed";
      else if (e.type == SDL_EVENT_KEY_DOWN && e.key.scancode == SDL_SCANCODE_ESCAPE) running = false, quit_by = "escape";
      else if ((e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) && !scene_view() && !editing) input.taken = true;
      else if (e.type == SDL_EVENT_GAMEPAD_ADDED) {
        if (SDL_Gamepad* g = SDL_OpenGamepad(e.gdevice.which)) input.pads.push_back(g);
      } else if (e.type == SDL_EVENT_GAMEPAD_REMOVED) {
        for (std::size_t i = 0; i < input.pads.size(); i += 1) {
          if (SDL_GetGamepadID(input.pads[i]) != e.gdevice.which) continue;
          SDL_CloseGamepad(input.pads[i]);
          input.pads.erase(input.pads.begin() + std::ptrdiff_t(i));
          break;
        }
      } else if (e.type == SDL_EVENT_WINDOW_MINIMIZED) {
        platform.tell(Lifecycle::suspending);
        app->keep();
      } else if (e.type == SDL_EVENT_WINDOW_RESTORED) {
        platform.tell(Lifecycle::resumed);
      } else if (e.type == SDL_EVENT_MOUSE_BUTTON_UP && e.button.button == SDL_BUTTON_LEFT && !overlay && !scene_view() && !editing) {
        const float density = SDL_GetWindowPixelDensity(window);
#ifdef KEEL_APP_PLAY_TAPES
        const int x = int(e.button.x * density), y = int(e.button.y * density);
        if (recording && !tape_out.empty()) {
          int w = 0, h = 0; SDL_GetWindowSizeInPixels(window, &w, &h);
          branch(); tape_taps[at].push_back({x, y, w & ~1, h & ~1});
        }
        app->tap(x, y);
#else
        app->tap(int(e.button.x * density), int(e.button.y * density));
#endif
      }
      float x = 0, y = 0;
      if (overlay && !scene_view() && !editing && touch.feed(e, x, y)) {
        int w = 0, h = 0;
        SDL_GetWindowSizeInPixels(window, &w, &h);
#ifdef KEEL_APP_PLAY_TAPES
        const int px = int(x * float(w & ~1)), py = int(y * float(h & ~1));
        if (recording && !tape_out.empty()) { branch(); tape_taps[at].push_back({px, py, w & ~1, h & ~1}); }
        app->tap(px, py);
#else
        app->tap(int(x * float(w & ~1)), int(y * float(h & ~1)));
#endif
      }
    }
    if (editor != nullptr) {
      if (editor->gone()) running = false, quit_by = editor->lost().empty() ? "editor closed" : "frame file gone";
      if (editor->pressed() && !scene_view() && !editing) input.taken = true;
      // The tick asked for first, then the tunings: a `g` read after a `v` finds that `v` taken here, whatever the timing.
      const long long to = editor->seek();
#if !defined(_WIN32)
      for (const auto& [name, value] : editor->tunings()) {
        const char* said = "";
        if (keel_tune(name.c_str(), value.c_str(), &said) != 0) {
          retune = true;
#ifdef KEEL_APP_PLAY_TAPES
          history_tunings.clear();
#endif
        }
        changed += 1;
        std::printf("%s\n", said);
        std::fflush(stdout);
      }
      // A level, like a tuning, plays from tick 0 at the next g.
      for (const std::string& file : editor->levels()) {
        std::ifstream in(file, std::ios::binary);
        std::stringstream text;
        text << in.rdbuf();
        const char* said = "Refused the level: can't read it";
        if (in) keel_level_file(file.c_str());
#ifdef KEEL_APP_PLAY_TAPES
        if (in && keel_level(text.str().c_str(), &said) != 0) { retune = true; level_edit = text.str(); has_level_edit = true; level_edit_error.clear(); }
#else
        if (in && keel_level(text.str().c_str(), &said) != 0) retune = true;
#endif
        changed += 1;
        std::printf("%s\n", said);
        std::fflush(stdout);
      }
#endif
      // Recording on or off, then a new seed: each says what it did. The editor waits for the line before its next.
      for (const bool on : editor->records()) std::printf("%s\n", (on ? record_on() : record_off()).c_str()), std::fflush(stdout);
      for (const std::string& word : editor->seeds()) {
        long long seed = -1;
        changed += 1;
        const auto random = [&] {
          static std::random_device device;
          return (long long)device();
        };
        if (word == "random") seed = random();
        else if (word == "reroll") {
          seed = random();
          while (std::to_string(seed) == run_seed()) seed = random();
        } else if (!word.empty() && word.size() <= 10 && word.find_first_not_of("0123456789") == std::string::npos && std::stoll(word) <= 4294967295LL) {
          seed = std::stoll(word);
        }
        if (seed < 0) std::printf("Refused seed %s: a seed is a whole number from 0 to 4294967295, random or reroll\n", word.c_str());
        else std::printf("Seeded %lld: the world starts again from tick 0%s\n", seed, set_seed(seed).c_str());
        std::fflush(stdout);
      }
      if (to >= 0 && editing) {
        place_replies.push_back("Refused g " + std::to_string(to) + ": edit mode holds tick 0: edit off first");
      } else if (to >= 0) {
        if (const std::string why = go_to(to); !why.empty()) std::printf("Couldn't go to tick %lld: %s\n", to, why.c_str()), std::fflush(stdout);
      }
      // Held at tick 0 in edit mode: `p 0` doesn't play it, and a tuning, a level or a seed plays tick 0 again with its value.
      if (editing) {
        editor->pause();
        if (retune) go_to(0);
      }
      const char* smoke = ", tuned: a smoke run (proof: false) until the source has these values";
      if (const std::string file = editor->save_to(); !file.empty()) {
        if (const std::string why = save_tape(file); why.empty()) std::printf("Saved the tape, %zu ticks, to %s%s\n", tape.size(), file.c_str(), played.empty() ? "" : smoke);
        else std::printf("Couldn't save the tape to %s: %s\n", file.c_str(), why.c_str());
        std::fflush(stdout);
      }
      if (const std::string file = editor->open_from(); !file.empty()) {
        changed += 1;
        if (const std::string why = open_tape(file); why.empty()) std::printf("Opened the tape %s, %zu ticks%s\n", file.c_str(), tape.size(), played.empty() ? "" : smoke);
        else std::printf("Couldn't open the tape %s: %s\n", file.c_str(), why.c_str());
        std::fflush(stdout);
      }
      if (const std::string file = editor->state_to(); !file.empty()) {
        // The tape to here when one is kept from tick 0, and the held game itself, so it loads with recording on or off.
        std::string why = "this build keeps no states: build it with --play";
#if !defined(_WIN32)
        const std::unique_ptr<AppState> now = app->state();
        const std::string held = now != nullptr ? app->state_text(*now) : "";
        const bool taped = recording && tape_from == 0;
#ifdef KEEL_APP_PLAY_TAPES
        if (retune) why = "a tuning or level edit has not started yet: go to tick 0 before saving";
        else if (!level_edit_error.empty()) why = level_edit_error;
        else {
        const bool with_context = taped || !held.empty();
        const std::string tape_now = with_context ? tape_text(taped ? at : 0, false, !taped) : "";
#else
        const std::string tape_now = taped ? tape_text(at, false) : "";
#endif
        const char* text = nullptr;
#ifdef KEEL_APP_PLAY_TAPES
        if (taped || !held.empty()) text = keel_state_save(!tape_now.empty() ? tape_now.c_str() : nullptr, (!history_proof && !history_tunings.empty()) ? "" : played.c_str(), at, app->snapshot().c_str(), held.empty() ? nullptr : held.c_str(), scene_seed);
#else
        if (taped || !held.empty()) text = keel_state_save(taped ? tape_now.c_str() : nullptr, played.c_str(), at, app->snapshot().c_str(), held.empty() ? nullptr : held.c_str(), scene_seed);
#endif
        if (text != nullptr) {
          std::ofstream o(file, std::ios::binary);
          why = (o << text) ? "" : "it couldn't be written there";
        } else if (*keel_tune_source() != 0) {
          why = "recording is off, and this game's app can't write its state without a tape: `record on`, then g 0";
        }
#ifdef KEEL_APP_PLAY_TAPES
        }
#endif
#endif
        if (why.empty()) std::printf("Saved the state at tick %lld to %s\n", at, file.c_str());
        else std::printf("Couldn't save the state to %s: %s\n", file.c_str(), why.c_str());
        std::fflush(stdout);
      }
      if (const std::string file = editor->state_from(); !file.empty()) {
        changed += 1;
        if (editing) {
          std::printf("Refused the state %s: edit mode holds tick 0: edit off first\n", file.c_str());
        } else if (const std::string why = load_state(file); why.empty()) {
          editor->pause();
          std::printf("Loaded the state %s at tick %lld, paused: a starting point, not a proof\n", file.c_str(), at);
        } else {
          std::printf("Refused the state %s: %s\n", file.c_str(), why.c_str());
        }
        std::fflush(stdout);
      }
      if (editor->asked()) std::printf("tick %lld %s\n", at, app->done_line().c_str()), std::fflush(stdout);
      for (const std::string& name : editor->classes()) {
        changed += 1;
        if (!name.empty()) draw_as(name);
        else if (!class_said.empty()) std::printf("class %s\n", class_said.c_str()), std::fflush(stdout);
        else std::printf("class {\"class\": \"modern\", \"as\": null, \"width\": 0, \"height\": 0, \"depth\": 24, \"colours\": 0}\n"), std::fflush(stdout);
      }
      // `P NAME`: start is tick 0, and a menu or a scene is the first tick of the tape where it shows. Said with the frame.
      for (const std::string& name : editor->places()) {
        changed += 1;
        std::string why = editing && name != "start" ? "edit mode holds tick 0: edit off first" : "";
        int place = -1;
#if !defined(_WIN32)
        std::string names = "start";
        for (int i = 0; i < keel_place_count(); i += 1) {
          names += std::string(", ") + keel_place_name(i);
          if (name == keel_place_name(i)) place = i;
        }
        // A level beside the entry (`molten places`): taken as `level FILE` is, then tick 0 of it, in edit mode too.
        int level_place = -1;
        if (name != "start" && place < 0) {
          const char* level_said = "";
          level_place = keel_level_place(level_folder.c_str(), name.c_str(), &level_said);
#ifdef KEEL_APP_PLAY_TAPES
          if (level_place == 1) {
            why.clear(); retune = true;
            has_level_edit = true;
            level_edit_error = "a level selected by P cannot be saved in a tape: its exact loaded bytes are unavailable; use level FILE";
          }
#else
          if (level_place == 1) why.clear(), retune = true;
#endif
          else if (level_place == 0) why = std::string("its level was refused: ") + level_said;
        }
        if (why.empty() && name != "start" && place < 0 && level_place < 0) why = "no place called " + name + " is in this build: its places are " + names + (keel_place_count() == 0 ? " (build it with --play for its menus and scenes)" : "");
        // A menu or a scene is found on the tape: with recording off there's none, and the game stays where it is.
        if (why.empty() && place >= 0 && !recording) why = "recording is off, so there's no tape to find it on, and it's at tick " + std::to_string(at) + ": `record on` keeps one from here";
#else
        if (name != "start") why = "no place called " + name + " is in this build: its places are start";
#endif
        if (why.empty()) {
          const long long was = at;
          go_to(0);
#if !defined(_WIN32)
          if (place >= 0) {
#ifdef KEEL_APP_PLAY_TAPES
            while (!keel_place_shows(place) && recording && at < tape_end()) if (!again()) { why = replay_error; break; }
            if (why.empty() && !keel_place_shows(place)) why =
#else
            while (!keel_place_shows(place) && recording && at < tape_end()) again();
            if (!keel_place_shows(place)) why =
#endif
            "it doesn't show in the tape's " + std::to_string(tape_end() - tape_from) + " ticks: play on to it, or open a tape that gets there", go_to(was);
          }
#endif
        }
        if (why.empty()) editor->pause();
        place_replies.push_back(why.empty() ? "Went to the place " + name + " at tick " + std::to_string(at) + ", paused" : "Couldn't go to the place " + name + ": " + why);
      }
      for (const std::string& line : editor->scene()) scene_line(line);
#if !defined(_WIN32)
      // The extensions' lines (M19): an engine.* command's ops run here, each through the line it stands for.
      for (const std::string& line : editor->ext()) {
#ifdef KEEL_APP_PLAY_TAPES
        // This private link command runs only on a fresh candidate. The accepted App remains owned by the editor.
        keel_editor::ExtJson request;
        const bool engine_request = line.rfind("engine ", 0) == 0 && keel_editor::ExtJson::parse(line.substr(7), request);
        if (engine_request &&
            request.at("command").kind == keel_editor::ExtJson::Str && request.at("command").text == "engine.replaySession") {
          using J = keel_editor::ExtJson;
          const J& run = request.at("run"), &args = request.at("args");
          const std::string run_json = run.kind == J::Num && std::isfinite(run.num) && run.num >= 0 && run.num <= 2147483647 && std::floor(run.num) == run.num ? run.text : "null";
          std::string error, tape_hash;
          const std::string seed = run_seed();
          bool seed_ok = !seed.empty() && std::all_of(seed.begin(), seed.end(), [](char c) { return c >= '0' && c <= '9'; });
          if (seed_ok) { try { seed_ok = std::stoull(seed) <= UINT32_MAX; } catch (...) { seed_ok = false; } }
          if (request.kind != J::Obj || request.fields.size() != 3 || run_json == "null" || args.kind != J::Obj ||
              (args.fields.size() != 1 && args.fields.size() != 2) || args.at("schema").kind != J::Str ||
              args.at("schema").text != "keel-replay-session-request@1") error = "request must contain command, run and session schema with optional tape";
          else if (args.fields.size() == 2 && args.at("tape").kind != J::Str) error = "tape must be an absolute path";
          else if (retune || !level_edit_error.empty()) error = "a pending tuning or level has not started yet";
          else if (!seed_ok) error = "the current seed is not a 32-bit integer";
          else if (!built_level_available) error = "this app cannot expose its effective level bytes";
          else if (!keel_tape::digest(keel_tune_source()) || !keel_tape::digest(KEEL_CAPTURE_RENDER_IDENTITY)) error = "this app cannot expose its source and render identities";
          else if (args.fields.size() == 2) {
            const std::string file = args.at("tape").text;
            if (file.empty() || !fs::path(file).is_absolute()) error = "tape must be an absolute path";
            else if (!editor->paused()) error = "the accepted app must be paused before export";
            else if (!recording || tape_from != 0) error = "the current session has no complete recording from tick 0";
            else {
              const std::string text = tape_text((long long)tape.size(), true, true);
              keel_tape::Tape checked; std::istringstream in(text);
              if (const std::string why = keel_tape::read(in, checked); !why.empty()) error = why;
              else if (const std::string why = replay_export(file, text); !why.empty()) error = "could not export a new recording: " + why;
              else tape_hash = keel::sha256_hex(text);
            }
          }
          if (!error.empty()) {
            std::printf("engine {\"schema\":\"keel-replay-session-response@1\",\"command\":\"engine.replaySession\",\"run\":%s,\"ok\":false,\"error\":%s}\n", run_json.c_str(), J::quote(error).c_str());
          } else {
            std::string tunes_json;
            const auto& known = history_tunings;
            std::vector<std::pair<std::string, std::string>> current;
            if (!history_proof && !known.empty()) current = known;
            else { std::istringstream in(played); for (std::string k, v; in >> k >> v;) current.emplace_back(k, v); }
            for (const auto& [key, value] : current) tunes_json += (tunes_json.empty() ? "" : ",") + std::string("{\"key\":") + J::quote(key) + ",\"value\":" + J::quote(value) + "}";
            const std::string& level = has_level_edit ? level_edit : built_level;
            const bool proven = history_proof && current.empty() && !has_level_edit;
            std::printf("engine {\"schema\":\"keel-replay-session-response@1\",\"command\":\"engine.replaySession\",\"run\":%s,\"ok\":true,\"result\":{\"schema\":\"keel-replay-session@1\",\"tick\":%lld,\"prefixBoundary\":%zu,\"startMode\":%s,\"paused\":%s,\"source\":%s,\"render\":%s,\"startSha256\":%s,\"levelSha256\":%s,\"seed\":%s,\"tunings\":[%s],\"inputContract\":%s,\"proof\":%s,\"tapeSha256\":%s}}\n",
                        run_json.c_str(), at, tape.size(), J::quote(std::getenv("KEEL_NO_REPLAY") != nullptr ? "manual" : "replay").c_str(), editor->paused() ? "true" : "false", J::quote(keel_tune_source()).c_str(), J::quote(KEEL_CAPTURE_RENDER_IDENTITY).c_str(), J::quote(keel::sha256_hex(start_inputs)).c_str(), J::quote(keel::sha256_hex(level)).c_str(), seed.c_str(), tunes_json.c_str(), J::quote(input_contract()).c_str(), proven ? "true" : "false", tape_hash.empty() ? "null" : J::quote(tape_hash).c_str());
          }
          std::fflush(stdout);
          continue;
        }
        if (engine_request &&
            request.at("command").kind == keel_editor::ExtJson::Str && request.at("command").text == "engine.counterfactual") {
          using J = keel_editor::ExtJson;
          const J& run = request.at("run"), &args = request.at("args");
          const std::string run_json = run.kind == J::Num && std::isfinite(run.num) && run.num >= 0 && run.num <= 2147483647 && std::floor(run.num) == run.num ? run.text : "null";
          bool mutated = false;
          const auto reply = [&](bool ok, const std::string& value) {
            std::printf("engine {\"schema\":\"keel-counterfactual-response@1\",\"command\":\"engine.counterfactual\",\"run\":%s,\"ok\":%s,%s}\n", run_json.c_str(), ok ? "true" : "false", value.c_str());
            std::fflush(stdout);
          };
          const auto refuse = [&](const std::string& why) {
            reply(false, "\"error\":" + J::quote(why) + ",\"candidateDiscardRequired\":" + (mutated ? "true" : "false"));
          };
          const auto execute = [&]() -> std::string {
            if (request.kind != J::Obj || request.fields.size() != 3 || run_json == "null" || args.kind != J::Obj || args.fields.size() != 11) return "request must contain command, run and exactly eleven args";
            const auto string = [&](const char* key) { const J& v = args.at(key); return v.kind == J::Str ? v.text : std::string(); };
            if (string("schema") != "keel-counterfactual-request@1") return "unsupported request schema";
            const std::string file = string("tape"), expected_hash = string("tapeSha256"), old_source = string("oldSource"), old_render = string("oldRender"), new_source = string("newSource"), new_render = string("newRender"), level_hash = string("levelSha256"), input_hash = string("inputContract");
            if (file.empty() || !fs::path(file).is_absolute()) return "tape must be an absolute path";
            for (const std::string* h : {&expected_hash, &old_source, &old_render, &new_source, &new_render, &level_hash, &input_hash}) if (!keel_tape::digest(*h)) return "identities must be 64 lowercase hexadecimal characters";
            const J& tick = args.at("tick"), &pause = args.at("pause");
            if (tick.kind != J::Num || !std::isfinite(tick.num) || tick.num < 0 || tick.num > keel_tape::max_ticks || std::floor(tick.num) != tick.num) return "tick must be a whole number within the tape limit";
            if (pause.kind != J::Bool) return "pause must be a boolean";
            if (editing || !editor->paused() || at != 0 || !tape.empty() || tape_from != 0 || retune || has_level_edit || !played.empty() || *keel_tunings() != 0) return "candidate must be fresh, paused and unedited at tick 0";
            if (new_source != keel_tune_source() || new_render != KEEL_CAPTURE_RENDER_IDENTITY) return "candidate source or render identity does not match the request";
            if (input_hash != input_contract()) return "physical input contract differs from the accepted app";
            if (start_inputs != built_start_inputs) return "candidate actual start was changed after launch";
            if (!built_level_available || keel::sha256_hex(built_level) != level_hash) return "candidate built level is missing or differs from the accepted level";
            std::error_code ec;
            const auto size = fs::file_size(file, ec);
            if (ec || size > keel_tape::max_bytes * 3) return "tape cannot be read or exceeds its size limit";
            std::ifstream in(file, std::ios::binary);
            if (!in) return "tape cannot be read";
            std::string text(std::size_t(size), '\0');
            if ((size && !in.read(text.data(), std::streamsize(size))) || in.peek() != std::char_traits<char>::eof() || in.bad()) return "tape changed while reading";
            if (keel::sha256_hex(text) != expected_hash) return "tape SHA-256 does not match the trusted request";
            keel_tape::Tape got;
            std::istringstream contents(text);
            if (const std::string why = keel_tape::read(contents, got); !why.empty()) return why;
            if (got.source != old_source || got.render.empty() || got.render != old_render) return "tape source or render provenance does not match the trusted request";
            if (!got.has_start || got.start != start_inputs) return "tape frame-zero inputs are missing or differ from the candidate's actual start";
            if (std::to_string(got.seed) != run_seed()) return "tape seed differs from the candidate";
            if (!got.has_level || got.level != built_level) return "tape effective level is missing or differs from the candidate";
            if (got.start != "[]") return "nonempty frame-zero inputs are not supported";
            const long long target = static_cast<long long>(tick.num);
            if (target > static_cast<long long>(got.pads.size())) return "requested tick is beyond the recorded input";
            if (got.taps.count(target)) return "a tap at the target tick cannot be imported unambiguously";
            for (const auto& [t, taps] : got.taps) if (t < target) for (const auto& tap : taps) if (!tap.width || !tap.height) return "recorded taps must include their original picture size";
            const char* tune_said = "";
            for (const auto& [key, value] : got.tunes) {
              if (keel_tune(key.c_str(), value.c_str(), &tune_said) == 0) {
                const std::string why = tune_said;
                keel_tune_clear();
                return "recorded tuning was refused: " + why;
              }
            }
            got.pads.resize(std::size_t(target));
            got.taps.erase(got.taps.lower_bound(target), got.taps.end());
            got.proof = false;
            const std::string prefix_hash = keel::sha256_hex(std::string("keel-counterfactual-prefix@1\n") + input_hash + "\n" + keel_tape::write(got, false));
            mutated = true;
            recording = true;
            drop_tape();
            tape = std::move(got.pads); tape_taps = std::move(got.taps); history_proof = false; history_tunings = got.tunes;
            restart();
            if (!app || !app->error().empty()) return "candidate fresh start failed: " + (app ? app->error() : std::string("no app"));
            if (input_contract() != input_hash) return "candidate physical input contract changed after fresh start";
            if (const std::string why = go_to(target); !why.empty()) return "candidate re-simulation failed: " + why;
            if (!app || !app->error().empty()) return "candidate re-simulation failed: " + (app ? app->error() : std::string("no app"));
            std::string digest;
            try { digest = keel::json::parse(app->done_line())["digest"].as_string(); } catch (const keel::json::Error&) { return "candidate did not report a digest"; }
            if (digest.empty()) return "candidate did not report a digest";
            if (pause.yes) editor->pause(); else editor->run();
            reply(true, "\"result\":{\"schema\":\"keel-counterfactual-result@1\",\"tick\":" + std::to_string(at) + ",\"digest\":" + J::quote(digest) + ",\"paused\":" + (pause.yes ? "true" : "false") + ",\"proof\":false,\"oldSource\":" + J::quote(old_source) + ",\"oldRender\":" + J::quote(old_render) + ",\"newSource\":" + J::quote(new_source) + ",\"newRender\":" + J::quote(new_render) + ",\"tapeSha256\":" + J::quote(expected_hash) + ",\"inputPrefixSha256\":" + J::quote(prefix_hash) + "}");
            return "";
          };
          if (const std::string why = execute(); !why.empty()) refuse(why);
          continue;
        }
#endif
        keel_editor::ExtOps ops;
        ops.tune = [&](const std::string& key, const std::string& value, std::string& said) {
          const char* text = "";
          const int took = keel_tune(key.c_str(), value.c_str(), &text);
          said = text;
          if (took != 0) {
            retune = true;
#ifdef KEEL_APP_PLAY_TAPES
            history_tunings.clear();
#endif
          }
          changed += 1;
          if (took != 0 && editing) go_to(0);
          return took != 0;
        };
        ops.seed = [&](const std::string& word, std::string& said) {
          long long seed = -1;
          static std::random_device device;
          if (word == "random" || word == "reroll") {
            seed = (long long)device();
            while (word == "reroll" && std::to_string(seed) == run_seed()) seed = (long long)device();
          } else if (!word.empty() && word.size() <= 10 && word.find_first_not_of("0123456789") == std::string::npos && std::stoll(word) <= 4294967295LL) {
            seed = std::stoll(word);
          }
          if (seed < 0) return said = "Refused seed " + word + ": a seed is a whole number from 0 to 4294967295, random or reroll", false;
          changed += 1;
          said = "Seeded " + std::to_string(seed) + ": the world starts again from tick 0" + set_seed(seed);
          return true;
        };
        const auto scene_said = [&](const std::string& line, std::string& said) {
          const std::size_t before = place_replies.size(), asks = scene_asks.size();
          scene_line(line);
          if (place_replies.size() > before && place_replies.back().rfind("Refused ", 0) == 0) return said = place_replies.back(), false;
          said = scene_asks.size() > asks || place_replies.size() > before ? "its own reply comes in this frame" : "done";
          return true;
        };
        ops.select = [&](const std::string& id, std::string& said) { return scene_said(id.empty() ? "sel" : "sel " + id, said); };
        ops.frame = [&](const std::string& id, std::string& said) { return scene_said("cam frame " + id, said); };
        ops.pause = [&](bool paused, std::string& said) {
          if (paused) editor->pause();
          else if (editing) return said = "edit mode holds tick 0: edit off first", false;
          else editor->run();
          said = paused ? "paused" : "playing";
          return true;
        };
        ops.step = [&](long long ticks, std::string& said) {
          if (editing) return said = "edit mode holds tick 0: edit off first", false;
          editor->pause();
          editor->step(int(ticks));
          said = "paused, and " + std::to_string(ticks) + (ticks == 1 ? " tick" : " ticks") + " on";
          return true;
        };
        ops.edit = [&](bool on, std::string& said) { return scene_said(on ? "edit on" : "edit off", said); };
        ext.line(line, ops);
      }
#endif
      int vw = 0, vh = 0, vdepth = 24, vcolours = 0;
      view_size(vw, vh, vdepth, vcolours);
      for (const auto& [x, y] : editor->clicks()) {
        if (scene_view() || editing) continue;  // The Scene takes no player input.
        changed += 1;
        const int px = int(x * float(vw)), py = int(y * float(vh));
        branch();
#ifdef KEEL_APP_PLAY_TAPES
        if (recording) tape_taps[at].push_back({px, py, vw, vh});
#else
        if (recording) tape_taps[at].emplace_back(px, py);
#endif
        app->tap(px, py);
      }
    }
    if (!running) break;
    Pad pad = overlay ? touch.pad() : input.read();
    if (scene_view() || editing) scene_input_release = true;
    else if (scene_input_release && pad.buttons == 0 && pad.left_x == 0 && pad.left_y == 0 && pad.right_x == 0 && pad.right_y == 0) scene_input_release = false;
    if (scene_view() || editing || scene_input_release) pad = {};
    platform.set_pads({pad});
    const bool handed = input.taken || touch.touched();
    if (app->scripted() && !handed && !live) {
      // As fast as it can, and a picture now and then so the window shows it's alive.
      const auto until = Clock::now() + std::chrono::milliseconds(30);
      while (app->scripted() && Clock::now() < until) {
        app->step_script();
        stops();
      }
    } else {
      const auto now = Clock::now();
      debt = std::min(debt + std::chrono::duration<double>(now - then).count() * 60.0, 12.0);
      then = now;
      if (editor != nullptr && editor->paused()) {
        debt = 0;  // Paused in the editor: only the ticks it asks for, one at a time.
        for (int n = editing ? (editor->steps(), 0) : editor->steps(); n > 0; n -= 1) {
#ifdef KEEL_APP_PLAY_TAPES
          if (recording && at < tape_end()) {
            if (!again()) { std::fprintf(stderr, "Couldn't replay tape: %s\n", replay_error.c_str()); break; }
          } else record(pad);
#else
          if (recording && at < tape_end()) again();
          else record(pad);
#endif
        }
      }
      for (; debt >= 1; debt -= 1) {
        if (app->scripted() && !handed) {
          app->step_script();
          stops();
        } else if (editor != nullptr) {
          record(pad);
#ifdef KEEL_APP_PLAY_TAPES
        } else if (recording && !tape_out.empty()) {
          record(pad);
#endif
        } else {
          app->step_player(pad);
        }
      }
    }
#if !defined(_WIN32)
    if (editor != nullptr) {
      // The Flow trace (editor_trace.hpp): a new world ends a subscription first; then its lines, answered after this loop's
      // ticks, so a poll after `n` has that tick's sample.
      const long long world_tick = keel_ext_tick();
      if (world_serial != trace_serial) {
        trace_serial = world_serial;
        if (const std::string ended = trace.replaced(world_why, at, world_tick, editor->paused()); !ended.empty()) std::printf("%s\n", ended.c_str());
      }
      for (const std::string& line : editor->traces()) std::printf("%s\n", trace.line(line, at, world_tick, editor->paused()).c_str());
      std::fflush(stdout);
    }
#endif
    if (!reported && !app->scripted()) {
      report();
      if (quit_when_done) break;
    }
    int w = 0, h = 0;
    SDL_GetWindowSizeInPixels(window, &w, &h);
    w &= ~1, h &= ~1;
    if (editor != nullptr) {
      // The editor shows it: read the picture back and hand it over, at about 60 a second.
      const auto start = Clock::now();
      int ew = 0, eh = 0, depth = 24, colours = 0;
      view_size(ew, eh, depth, colours);
      // `? X Y` is answered on this frame: drawn once with each call's line and row kept, then again without some, in halves.
      const std::vector<std::pair<int, int>> picks = editor->picks();
      const auto drawn = [&](int census, long long skip_from, long long skip_to, std::vector<std::uint8_t>& rgba) {
#if !defined(_WIN32)
        keel_view_begin(census, skip_from, skip_to);
#endif
        const gpu::Texture picture = app->draw(ew, eh, false);
        if (overlay) overlay->draw(picture, ew, eh, touch.buttons(), touch.pad().buttons);
        gfx->finish();
        return gfx->read_rgba8(picture, rgba, true);
      };
#if !defined(_WIN32)
      // The game's camera the view draws from this frame, if any: once a frame, so a blend preview moves on a frame.
      if (scene_view()) {
        const EditorCamera c = editor_camera();
        scene_view_applied = app->view_from(&c);
        cam_driven = false;
      } else if (double f[11]; game_cams.view(editing, f)) {
        EditorCamera c;
        for (int i = 0; i < 3; i += 1) c.eye[i] = f[i], c.target[i] = f[3 + i], c.up[i] = f[6 + i];
        c.fov = f[9] > 0 ? f[9] : scene_cam.fov;
        camera_view_applied = app->view_from(&c);
        cam_driven = camera_view_applied, cam_seen = c, scene_view_applied = false;
      } else {
        app->view_from(nullptr), cam_driven = false, scene_view_applied = false, camera_view_applied = true;
      }
#endif
      std::vector<std::uint8_t> rgba;
      if (drawn(picks.empty() ? 0 : 1, 0, 0, rgba)) {
        std::vector<std::string> replies = std::exchange(place_replies, {});
#if !defined(_WIN32)
        // The Scene's, in this frame: a fit (put when its line came, so this frame shows it), objects, and the outline.
        const std::string frame_no = std::to_string(editor->frames() + 1);
        std::vector<std::uint8_t> without, alone, bare, mask;
        int box[4] = {0, 0, 0, 0};
        // The object drawn alone against nothing at all is its own pixels (no HUD its show lines put up, no other line's
        // change); the frame without its row says which of them show.
        const int ui_was = keel_ui_shown();
        // Quick (the selection moving): alone and bare only, so no `behind`.
        const auto outline_of = [&](int kind, long long row, bool quick) {
          if (ui_was == 1) keel_ui_show(0);  // The object's own pixels: the UI layer over it isn't them.
          bool ok = true;
          if (!quick) {
            keel_view_hide(kind, row);
            ok = drawn(0, 0, 0, without);
          }
          keel_view_only(kind, row);
          ok = ok && drawn(0, 0, 0, alone);
          keel_view_only(-2, 0);
          ok = ok && drawn(0, 0, 0, bare);
          keel_view_only(-1, 0);
          if (ui_was == 1) keel_ui_show(1);
          static const std::vector<std::uint8_t> none;
          return ok && keel_editor::mask_alone(quick ? none : rgba, quick ? none : without, alone, bare, ew, eh, mask, box);
        };
        // The frame's own camera, held for every other draw of it (the outline's and a pick's). A game whose camera is one
        // of its own show lines (the space game's `show eye` of the player) loses it when keel_view_only or a pick leaves
        // that line out: those draws would be from no camera at all, so the ring was empty and a pick found the eye line.
        // In the Scene, or through one of the game's cameras (M16), the camera is already the host's.
        EditorCamera pin;
        const bool pinned = !scene_view() && !cam_driven && app->game_camera(pin) && app->view_from(&pin);
        std::string pin_key;
        if (pinned) {
          std::ostringstream k;
          k.precision(9);
          for (const double* v : {pin.eye, pin.target, pin.up}) k << v[0] << ' ' << v[1] << ' ' << v[2] << ' ';
          k << pin.fov;
          pin_key = k.str();
        }
        for (const SceneAsk& a : std::exchange(scene_asks, {})) {
          if (a.what == "sel") {
            replies.push_back("sel ");  // Said once the outline is drawn, below.
          } else if (a.what == "uisel") {
            replies.push_back("uisel ");  // Said once the outline is drawn, below.
          } else if (a.what == "objects") {
            replies.push_back("objects {\"frame\": " + frame_no + ", " + with_ui(keel_editor::GameCams::with_cameras(keel_objects()), ew, eh).substr(1));
          } else if (a.what == "cams") {
            std::string said;
            game_cams.line(a.line, editing, said);
            replies.push_back("cams {\"frame\": " + frame_no + ", " + said.substr(6));
          } else if (a.what == "cam") {
            const std::string& selected = ui_sel.empty() ? sel_id : ui_sel;
            replies.push_back(a.said.rfind("cam {", 0) == 0 ? "cam {\"frame\": " + frame_no + ", \"tick\": " + std::to_string(at) + ", \"selection\": " + (selected.empty() ? "null" : ::quoted(selected)) + ", \"paused\": " + (editor->paused() ? "true" : "false") + ", \"view_applied\": " + ((scene_view() ? scene_view_applied : camera_view_applied) ? "true" : "false") + ", " + a.said.substr(5) : a.said);
          } else if (a.what == "frame") {
            replies.push_back("cam " + scene_cam.json().insert(1, "\"frame\": " + frame_no + ", " + a.said));  // The camera was put when the line came.
          }
        }
#endif
#if !defined(_WIN32)
        const long long calls = keel_view_calls();
        for (const auto& [x, y] : picks) {
          std::string thing, why = "nothing the game draws is there";
          if (x < 0 || y < 0 || x >= ew || y >= eh) {
            why = "it's outside the " + std::to_string(ew) + "x" + std::to_string(eh) + " picture";
          } else if (const std::string ui = keel_ui_at(x, y, ew, eh); !ui.empty()) {
            thing = ui.substr(1, ui.size() - 2);  // The UI layer is over the game's picture: its element is what's there.
          } else {
            std::vector<std::uint8_t> again;
            const long long call = keel_editor::pick_call(calls, keel_editor::pixel_at(rgba, ew, x, y), [&](long long from, long long to) {
              return drawn(0, from, to, again) ? keel_editor::pixel_at(again, ew, x, y) : keel_editor::pixel_at(rgba, ew, x, y);
            });
            thing = keel_view_thing(call);
          }
          replies.push_back("at " + std::to_string(x) + " " + std::to_string(y) + " " + keel_editor::picked(editor->frames() + 1, at, ew, eh, thing, why));
        }
#endif
#if !defined(_WIN32)
        // The selection's outline, in the edit view, the game held paused and the game playing: the pixels its lines draw,
        // found before the colours are cut, ringed in orange. At another tick the id is found again: its row may have moved.
        const auto sel_from = Clock::now();
        int ringed = 0;
        std::string key, ident;
        if (!sel_id.empty()) {
          std::ostringstream k;
          k << (pinned ? pin_key : scene_cam.json()) << editing << ' ' << scene_view() << ' ' << cam_driven << ' ' << sel_id << ' ' << at << ' ' << ew << 'x' << eh << ' ' << depth << ' ' << colours << ' ' << changed;
          if (cam_driven) for (const double* v : {cam_seen.eye, cam_seen.target, cam_seen.up}) k << ' ' << v[0] << ' ' << v[1] << ' ' << v[2];
          if (cam_driven) k << ' ' << cam_seen.fov;
          key = k.str();
          ident = sel_id + ' ' + std::to_string(ew) + 'x' + std::to_string(eh) + ' ' + std::to_string(depth) + ' ' + std::to_string(colours);
        }
        const double now_ms = std::chrono::duration<double, std::milli>(Clock::now() - sel_clock).count();
        if (const auto how = sel_pace.due(key, ident, now_ms, sel_traced && ident == sel_traced_for); how != keel_editor::OutlinePace::keep) {
          if (at != sel_at) {
            // Its row at this tick; its JSON only when a `sel` reply says it (below).
            int k = -1;
            long long r = 0;
            sel_kind = keel_object_row(sel_id.c_str(), &k, &r) != 0 ? k : -1;  // Not there at this tick: no outline.
            sel_row = r, sel_at = at;
          }
          // Where the object's triangles land in this frame, from the app with no draw (App::drawn_screen): 1 with pixels,
          // 0 with none in the picture, -1 when the app can't say.
          const auto traced = [&]() -> int {
            if (sel_kind < 0) return 0;
            keel_view_only(sel_kind, sel_row);
            const bool said = app->drawn_screen(ew, eh, sel_xy);
            keel_view_only(-1, 0);
            sel_traced = said, sel_traced_for = ident;
            if (!said) return -1;
            return keel_editor::mask_triangles(sel_xy, ew, eh, sel_tmask, sel_tbox, sel_twas) ? 1 : 0;
          };
          const int tr = how == keel_editor::OutlinePace::trace || how == keel_editor::OutlinePace::whole ? traced() : -1;
          if (tr >= 0 && how == keel_editor::OutlinePace::whole) {
            // Whole from the triangles: one draw without the object's row says which of its pixels show (2) and which
            // something covers (1), for `behind`.
            bool ring = tr == 1;
            if (ring) {
              keel_view_hide(sel_kind, sel_row);
              ring = drawn(0, 0, 0, without) && keel_editor::mark_covered(rgba, without, ew, eh, sel_tmask, sel_tbox);
              keel_view_only(-1, 0);
            }
            if (ring) sel_ring = keel_editor::ring_of(sel_tmask, ew, eh, sel_tbox);
            sel_pace.drawn(how, key, ident, now_ms, ring);
          } else if (tr >= 0) {
            // Moving: the triangles' ring, every frame, all of it full orange (nothing drawn to say what's behind).
            if (tr == 1) sel_ring = keel_editor::ring_of(sel_tmask, ew, eh, sel_tbox);
            sel_pace.drawn(how, key, ident, now_ms, tr == 1);
          } else {
            // An app that can't trace: alone, bare and (whole) without, drawn in this frame.
            const bool ring = sel_kind >= 0 && outline_of(sel_kind, sel_row, how == keel_editor::OutlinePace::quick);
            if (ring) sel_ring = keel_editor::ring_of(mask, ew, eh, box);
            sel_pace.drawn(how, key, ident, now_ms, ring);
          }
        }
        const bool selected = sel_pace.ready(ident) && sel_pace.has;
        sel_ms = std::chrono::duration<double, std::milli>(Clock::now() - sel_from).count();
        // A UI element's outline: its rect on the screen layer at this size, while the layer is drawn.
        int ui_rect[4] = {0, 0, 0, 0}, ui_ringed = 0;
        const char* ui_text = "";
        const bool ui_found = !ui_sel.empty() && keel_ui_find(ui_sel.c_str(), ew, eh, ui_rect, &ui_text) != 0;
        const std::string ui_said = ui_text;
        keel_editor::Ring ui_ring;
        if (ui_found && keel_ui_shown() == 1 && ui_rect[2] > 0 && ui_rect[3] > 0) {
          mask.assign(std::size_t(ew) * std::size_t(eh), 0);
          const int box_ui[4] = {std::max(0, ui_rect[0]), std::max(0, ui_rect[1]), std::min(ew, ui_rect[0] + ui_rect[2]) - 1, std::min(eh, ui_rect[1] + ui_rect[3]) - 1};
          for (int y = box_ui[1]; y <= box_ui[3]; y += 1) std::fill_n(&mask[std::size_t(y) * std::size_t(ew) + std::size_t(box_ui[0])], std::max(0, box_ui[2] - box_ui[0] + 1), std::uint8_t(2));
          ui_ring = keel_editor::ring_of(mask, ew, eh, box_ui);
        }
        if (pinned) app->view_from(nullptr);  // The game's own camera again, for the next frame.
#endif
        keel_editor::cut_colours(rgba, depth, colours);
#if !defined(_WIN32)
        // The extensions' views (M19), on their own layer: over the world, under the selection's ring. None on, none drawn.
        if (ext.drawing()) {
          keel_editor::ExtPicture picture;
          picture.rgba = &rgba, picture.width = ew, picture.height = eh;
          // Through the camera the picture is drawn from: the app's own projection when it can say, else the one it was
          // given this frame (the editor's, or one of the game's cameras), else the app's own camera, else the editor's.
          EditorCamera seen = cam_driven ? cam_seen : editor_camera();
          const bool own = !scene_view() && !cam_driven && app->game_camera(seen);
          picture.through = scene_view() ? "editor" : cam_driven || own ? "game" : "editor";
          picture.project = [&](const double w[3], double out[2]) {
            const int said = app->picture_of(w, ew, eh, out);
            if (said >= 0) return said == 1;
            return keel_editor::Ext::project_through(seen.eye, seen.target, seen.up, seen.fov, ew, eh, w, out);
          };
          picture.level = [&](double x, double y, double out[3]) { app->level_to_world(x, y, out); };
          ext.draw(picture);
        }
#endif
#if !defined(_WIN32)
        int faint = 0;
        const auto paint_from = Clock::now();
        if (selected) ringed = keel_editor::paint_ring(rgba, sel_ring, &faint);
        sel_ms += std::chrono::duration<double, std::milli>(Clock::now() - paint_from).count();
        if (!ui_ring.full.empty()) ui_ringed = keel_editor::paint_ring(rgba, ui_ring);
        for (std::string& r : replies) {
          if (r != "uisel ") continue;
          r = ui_found ? "sel {\"frame\": " + frame_no + ", \"outlined\": " + std::to_string(ui_ringed) + ", \"behind\": 0" +
                             (keel_ui_shown() == 1 ? "" : ", \"why\": \"the UI layer is off: ui on draws it\"") + ", \"object\": " + ui_said + "}"
                       : "Refused sel " + ui_sel + ": " + ui_said;
        }
        sel_waiting += int(std::erase(replies, std::string("sel ")));
        if (sel_waiting > 0 && (key.empty() || sel_pace.ready(ident))) replies.insert(replies.end(), std::size_t(std::exchange(sel_waiting, 0)), std::string("sel "));
        if (sel_kind >= 0 && sel_said_at != sel_at && std::find(replies.begin(), replies.end(), std::string("sel ")) != replies.end()) {
          const char* text = "";
          int k = -1;
          long long r = 0;
          if (keel_object_find(sel_id.c_str(), &k, &r, &text) != 0) sel_said = text, sel_said_at = sel_at;
        }
        for (std::string& r : replies) {
          if (r == "sel ") r = "sel {\"frame\": " + frame_no + ", \"outlined\": " + std::to_string(ringed) + ", \"behind\": " + std::to_string(faint) + ", \"object\": " + sel_said + "}";
        }
#endif
#if !defined(_WIN32)
        ext.said(editor->frames() + 1, replies);
#endif
        editor->show(rgba, ew, eh, at, recording ? tape_end() : at);
        for (const std::string& r : replies) std::printf("%s\n", r.c_str());
        if (!replies.empty()) std::fflush(stdout);
      }
      const auto end = Clock::now();
      draw_ms.push_back(std::chrono::duration<double, std::milli>(end - start).count());
      if (times != nullptr) std::fprintf(times, "%lld %.3f %.3f\n", (long long)editor->frames(), draw_ms.back(), sel_ms), std::fflush(times);
      sel_ms = 0;
      const double spare = 1000.0 / 60.0 - std::chrono::duration<double, std::milli>(end - last_frame).count();
      if (spare > 0) SDL_DelayNS(Uint64(spare * 1e6));
      frame_ms.push_back(std::chrono::duration<double, std::milli>(Clock::now() - last_frame).count());
      last_frame = Clock::now();
      continue;
    }
    if (w <= 0 || h <= 0 || (SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED)) {
      SDL_WaitEventTimeout(nullptr, 50);
      then = Clock::now();
      continue;
    }
    const auto start = Clock::now();
    const gpu::Texture picture = app->draw(w, h, false);
    if (overlay) overlay->draw(picture, w, h, touch.buttons(), touch.pad().buttons);
    SDL_GPUCommandBuffer* frame = SDL_AcquireGPUCommandBuffer(device);
    SDL_GPUTexture* chain = nullptr;
    Uint32 cw = 0, ch = 0;
    if (frame != nullptr && SDL_WaitAndAcquireGPUSwapchainTexture(frame, window, &chain, &cw, &ch) && chain != nullptr) {
      gpu::sdl_use_command_buffer(*gfx, frame);
      gpu::Texture target = gpu::sdl_wrap_texture(*gfx, chain, SDL_GetGPUSwapchainTextureFormat(device, window), int(cw), int(ch));
      gfx->blit(picture, target, true, gpu::Filter::nearest);  // Row 0 is the picture's bottom, and the first row of a swapchain is its top.
      gfx->destroy(target);
      gpu::sdl_use_command_buffer(*gfx, nullptr);
    }
    if (frame != nullptr) SDL_SubmitGPUCommandBuffer(frame);
    const auto end = Clock::now();
    draw_ms.push_back(std::chrono::duration<double, std::milli>(end - start).count());
    frame_ms.push_back(std::chrono::duration<double, std::milli>(end - last_frame).count());
    last_frame = end;
  }
#ifdef KEEL_APP_PLAY_TAPES
  int tape_status = 0;
  if (!tape_out.empty()) {
    const std::string why = save_tape(tape_out);
    if (why.empty()) std::printf("Saved the tape, %zu ticks, to %s\n", tape.size(), tape_out.c_str());
    else { std::fprintf(stderr, "Couldn't save the tape to %s: %s\n", tape_out.c_str(), why.c_str()); tape_status = 1; }
  }
#endif
#if !defined(_WIN32)
  if (editor != nullptr) {
    if (const std::string ended = trace.exit(at, keel_ext_tick(), editor->paused()); !ended.empty()) std::printf("%s\n", ended.c_str()), std::fflush(stdout);
  }
#endif
  // The save lands before anything closes. Then everything that holds a GPU object goes before the Gfx, and the Gfx before its device.
  const int writes_before = platform.writes();
  platform.tell(Lifecycle::quitting);
  app->keep();
  std::ostringstream log;
  log << "{\"quitBy\":" << quoted(quit_by) << (injected ? ",\"injectedBy\":\"KEEL_PRESS\"" : "") << ",\"arch\":" << quoted(arch()) << ",\"platform\":" << quoted(platform.name()) << ",\"renderer\":" << quoted(gfx->renderer())
      << ",\"savesFolder\":" << quoted(folder) << ",\"entriesReadAtStart\":" << loaded << ",\"entriesWritten\":" << platform.writes()
      << ",\"writtenAtQuit\":" << (platform.writes() - writes_before) << ",\"frame\":" << app->frame();
  if (editor != nullptr) log << ",\"states\":{\"every\":" << states.every() << ",\"held\":" << states.count() << ",\"bytes\":" << states.bytes() << "}";
  log << ",\"stats\":" << stats() << "}\n";
  write_text(log_file, log.str());
  if (!out.empty()) write_text(out / "last-run.json", log.str());
  overlay.reset();
  shell.app = nullptr;
  app.reset();
  gfx.reset();
  for (SDL_Gamepad* g : input.pads) SDL_CloseGamepad(g);
  SDL_ReleaseWindowFromGPUDevice(device, window);
  SDL_DestroyGPUDevice(device);
  SDL_DestroyWindow(window);
  SDL_Quit();
#ifdef KEEL_APP_PLAY_TAPES
  return tape_status;
#else
  return 0;
#endif
}
