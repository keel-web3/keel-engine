// The ops behind the public suites. Each one names the TypeScript it answers to in vectors/tools/ops.ts, op for op.
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <span>
#include <stdexcept>

#include "keel/colour.hpp"
#include "keel/palette.hpp"
#include "keel/dmath.hpp"
#include "keel/jsmath.hpp"
#include "keel/json.hpp"
#include "keel/rng.hpp"
#include "keel/sha256.hpp"
#include "vectors/vectors.hpp"

namespace keel::vectors {

std::string d(double x) {
  if (std::isnan(x)) return "d:nan";
  char b[19];
  std::snprintf(b, sizeof b, "d:%016llx", static_cast<unsigned long long>(std::bit_cast<std::uint64_t>(x)));
  return b;
}
double d(std::string_view token) {
  if (token == "d:nan") return std::numeric_limits<double>::quiet_NaN();
  return std::bit_cast<double>(static_cast<std::uint64_t>(std::strtoull(std::string(token.substr(2)).c_str(), nullptr, 16)));
}
std::string u(unsigned long long x) { return "u:" + std::to_string(x); }
unsigned long long u(std::string_view token) { return std::strtoull(std::string(token.substr(2)).c_str(), nullptr, 10); }
std::string s(std::string_view text) {
  static const char* hex = "0123456789ABCDEF";
  std::string out = "s:";
  for (const char c : text) {
    const auto b = static_cast<unsigned char>(c);
    if ((b >= 'a' && b <= 'z') || (b >= 'A' && b <= 'Z') || (b >= '0' && b <= '9') || c == '-' || c == '_' || c == '.' || c == ':') {
      out += c;
    } else {
      out += '%';
      out += hex[b >> 4];
      out += hex[b & 15];
    }
  }
  return out;
}
std::string s_of(std::string_view token) {
  std::string out;
  for (std::size_t i = 2; i < token.size(); ++i) {
    if (token[i] == '%') {
      out += static_cast<char>(std::strtoul(std::string(token.substr(i + 1, 2)).c_str(), nullptr, 16));
      i += 2;
    } else {
      out += token[i];
    }
  }
  return out;
}

namespace {

using One = double (*)(double);
using Two = double (*)(double, double);

Op unary(One f) {
  return [f](const Tokens& in) { return Tokens{d(f(d(in.at(0))))}; };
}
Op binary(Two f) {
  return [f](const Tokens& in) { return Tokens{d(f(d(in.at(0)), d(in.at(1))))}; };
}

/** The sweeps' inputs: a 32-bit xorshift, each draw u turned into u / 2^32. Exact operations, so every host rebuilds them. */
std::vector<double> draws(std::uint32_t seed, std::size_t n) {
  std::vector<double> out(n);
  std::uint32_t x = seed;
  for (std::size_t i = 0; i < n; ++i) {
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    out[i] = x / 4294967296.0;
  }
  return out;
}

double js_sweep_call(const std::string& fn, double a, double b) {
  if (fn == "sin") return jsmath::sin(a);
  if (fn == "tan") return jsmath::tan(a);
  if (fn == "cos") return jsmath::cos(a);
  if (fn == "exp") return jsmath::exp(a);
  if (fn == "pow") return jsmath::pow(a, b);
  if (fn == "pow22") return jsmath::pow(a, 22);
  if (fn == "pow0.75") return jsmath::pow(a, 0.75);
  if (fn == "pow-round") return jsmath::pow(a, js_round(b));
  if (fn == "atan2") return jsmath::atan2(a, b);
  throw std::runtime_error("no sweep function " + fn);
}

/** js.sweep fn seed count lo hi lo2 hi2 = the sha256 of the outputs' float64 bytes. lo2 == hi2 means one input. */
Tokens js_sweep(const Tokens& in) {
  const std::string fn = s_of(in.at(0));
  const auto seed = static_cast<std::uint32_t>(u(in.at(1)));
  const auto count = static_cast<std::size_t>(u(in.at(2)));
  const double lo = d(in.at(3)), hi = d(in.at(4)), lo2 = d(in.at(5)), hi2 = d(in.at(6));
  const bool two = lo2 != hi2;
  const std::vector<double> raw = draws(seed, two ? count * 2 : count);
  std::vector<double> out(count);
  for (std::size_t i = 0; i < count; ++i) {
    const double a = lo + raw[two ? i * 2 : i] * (hi - lo), b = two ? lo2 + raw[i * 2 + 1] * (hi2 - lo2) : 0;
    out[i] = js_sweep_call(fn, a, b);
  }
  return {s(sha256_hex(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(out.data()), out.size() * 8)))};
}

LookFinish finish_of(const std::string& name) {
  if (name == "matte") return LookFinish::matte;
  if (name == "cloth") return LookFinish::cloth;
  if (name == "leather") return LookFinish::leather;
  if (name == "metal") return LookFinish::metal;
  if (name == "glow") return LookFinish::glow;
  throw std::runtime_error("no finish " + name);
}

Tokens stream_values(const Tokens& in, bool ranged) {
  const Seed seed = s_of(in.at(0));
  Stream st = stream(create_roll(seed), static_cast<std::uint32_t>(u(in.at(1))));
  const double a = ranged ? d(in.at(3)) : 0, b = ranged ? d(in.at(4)) : 0;
  Tokens out;
  for (unsigned long long i = 0, n = u(in.at(2)); i < n; ++i) out.push_back(d(ranged ? st.between(a, b) : st.f()));
  return out;
}

void add_dmath(Table& t) {
  const std::pair<const char*, One> one[] = {{"sin", dsin}, {"cos", dcos}, {"tan", dtan}, {"atan", datan}, {"exp", dexp}, {"log", dlog}, {"log10", dlog10}, {"log2", dlog2}, {"cbrt", dcbrt}, {"asin", dasin}, {"acos", dacos}};
  for (const auto& [name, f] : one) t[std::string("dmath.") + name] = unary(f);
  t["dmath.atan2"] = binary(datan2);
  t["dmath.pow"] = binary(dpow);
  t["dmath.hypot"] = [](const Tokens& in) {
    return Tokens{d(in.size() == 2 ? dhypot(d(in[0]), d(in[1])) : dhypot(d(in.at(0)), d(in.at(1)), d(in.at(2))))};
  };
}

void add_js(Table& t) {
  t["js.sin"] = unary(jsmath::sin);
  t["js.tan"] = unary(jsmath::tan);
  t["js.cos"] = unary(jsmath::cos);
  t["js.exp"] = unary(jsmath::exp);
  t["js.pow"] = binary(jsmath::pow);
  t["js.atan2"] = binary(jsmath::atan2);
  t["js.sweep"] = js_sweep;
}

void add_rng(Table& t) {
  t["rng.normalize"] = [](const Tokens& in) { return Tokens{s(normalize_seed(s_of(in.at(0))))}; };
  t["rng.token"] = [](const Tokens& in) { return Tokens{s(seed_from_token(static_cast<std::uint64_t>(u(in.at(0))), s_of(in.at(1))))}; };
  t["rng.at"] = [](const Tokens& in) { return Tokens{u(create_roll(s_of(in.at(0))).at(static_cast<std::uint32_t>(u(in.at(1)))))}; };
  t["rng.sub"] = [](const Tokens& in) {
    auto sub = create_roll(s_of(in.at(0))).sub(static_cast<std::uint32_t>(u(in.at(1))));
    Tokens out;
    for (unsigned long long i = 0, n = u(in.at(2)); i < n; ++i) out.push_back(u(sub.next()));
    return out;
  };
  t["palette.oklch"] = [](const Tokens& in) { const RGB c = oklch(d(in.at(0)), d(in.at(1)), d(in.at(2))); return Tokens{u(static_cast<unsigned long long>(c[0])), u(static_cast<unsigned long long>(c[1])), u(static_cast<unsigned long long>(c[2]))}; };
  t["palette.cmax"] = [](const Tokens& in) { return Tokens{d(cmax(d(in.at(0)), d(in.at(1))))}; };
  t["palette.hue-name"] = [](const Tokens& in) { return Tokens{s(hue_name(d(in.at(0))))}; };
  t["palette.make"] = [](const Tokens& in) {
    Stream st = stream(create_roll(s_of(in.at(0))), static_cast<std::uint32_t>(u(in.at(1))));
    PaletteForce force;
    if (!s_of(in.at(2)).empty()) force.scheme = s_of(in.at(2));
    if (s_of(in.at(3)) == "hue") force.hue = d(in.at(4));
    const Harmony h = make_palette(st, force);
    const auto ramp_text = [](const RampSpec& r) {
      std::string out;
      for (const double v : r.hues) out += d(v) + ",";
      for (const double v : {r.chroma, r.lift, r.top, r.gamma, r.shift}) out += d(v) + ",";
      return out + (r.cool_top ? "1" : "0");
    };
    const Palette p = build_palette(h.ramps);
    std::string colours, slots;
    for (const RGB& c : p.colours) colours += std::to_string(c[0]) + "," + std::to_string(c[1]) + "," + std::to_string(c[2]) + ";";
    const auto slot = [](const char* n, const RampSlot& r) { return std::string(n) + ":" + std::to_string(r.base) + ":" + std::to_string(r.len) + ";"; };
    slots = slot("key", p.key) + slot("accent", p.accent);
    if (p.outside) slots += slot("outside", *p.outside);
    if (p.accent2) slots += slot("accent2", *p.accent2);
    // A ramp alone is the whole's unless an accent was pushed apart afterwards; the key never is.
    const std::vector<RGB> alone = palette_ramp(h.ramps, RampName::key);
    for (std::size_t i = 0; i < alone.size(); ++i) {
      if (alone[i] != p.colours[static_cast<std::size_t>(p.key.base) + i]) throw std::runtime_error("a ramp alone isn't the whole's");
    }
    return Tokens{s(h.scheme), d(h.hue), u(static_cast<unsigned long long>(h.hues)), s(h.name), s(h.accent_name), s(ramp_text(h.ramps.key)), s(ramp_text(h.ramps.accent)), s(h.ramps.outside ? ramp_text(*h.ramps.outside) : ""), s(h.ramps.accent2 ? ramp_text(*h.ramps.accent2) : ""), s(colours), s(slots)};
  };
  t["rng.stream"] = [](const Tokens& in) { return stream_values(in, false); };
  t["rng.between"] = [](const Tokens& in) { return stream_values(in, true); };
  t["rng.derive"] = [](const Tokens& in) { return Tokens{s(derive_seed(s_of(in.at(0)), std::string_view(s_of(in.at(1)))))}; };
  t["rng.derive_n"] = [](const Tokens& in) { return Tokens{s(derive_seed(s_of(in.at(0)), static_cast<std::int64_t>(u(in.at(1)))))}; };
}

void add_colour(Table& t) {
  t["colour.oklch"] = [](const Tokens& in) {
    const RGB c = oklch(d(in.at(0)), d(in.at(1)), d(in.at(2)));
    return Tokens{u(c[0]), u(c[1]), u(c[2])};
  };
  t["colour.ramp"] = [](const Tokens& in) {
    const RoleRamp r{d(in.at(0)), d(in.at(1)), d(in.at(2)), d(in.at(3)), finish_of(s_of(in.at(4)))};
    Tokens out;
    for (const RGB& c : ramp_colours(r, static_cast<double>(u(in.at(5))))) {
      out.push_back(u(c[0]));
      out.push_back(u(c[1]));
      out.push_back(u(c[2]));
    }
    return out;
  };
}

}  // namespace

void add_core_ops(Table& t) {
  add_dmath(t);
  add_js(t);
  add_rng(t);
  add_colour(t);
  t["sha256"] = [](const Tokens& in) { return Tokens{s(sha256_hex(s_of(in.at(0))))}; };
  t["json.canonical"] = [](const Tokens& in) { return Tokens{s(json::canonical(json::parse(s_of(in.at(0)))))}; };
}

}  // namespace keel::vectors
