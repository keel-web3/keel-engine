// The ops behind packages/input: vectors/tools/input-ops.ts, op for op. input.run saves and reloads the state at a step the case names.
#include <cmath>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "keel/input.hpp"
#include "keel/json.hpp"
#include "keel/sha256.hpp"
#include "vectors/vectors.hpp"

namespace keel::vectors {
namespace {

using json::Value;

std::string sha(const std::vector<double>& a) { return s(sha256_hex(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(a.data()), a.size() * sizeof(double)))); }

KeyLike key_of(const Value& v) {
  if (v.is_string()) return v.as_string();
  KeyEvent e;
  if (const Value* x = v.find("key")) e.key = x->as_string();
  if (const Value* x = v.find("code")) e.code = x->as_string();
  if (const Value* x = v.find("metaKey")) e.meta = x->as_bool();
  if (const Value* x = v.find("ctrlKey")) e.ctrl = x->as_bool();
  if (const Value* x = v.find("altKey")) e.alt = x->as_bool();
  return e;
}
InputOptions options_of(const Value& v) {
  InputOptions o;
  if (const Value* x = v.find("sensitivity")) o.sensitivity = x->as_number();
  if (const Value* x = v.find("invertY")) o.invert_y = x->as_bool();
  if (const Value* x = v.find("lookSpeed")) o.look_speed = x->as_number();
  if (const Value* x = v.find("deadzone")) o.deadzone = x->as_number();
  if (const Value* x = v.find("idle")) o.idle = x->as_number();
  if (const Value* x = v.find("start")) o.start = *driver_named(x->as_string());
  if (const Value* x = v.find("touchSensitivity")) o.touch_sensitivity = x->as_number();
  if (const Value* x = v.find("touchRadius")) o.touch_radius = x->as_number();
  if (const Value* x = v.find("maxMouse")) o.max_mouse = x->as_number();
  return o;
}
std::optional<PadState> pad_of(const Value& v) {
  if (v.is_null()) return std::nullopt;
  PadState p;
  if (const Value* a = v.find("axes"))
    for (const Value& x : a->as_array()) p.axes.push_back(x.as_number());
  if (const Value* b = v.find("buttons"))
    for (const Value& x : b->as_array()) {
      if (x.is_number()) p.buttons.emplace_back(x.as_number());
      else if (x.is_object()) p.buttons.emplace_back(x.find("pressed") && x["pressed"].as_bool());
      else p.buttons.emplace_back(std::monostate{});
    }
  return p;
}

}  // namespace

void add_input_ops(Table& t) {
  t["input.keys"] = [](const Tokens&) {
    Tokens out;
    for (int k = 0; k < kGameKeys; ++k) {
      const auto key = static_cast<GameKey>(k);
      out.push_back(s(std::string(code_name(key)) + "=" + std::string(name_of(action_of(key)))));
    }
    return out;
  };
  t["input.code"] = [](const Tokens& in) {
    Tokens out;
    const Value list = json::parse(s_of(in.at(0)));
    for (const Value& v : list.as_array()) {
      const auto c = code_of(key_of(v));
      out.push_back(s(c ? std::string(code_name(*c)) : "-"));
    }
    return out;
  };
  t["input.arbiter"] = [](const Tokens& in) {
    Arbiter a;
    a.idle = d(in.at(0));
    a.driver = *driver_named(s_of(in.at(1)));
    const double dt = d(in.at(2));
    std::string out;
    bool first = true;
    for (const char c : s_of(in.at(3))) {
      if (c == 't') a.take_over();
      else if (c == 'g') a.give_back();
      else a.update(dt, c == '1');
      out += (first ? "" : ";") + std::string(name_of(a.driver)) + ":" + d(a.idle_for);
      first = false;
    }
    return Tokens{s(out)};
  };
  t["input.run"] = [](const Tokens& in) {
    Input input(options_of(json::parse(s_of(in.at(0)))));
    const auto save_at = static_cast<long long>(u(in.at(2)));
    std::vector<double> out;
    std::string text;
    long long samples = 0;
    const Value script = json::parse(s_of(in.at(1)));
    for (const Value& e : script.as_array()) {
      const std::string& kind = e[std::size_t{0}].as_string();
      if (kind == "key") out.push_back(input.key(key_of(e[1]), e[2].as_bool()) ? 1 : 0);
      else if (kind == "look") input.look(e[1].as_number(), e[2].as_number());
      else if (kind == "touch") input.touch_look(e[1].as_number(), e[2].as_number());
      else if (kind == "stick") input.stick(e[1].as_number(), e[2].as_number());
      else if (kind == "tap") input.tap();
      else if (kind == "pad") input.pad(pad_of(e[1]));
      else if (kind == "blur") input.blur();
      else {
        const Intent it = input.sample(e[1].as_number(), e[2].as_number());
        for (const double n : {it.move[0], it.move[1], it.axes[0], it.axes[1], it.look[0], it.look[1], it.jump ? 1.0 : 0.0, it.hold ? 1.0 : 0.0, it.sprint ? 1.0 : 0.0, it.player ? 1.0 : 0.0, input.arbiter().idle_for}) out.push_back(n);
        text += (samples ? "," : "") + std::string(name_of(it.driver));
        if (++samples == save_at) {
          Input again(input.options());
          again.load(load_input(save_input(input.state())));
          input.load(again.state());
        }
      }
    }
    return Tokens{sha(out), s(text), u(out.size())};
  };
}

}  // namespace keel::vectors
