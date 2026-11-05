// An opt-in offscreen host for the real App and its normal renderer.
#include <cmath>
#include <dlfcn.h>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>
#include "keel/exact/raster.hpp"
#include "keel/gpu/gfx_gl.hpp"
#include "keel/json.hpp"
#include "keel/platform/app.hpp"
#include "keel/platform/atomic_file.hpp"
#include "../desktop/src/play_tape.hpp"
#include "../desktop/src/editor_scene.hpp"
#ifdef __APPLE__
#include <OpenGL/OpenGL.h>
#endif

// A --play build supplies these through generated game.cpp. Missing hooks refuse tape features.
extern "C" __attribute__((weak)) int keel_tune(const char*, const char*, const char** said) { *said = "this build takes no tunings"; return 0; }
extern "C" __attribute__((weak)) void keel_tune_apply() {}
extern "C" __attribute__((weak)) void keel_tune_clear() {}
extern "C" __attribute__((weak)) const char* keel_tune_source() { return ""; }
extern "C" __attribute__((weak)) int keel_level(const char*, const char** said) { *said = "this build takes no live level"; return 0; }
extern "C" __attribute__((weak)) const char* keel_seed(long long) { return ""; }
extern "C" __attribute__((weak)) const char* keel_objects() { return "{\"objects\":[]}"; }
extern "C" __attribute__((weak)) int keel_object_find(const char*, int*, long long*, const char** said) { *said = "this build lists no objects; build with --play"; return 0; }
extern "C" __attribute__((weak)) void keel_view_begin(int, long long, long long) {}
extern "C" __attribute__((weak)) void keel_view_only(int, long long) {}
extern "C" __attribute__((weak)) void keel_view_hide(int, long long) {}
extern "C" __attribute__((weak)) void keel_level_to_world(void (*)(void*, double, double, double*), void*) {}
extern "C" __attribute__((weak)) int keel_cam_frame(const char*, double*, const char** said) { *said = "this build has no named cameras"; return 0; }
extern "C" __attribute__((weak)) int keel_ui_shown() { return -1; }

namespace fs = std::filesystem;
using namespace keel;
using namespace keel::platform;

namespace {
class MemoryPlatform final : public Platform, public SaveStore, public Users, public Controllers, public Achievements, public Online {
 public:
  std::string name() const override { return "capture"; }
  SaveStore& saves() override { return *this; }
  Users& users() override { return *this; }
  Controllers& controllers() override { return *this; }
  Achievements& achievements() override { return *this; }
  Online& online() override { return *this; }
  void on_lifecycle(std::function<void(Lifecycle)>) override {}
  bool read(const std::string&, std::vector<std::uint8_t>&) override { return false; }
  bool write(const std::string&, const std::vector<std::uint8_t>&) override { return false; }
  bool remove(const std::string&) override { return false; }
  std::vector<User> signed_in() override { return {{"local", "Player"}}; }
  int count() override { return 0; }
  bool read(int, Pad&) override { return false; }
  bool unlock(const std::string&) override { return false; }
  bool unlocked(const std::string&) override { return false; }
  bool available() override { return false; }
};

class Context {
 public:
#ifdef __APPLE__
  CGLContextObj context = nullptr;
  Context() { try {
    CGLPixelFormatAttribute attrs[] = {kCGLPFAOpenGLProfile, (CGLPixelFormatAttribute)kCGLOGLPVersion_3_2_Core, (CGLPixelFormatAttribute)0};
    CGLPixelFormatObj format = nullptr; GLint n = 0;
    const auto chosen = CGLChoosePixelFormat(attrs, &format, &n);
    if (chosen != kCGLNoError || !format) {
      if (format) CGLReleasePixelFormat(format);
      throw std::runtime_error("CGL could not choose an offscreen OpenGL format");
    }
    auto err = CGLCreateContext(format, nullptr, &context); CGLReleasePixelFormat(format);
    if (err != kCGLNoError || !context || CGLSetCurrentContext(context) != kCGLNoError) throw std::runtime_error("CGL could not create an offscreen OpenGL context");
  } catch (...) { release(); throw; } }
  ~Context() { release(); }
  void release() noexcept { CGLSetCurrentContext(nullptr); if (context) CGLReleaseContext(context); context = nullptr; }
  static void* proc(const char* name) { return dlsym(RTLD_DEFAULT, name); }
#else
  using D = void*; using I = int; using B = unsigned int;
  void* lib = nullptr; D display = nullptr, context = nullptr, surface = nullptr;
  using GetProc = void* (*)(const char*); static GetProc get_proc;
  template<class T> T sym(const char* n) { auto p = reinterpret_cast<T>(dlsym(lib, n)); if (!p) throw std::runtime_error(std::string("EGL missing ") + n); return p; }
  Context() { try {
    lib = dlopen("libEGL.so.1", RTLD_NOW | RTLD_LOCAL); if (!lib) throw std::runtime_error("libEGL.so.1 unavailable");
    get_proc = sym<GetProc>("eglGetProcAddress");
    auto platform = reinterpret_cast<D (*)(unsigned int, D, const I*)>(get_proc("eglGetPlatformDisplayEXT"));
    if (!platform) throw std::runtime_error("EGL surfaceless platform unavailable");
    display = platform(0x31DD, nullptr, nullptr); I major = 0, minor = 0;
    if (!display || !sym<B (*)(D,I*,I*)>("eglInitialize")(display, &major, &minor)) throw std::runtime_error("EGL surfaceless initialization failed");
    if (!sym<B (*)(unsigned int)>("eglBindAPI")(0x30A2)) throw std::runtime_error("EGL OpenGL API unavailable");
    const I attrs[] = {0x3033, 0x0001, 0x3040, 0x0008, 0x3024, 8, 0x3023, 8, 0x3022, 8, 0x3038};
    D config = nullptr; I count = 0;
    if (!sym<B (*)(D,const I*,D*,I,I*)>("eglChooseConfig")(display, attrs, &config, 1, &count) || !count) throw std::runtime_error("EGL OpenGL config unavailable");
    const I pbuffer[] = {0x3057, 1, 0x3056, 1, 0x3038};
    surface = sym<D (*)(D,D,const I*)>("eglCreatePbufferSurface")(display, config, pbuffer);
    const I context_attrs[] = {0x3098, 4, 0x30FB, 1, 0x30FD, 1, 0x3038};
    context = sym<D (*)(D,D,D,const I*)>("eglCreateContext")(display, config, nullptr, context_attrs);
    if (!surface || !context || !sym<B (*)(D,D,D,D)>("eglMakeCurrent")(display, surface, surface, context)) throw std::runtime_error("EGL could not create an offscreen OpenGL 4.1 context");
  } catch (...) { release(); throw; } }
  ~Context() { release(); }
  void release() noexcept {
    if (display && lib) {
      auto current = reinterpret_cast<B (*)(D,D,D,D)>(dlsym(lib, "eglMakeCurrent"));
      auto destroy_context = reinterpret_cast<B (*)(D,D)>(dlsym(lib, "eglDestroyContext"));
      auto destroy_surface = reinterpret_cast<B (*)(D,D)>(dlsym(lib, "eglDestroySurface"));
      auto terminate = reinterpret_cast<B (*)(D)>(dlsym(lib, "eglTerminate"));
      if (current) current(display, nullptr, nullptr, nullptr);
      if (context && destroy_context) destroy_context(display, context);
      if (surface && destroy_surface) destroy_surface(display, surface);
      if (terminate) terminate(display);
    }
    if (lib) dlclose(lib);
    lib = display = context = surface = nullptr;
  }
  static void* proc(const char* n) { return get_proc(n); }
#endif
};
#ifndef __APPLE__
Context::GetProc Context::get_proc = nullptr;
#endif
std::string read_file(const fs::path& p, std::size_t limit = keel_tape::max_bytes) {
  std::error_code ec;
  const auto size = fs::file_size(p, ec);
  if (ec) throw std::runtime_error("cannot read " + p.string());
  if (size > limit) throw std::runtime_error("input file exceeds the size limit: " + p.string());
  std::ifstream in(p, std::ios::binary);
  if (!in) throw std::runtime_error("cannot read " + p.string());
  std::string text(std::size_t(size), '\0');
  if (size && !in.read(text.data(), std::streamsize(size))) throw std::runtime_error("input file changed while reading: " + p.string());
  if (in.peek() != std::char_traits<char>::eof() || in.bad()) throw std::runtime_error("input file changed while reading: " + p.string());
  return text;
}
void write_file(const fs::path& p, const std::string& s) {
  std::string why;
  if (!write_atomic(p, s, why)) throw std::runtime_error("cannot write " + p.string() + ": " + why);
}
int integer(const json::Value& v, int max, const char* name) { double n = v.as_number(); if (!std::isfinite(n) || n < 0 || n > max || std::floor(n) != n) throw std::runtime_error(std::string("invalid ") + name); return int(n); }
std::uint32_t seed_of(const json::Value& v, const char* name) {
  const double n = v.as_number();
  if (!std::isfinite(n) || n < 0 || n > UINT32_MAX || std::floor(n) != n) throw std::runtime_error(std::string("invalid ") + name);
  return static_cast<std::uint32_t>(n);
}
}

int main(int argc, char** argv) {
  if (argc != 3) return 2;
  json::Value summary(json::Object{{"ok", false}, {"frames", json::Array{}}, {"errors", json::Array{}}});
  try {
    const auto req = json::parse(read_file(argv[1]));
    if (req["schema"].as_string() != "molten-capture-request@1") throw std::runtime_error("unsupported request schema");
    const auto entry = req["entry"].as_string(), output = req["output"].as_string(), target = req["target"].as_string();
    const bool exact = req["exact"].as_bool();
    int w = integer(req["width"], 4096, "width"), h = integer(req["height"], 4096, "height");
    if (!w || !h || !fs::path(entry).is_absolute() || !fs::path(output).is_absolute()) throw std::runtime_error("entry and output must be absolute, and size must be nonzero");
    summary.set("entry", entry); summary.set("target", target); summary.set("exact", exact); summary.set("width", w); summary.set("height", h);
    const std::string source = keel_tune_source();
    summary.set("sourceIdentity", source.empty() ? "unavailable: build with --play" : source);
    const std::string render = KEEL_CAPTURE_RENDER_IDENTITY;
    summary.set("renderSourceIdentity", render.empty() ? "unavailable" : render);
    summary.set("renderSourceScope", "keel-render-sources@1");
    if (target != "native") throw std::runtime_error("unsupported target: " + target);
    if (req.find("camera") && req.find("object")) throw std::runtime_error("camera and object cannot be used together");
    std::string camera_name, object_name;
    if (const auto* camera = req.find("camera")) { camera_name = camera->as_string(); if (camera_name.empty()) throw std::runtime_error("camera name is empty"); }
    if (const auto* object = req.find("object")) { object_name = object->as_string(); if (object_name.empty()) throw std::runtime_error("object id is empty"); }
    std::vector<int> ticks; for (const auto& v : req["at"].as_array()) {
      if (ticks.size() == 1000) throw std::runtime_error("at most 1000 frames are allowed");
      int n = integer(v, 1000000, "tick"); if (!ticks.empty() && n <= ticks.back()) throw std::runtime_error("ticks must be sorted and unique"); ticks.push_back(n);
    }
    if (ticks.empty()) throw std::runtime_error("at must contain at least one tick");
    if (std::uint64_t(w) * std::uint64_t(h) * ticks.size() > 268435456ull) throw std::runtime_error("capture exceeds the 268435456 pixel frame budget");
    std::string replay, fresh_start;
    bool scripted = false, taped = false;
    keel_tape::Tape tape;
    if (req.find("tape") && req.find("input")) throw std::runtime_error("tape and input cannot be used together");
    if (const auto* tape_path = req.find("tape")) {
      const fs::path path(tape_path->as_string());
      if (!path.is_absolute()) throw std::runtime_error("tape path must be absolute");
      std::string text;
      try { text = read_file(path, keel_tape::max_bytes * 3); }
      catch (const std::exception& e) { throw std::runtime_error("tape: " + std::string(e.what())); }
      std::istringstream in(text);
      if (const std::string why = keel_tape::read(in, tape); !why.empty()) throw std::runtime_error(why);
      if (source.empty() || tape.source != source) throw std::runtime_error("tape source digest does not match this build (including its built level)");
      summary.set("tapeRenderSourceIdentity", tape.render.empty() ? "unavailable" : tape.render);
      if (!tape.render.empty() && (render.empty() || tape.render != render)) throw std::runtime_error("tape render source digest does not match this build");
      if (exact && tape.render.empty()) throw std::runtime_error("exact tape replay needs a render source digest; this legacy tape cannot identify its renderer");
      if (ticks.back() > int(tape.pads.size())) throw std::runtime_error("tape ends before the requested tick");
      if (const auto* requested = req.find("seed")) {
        if (seed_of(*requested, "seed") != tape.seed) throw std::runtime_error("tape and request seeds differ");
      }
      for (const auto& [tick, taps] : tape.taps) for (const auto& tap : taps)
        if (!tap.width || !tap.height) throw std::runtime_error("tape has a tap without its original picture size; its replay is unsupported");
        else if (tap.width > 4096 || tap.height > 4096) throw std::runtime_error("tape tap picture exceeds the 4096 dimension limit");
      std::string start = "[]";
      if (tape.has_start) start = tape.start;
      else {
        const fs::path file = fs::path(KEEL_SHOT_APP_SOURCE) / "start.json";
        if (fs::exists(file)) start = json::canonical(json::parse(read_file(file))["inputs"]);
      }
      json::Value inputs = json::parse(start);
      (void)inputs.as_array();
      const char* said = "";
      keel_tune_clear();
      for (const auto& [key, value] : tape.tunes)
        if (!keel_tune(key.c_str(), value.c_str(), &said)) throw std::runtime_error("tape tuning refused: " + std::string(said));
      if (tape.has_level && !keel_level(tape.level.c_str(), &said)) throw std::runtime_error("tape level refused: " + std::string(said));
      keel_tune_apply();
      if (const char* notes = keel_seed(tape.seed); notes && *notes) summary.set("seedNotes", notes);
      replay = json::canonical(json::Object{{"schema", "molten-replay@1"}, {"seed", double(tape.seed)}, {"frames", ticks.back() + 1}, {"inputs", inputs}});
      taped = true;
    } else if (const auto* input = req.find("input")) {
      const fs::path path(input->as_string());
      if (!path.is_absolute()) throw std::runtime_error("input path must be absolute");
      replay = read_file(path);
      auto value = json::parse(replay);
      if (value["schema"].as_string() != "molten-replay@1") throw std::runtime_error("unsupported input schema");
      int frames = integer(value["frames"], 1000000, "input frames");
      if (frames < ticks.back()) throw std::runtime_error("input ends before the requested tick");
      (void)value["inputs"].as_array();
      if (const auto* named_entry = value.find("entry")) {
        fs::path named(named_entry->as_string());
        if (named.is_relative()) named = path.parent_path() / named;
        if (fs::weakly_canonical(named) != fs::weakly_canonical(entry)) throw std::runtime_error("input entry does not match request entry");
      }
      const auto seed = seed_of(value["seed"], "input seed");
      if (const auto* requested = req.find("seed")) if (seed_of(*requested, "seed") != seed) throw std::runtime_error("input and request seeds differ");
      scripted = true;
    } else if (const auto* seed = req.find("seed")) {
      const auto n = seed_of(*seed, "seed");
      if (const char* notes = keel_seed(n); notes && *notes) summary.set("seedNotes", notes);
      json::Value inputs(json::Array{});
      const fs::path start = fs::path(KEEL_SHOT_APP_SOURCE) / "start.json";
      if (fs::exists(start)) inputs = json::parse(read_file(start))["inputs"];
      (void)inputs.as_array();
      replay = json::canonical(json::Object{{"schema", "molten-replay@1"}, {"seed", double(n)}, {"frames", ticks.back() + 1}, {"inputs", inputs}});
    } else {
      const fs::path start = fs::path(KEEL_SHOT_APP_SOURCE) / "start.json";
      if (fs::exists(start)) {
        fresh_start = json::canonical(json::parse(read_file(start))["inputs"]);
        if (const std::string why = keel_tape::check_start(fresh_start); !why.empty()) throw std::runtime_error("invalid fresh start: " + why);
      }
    }
    Context context; std::string error;
    auto gfx = gpu::make_gl_gfx(Context::proc, &error); if (!gfx) throw std::runtime_error(error);
    MemoryPlatform platform; auto app = make_app(*gfx, platform, replay);
    if (!app) throw std::runtime_error("app construction failed");
    if (!app->error().empty()) throw std::runtime_error(app->error());
    if (!fresh_start.empty() && fresh_start != "[]") {
      std::string why;
      if (!app->fresh_inputs(fresh_start, why)) throw std::runtime_error("fresh start refused: " + why);
    }
    keel_level_to_world([](void* p, double x, double y, double out[3]) { static_cast<App*>(p)->level_to_world(x, y, out); }, app.get());
    if (!replay.empty() && !app->scripted()) throw std::runtime_error("app does not accept scripted initialization");
    auto apply_taps = [&](int tick) {
      if (!taped) return;
      auto it = tape.taps.find(tick);
      if (it == tape.taps.end()) return;
      for (const auto& tap : it->second) {
        app->view_from(nullptr);
        if (!app->draw(tap.width, tap.height, true) || !app->error().empty()) throw std::runtime_error("could not prepare tape tap picture");
        app->tap(tap.x, tap.y);
      }
    };
    auto drawn = [&](int width, int height, std::vector<std::uint8_t>& pixels) {
      keel_view_begin(0, 0, 0);
      if (exact) {
        std::string why;
        if (!app->draw_exact(width, height, pixels, why)) throw std::runtime_error("exact capture refused: " + why);
        if (pixels.size() != std::size_t(width) * std::size_t(height) * 4) throw std::runtime_error("exact capture returned the wrong picture size");
      } else {
        auto picture = app->draw(width, height, true);
        if (!app->error().empty()) throw std::runtime_error(app->error());
        if (!picture || !gfx->read_rgba8(picture, pixels, true)) throw std::runtime_error("could not read app picture");
      }
    };
    auto camera_json = [](const EditorCamera& c) {
      return json::Value(json::Object{{"eye", json::Array{c.eye[0], c.eye[1], c.eye[2]}}, {"target", json::Array{c.target[0], c.target[1], c.target[2]}},
                                      {"up", json::Array{c.up[0], c.up[1], c.up[2]}}, {"fov", c.fov}});
    };
    fs::create_directories(output); json::Array frames; int tick = 0; bool tapped = false;
    for (int at : ticks) {
      while (tick < at) {
        if (!tapped) apply_taps(tick);
        if (scripted) { if (!app->scripted()) throw std::runtime_error("app stopped before the requested tick"); app->step_script(); }
        else app->step_player(taped ? tape.pads[std::size_t(tick)] : Pad{});
        ++tick; tapped = false;
      }
      if (!tapped) { apply_taps(tick); tapped = true; }
      // Start from the game's own camera at this tick before selecting another view.
      app->view_from(nullptr);
      std::vector<std::uint8_t> rgba;
      drawn(w, h, rgba);
      EditorCamera cam;
      bool has_camera = app->game_camera(cam);
      json::Value framing;
      if (!camera_name.empty() && camera_name != "game") {
        const std::string name = camera_name.rfind("camera:", 0) == 0 ? camera_name.substr(7) : camera_name;
        double f[11]; const char* said = "";
        if (!keel_cam_frame(name.c_str(), f, &said)) throw std::runtime_error("camera " + name + ": " + said);
        for (int i = 0; i < 3; ++i) cam.eye[i] = f[i], cam.target[i] = f[3 + i], cam.up[i] = f[6 + i];
        cam.fov = f[9] > 0 ? f[9] : 60;
        if (!app->view_from(&cam)) throw std::runtime_error("app cannot draw through the requested camera");
        has_camera = true;
        drawn(w, h, rgba);
      } else if (!object_name.empty()) {
        int kind = -1; long long row = 0; const char* said = "";
        if (!keel_object_find(object_name.c_str(), &kind, &row, &said)) throw std::runtime_error("object " + object_name + ": " + said);
        if (!has_camera) throw std::runtime_error("app cannot report a camera for object framing");
        keel_editor::SceneCamera scene; scene.look(cam.eye, cam.target); scene.fov = cam.fov;
        double axes[9], lo[3], hi[3], p[3];
        keel_editor::view_axes(scene, axes);
        keel_view_only(kind, row);
        const bool boxed = app->drawn_box(axes, lo, hi);
        keel_view_only(-1, 0);
        std::string from = "triangles";
        if (!boxed || !keel_editor::fit_box(scene, lo, hi, w, h)) {
          const std::string info = said;
          const auto pos = info.find("\"pos\": ");
          if (pos == std::string::npos || !keel_editor::three_of(info.substr(pos + 7), p)) throw std::runtime_error(object_name + " draws no triangles and has no position to frame");
          const double r = keel_editor::radius_of(info);
          for (int k = 0; k < 3; ++k) {
            const double along = axes[k * 3] * p[0] + axes[k * 3 + 1] * p[1] + axes[k * 3 + 2] * p[2];
            lo[k] = along - r; hi[k] = along + r;
          }
          if (!keel_editor::fit_box(scene, lo, hi, w, h)) throw std::runtime_error("cannot frame object " + object_name);
          from = "position";
        }
        double forward[3], right[3];
        scene.eye(cam.eye); scene.axes(forward, right, cam.up);
        for (int i = 0; i < 3; ++i) cam.target[i] = scene.target[i];
        cam.fov = scene.fov;
        if (!app->view_from(&cam)) throw std::runtime_error("app cannot draw through an object framing camera");
        framing = json::Object{{"object", object_name}, {"from", from}};
        drawn(w, h, rgba);
      }
      // List the real runtime objects. Verify a bounded number with the editor's own four-picture mask;
      // retain every other row as unknown, rather than guessing that its position makes it visible.
      json::Array objects = json::parse(keel_objects())["objects"].as_array();
      bool pinned = has_camera && app->view_from(&cam);
      int checked = 0;
      for (auto& object : objects) {
        object.set("visibility", "unknown");
        const auto* id = object.find("id"); const auto* what = object.find("what");
        if (!pinned || keel_ui_shown() == 1 || !id || !id->is_string() || !what || !what->is_string() || what->as_string() == "part") continue;
        const bool wanted = id->as_string() == object_name;
        if (checked >= 8 && !wanted) continue;
        int kind = -1; long long row = 0; const char* said = "";
        if (!keel_object_find(id->as_string().c_str(), &kind, &row, &said)) continue;
        ++checked;
        std::vector<std::uint8_t> without, alone, bare, mask; int box[4];
        keel_view_hide(kind, row); drawn(w, h, without);
        keel_view_only(kind, row); drawn(w, h, alone);
        keel_view_only(-2, 0); drawn(w, h, bare);
        keel_view_only(-1, 0);
        if (keel_editor::mask_alone(rgba, without, alone, bare, w, h, mask, box)) {
          if (std::find(mask.begin(), mask.end(), 2) != mask.end()) object.set("visibility", "visible");
          else object.set("visibility", "occluded");
        }
      }
      json::Value state;
      try { state = json::parse(app->done_line()); } catch (const json::Error&) {}
      if (const auto* bad = state.find("bad"); bad && bad->is_string() && !bad->as_string().empty())
        throw std::runtime_error("app replay failed: " + bad->as_string());
      auto bytes = exact::png_of(rgba, w, h); fs::path file = fs::path(output) / ("frame-" + std::to_string(at) + ".png");
      write_file(file, std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
      json::Value result(json::Object{{"tick", at}, {"path", file.string()}, {"camera", has_camera ? camera_json(cam) : json::Value()}, {"objects", objects}, {"errors", json::Array{}}});
      if (!framing.is_null()) result.set("framing", framing);
      if (const auto* digest = state.find("digest"); digest && digest->is_string()) result.set("digest", *digest);
      frames.emplace_back(std::move(result));
      summary.set("frames", frames);
    }
    summary.set("frames", std::move(frames)); summary.set("ok", true);
  } catch (const std::exception& e) { summary.set("errors", json::Array{json::Value(e.what())}); }
  try { summary.set("schema", "molten-capture@1"); write_file(argv[2], json::canonical(summary) + "\n"); }
  catch (...) { return 2; }
  return summary["ok"].as_bool() ? 0 : 1;
}
