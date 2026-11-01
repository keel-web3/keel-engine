#include <algorithm>
#include <cmath>

#include "keel/platform/ios.hpp"

namespace keel::platform {

IosPlatform::IosPlatform(std::string folder, TouchPad& touch) : store_(make_folder_store(std::move(folder))), touch_(touch) {}

bool IosPlatform::read(int index, Pad& out) {
  if (index != 0) return false;
  out = touch_.pad();
  return true;
}

namespace {
constexpr float kStickReach = 0.12f, kTapReach = 0.02f;
}

void TouchPad::settle() {
  pad_ = Pad{};
  for (const Finger& f : fingers_) {
    if (f.button >= 0) {
      pad_.buttons |= buttons_[std::size_t(f.button)].bit;
    } else {
      pad_.left_x = std::clamp((f.x - f.start_x) / kStickReach, -1.0f, 1.0f);
      pad_.left_y = std::clamp((f.y - f.start_y) / kStickReach, -1.0f, 1.0f);
    }
  }
}

bool TouchPad::feed(const SDL_Event& e, float& tap_x, float& tap_y) {
  bool tapped = false;
  if (e.type == SDL_EVENT_FINGER_DOWN) {
    touched_ = true;
    Finger f;
    f.id = e.tfinger.fingerID, f.start_x = f.x = e.tfinger.x, f.start_y = f.y = e.tfinger.y;
    for (std::size_t i = 0; i < buttons_.size(); i += 1) {
      const TouchButton& b = buttons_[i];
      if (f.x >= b.x && f.x < b.x + b.width && f.y >= b.y && f.y < b.y + b.height) f.button = int(i);
    }
    fingers_.push_back(f);
  } else if (e.type == SDL_EVENT_FINGER_MOTION || e.type == SDL_EVENT_FINGER_UP || e.type == SDL_EVENT_FINGER_CANCELED) {
    for (std::size_t i = 0; i < fingers_.size(); i += 1) {
      Finger& f = fingers_[i];
      if (f.id != e.tfinger.fingerID) continue;
      f.x = e.tfinger.x, f.y = e.tfinger.y;
      f.moved = f.moved || std::hypot(f.x - f.start_x, f.y - f.start_y) > kTapReach;
      if (e.type != SDL_EVENT_FINGER_MOTION) {
        if (e.type == SDL_EVENT_FINGER_UP && f.button < 0 && !f.moved) tapped = true, tap_x = f.x, tap_y = f.y;
        fingers_.erase(fingers_.begin() + std::ptrdiff_t(i));
      }
      break;
    }
  }
  settle();
  return tapped;
}

}  // namespace keel::platform
