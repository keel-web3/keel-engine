// keel/input: one step's intents, and a key read as a code. The arbiter's numbers live in JavaScript and come in and out with each sample.
#include "keel/input.hpp"
#include "kp.hpp"

#include <array>
#include <cstdint>

using keel::Driver;
using keel::Input;

namespace {
keel::KeyLike key_of(int kind, const char* key, std::size_t key_len, const char* code, std::size_t code_len, int flags) {
  if (kind == 0) return std::string(key, key_len);
  keel::KeyEvent e;
  if (flags & 1) e.key = std::string(key, key_len);
  if (flags & 2) e.code = std::string(code, code_len);
  e.meta = flags & 4; e.ctrl = flags & 8; e.alt = flags & 16;
  return e;
}
std::optional<keel::PadState> pad_of(const double* at, int axes, int buttons) {
  if (axes < 0) return std::nullopt;
  keel::PadState p;
  p.axes.assign(at, at + axes);
  p.buttons.reserve(static_cast<std::size_t>(buttons));
  // Each button is a kind and a value: 0 nothing, 1 a number, 2 a flag.
  for (int i = 0; i < buttons; i += 1) {
    const double kind = at[axes + i * 2], v = at[axes + i * 2 + 1];
    if (kind == 1) p.buttons.emplace_back(v);
    else if (kind == 2) p.buttons.emplace_back(v != 0);
    else p.buttons.emplace_back(std::monostate{});
  }
  return p;
}
std::array<double, 11> sampled;
double sample_into(Input& in, double dt, double yaw) {
  const keel::Intent it = in.sample(dt, yaw);
  sampled = {it.move[0], it.move[1], it.axes[0], it.axes[1], it.look[0], it.look[1], it.jump ? 1. : 0., it.hold ? 1. : 0., it.sprint ? 1. : 0., it.driver == Driver::player ? 1. : 0., in.arbiter().idle_for};
  return sampled[0] + sampled[4] + sampled[10];
}
Input* held = nullptr;
keel::PadState held_pad;
double held_dt = 0, held_yaw = 0;
}  // namespace

/** Which of the game's keys, or -1. */
KP_EXPORT int kp_code_of(int kind, const char* key, std::size_t key_len, const char* code, std::size_t code_len, int flags) {
  const auto c = keel::code_of(key_of(kind, key, key_len, code, code_len, flags));
  return c ? static_cast<int>(*c) : -1;
}
KP_EXPORT double kp_code_repeat(int n, const char* key, std::size_t key_len) {
  double sum = 0;
  std::string text(key, key_len);
  for (int i = 0; i < n; i += 1) {
    // A new first letter each odd turn, or the compiler lifts the call out of the loop.
    text[0] = static_cast<char>(i & 1 ? key[0] : key[0] ^ 32);
    const auto c = keel::code_of(keel::KeyLike(text));
    sum += c ? static_cast<int>(*c) : -1;
  }
  return sum;
}

KP_EXPORT Input* kp_input_new(double sensitivity, int invert_y, double look_speed, double deadzone, double idle, int player, double touch_sensitivity, double touch_radius, double max_mouse) {
  keel::InputOptions o;
  o.sensitivity = sensitivity; o.invert_y = invert_y; o.look_speed = look_speed; o.deadzone = deadzone; o.idle = idle;
  o.start = player ? Driver::player : Driver::autopilot;
  o.touch_sensitivity = touch_sensitivity; o.touch_radius = touch_radius; o.max_mouse = max_mouse;
  return new Input(o);
}
KP_EXPORT void kp_input_free(Input* in) { delete in; }
KP_EXPORT int kp_input_key(Input* in, int kind, const char* key, std::size_t key_len, const char* code, std::size_t code_len, int flags, int down) {
  return in->key(key_of(kind, key, key_len, code, code_len, flags), down);
}
KP_EXPORT void kp_input_look(Input* in, double dx, double dy) { in->look(dx, dy); }
KP_EXPORT void kp_input_touch(Input* in, double dx, double dy) { in->touch_look(dx, dy); }
KP_EXPORT void kp_input_stick(Input* in, double x, double y) { in->stick(x, y); }
KP_EXPORT void kp_input_tap(Input* in) { in->tap(); }
KP_EXPORT void kp_input_blur(Input* in) { in->blur(); }
/** pad: axes then kind, value per button; axes < 0 is no pad. The result is 11 doubles at the returned pointer. */
KP_EXPORT const double* kp_input_sample(Input* in, double dt, double yaw, int player, double idle_for, double idle, const double* pad, int axes, int buttons) {
  auto& a = in->arbiter();
  a.driver = player ? Driver::player : Driver::autopilot;
  a.idle_for = idle_for; a.idle = idle;
  in->pad(pad_of(pad, axes, buttons));
  sample_into(*in, dt, yaw);
  return sampled.data();
}

/** One frame's worth, n times, with nothing crossing. */
KP_EXPORT void kp_sample_prepare(const double* pad, int axes, int buttons, double dt, double yaw) {
  delete held;
  held = new Input();
  held_pad = *pad_of(pad, axes, buttons);
  held_dt = dt; held_yaw = yaw;
}
KP_EXPORT double kp_sample_repeat(int n) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) {
    held->key(keel::KeyLike(std::string("w")), true);
    held->look(3, -2);
    held->pad(held_pad);
    sum += sample_into(*held, held_dt, held_yaw + i * 1e-9);
  }
  return sum;
}
