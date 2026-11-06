// The app of a game with no ENTRY.app.cpp: its rules and its saves run, and the screen is a plain colour that shifts with the state.
// A build whose level has the editor's shapes (every play build of a game with a level) draws them too, over that colour, with
// keel::platform::LevelShapes, from a camera over the level or the editor's Scene camera. A build whose level places the
// catalog's generators (every play build of a game with a level) runs and draws them under those, with
// keel::platform::LevelGens: the ground, the plants, the bridges.
#define main molten_run_main
#include "game.cpp"
#undef main

#include <cstdlib>
#include <sstream>

#include "keel/platform/app.hpp"
#if defined(MOLTEN_LEVEL_SHAPES) || defined(MOLTEN_LEVEL_GENS)
// It draws a level: from a camera over it, or the editor's.
#define MOLTEN_LEVEL_DRAWN 1
#include "keel/platform/level_shapes.hpp"
#include "keel/platform/screen_triangles.hpp"
#endif
#ifdef MOLTEN_LEVEL_GENS
#include "keel/platform/level_gens.hpp"
#endif
#ifdef MOLTEN_UI_LAYER
#include "keel/platform/ui_overlay.hpp"
#endif

using namespace keel::platform;
namespace gpu = keel::gpu;

namespace {

#ifdef MOLTEN_UI_LAYER
// The editor's `ui on` and `ui off`: whether the layer is drawn. Off, it still routes, holds focus and lays out.
bool& ui_on() {
  static bool on = true;
  return on;
}
bool ui_shown() { return ui_on(); }
#endif

class PlainApp final : public App {
 public:
  PlainApp(gpu::Gfx& gfx, const std::string& replay) : gfx_(gfx), text_(replay) {
#ifdef MOLTEN_LEVEL_SHAPES
    LevelShapes::hook(&shapes_);
    molten_world::level_draw_shape = [](const std::string& key, const mol::Vec3& at, const std::string& node) { LevelShapes::take(key, at.x, at.y, at.z, node); };
#endif
#ifdef MOLTEN_SHAPE_TURNS
    // A level's shapes turned and scaled (EU1): each with its world yaw, pitch, roll and scale.
    molten_world::level_draw_shape_turned = [](const std::string& key, const mol::Vec3& at, const molten_world::LevelTurn& t, const std::string& node) {
      LevelShapes::take_turned(key, at.x, at.y, at.z, t.yaw, t.pitch, t.roll, t.sx, t.sy, t.sz, node);
    };
#endif
#ifdef MOLTEN_LEVEL_DRAWN
    // The game's own camera: over the whole level, from its "size".
    mol::JsonReader level_reader(molten_game::level_text());
    const mol::Json level = level_reader.value();
    const mol::Json& size = level.at("size");
    camera_ = LevelShapes::overview(size.items.size() == 2 ? size.items[0].number() : 16, size.items.size() == 2 ? size.items[1].number() : 16);
#endif
#ifdef MOLTEN_LEVEL_GENS
    LevelGens::hook(&gens_);
    molten_world::level_draw_gen = [](const molten_world::LevelGen& g, size_t row, bool (*on)(size_t)) { LevelGens::take(gen_place(g), row, on); };
#endif
    molten_game::the_game = &game_;
    game_ = molten_game::Game{};  // A new app is a new game: the editor makes one to go back, and new_game adds to the tables it finds.
    mol::JsonReader reader(text_);
    if (!text_.empty()) replay_ = reader.value();
    const bool played = !text_.empty() && !reader.bad;
    molten_game::new_game(game_, played ? uint32_t(replay_.at("seed").whole()) : 7);
    if (played) {
      frames_ = replay_.at("frames").whole();
      for (const mol::Json& j : replay_.at("inputs").items) inputs_[j.at("frame").whole()].push_back(&j);
    }
  }
#ifdef KEEL_MOBILE_CAPTURE
  ~PlainApp() override { gfx_.destroy(picture_); }
#endif
  std::string error() const override {
#ifdef KEEL_MOBILE_CAPTURE
    return error_;
#else
    return "";
#endif
  }
#if defined(KEEL_APP_PLAY_TAPES) && defined(MOLTEN_LEVEL_DRAWN)
  bool level_bytes(std::string& out) const override { out = molten_game::level_text(); return true; }
  bool restore_level_bytes(const std::string& text) override { molten_game::level_text() = text; return true; }
#endif
#ifdef KEEL_APP_EXACT
  bool fresh_inputs(const std::string& text, std::string& why) override {
    if (game_.frame != 0 || !text_.empty()) { why = "the app is not a fresh start"; return false; }
    mol::JsonReader reader(text);
    mol::Json start = reader.value();
    if (reader.bad || start.kind != mol::Json::Arr) { why = "invalid frame-zero inputs"; return false; }
    replay_ = std::move(start);
    inputs_.clear();
    for (const mol::Json& input : replay_.items) inputs_[0].push_back(&input);
    return true;
  }
#endif
#ifdef MOLTEN_UI_LAYER
  // The UI layer's confirm (Return, pad a) and back (Backspace, pad b: Escape quits a desktop window). Arrows and the stick
  // move its focus; a tap points.
  std::vector<TouchButton> buttons() const override { return {{"OK", 0.80f, 0.82f, 0.08f, 0.1f, 1, "Return", "a"}, {"BACK", 0.90f, 0.82f, 0.08f, 0.1f, 2, "Backspace", "b"}}; }
#else
  std::vector<TouchButton> buttons() const override { return {}; }
#endif
  bool scripted() const override { return game_.frame < frames_; }
  void step_script() override {
    molten_game::one_frame(game_, inputs_[game_.frame]);
    if (game_.frame % 60 == 0 && game_.frame != 0) checkpoints_ += (checkpoints_.empty() ? "\"" : ",\"") + std::to_string(game_.frame) + "\":\"" + molten_game::digest_of(game_) + "\"";
  }
  // A replay's inputs at frame 0 are where the game starts, played by hand or not: the editor's Play passes them so.
#ifdef MOLTEN_UI_LAYER
  // The pad goes to the UI layer first, as `ui` inputs a replay can hold: a press, not a hold, moves or fires once.
  void step_player(const Pad& pad) override {
    std::vector<std::string> said;
    const auto edge = [&](bool now, bool& was, const char* what) {
      if (now && !was) said.push_back(std::string("{\"ui\":\"") + what + "\"}");
      was = now;
    };
    edge(pad.left_y < -0.5f, held_[0], "up");
    edge(pad.left_y > 0.5f, held_[1], "down");
    edge(pad.left_x < -0.5f, held_[2], "left");
    edge(pad.left_x > 0.5f, held_[3], "right");
    edge((pad.buttons & 1) != 0, held_[4], "confirm");
    edge((pad.buttons & 2) != 0, held_[5], "back");
    for (const auto& [x, y] : taps_) said.push_back("{\"ui\":\"point\",\"x\":" + std::to_string(x) + ",\"y\":" + std::to_string(y) + ",\"w\":" + std::to_string(width_) + ",\"h\":" + std::to_string(height_) + "}");
    taps_.clear();
    std::vector<mol::Json> read;
    for (const std::string& text : said) read.push_back(mol::JsonReader(text).value());
    std::vector<const mol::Json*> now = game_.frame == 0 ? inputs_[0] : std::vector<const mol::Json*>{};
    for (const mol::Json& j : read) now.push_back(&j);
    molten_game::one_frame(game_, now);
  }
  void tap(int x, int y) override { taps_.emplace_back(x, y); }
#else
  void step_player(const Pad&) override { molten_game::one_frame(game_, game_.frame == 0 ? inputs_[0] : std::vector<const mol::Json*>{}); }
  void tap(int, int) override {}
#endif
  gpu::Texture draw(int width, int height, bool) override {
    if (width != width_ || height != height_) {
      gfx_.destroy(picture_);
      gpu::TextureDesc d;
      d.width = width, d.height = height, d.use = gpu::use_sampled | gpu::use_colour_target;
      picture_ = gfx_.create_texture(d);
      width_ = width, height_ = height;
    }
    const float shade = float(std::hash<std::string>{}(molten_game::digest_of(game_)) % 256) / 255.0f;
#ifdef MOLTEN_LEVEL_DRAWN
    // The shade, then the level's generators over it and its shapes over those, from the editor's camera in its Scene,
    // else the one over the level.
    const std::array<float, 4> clear = {0.1f, 0.15f + shade * 0.3f, 0.3f, 1};
    bool drawn = false;
#ifdef MOLTEN_LEVEL_GENS
    gens_begin();
    molten_world::draw_gens();
    drawn = gens_.draw(picture_, width, height, editor_ ? editor_camera_ : camera_, &clear);
#ifdef KEEL_MOBILE_CAPTURE
    if (!drawn) error_ = "the level generator renderer failed";
#endif
#endif
#ifdef MOLTEN_LEVEL_SHAPES
    shapes_.begin();
    molten_world::draw_shapes();
    drawn = shapes_.draw(picture_, width, height, editor_ ? editor_camera_ : camera_, drawn ? nullptr : &clear);
#ifdef KEEL_MOBILE_CAPTURE
    if (!drawn) error_ = "the level shape renderer failed";
#endif
#endif
    if (drawn) {
#ifdef MOLTEN_UI_LAYER
#ifdef MOLTEN_LEVEL_SHAPES
      // The UI layer's pass, after the game's: world screens stand in the level and hide behind its shapes.
      const gpu::Projection view = LevelShapes::view_of(editor_ ? editor_camera_ : camera_, width, height);
      UiView seen;
      seen.project = [view](double x, double y, double z) { return view.project({-x, y, z}); };  // Mirrored in x, as the shapes.
      for (int k = 0; k < 3; k += 1) seen.right[k] = (k == 0 ? -1 : 1) * view.right[size_t(k)], seen.up[k] = (k == 0 ? -1 : 1) * view.up[size_t(k)];
      seen.depth = shapes_.depth();
      draw_layer(width, height, seen);
#else
      // Generators only: world screens from the plain camera, as with no level.
      const double eye[3] = {0, 1.5, 8}, at[3] = {0, 1.5, 0};
      draw_layer(width, height, ui_look(eye, at, width, height));
#endif
#endif
      return picture_;
    }
#endif
    gfx_.begin_frame();
    gfx_.begin_pass({.colours = {{.texture = picture_, .clear = true, .clear_colour = {0.1f, 0.15f + shade * 0.3f, 0.3f, 1}}}});
    gfx_.end_pass();
    gfx_.end_frame();
#ifdef MOLTEN_UI_LAYER
    // No level, so no camera of the game's: world screens are seen from a plain one, standing back from the middle.
    const double eye[3] = {0, 1.5, 8}, at[3] = {0, 1.5, 0};
    draw_layer(width, height, ui_look(eye, at, width, height));
#endif
    return picture_;
  }
#ifdef MOLTEN_UI_LAYER
  // The layer as the world is now (a step changed it since its frame began), then over the picture.
  void draw_layer(int width, int height, const UiView& view) {
    molten_world::draw_ui(game_.w, game_.ui);
    game_.ui.hidden = !ui_shown();
    overlay_.draw(picture_, width, height, game_.ui, view);
  }
#endif
  void keep() override {}
  long long frame() const override { return game_.frame; }
  std::string snapshot() override { return molten_game::game_snapshot(game_); }
#ifdef MOLTEN_STATES
  // A play build's held game. The plain app keeps nothing of its own that a step reads.
  struct Held final : AppState {
    molten_game::Held game;
  };
  std::unique_ptr<AppState> state() override {
    auto held = std::make_unique<Held>();
    held->game = molten_game::hold(game_);
    return held;
  }
  void restore(const AppState& state) override { molten_game::put(game_, static_cast<const Held&>(state).game); }
  std::string state_text(const AppState& state) override { return molten_game::held_text(static_cast<const Held&>(state).game, game_); }
  std::unique_ptr<AppState> state_from(const std::string& text) override {
    auto held = std::make_unique<Held>();
    if (!molten_game::held_read(text, held->game, game_)) return nullptr;
    return held;
  }
#endif
#ifdef MOLTEN_LEVEL_DRAWN
  // The editor's Scene: the shapes from its camera. The game's own camera looks over the level.
  bool view_from(const EditorCamera* camera) override {
    editor_ = camera != nullptr;
    if (camera != nullptr) editor_camera_ = *camera;
    return true;
  }
  bool game_camera(EditorCamera& out) override {
    out = camera_;
    return true;
  }
  // The editor's debug layer (M19): a point as this draw projects it, through the same camera, mirrored in x as LevelShapes
  // draws (look_mesh), so an extension's view lies on what's drawn.
  int picture_of(const double p[3], int width, int height, double out[2]) override {
    const EditorCamera& c = editor_ ? editor_camera_ : camera_;
    const gpu::Projection view = gpu::projection_of(gpu::PerspShot{{-c.eye[0], c.eye[1], c.eye[2]}, {-c.target[0], c.target[1], c.target[2]}, c.fov * M_PI / 180}, width, height);
    const gpu::Vec3d at{-p[0], p[1], p[2]};
    const double ahead = (at[0] - view.origin[0]) * view.forward[0] + (at[1] - view.origin[1]) * view.forward[1] + (at[2] - view.origin[2]) * view.forward[2];
    if (!(ahead > 1e-4)) return 0;
    const auto q = view.project(at);
    out[0] = q[0], out[1] = q[1];
    return 1;
  }
  // `cam frame`: the shapes this draw would hand over (keel_view_only leaves one), their triangles' box.
  bool drawn_box(const double axes[9], double lo[3], double hi[3]) override {
    bool any = false;
#ifdef MOLTEN_LEVEL_SHAPES
    shapes_.begin();
    molten_world::draw_shapes();
    any = shapes_.box(axes, lo, hi);
    shapes_.begin();
#endif
#ifdef MOLTEN_LEVEL_GENS
    // And the generators' pieces it would draw: `cam frame gen:ID` boxes its triangles.
    double glo[3], ghi[3];
    gens_begin();
    molten_world::draw_gens();
    if (gens_.box(axes, glo, ghi)) {
      for (int k = 0; k < 3; k += 1) lo[k] = any ? std::min(lo[k], glo[k]) : glo[k], hi[k] = any ? std::max(hi[k], ghi[k]) : ghi[k];
      any = true;
    }
    gens_begin();
#endif
    return any;
  }
  // The editor's ring on a moving selection: the triangles drawn_box boxes, where this frame's camera puts them in the
  // picture (mirrored in x, as the shapes and the generators draw). None, or a relief too big to trace each frame: false,
  // and the editor draws the object to find it.
  bool drawn_screen(int width, int height, std::vector<float>& xy) override {
    const gpu::Projection view = LevelShapes::view_of(editor_ ? editor_camera_ : camera_, width, height);
    ScreenCamera sc;
    sc.eye = view.origin, sc.right = view.right, sc.up = view.up, sc.forward = view.forward;
    sc.tan_half_fov = view.tan_half_fov, sc.width = width, sc.height = height;
    const auto add = [&](const std::array<double, 3>& a, const std::array<double, 3>& b, const std::array<double, 3>& c) {
      sc.add({-a[0], a[1], a[2]}, {-b[0], b[1], b[2]}, {-c[0], c[1], c[2]}, xy);
    };
    xy.clear();
    std::size_t n = 0;
#ifdef MOLTEN_LEVEL_SHAPES
    shapes_.begin();
    molten_world::draw_shapes();
    n += shapes_.triangles(add);
    shapes_.begin();
#endif
#ifdef MOLTEN_LEVEL_GENS
    constexpr std::size_t kMost = 200000;
    gens_begin();
    molten_world::draw_gens();
    const std::size_t g = gens_.triangles(add, kMost);
    gens_begin();
    if (g > kMost) return false;
    n += g;
#endif
    return n > 0;
  }
#endif
#ifdef MOLTEN_LEVEL_GENS
  // A frame of generators: every one the level places, whose reliefs are the ground the others stand on.
  void gens_begin() {
    std::vector<GenPlace> all;
    all.reserve(molten_world::level_gens().size());
    for (const molten_world::LevelGen& g : molten_world::level_gens()) all.push_back(gen_place(g));
    gens_.begin(std::move(all));
  }
#endif
  std::string done_line() override {
    std::ostringstream out;
    out << "{\"type\":\"done\",\"frames\":" << game_.frame << ",\"tick\":" << game_.w.tick << ",\"digest\":\"" << molten_game::digest_of(game_) << "\",\"failures\":" << game_.failures << ",\"checkpoints\":{" << checkpoints_ << "}}";
    return out.str();
  }

#ifdef MOLTEN_UI_LAYER
  // The layer as the editor link asks about it (keel_ui_*, below): the one game's.
  static mol_ui::Layer& layer() { return game_.ui; }
#endif

 private:
  static inline molten_game::Game game_;
  gpu::Gfx& gfx_;
#ifdef KEEL_MOBILE_CAPTURE
  std::string error_;
#endif
  gpu::Texture picture_ = nullptr;
  int width_ = 0, height_ = 0;
  std::string text_, checkpoints_;
  mol::Json replay_;
  int64_t frames_ = 0;
  std::map<int64_t, std::vector<const mol::Json*>> inputs_;
#ifdef MOLTEN_UI_LAYER
  UiOverlay overlay_{gfx_};
  bool held_[6] = {};
  std::vector<std::pair<int, int>> taps_;
#endif
#ifdef MOLTEN_LEVEL_SHAPES
  LevelShapes shapes_{gfx_};
#endif
#ifdef MOLTEN_LEVEL_DRAWN
  EditorCamera camera_, editor_camera_;
  bool editor_ = false;
#endif
#ifdef MOLTEN_LEVEL_GENS
  LevelGens gens_{gfx_};
#endif
};

}  // namespace

#ifdef MOLTEN_UI_LAYER
// The editor link's view of the UI layer (desktop_main.cpp has the weak defaults, for an app with no layer): `ui on|off`,
// `? X Y` and `sel ui:ID` on the screen layer laid out at the picture's size, and its elements for `objects`.
namespace {
std::string ui_said;
std::string ui_element(const mol_ui::Layer& ui, size_t i) {
  const mol_ui::Node& n = ui.nodes[i];
  const mol_ui::Screen* s = ui.screen_of(int(i));
  return "{\"id\": " + mol_ui::Layer::quote("ui:" + n.id) + ", \"layer\": \"ui\", \"what\": \"ui\", \"type\": \"" + mol_ui::type_name(n.type) + "\", \"screen\": " +
         mol_ui::Layer::quote(s != nullptr ? s->name : "") + ", \"rect\": [" + std::to_string(n.x) + ", " + std::to_string(n.y) + ", " + std::to_string(n.w) + ", " +
         std::to_string(n.h) + "], \"focus\": " + (n.id == ui.focus ? "true" : "false") + "}";
}
bool ui_on_screen(const mol_ui::Layer& ui, size_t i) {
  const mol_ui::Screen* s = ui.screen_of(int(i));
  return s != nullptr && s->target == mol_ui::ON_SCREEN && ui.nodes[i].placed && !ui.nodes[i].id.empty();
}
}  // namespace
extern "C" void keel_ui_show(int on) { ui_on() = on != 0; }
extern "C" int keel_ui_shown() { return ui_on() ? 1 : 0; }
// Each element on the screen layer laid out at that size, as a JSON array.
extern "C" const char* keel_ui_elements(int width, int height) {
  mol_ui::Layer& ui = PlainApp::layer();
  ui.layout(width, height);
  ui_said = "[";
  for (size_t i = 0; i < ui.nodes.size(); i += 1) {
    if (ui_on_screen(ui, i)) ui_said += (ui_said.size() > 1 ? ", " : "") + ui_element(ui, i);
  }
  ui_said += "]";
  return ui_said.c_str();
}
// The innermost element at that pixel, or "" when the layer is off or nothing of it is there.
extern "C" const char* keel_ui_at(int x, int y, int width, int height) {
  mol_ui::Layer& ui = PlainApp::layer();
  ui_said.clear();
  if (!ui_on()) return "";
  ui.layout(width, height);
  for (size_t i = 0; i < ui.nodes.size(); i += 1) {
    const mol_ui::Node& n = ui.nodes[i];
    if (ui_on_screen(ui, i) && x >= n.x && y >= n.y && x < n.x + n.w && y < n.y + n.h) ui_said = ui_element(ui, i);  // Children follow their parents.
  }
  return ui_said.c_str();
}
// An element's rect at that size and its JSON: 0 when there's no such element on the screen layer now.
extern "C" int keel_ui_find(const char* id, int width, int height, int rect[4], const char** said) {
  mol_ui::Layer& ui = PlainApp::layer();
  ui.layout(width, height);
  const std::string want = std::string(id).rfind("ui:", 0) == 0 ? std::string(id).substr(3) : std::string(id);
  for (size_t i = 0; i < ui.nodes.size(); i += 1) {
    const mol_ui::Node& n = ui.nodes[i];
    if (n.id != want || !ui_on_screen(ui, i)) continue;
    rect[0] = n.x, rect[1] = n.y, rect[2] = n.w, rect[3] = n.h;
    ui_said = ui_element(ui, i);
    *said = ui_said.c_str();
    return 1;
  }
  ui_said = std::string(id) + " isn't on the screen layer now: `objects` lists what is";
  *said = ui_said.c_str();
  return 0;
}
#endif

#ifdef MOLTEN_UI_KIT
// The link's `kit` lines (M18): the kit the layer draws from, previewed at another seed or family. The layer keeps what's said
// (kit_said) over the theme's until `kit game`; each kit made is kept by its key, so going back to one makes nothing.
namespace {
std::string kit_said_text;
}
extern "C" const char* keel_ui_kit(const char* text) {
  mol_ui::Layer& ui = PlainApp::layer();
  std::istringstream words(text);
  std::string verb, how, arg, more;
  words >> verb >> how >> arg >> more;
  const auto refuse = [&](const std::string& why) { return (kit_said_text = "!" + why).c_str(); };
  if (!more.empty()) return refuse("kit takes reroll, seed N, family F or game");
  if (how == "reroll" && arg.empty()) {
    ui.kit_said = true, ui.kit_seed = ui.kit_seed * 1664525u + 1013904223u;
  } else if (how == "seed") {
    char* end = nullptr;
    const unsigned long long n = std::strtoull(arg.c_str(), &end, 0);
    if (arg.empty() || *end != 0 || arg[0] == '-' || n > 0xffffffffull) return refuse("kit seed takes a whole number, 0 to 4294967295");
    ui.kit_said = true, ui.kit_seed = uint32_t(n);
  } else if (how == "family") {
    const int f = mol_kit::family_of(arg);
    if (f < 0) return refuse("kit family takes clean, scifi, fantasy or pixel");
    ui.kit_said = true, ui.kit_family = f;
  } else if (how == "game" && arg.empty()) {
    ui.kit_said = false;
  } else if (!how.empty()) {
    return refuse("kit takes reroll, seed N, family F or game");
  }
  ui.kit_use(ui.kit_game_family, ui.kit_game_seed, ui.kit_game_version);  // what's said wins over the theme's while kit_said
  kit_said_text = std::string("{\"family\": \"") + mol_kit::family_name(ui.kit_family) + "\", \"seed\": " + std::to_string(ui.kit_seed) + ", \"version\": " +
                  std::to_string(ui.kit_version) + ", \"key\": \"" + ui.kit.key + "\", \"digest\": \"" + ui.kit.digest + "\", \"said\": " + (ui.kit_said ? "true" : "false") +
                  ", \"made\": " + std::to_string(ui.kits_made.size()) + ", \"hits\": " + std::to_string(ui.kit_hits) + "}";
  return kit_said_text.c_str();
}
#endif

namespace keel::platform {
std::unique_ptr<App> make_app(gpu::Gfx& gfx, Platform&, const std::string& replay) { return std::make_unique<PlainApp>(gfx, replay); }
}  // namespace keel::platform
