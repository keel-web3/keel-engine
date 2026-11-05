#include "keel/platform/app.hpp"
#include "keel/json.hpp"
using namespace keel;
using namespace keel::platform;
namespace {
int tuned = 0;
bool live_texture = false;
int filter = -1;
std::string level;
class Fixture final : public App {
  gpu::Gfx& gfx_; gpu::Texture tex_ = nullptr; int tick_ = 0; int frames_ = 0; int inputs_ = 0; bool start_ = false; EditorCamera camera_;
 public:
  explicit Fixture(gpu::Gfx& gfx, const std::string& replay) : gfx_(gfx) {
    if (!replay.empty()) {
      const auto value = json::parse(replay);
      frames_ = int(value["frames"].as_number());
      start_ = !value["inputs"].as_array().empty();
    }
  }
  ~Fixture() override { if (tex_) gfx_.destroy(tex_); }
  std::string error() const override { return {}; }
  std::vector<TouchButton> buttons() const override { return {}; }
  bool scripted() const override { return tick_ < frames_; }
  void step_script() override { if (tick_ == 0 && start_) ++inputs_; ++tick_; }
  void step_player(const Pad& pad) override { if (tick_ == 0 && start_) ++inputs_; ++tick_; inputs_ += int(pad.buttons); }
  void tap(int, int) override { inputs_ += 2; }
  gpu::Texture draw(int w, int h, bool) override {
    if (tex_) gfx_.destroy(tex_);
    gpu::TextureDesc desc; desc.width = w; desc.height = h; desc.use = gpu::use_colour_target;
    tex_ = gfx_.create_texture(desc); gfx_.begin_frame();
    gpu::PassDesc pass; pass.colours.push_back({.texture = tex_, .clear = true, .clear_colour = {tick_ ? 0.8f : 0.2f, inputs_ ? 0.6f : 0.4f, filter == 0 || filter == -2 ? 0.1f : tuned && !level.empty() ? 0.8f : 0.6f, 1.0f}});
    gfx_.begin_pass(pass); gfx_.end_pass(); gfx_.end_frame(); return tex_;
  }
#ifdef KEEL_APP_EXACT
  bool fresh_inputs(const std::string& inputs, std::string&) override { start_ = !json::parse(inputs).as_array().empty(); return true; }
  bool draw_exact(int w, int h, std::vector<std::uint8_t>& rgba, std::string& why) override {
    if (live_texture) { why = "live texture has no exact CPU form"; return false; }
    rgba.resize(std::size_t(w) * h * 4);
    for (std::size_t i = 0; i < rgba.size(); i += 4) {
      rgba[i] = tick_ ? 204 : 51; rgba[i + 1] = inputs_ ? 153 : 102;
      rgba[i + 2] = filter == 0 || filter == -2 ? 26 : tuned && !level.empty() ? 204 : 153; rgba[i + 3] = 255;
    }
    return true;
  }
#endif
  bool game_camera(EditorCamera& out) override { out = camera_; return true; }
  bool view_from(const EditorCamera* camera) override { if (camera) camera_ = *camera; return true; }
  bool drawn_box(const double*, double lo[3], double hi[3]) override {
    if (filter != 1) return false;
    for (int i = 0; i < 3; ++i) lo[i] = -1, hi[i] = 1;
    return true;
  }
  void keep() override {}
  long long frame() const override { return tick_; }
  std::string snapshot() override { return {}; }
  std::string done_line() override { return {}; }
};
}
std::unique_ptr<App> keel::platform::make_app(gpu::Gfx& gfx, Platform&, const std::string& replay) { return std::make_unique<Fixture>(gfx, replay); }

extern "C" const char* keel_tune_source() { return "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"; }
extern "C" void keel_tune_clear() { tuned = 0; live_texture = false; }
extern "C" void keel_tune_apply() {}
extern "C" int keel_tune(const char* key, const char* value, const char** said) {
  if (std::string(key) == "test.value" && std::string(value) == "1") { tuned = 1; return 1; }
  if (std::string(key) == "test.shader" && std::string(value) == "1") { live_texture = true; return 1; }
  *said = "unknown tuning"; return 0;
}
extern "C" int keel_level(const char* text, const char** said) {
  if (std::string(text) == "edited level") { level = text; return 1; }
  *said = "invalid level"; return 0;
}
extern "C" const char* keel_seed(long long) { return ""; }

extern "C" const char* keel_objects() { return "{\"objects\":[{\"id\":\"Ship#7\",\"what\":\"kind\",\"pos\":[0,0,0]},{\"id\":\"part:7\",\"what\":\"part\"}]}"; }
extern "C" int keel_object_find(const char* id, int* kind, long long* row, const char** said) {
  if (std::string(id) == "Ship#7") { *kind = 1; *row = 7; *said = "{\"pos\": [0,0,0], \"scale\": 1}"; return 1; }
  *said = "no such object"; return 0;
}
extern "C" void keel_view_hide(int, long long) { filter = 0; }
extern "C" void keel_view_only(int kind, long long) { filter = kind; }
extern "C" int keel_cam_frame(const char* id, double out[11], const char** said) {
  if (std::string(id) != "test") { *said = "no such camera"; return 0; }
  const double frame[] = {2, 3, 10, 0, 0, 0, 0, 1, 0, 60, 0};
  for (int i = 0; i < 11; ++i) out[i] = frame[i];
  return 1;
}
