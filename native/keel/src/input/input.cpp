// packages/input/src/input.ts, in its order. attach() and its listeners are a browser's, and aren't here.
#include "keel/input.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>

#include "keel/dmath.hpp"
#include "keel/frame.hpp"
#include "keel/js_math.hpp"
#include "keel/plain.hpp"

namespace keel {
namespace {

constexpr std::string_view kCodes[kGameKeys] = {"KeyW", "ArrowUp", "KeyS", "ArrowDown", "KeyA", "ArrowLeft", "KeyD", "ArrowRight", "Space", "ShiftLeft", "ShiftRight"};
constexpr InputAction kActions[kGameKeys] = {InputAction::forward, InputAction::forward, InputAction::back, InputAction::back, InputAction::left, InputAction::left,
                                             InputAction::right, InputAction::right, InputAction::jump, InputAction::sprint, InputAction::sprint};
struct Named {
  std::string_view name;
  GameKey key;
};
constexpr Named kByName[] = {{"w", GameKey::key_w}, {"a", GameKey::key_a}, {"s", GameKey::key_s}, {"d", GameKey::key_d}, {" ", GameKey::space}, {"space", GameKey::space},
                             {"spacebar", GameKey::space}, {"shift", GameKey::shift_left}, {"arrowup", GameKey::arrow_up}, {"arrowdown", GameKey::arrow_down},
                             {"arrowleft", GameKey::arrow_left}, {"arrowright", GameKey::arrow_right}, {"up", GameKey::arrow_up}, {"down", GameKey::arrow_down},
                             {"left", GameKey::arrow_left}, {"right", GameKey::arrow_right}};
constexpr std::string_view kModifiers[] = {"meta", "os", "control", "alt", "altgraph", "contextmenu", "fn", "hyper", "super", "capslock"};

std::string lower(std::string_view s) {
  std::string out(s);
  for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return out;
}
bool ends_with(std::string_view s, std::string_view end) { return s.size() >= end.size() && s.substr(s.size() - end.size()) == end; }
bool is_modifier(std::string_view name) {
  std::string l = lower(name);
  if (ends_with(l, "left")) l.resize(l.size() - 4);
  else if (ends_with(l, "right")) l.resize(l.size() - 5);
  return std::find(std::begin(kModifiers), std::end(kModifiers), l) != std::end(kModifiers);
}
std::optional<GameKey> by_code(std::string_view code) {
  for (int k = 0; k < kGameKeys; ++k)
    if (kCodes[k] == code) return static_cast<GameKey>(k);
  return std::nullopt;
}
// `v || 0`: NaN and -0 become 0.
double or_zero(double v) { return v == 0 || std::isnan(v) ? 0 : v; }
bool truthy(double v) { return v != 0 && !std::isnan(v); }

std::array<double, 2> deadzone(double x, double y, double dz) {
  const double l = dhypot(x, y);
  if (l <= dz) return {0, 0};
  const double k = js::min(1, (l - dz) / (1 - dz)) / l;
  return {x * k, y * k};
}
bool pressed(const std::vector<PadButton>& b, std::size_t i) {
  if (i >= b.size()) return false;
  if (const double* n = std::get_if<double>(&b[i])) return *n > 0.5;
  if (const bool* p = std::get_if<bool>(&b[i])) return *p;
  return false;
}
double axis(const std::vector<double>& a, std::size_t i) { return i < a.size() ? a[i] : 0; }
std::uint16_t bit(GameKey k) { return static_cast<std::uint16_t>(1u << static_cast<int>(k)); }

}  // namespace

std::string_view name_of(InputAction action) {
  static constexpr std::string_view names[] = {"forward", "back", "left", "right", "jump", "sprint"};
  return names[static_cast<int>(action)];
}
std::string_view code_name(GameKey key) { return kCodes[static_cast<int>(key)]; }
InputAction action_of(GameKey key) { return kActions[static_cast<int>(key)]; }
std::string_view name_of(Driver driver) { return driver == Driver::player ? "player" : "autopilot"; }
std::optional<Driver> driver_named(std::string_view name) {
  if (name == "player") return Driver::player;
  if (name == "autopilot") return Driver::autopilot;
  return std::nullopt;
}

std::optional<GameKey> code_of(const KeyLike& k) {
  if (const KeyEvent* e = std::get_if<KeyEvent>(&k)) {
    if (e->code && !e->code->empty())
      if (const auto c = by_code(*e->code)) return c;
    return code_of(KeyLike(e->key.value_or("")));
  }
  const std::string& s = std::get<std::string>(k);
  if (const auto c = by_code(s)) return c;
  const std::string l = lower(s);
  for (const Named& n : kByName)
    if (n.name == l) return n.key;
  return std::nullopt;
}

Driver Arbiter::update(double dt, bool real) {
  if (real) {
    driver = Driver::player;
    idle_for = 0;
  } else {
    idle_for += dt;
    if (driver == Driver::player && idle_for >= idle - 1e-9) driver = Driver::autopilot;  // (steps summed in floats: 240 of 1/120 is 2 s)
  }
  return driver;
}
void Arbiter::take_over() {
  driver = Driver::player;
  idle_for = 0;
}
void Arbiter::give_back() { driver = Driver::autopilot; }

Input::Input(const InputOptions& options) : opt_(options) {
  s_.arbiter.driver = options.start;
  s_.arbiter.idle = options.idle;
}

bool Input::doing(InputAction action) const {
  for (int k = 0; k < kGameKeys; ++k)
    if ((s_.held >> k & 1) && kActions[k] == action) return true;
  return false;
}

bool Input::key(const KeyLike& k, bool down) {
  const KeyEvent* ev = std::get_if<KeyEvent>(&k);
  // A modifier going down: the keys held now may never see their key-up (Cmd+Tab), so let go of them all.
  const std::string first = ev ? ev->key.value_or(ev->code.value_or("")) : std::get<std::string>(k);
  if (is_modifier(first) || (ev && is_modifier(ev->code.value_or("")))) {
    if (down) blur();
    return false;
  }
  const auto code = code_of(k);
  if (!code) return false;
  if (!down) {
    s_.held = static_cast<std::uint16_t>(s_.held & ~bit(*code));
    return true;
  }
  if (ev && (ev->meta || ev->ctrl || ev->alt)) return false;  // (a shortcut, not a move)
  if (!(s_.held & bit(*code))) {
    s_.held = static_cast<std::uint16_t>(s_.held | bit(*code));
    if (action_of(*code) == InputAction::jump) s_.jump_latch = true;
    if (action_of(*code) != InputAction::sprint) s_.real = true;  // (shift alone takes nothing over)
  }
  return true;
}

void Input::look(double dx, double dy) {
  const auto c = [&](double v) { return js::max(-opt_.max_mouse, js::min(opt_.max_mouse, or_zero(v))); };
  s_.mouse = {s_.mouse[0] + c(dx), s_.mouse[1] + c(dy)};
  if (truthy(dx) || truthy(dy)) s_.real = true;
}
void Input::touch_look(double dx, double dy) {
  s_.touch_look = {s_.touch_look[0] + dx, s_.touch_look[1] + dy};
  if (truthy(dx) || truthy(dy)) s_.real = true;
}
void Input::stick(double x, double y) {
  s_.stick = {x, y};
  if (truthy(x) || truthy(y)) s_.real = true;
}
void Input::tap() {
  s_.jump_latch = true;
  s_.real = true;
}
void Input::pad(std::optional<PadState> p) { s_.pad = std::move(p); }
void Input::blur() {
  s_.held = 0;
  s_.stick = {0, 0};
  s_.mouse = {0, 0};
  s_.touch_look = {0, 0};
}

Intent Input::sample(double dt, double view_yaw) {
  if (poll_pads) s_.pad = poll_pads();
  double fwd = (doing(InputAction::forward) ? 1 : 0) - (doing(InputAction::back) ? 1 : 0);
  double strafe = (doing(InputAction::right) ? 1 : 0) - (doing(InputAction::left) ? 1 : 0);
  const double inv = opt_.invert_y ? -1 : 1;
  double look_yaw = s_.mouse[0] * opt_.sensitivity + s_.touch_look[0] * opt_.touch_sensitivity;
  double look_pitch = -(s_.mouse[1] * opt_.sensitivity + s_.touch_look[1] * opt_.touch_sensitivity) * inv;
  s_.mouse = {0, 0};
  s_.touch_look = {0, 0};
  bool pad_jump = false, pad_sprint = false;
  if (s_.pad) {
    const auto& ax = s_.pad->axes;
    const auto [lx, ly] = deadzone(axis(ax, 0), axis(ax, 1), opt_.deadzone);
    const auto [rx, ry] = deadzone(axis(ax, 2), axis(ax, 3), opt_.deadzone);
    strafe += lx;
    fwd -= ly;  // (a stick's up is -y)
    look_yaw += rx * opt_.look_speed * dt;
    look_pitch -= ry * opt_.look_speed * dt * inv;
    const auto& b = s_.pad->buttons;
    pad_jump = pressed(b, 0);
    pad_sprint = pressed(b, 10) || pressed(b, 5);
    if (pad_jump && !s_.pad_jump_was) s_.jump_latch = true;
    if (truthy(lx) || truthy(ly) || truthy(rx) || truthy(ry) || pad_jump) s_.real = true;
  }
  s_.pad_jump_was = pad_jump;
  strafe += s_.stick[0];
  fwd += s_.stick[1];
  const double l = dhypot(strafe, fwd);
  if (l > 1) {
    strafe /= l;
    fwd /= l;
  }
  const bool jump = s_.jump_latch;
  s_.jump_latch = false;
  const bool hold = doing(InputAction::jump) || pad_jump || jump;
  const bool moving = std::fabs(fwd) + std::fabs(strafe) > 0;
  const Driver driver = s_.arbiter.update(dt, s_.real || moving || hold);
  s_.real = false;
  Intent out;
  const auto [mx, mz] = move_from_view(view_yaw, fwd, strafe);
  out.move = {mx, mz};
  out.axes = {or_zero(strafe), or_zero(fwd)};  // (|| 0: no -0s)
  out.look = {or_zero(look_yaw), or_zero(look_pitch)};
  out.jump = jump;
  out.hold = hold;
  out.sprint = doing(InputAction::sprint) || pad_sprint;
  out.driver = driver;
  out.player = driver == Driver::player;
  return out;
}

std::vector<std::uint8_t> save_input(const InputState& s) {
  PlainWriter w;
  w.value(static_cast<std::uint8_t>(s.arbiter.driver));
  w.value(s.arbiter.idle_for);
  w.value(s.arbiter.idle);
  w.value(static_cast<std::uint8_t>(s.locked));
  w.value(s.held);
  for (const auto& a : {s.mouse, s.touch_look, s.stick}) w.value(a);
  w.value(static_cast<std::uint8_t>(s.pad.has_value()));
  if (s.pad) {
    w.array(s.pad->axes);
    w.value(static_cast<std::uint64_t>(s.pad->buttons.size()));
    for (const PadButton& b : s.pad->buttons) {
      w.value(static_cast<std::uint8_t>(b.index()));
      w.value(std::holds_alternative<double>(b) ? std::get<double>(b) : std::holds_alternative<bool>(b) && std::get<bool>(b) ? 1.0 : 0.0);
    }
  }
  w.value(static_cast<std::uint8_t>(s.pad_jump_was));
  w.value(static_cast<std::uint8_t>(s.jump_latch));
  w.value(static_cast<std::uint8_t>(s.real));
  return w.take();
}

InputState load_input(std::span<const std::uint8_t> bytes) {
  PlainReader r(bytes);
  InputState s;
  s.arbiter.driver = static_cast<Driver>(r.value<std::uint8_t>());
  s.arbiter.idle_for = r.value<double>();
  s.arbiter.idle = r.value<double>();
  s.locked = r.value<std::uint8_t>() != 0;
  s.held = r.value<std::uint16_t>();
  s.mouse = r.value<std::array<double, 2>>();
  s.touch_look = r.value<std::array<double, 2>>();
  s.stick = r.value<std::array<double, 2>>();
  if (r.value<std::uint8_t>()) {
    PadState p;
    p.axes = r.array<double>();
    const auto n = r.value<std::uint64_t>();
    for (std::uint64_t i = 0; i < n; ++i) {
      const auto kind = r.value<std::uint8_t>();
      const double v = r.value<double>();
      if (kind == 1) p.buttons.emplace_back(v);
      else if (kind == 2) p.buttons.emplace_back(v != 0);
      else p.buttons.emplace_back(std::monostate{});
    }
    s.pad = std::move(p);
  }
  s.pad_jump_was = r.value<std::uint8_t>() != 0;
  s.jump_latch = r.value<std::uint8_t>() != 0;
  s.real = r.value<std::uint8_t>() != 0;
  return s;
}

}  // namespace keel
