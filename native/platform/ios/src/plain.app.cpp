// The app of a game with no ENTRY.app.cpp: its rules and its saves run, and the screen is a plain colour that shifts with the state.
// A build whose level has the editor's shapes (every play build of a game with a level) draws them too, over that colour, with
// keel::platform::LevelShapes, from a camera over the level or the editor's Scene camera.
#define main molten_run_main
#include "game.cpp"
#undef main

#include <sstream>

#include "keel/platform/app.hpp"
#ifdef MOLTEN_LEVEL_SHAPES
#include "keel/platform/level_shapes.hpp"
#endif

using namespace keel::platform;
namespace gpu = keel::gpu;

namespace {

class PlainApp final : public App {
 public:
  PlainApp(gpu::Gfx& gfx, const std::string& replay) : gfx_(gfx), text_(replay) {
#ifdef MOLTEN_LEVEL_SHAPES
    LevelShapes::hook(&shapes_);
    molten_world::level_draw_shape = [](const std::string& key, const mol::Vec3& at, const std::string& node) { LevelShapes::take(key, at.x, at.y, at.z, node); };
    // The game's own camera: over the whole level, from its "size".
    mol::JsonReader level_reader(molten_game::level_text());
    const mol::Json level = level_reader.value();
    const mol::Json& size = level.at("size");
    camera_ = LevelShapes::overview(size.items.size() == 2 ? size.items[0].number() : 16, size.items.size() == 2 ? size.items[1].number() : 16);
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
  std::string error() const override { return ""; }
  std::vector<TouchButton> buttons() const override { return {}; }
  bool scripted() const override { return game_.frame < frames_; }
  void step_script() override {
    molten_game::one_frame(game_, inputs_[game_.frame]);
    if (game_.frame % 60 == 0 && game_.frame != 0) checkpoints_ += (checkpoints_.empty() ? "\"" : ",\"") + std::to_string(game_.frame) + "\":\"" + molten_game::digest_of(game_) + "\"";
  }
  // A replay's inputs at frame 0 are where the game starts, played by hand or not: the editor's Play passes them so.
  void step_player(const Pad&) override { molten_game::one_frame(game_, game_.frame == 0 ? inputs_[0] : std::vector<const mol::Json*>{}); }
  void tap(int, int) override {}
  gpu::Texture draw(int width, int height, bool) override {
    if (width != width_ || height != height_) {
      gfx_.destroy(picture_);
      gpu::TextureDesc d;
      d.width = width, d.height = height, d.use = gpu::use_sampled | gpu::use_colour_target;
      picture_ = gfx_.create_texture(d);
      width_ = width, height_ = height;
    }
    const float shade = float(std::hash<std::string>{}(molten_game::digest_of(game_)) % 256) / 255.0f;
#ifdef MOLTEN_LEVEL_SHAPES
    // The shade, then the level's shapes over it, from the editor's camera in its Scene, else the one over the level.
    const std::array<float, 4> clear = {0.1f, 0.15f + shade * 0.3f, 0.3f, 1};
    shapes_.begin();
    molten_world::draw_shapes();
    if (shapes_.draw(picture_, width, height, editor_ ? editor_camera_ : camera_, &clear)) return picture_;
#endif
    gfx_.begin_frame();
    gfx_.begin_pass({.colours = {{.texture = picture_, .clear = true, .clear_colour = {0.1f, 0.15f + shade * 0.3f, 0.3f, 1}}}});
    gfx_.end_pass();
    gfx_.end_frame();
    return picture_;
  }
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
#ifdef MOLTEN_LEVEL_SHAPES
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
  // `cam frame`: the shapes this draw would hand over (keel_view_only leaves one), their triangles' box.
  bool drawn_box(const double axes[9], double lo[3], double hi[3]) override {
    shapes_.begin();
    molten_world::draw_shapes();
    const bool any = shapes_.box(axes, lo, hi);
    shapes_.begin();
    return any;
  }
#endif
  std::string done_line() override {
    std::ostringstream out;
    out << "{\"type\":\"done\",\"frames\":" << game_.frame << ",\"tick\":" << game_.w.tick << ",\"digest\":\"" << molten_game::digest_of(game_) << "\",\"failures\":" << game_.failures << ",\"checkpoints\":{" << checkpoints_ << "}}";
    return out.str();
  }

 private:
  static inline molten_game::Game game_;
  gpu::Gfx& gfx_;
  gpu::Texture picture_ = nullptr;
  int width_ = 0, height_ = 0;
  std::string text_, checkpoints_;
  mol::Json replay_;
  int64_t frames_ = 0;
  std::map<int64_t, std::vector<const mol::Json*>> inputs_;
#ifdef MOLTEN_LEVEL_SHAPES
  LevelShapes shapes_{gfx_};
  EditorCamera camera_, editor_camera_;
  bool editor_ = false;
#endif
};

}  // namespace

namespace keel::platform {
std::unique_ptr<App> make_app(gpu::Gfx& gfx, Platform&, const std::string& replay) { return std::make_unique<PlainApp>(gfx, replay); }
}  // namespace keel::platform
