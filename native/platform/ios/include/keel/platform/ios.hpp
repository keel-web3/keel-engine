// The iOS platform layer: saves in the app's own storage, touch as a pad, suspend and resume.
#pragma once

#include <SDL3/SDL.h>

#include <vector>

#include "keel/gpu/gfx_sdl.hpp"
#include "keel/platform/app.hpp"
#include "keel/platform/overlay.hpp"
#include "keel/platform/platform.hpp"

namespace keel::platform {

/** What a phone's touch answers as, on its one pad: the left stick is a thumb on the left half, the rest are TouchButton bits. */
class TouchPad {
 public:
  void set_buttons(std::vector<TouchButton> buttons) { buttons_ = std::move(buttons); }
  const std::vector<TouchButton>& buttons() const { return buttons_; }
  /** Feeds one SDL finger event. True if it was a tap: down and up in one place, on nothing else. */
  bool feed(const SDL_Event& event, float& tap_x, float& tap_y);
  const Pad& pad() const { return pad_; }
  bool touched() const { return touched_; }

 private:
  struct Finger {
    SDL_FingerID id = 0;
    int button = -1;  // -1 is the stick.
    float start_x = 0, start_y = 0, x = 0, y = 0;
    bool moved = false;
  };
  void settle();
  std::vector<TouchButton> buttons_;
  std::vector<Finger> fingers_;
  Pad pad_;
  bool touched_ = false;
};

/** The platform an iOS app runs on. `folder` is the app's own storage. */
class IosPlatform final : public Platform, Users, Controllers, Achievements, Online {
 public:
  IosPlatform(std::string folder, TouchPad& touch);
  std::string name() const override { return "ios"; }
  SaveStore& saves() override { return *store_; }
  Users& users() override { return *this; }
  Controllers& controllers() override { return *this; }
  Achievements& achievements() override { return *this; }
  Online& online() override { return *this; }
  void on_lifecycle(std::function<void(Lifecycle)> handler) override { handler_ = std::move(handler); }
  std::vector<User> signed_in() override { return {{"local", "Player"}}; }
  int count() override { return 1; }
  bool read(int index, Pad& out) override;
  bool unlock(const std::string&) override { return false; }
  bool unlocked(const std::string&) override { return false; }
  bool available() override { return false; }
  /** The shell tells the game. */
  void tell(Lifecycle state) {
    if (handler_) handler_(state);
  }

 private:
  std::unique_ptr<SaveStore> store_;
  TouchPad& touch_;
  std::function<void(Lifecycle)> handler_;
};

/** Finds shaders compiled ahead by tools/ahead-shaders.mjs. */
gpu::AheadFinder ahead_finder();

}  // namespace keel::platform
