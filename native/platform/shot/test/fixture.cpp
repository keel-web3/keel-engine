#include "keel/platform/app.hpp"
#include "keel/json.hpp"
using namespace keel;
using namespace keel::platform;
namespace {
int tuned = 0;
std::string level;
class Fixture final : public App {
  gpu::Gfx& gfx_; gpu::Texture tex_ = nullptr; int tick_ = 0; int frames_ = 0; int inputs_ = 0;
 public:
  explicit Fixture(gpu::Gfx& gfx, const std::string& replay) : gfx_(gfx) { if (!replay.empty()) frames_ = int(json::parse(replay)["frames"].as_number()); }
  ~Fixture() override { if (tex_) gfx_.destroy(tex_); }
  std::string error() const override { return {}; }
  std::vector<TouchButton> buttons() const override { return {}; }
  bool scripted() const override { return tick_ < frames_; }
  void step_script() override { ++tick_; }
  void step_player(const Pad& pad) override { ++tick_; inputs_ += int(pad.buttons); }
  void tap(int, int) override { inputs_ += 2; }
  gpu::Texture draw(int w, int h, bool) override {
    if (tex_) gfx_.destroy(tex_);
    gpu::TextureDesc desc; desc.width = w; desc.height = h; desc.use = gpu::use_colour_target;
    tex_ = gfx_.create_texture(desc); gfx_.begin_frame();
    gpu::PassDesc pass; pass.colours.push_back({.texture = tex_, .clear = true, .clear_colour = {tick_ ? 0.8f : 0.2f, inputs_ ? 0.6f : 0.4f, tuned && !level.empty() ? 0.8f : 0.6f, 1.0f}});
    gfx_.begin_pass(pass); gfx_.end_pass(); gfx_.end_frame(); return tex_;
  }
  void keep() override {}
  long long frame() const override { return tick_; }
  std::string snapshot() override { return {}; }
  std::string done_line() override { return {}; }
};
}
std::unique_ptr<App> keel::platform::make_app(gpu::Gfx& gfx, Platform&, const std::string& replay) { return std::make_unique<Fixture>(gfx, replay); }

extern "C" const char* keel_tune_source() { return "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"; }
extern "C" void keel_tune_clear() { tuned = 0; }
extern "C" void keel_tune_apply() {}
extern "C" int keel_tune(const char* key, const char* value, const char** said) {
  if (std::string(key) == "test.value" && std::string(value) == "1") { tuned = 1; return 1; }
  *said = "unknown tuning"; return 0;
}
extern "C" int keel_level(const char* text, const char** said) {
  if (std::string(text) == "edited level") { level = text; return 1; }
  *said = "invalid level"; return 0;
}
extern "C" const char* keel_seed(long long) { return ""; }
