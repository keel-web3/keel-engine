// Input: packages/input. Devices in, one step's intents out: keys, the mouse, a touch stick and a gamepad all come down to the same
// Intent, taken once per fixed step, and the arbiter says who is driving. Nothing here listens to a device: a host calls key(), look(),
// pad() and the rest, and sample() steps. The browser's listeners (Input.attach) are the host's job, not this library's. All state
// is plain values: InputState saves and reloads mid-run with the same bits.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace keel {

enum class InputAction : std::uint8_t { forward, back, left, right, jump, sprint };
std::string_view name_of(InputAction action);

/** The game's keys, by KeyboardEvent.code. */
enum class GameKey : std::uint8_t { key_w, arrow_up, key_s, arrow_down, key_a, arrow_left, key_d, arrow_right, space, shift_left, shift_right };
inline constexpr int kGameKeys = 11;
/** GAME_KEYS: the key's code, and what it does. */
std::string_view code_name(GameKey key);
InputAction action_of(GameKey key);

/** What a key event carries. */
struct KeyEvent {
  std::optional<std::string> key, code;
  bool meta = false, ctrl = false, alt = false;
};
/** A key: a name ("w", " ", "ArrowUp"), a code ("KeyW"), or an event. */
using KeyLike = std::variant<std::string, KeyEvent>;
/** A key as one of the game's, or nothing. */
std::optional<GameKey> code_of(const KeyLike& key);

enum class Driver : std::uint8_t { player, autopilot };
std::string_view name_of(Driver driver);
std::optional<Driver> driver_named(std::string_view name);

/** Who's driving: the autopilot until the player does something real, then the player until `idle` seconds pass with nothing. */
struct Arbiter {
  Driver driver = Driver::autopilot;
  double idle_for = 0, idle = 6;
  Driver update(double dt, bool real);
  void take_over();
  void give_back();
};

/** A gamepad button: a number (pressed past 0.5) or { pressed }. */
using PadButton = std::variant<std::monostate, double, bool>;
/** Axes [lx, ly, rx, ry], buttons in the standard mapping: 0 A, 5 RB, 10 L3. */
struct PadState {
  std::vector<double> axes;
  std::vector<PadButton> buttons;
};

/** One step's intents. `move` is a world direction on the ground; `axes` the same before the view turned it; `look` radians this step. */
struct Intent {
  std::array<double, 2> move{0, 0}, axes{0, 0}, look{0, 0};
  bool jump = false, hold = false, sprint = false;
  Driver driver = Driver::autopilot;
  bool player = false;
};

struct InputOptions {
  double sensitivity = 0.0025;
  bool invert_y = false;
  double look_speed = 2.8, deadzone = 0.18, idle = 6;
  Driver start = Driver::autopilot;
  double touch_sensitivity = 0.006, touch_radius = 48, max_mouse = 240;
};

/** Everything that changes as it runs. Plain values only. */
struct InputState {
  Arbiter arbiter;
  bool locked = false;
  std::uint16_t held = 0;  // a bit per GameKey
  std::array<double, 2> mouse{0, 0}, touch_look{0, 0}, stick{0, 0};
  std::optional<PadState> pad;
  bool pad_jump_was = false, jump_latch = false, real = false;
};
std::vector<std::uint8_t> save_input(const InputState& state);
InputState load_input(std::span<const std::uint8_t> bytes);

class Input {
 public:
  explicit Input(const InputOptions& options = {});
  const InputOptions& options() const { return opt_; }
  Arbiter& arbiter() { return s_.arbiter; }
  const Arbiter& arbiter() const { return s_.arbiter; }
  Driver driver() const { return s_.arbiter.driver; }
  bool player() const { return s_.arbiter.driver == Driver::player; }
  /** Polled in sample() when set. */
  std::function<std::optional<PadState>()> poll_pads;
  /** A key down or up. True if it was the game's. */
  bool key(const KeyLike& k, bool down);
  /** Mouse movement in pixels: right and down are positive. */
  void look(double dx, double dy);
  void touch_look(double dx, double dy);
  /** The touch stick: x right, y forward, each -1..1. */
  void stick(double x, double y);
  /** A tap that jumps. */
  void tap();
  void pad(std::optional<PadState> p);
  /** Let go of everything (the window lost focus). */
  void blur();
  /** The intents for one fixed step, relative to the view's yaw. */
  Intent sample(double dt, double view_yaw = 0);
  const InputState& state() const { return s_; }
  void load(InputState state) { s_ = std::move(state); }

 private:
  bool doing(InputAction action) const;
  InputOptions opt_;
  InputState s_;
};

}  // namespace keel
