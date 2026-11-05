// keel::platform::App: what a game gives an app shell, a phone's or a desktop's. One file beside the entry, ENTRY.app.cpp, defines
// make_app. The shell owns the window, the device, input, suspend and resume, and asks this for steps and pictures.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "keel/gpu/gfx.hpp"
#include "keel/platform/platform.hpp"

namespace keel::platform {

/** One on-screen button. Places are parts of the screen, 0 to 1 from the top left. On a desktop, `key` (an SDL key name, "Space")
    and `pad` (an SDL gamepad button name, "a") hold it down instead; with neither on any button, a desktop draws the buttons. */
struct TouchButton {
  std::string label;
  float x = 0, y = 0, width = 0, height = 0;
  std::uint32_t bit = 0;
  std::string key, pad;
};

/** What App::state gives: a copy of everything a step reads, for App::restore to put back. */
class AppState {
 public:
  virtual ~AppState() = default;
};

/** The editor's Scene camera, in the game's own units: the eye, the point it looks at, which way is up, the vertical fov. */
struct EditorCamera {
  double eye[3] = {0, 0, 10}, target[3] = {0, 0, 0}, up[3] = {0, 1, 0};
  double fov = 60;
};

class App {
 public:
  virtual ~App() = default;
  /** Empty when it's ready to run. */
  virtual std::string error() const = 0;
  virtual std::vector<TouchButton> buttons() const = 0;

  /** A built-in replay is still playing. A touch hands the game to the player. */
  virtual bool scripted() const = 0;
  virtual void step_script() = 0;
  virtual void step_player(const Pad& pad) = 0;
  /** A tap in picture pixels, top row 0: a button of the game's own. */
  virtual void tap(int x, int y) = 0;

#ifdef KEEL_APP_PLAY_TAPES
  /** The current level bytes, for rolling back a refused state load. */
  virtual bool level_bytes(std::string& out) const { (void)out; return false; }
  /** Restore bytes previously returned by level_bytes without changing their source attribution. */
  virtual bool restore_level_bytes(const std::string& text) { (void)text; return false; }
#endif
  /** Draws, and gives the picture: rgba8, row 0 at the bottom. `settle` loads everything first, for a picture that's kept. */
  virtual gpu::Texture draw(int width, int height, bool settle) = 0;
#ifdef KEEL_APP_EXACT
  /** Attach generated frame-zero inputs to a fresh app without changing its default seed. */
  virtual bool fresh_inputs(const std::string& inputs, std::string& why) {
    (void)inputs;
    why = "this app cannot apply its frame-zero inputs to a fresh start";
    return false;
  }
  /** Opt-in CPU reference picture, top row first. False reports the unsupported feature without substituting a GPU frame. */
  virtual bool draw_exact(int width, int height, std::vector<std::uint8_t>& rgba, std::string& why) {
    (void)width, (void)height, (void)rgba;
    why = "this app does not provide a full-scene exact renderer";
    return false;
  }
#endif
  /** Writes the save, however little time is left. */
  virtual void keep() = 0;

  virtual long long frame() const = 0;
  /** The same snapshot `molten snapshot --json` gives. */
  virtual std::string snapshot() = 0;
  /** The same done line a molten run ends with, checkpoints and all. */
  virtual std::string done_line() = 0;

  /** For the editor's saved states: a copy of everything a step reads, the game's and this app's own, so going back puts it back
      and steps on rather than playing from tick 0. Null when the app can't say what that is, and the editor plays from tick 0. */
  virtual std::unique_ptr<AppState> state() { return nullptr; }
  /** Puts back what state() gave: the next step plays as it did from there. */
  virtual void restore(const AppState& state) { (void)state; }
  /** A state as text, for a state file saved with no tape: the same state() copy, written out. Empty when the app can't. */
  virtual std::string state_text(const AppState& state) { (void)state; return ""; }
  /** Reads what state_text gave back into a state for restore(). Null when it isn't this app's, of this build. */
  virtual std::unique_ptr<AppState> state_from(const std::string& text) { (void)text; return nullptr; }

  /** For the editor's Scene: draw from this camera, or from the game's own again with nullptr. False when the app only
      draws from its own; the editor then says so, and its Scene is the game's own view held at tick 0. */
  virtual bool view_from(const EditorCamera* camera) { (void)camera; return false; }
  /** Where the game's own camera is, for the editor's to start at. False when the app can't say. */
  virtual bool game_camera(EditorCamera& out) { (void)out; return false; }
  /** For the editor's `cam frame`: the box around every triangle one draw of the game would emit now, worked out without
      drawing, in the game's units along `axes` (three unit vectors, x's then y's then z's: 1 0 0 0 1 0 0 0 1 for the world's
      own box, the view's right, up and forward for one that hugs what's seen). Each vertex v gives lo[i] <= dot(v, axis i) <=
      hi[i]. The editor calls it with keel_view_only set, so it's one object's triangles. False when it emits none, or the app
      can't say; the editor then frames the object's pos with a radius. */
  virtual bool drawn_box(const double axes[9], double lo[3], double hi[3]) { (void)axes, (void)lo, (void)hi; return false; }
  /** For the editor's outline of a moving selection: where every triangle one draw of the game would emit now lands in a
      picture `width` by `height` drawn from the camera the last draw used, worked out without drawing. `xy` gets x, y in
      picture pixels (top row 0) a vertex, three a triangle, cut at the near plane. The editor calls it with keel_view_only
      set, so it's one object's, and rings those pixels on every frame the object or the camera moves, with no draw. False
      when the app can't say; the editor then draws the object to find its pixels, every so often. */
  virtual bool drawn_screen(int width, int height, std::vector<float>& xy) { (void)width, (void)height, (void)xy; return false; }
  /** Where a spot on the game's level (x and y as the level file places things) is in the game's world, for what the editor
      says is there: a level shape's `pos` in `objects`, and so where `cam frame` looks when it has no triangles. A game that
      draws its level's things somewhere else, as one that lays the level's map over its own world does, says where; any
      placed level thing the engine lists goes through it. By default the level lies on the ground: (x, 0, y). */
  virtual void level_to_world(double x, double y, double out[3]) { out[0] = x, out[1] = 0, out[2] = y; }
  /** For the editor's debug layer (M19, an extension's views): where a point in the game's units lands in the width x height
      picture this app draws now, in pixels from the top left, as its own draw projects it. 1 with `out` set, 0 when it's
      behind the camera, -1 when the app can't say; the editor then projects through the camera it knows. */
  virtual int picture_of(const double world[3], int width, int height, double out[2]) {
    (void)world, (void)width, (void)height, (void)out;
    return -1;
  }
};

/** Defined by the game. `replay` is empty when it's played by hand. */
std::unique_ptr<App> make_app(gpu::Gfx& gfx, Platform& platform, const std::string& replay);

}  // namespace keel::platform
