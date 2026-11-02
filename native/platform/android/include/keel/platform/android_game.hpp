// What a game gives the Android app. This names no game: each game's ENTRY.android.cpp, beside its entry, makes one.
//   // keel-link: libraries it links, by target name
#pragma once

#include <memory>
#include <string>

#include "keel/gpu/gfx.hpp"

namespace keel::platform {

/** What the player holds this tick, from touch or a controller. */
struct GameInput {
  bool pitch_up = false, pitch_down = false, yaw_left = false, yaw_right = false, roll_left = false, roll_right = false, faster = false, slower = false;
  bool assist_off = false, cruise = false, fire = false, dock = false, gate = false, pick = false;
};

class Game {
 public:
  virtual ~Game() = default;
  virtual bool ok() const = 0;
  virtual std::string error() const = 0;

  virtual bool by_replay() const = 0;
  virtual bool replay_done() const = 0;
  virtual void step_replay() = 0;
  virtual void step(const GameInput& input) = 0;
  /** A press at a picture pixel, top row 0. True if it landed on something of the game's own. */
  virtual bool press(int x, int y) = 0;
  /** Writes the save now. */
  virtual void keep() = 0;

  virtual long long frame() const = 0;
  virtual long long tick() const = 0;
  virtual std::string digest() = 0;
  virtual long failures() const = 0;
  virtual std::string bad() const = 0;

  /** Draws into picture(). `settle` waits for everything to stream in, for a picture that's compared. */
  virtual void draw(int width, int height, bool settle) = 0;
  /** rgba8, WebGL's layout: row 0 is the bottom. */
  virtual gpu::Texture picture() const = 0;
  /** One line about the last draw. */
  virtual std::string stats() const = 0;
};

}  // namespace keel::platform

/** The game's file defines this. `replay` is the replay's text, or empty to play. */
std::unique_ptr<keel::platform::Game> keel_make_game(keel::gpu::Gfx& gfx, const std::string& replay);
