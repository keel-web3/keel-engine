// A real custom App whose normal opening seed is visible in the first pixel.
#include "keel/json.hpp"
#include "keel/platform/app.hpp"

using namespace keel;
using namespace keel::platform;
namespace {
class CaptureFixture final : public App {
 public:
  CaptureFixture(gpu::Gfx& gfx, const std::string& replay) : gfx_(gfx) {
    if (!replay.empty()) {
      auto value = json::parse(replay);
      seed_ = int(value["seed"].as_number());
      frames_ = int(value["frames"].as_number());
    }
  }
  ~CaptureFixture() override { if (texture_) gfx_.destroy(texture_); }
  std::string error() const override { return {}; }
  std::vector<TouchButton> buttons() const override { return {}; }
  bool scripted() const override { return tick_ < frames_; }
  void step_script() override { ++tick_; }
  void step_player(const Pad&) override { ++tick_; }
  void tap(int, int) override {}
  gpu::Texture draw(int w, int h, bool) override {
    if (texture_) gfx_.destroy(texture_);
    gpu::TextureDesc desc; desc.width = w; desc.height = h; desc.use = gpu::use_colour_target;
    texture_ = gfx_.create_texture(desc);
    gfx_.begin_frame();
    gpu::PassDesc pass;
    pass.colours.push_back({.texture = texture_, .clear = true, .clear_colour = {float(seed_) / 255.0f, tick_ ? 0.8f : 0.4f, 0.6f, 1.0f}});
    gfx_.begin_pass(pass); gfx_.end_pass(); gfx_.end_frame();
    return texture_;
  }
  void keep() override {}
  long long frame() const override { return tick_; }
  std::string snapshot() override { return {}; }
  std::string done_line() override { return {}; }
 private:
  gpu::Gfx& gfx_;
  gpu::Texture texture_ = nullptr;
  int seed_ = 77, tick_ = 0, frames_ = 0;
};
}
std::unique_ptr<App> keel::platform::make_app(gpu::Gfx& gfx, Platform&, const std::string& replay) {
  return std::make_unique<CaptureFixture>(gfx, replay);
}
