// Capture-only Android adapter for the engine's ordinary plain App. It is never a fallback for a normal Android build.
// keel-link: keel_gpu_gl
#include "../../ios/src/plain.app.cpp"
#include "keel/platform/android_game.hpp"

namespace {
class PlainCaptureGame final : public keel::platform::Game {
 public:
  PlainCaptureGame(keel::gpu::Gfx& gfx, const std::string& replay)
      : platform_(keel::platform::make_platform("folder")), app_(keel::platform::make_app(gfx, *platform_, replay)), replay_(!replay.empty()) {
#ifdef KEEL_ANDROID_HARVEST
    // Draw once on the shader collector, so programs created lazily by the App are harvested too.
    app_->draw(1280, 720, true);
#endif
  }
  bool ok() const override { return app_->error().empty(); }
  std::string error() const override { return app_->error(); }
  bool by_replay() const override { return replay_; }
  bool replay_done() const override { return !app_->scripted(); }
  void step_replay() override { app_->step_script(); }
  void step(const keel::platform::GameInput&) override { app_->step_player({}); }
  bool press(int, int) override { return false; }
  void keep() override { app_->keep(); }
  long long frame() const override { return app_->frame(); }
  long long tick() const override { return done().at("tick").whole(); }
  std::string digest() override { return done().at("digest").text; }
  long failures() const override { return long(done().at("failures").whole()); }
  std::string bad() const override { return app_->error(); }
  void draw(int w, int h, bool settle) override { picture_ = app_->draw(w, h, settle); }
  keel::gpu::Texture picture() const override { return picture_; }
  std::string stats() const override { return ""; }

 private:
  mol::Json done() const { return mol::JsonReader(app_->done_line()).value(); }
  std::unique_ptr<keel::platform::Platform> platform_;
  std::unique_ptr<keel::platform::App> app_;
  bool replay_;
  keel::gpu::Texture picture_ = nullptr;
};
}  // namespace

std::unique_ptr<keel::platform::Game> keel_make_game(keel::gpu::Gfx& gfx, const std::string& replay) {
  return std::make_unique<PlainCaptureGame>(gfx, replay);
}
