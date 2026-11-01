// The ops behind screens, quantize and the depth plan: vectors/tools/screen-ops.ts, op for op.
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "keel/json.hpp"
#include "keel/quantize.hpp"
#include "keel/sha256.hpp"
#include "vectors/maths_draw.hpp"
#include "vectors/vectors.hpp"

namespace keel::vectors {
namespace {

using json::Value;

template <class T>
std::string sha(const std::vector<T>& a) {
  return s(sha256_hex(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(a.data()), a.size() * sizeof(T))));
}

struct Shades {
  std::vector<float> light;
  std::vector<std::uint8_t> accent, layer, halo, cyc;
  QuantizeInput view() const { return {light, accent, layer, halo, cyc}; }
};
Shades shades(std::size_t n, Draw& r) {
  Shades b;
  b.light.resize(n);
  b.accent.resize(n);
  b.layer.resize(n);
  b.halo.resize(n);
  b.cyc.resize(n);
  for (std::size_t k = 0; k < n; ++k) {
    b.light[k] = static_cast<float>(r() * 1.2);
    const int a = static_cast<int>(std::floor(r() * 3));
    b.accent[k] = static_cast<std::uint8_t>(r() < 0.5 ? a : (a | (static_cast<int>(std::floor(r() * 15 + 1)) << 2)));
    b.layer[k] = static_cast<std::uint8_t>(std::floor(r() * 5));
    b.halo[k] = r() < 0.1 ? 1 : 0;
    b.cyc[k] = r() < 0.15 ? 1 : 0;
  }
  return b;
}

RampSlot slot(const Value& v) { return {static_cast<int>(v[0].as_number()), static_cast<int>(v[1].as_number())}; }
QuantizeRamps ramps_of(const Value& c) {
  const Value& r = c["ramps"];
  return {slot(r["key"]), slot(r["accent"]), slot(r["outside"]), slot(r["accent2"])};
}
std::vector<float> lums_from(const Value& colours) {
  std::vector<std::optional<std::array<double, 3>>> list;
  for (const Value& x : colours.as_array()) {
    if (x.is_null()) list.emplace_back();
    else list.push_back(std::array<double, 3>{x[0].as_number(), x[1].as_number(), x[2].as_number()});
  }
  return lums_of(list);
}
std::optional<Region> region_of(const Value& c) {
  const Value* r = c.find("region");
  if (!r) return std::nullopt;
  return Region{static_cast<int>((*r)[0].as_number()), static_cast<int>((*r)[1].as_number()), static_cast<int>((*r)[2].as_number()), static_cast<int>((*r)[3].as_number())};
}

RoleOverride override_of(const Value& v) {
  RoleOverride o;
  if (const Value* x = v.find("id")) o.id = screen_named(x->as_string());
  const auto number = [&](const char* name, std::optional<double>& to) { if (const Value* x = v.find(name)) to = x->as_number(); };
  number("steps", o.steps);
  number("bias", o.bias);
  number("scale", o.scale);
  number("contrast", o.contrast);
  number("pivot", o.pivot);
  number("gamma", o.gamma);
  number("flat", o.flat);
  if (const Value* x = v.find("phase")) o.phase = std::array<double, 2>{(*x)[0].as_number(), (*x)[1].as_number()};
  if (const Value* x = v.find("solid")) o.solid = x->as_bool();
  return o;
}
template <class E, std::size_t N>
void named_overrides(const Value* v, std::array<std::optional<RoleOverride>, N>& to) {
  if (!v) return;
  for (std::size_t i = 0; i < N; ++i) {
    if (const Value* x = v->find(std::string(name_of(static_cast<E>(i))))) to[i] = override_of(*x);
  }
}
DepthSpec spec_of(const Value& v) {
  DepthSpec p;
  p.seed = v["seed"].as_string();
  if (const Value* x = v.find("steps")) {
    if (const Value* y = x->find("near")) p.near_steps = static_cast<int>(y->as_number());
    if (const Value* y = x->find("mid")) p.mid_steps = static_cast<int>(y->as_number());
    if (const Value* y = x->find("far")) p.far_steps = static_cast<int>(y->as_number());
  }
  if (const Value* x = v.find("bias")) {
    for (int i = 0; i < 3; ++i) {
      if (const Value* y = x->find(std::string(name_of(static_cast<DepthBand>(i))))) p.bias[static_cast<std::size_t>(i)] = static_cast<int>(y->as_number());
    }
  }
  if (const Value* x = v.find("variety")) p.variety = x->as_number();
  if (const Value* x = v.find("shade")) p.shade = x->is_string() ? ShadeRule::hatch : x->as_bool() ? ShadeRule::denser : ShadeRule::off;
  if (const Value* x = v.find("edge")) p.edge = x->as_bool();
  if (const Value* x = v.find("aerial")) p.aerial = x->as_bool();
  if (const Value* ov = v.find("overrides")) {
    if (const Value* x = ov->find("all")) p.overrides.all = override_of(*x);
    named_overrides<DepthBand>(ov->find("bands"), p.overrides.bands);
    named_overrides<MaterialFamily>(ov->find("families"), p.overrides.families);
    named_overrides<LightSide>(ov->find("sides"), p.overrides.sides);
    if (const Value* x = ov->find("objects")) for (const auto& [k, o] : x->as_object()) p.overrides.objects[k] = override_of(o);
    if (const Value* x = ov->find("parts")) for (const auto& [k, o] : x->as_object()) p.overrides.parts[k] = override_of(o);
  }
  return p;
}
template <class E>
E enum_named(const std::string& name, int n) {
  for (int i = 0; i < n; ++i) {
    if (name_of(static_cast<E>(i)) == name) return static_cast<E>(i);
  }
  throw std::runtime_error("no " + name);
}
RoleKey key_of(const Value& v) {
  RoleKey k;
  k.band = enum_named<DepthBand>(v["band"].as_string(), 3);
  k.family = enum_named<MaterialFamily>(v["family"].as_string(), 10);
  if (const Value* x = v.find("side")) k.side = enum_named<LightSide>(x->as_string(), 3);
  if (const Value* x = v.find("object")) k.object = x->as_string();
  if (const Value* x = v.find("part")) k.part = x->as_string();
  return k;
}

Tokens plan_rows(const Tokens& in) {
  const Value c = json::parse(s_of(in.at(0)));
  DepthPlan plan(spec_of(c["plan"]));
  Tokens out;
  for (const Value& v : c["roles"].as_array()) {
    const int i = plan.index(key_of(v));
    const RoleScreen& R = plan.table()[static_cast<std::size_t>(i)];
    const auto n = [](double x) { return std::to_string(static_cast<long long>(x)); };
    out.push_back(s(std::to_string(i) + "|" + std::string(name_of(R.id)) + "|" + std::to_string(R.steps) + "|" + std::to_string(R.bias) + "|" + n(R.scale) + "|" + d(R.contrast) + "|" + d(R.pivot) + "|" + d(R.gamma) + "|" + n(R.phase[0]) + "|" + n(R.phase[1]) + "|" + (R.solid ? "1" : "0") + "|" + d(R.flat) + "|" + R.why));
  }
  return out;
}

Tokens depth(const Tokens& in) {
  const Value c = json::parse(s_of(in.at(0)));
  const int w = static_cast<int>(c["width"].as_number()), h = static_cast<int>(c["height"].as_number());
  const auto n = static_cast<std::size_t>(w * h);
  Draw r = drawer(static_cast<std::uint32_t>(c["seed"].as_number()));
  const Shades buf = shades(n, r);
  DepthPlan plan(spec_of(c["plan"]));
  std::vector<int> ids;
  for (const Value& v : c["roles"].as_array()) ids.push_back(plan.index(key_of(v)));
  std::vector<std::uint8_t> role(n), out(n, 0);
  std::vector<std::int8_t> phx(n), phy(n);
  for (std::size_t k = 0; k < n; ++k) {
    role[k] = static_cast<std::uint8_t>(ids[static_cast<std::size_t>(std::floor(r() * static_cast<double>(ids.size())))]);
    phx[k] = static_cast<std::int8_t>(std::floor((r() - 0.5) * 8));
    phy[k] = static_cast<std::int8_t>(std::floor((r() - 0.5) * 8));
  }
  DepthQuantizerSpec spec;
  spec.width = w;
  spec.height = h;
  spec.ramps = ramps_of(c);
  spec.lums = lums_from(c["colours"]);
  spec.plan = &plan;
  const Value* moved = c.find("moved");
  const bool move = moved && moved->as_bool();
  depth_quantize(spec, buf.view(), region_of(c), out, c["t"].as_number(), role, move ? std::span<const std::int8_t>(phx) : std::span<const std::int8_t>(), move ? std::span<const std::int8_t>(phy) : std::span<const std::int8_t>());
  return {sha(out)};
}

Tokens quantized(const Tokens& in) {
  const Value c = json::parse(s_of(in.at(0)));
  QuantizerSpec spec;
  spec.width = static_cast<int>(c["width"].as_number());
  spec.height = static_cast<int>(c["height"].as_number());
  for (const Value& v : c["screens"].as_array()) spec.screens.push_back({*screen_named(v["id"].as_string()), static_cast<int>(v["steps"].as_number()), static_cast<int>(v["bias"].as_number())});
  spec.ramps = ramps_of(c);
  spec.lums = lums_from(c["colours"]);
  Draw r = drawer(static_cast<std::uint32_t>(c["seed"].as_number()));
  const auto n = static_cast<std::size_t>(spec.width * spec.height);
  const Shades buf = shades(n, r);
  std::vector<std::uint8_t> out(n, 0);
  quantize(spec, buf.view(), region_of(c), out, c["t"].as_number());
  return {sha(out)};
}

}  // namespace

void add_screen_ops(Table& t) {
  t["screen.index"] = [](const Tokens& in) {
    Draw r = drawer(static_cast<std::uint32_t>(u(in.at(0))));
    std::vector<double> out(u(in.at(1)));
    for (double& v : out) {
      const auto a = take<8>(r);
      const auto len = static_cast<std::size_t>(3 + std::floor(a[6] * 10));
      std::vector<float> lums(len);
      for (std::size_t at = 0; at < len; ++at) lums[at] = static_cast<float>((static_cast<double>(at) + r()) / static_cast<double>(len));
      const LayerScreen screen{static_cast<ScreenId>(static_cast<int>(std::floor(a[3] * 13))), 2 + static_cast<int>(std::floor(a[4] * 6)), static_cast<int>(std::floor(a[5] * 3))};
      v = screen_index(a[0] * 1.1 - 0.05, static_cast<int>(std::floor((a[1] - 0.5) * 200)), static_cast<int>(std::floor((a[2] - 0.5) * 200)), screen, static_cast<int>(len), a[7] < 0.7 ? std::span<const float>(lums) : std::span<const float>());
    }
    return Tokens{sha(out)};
  };
  t["screen.pairs"] = [](const Tokens&) {
    std::vector<double> out(169);
    for (int i = 0; i < 13; ++i) {
      for (int j = 0; j < 13; ++j) out[static_cast<std::size_t>(i * 13 + j)] = screen_pair(static_cast<ScreenId>(i), static_cast<ScreenId>(j));
    }
    return Tokens{sha(out)};
  };
  t["screen.target"] = [](const Tokens& in) {
    const TargetScreen x = screen_for_target(static_cast<double>(u(in.at(0))), static_cast<double>(u(in.at(1))), s_of(in.at(2)));
    return Tokens{s(name_of(x.screen.id)), u(static_cast<unsigned long long>(x.screen.steps)), u(static_cast<unsigned long long>(x.screen.bias)), s(name_of(x.family)), s(name_of(x.band))};
  };
  t["screen.measure"] = [](const Tokens& in) {
    const ScreenMeasure m = measure_screen(*screen_named(s_of(in.at(0))));
    std::string lines;
    for (const int a : m.lines) lines += (lines.empty() ? "" : ",") + std::to_string(a);
    return Tokens{u(static_cast<unsigned long long>(m.levels)), d(m.max_bin), d(m.period), d(m.angle), d(m.r), s(lines)};
  };
  t["screen.lums"] = [](const Tokens& in) { return Tokens{sha(lums_from(json::parse(s_of(in.at(0)))))}; };
  t["screen.accent"] = [](const Tokens& in) {
    return Tokens{u(static_cast<unsigned long long>(accent_code(static_cast<int>(u(in.at(0))), in.at(1) == "u:999" ? -1 : static_cast<double>(u(in.at(1))) / 32)))};
  };
  t["screen.family"] = [](const Tokens& in) { return Tokens{s(name_of(family_of_material(s_of(in.at(0)))))}; };
  t["screen.quantize"] = quantized;
  t["screen.plan"] = plan_rows;
  t["screen.depth"] = depth;
  t["screen.solid"] = [](const Tokens& in) {
    Draw r = drawer(static_cast<std::uint32_t>(u(in.at(0))));
    std::vector<double> out(u(in.at(1)));
    for (double& v : out) {
      const auto a = take<4>(r);
      v = solid_index(a[0] * 1.2 - 0.1, {ScreenId::bayer4, 2 + static_cast<int>(std::floor(a[1] * 6)), static_cast<int>(std::floor(a[2] * 3))}, 3 + static_cast<int>(std::floor(a[3] * 10)));
    }
    return Tokens{sha(out)};
  };
}

}  // namespace keel::vectors
