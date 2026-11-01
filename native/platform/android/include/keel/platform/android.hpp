// keel::platform on Android: saves in app storage, one user, controllers, suspend and resume, over SDL's activity. Touch stays in
// android_main.cpp, because what a touch means is the game's. Google Play Games saved games would sit behind make_app_store.
#pragma once

#include <SDL3/SDL.h>

#include <memory>
#include <string>

#include "keel/platform/platform.hpp"

namespace keel::platform {

/** A SaveStore over one folder that doesn't call a write done until it's on the disk: a phone can lose power at any moment. */
std::unique_ptr<SaveStore> make_app_store(std::string folder);

class AndroidPlatform : public Platform {
 public:
  /** Every event SDL gives the loop goes here first. Fires on_lifecycle, and keeps the controllers' list. */
  virtual void take_event(const SDL_Event& event) = 0;
};
std::unique_ptr<AndroidPlatform> make_android_platform();

}  // namespace keel::platform
