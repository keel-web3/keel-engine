// packages/terrain/src/palette.ts.
#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "keel/colour.hpp"
#include "keel/dmath.hpp"
#include "keel/hash.hpp"
#include "keel/js_math.hpp"
#include "keel/js_number.hpp"
#include "keel/json.hpp"
#include "keel/terrain_palette.hpp"

namespace keel::terrain {
namespace {
constexpr double kPi = 3.141592653589793;
std::string base36(std::uint32_t h) {
  if (!h) return "0";
  std::string out;
  while (h) {
    out.insert(out.begin(), "0123456789abcdefghijklmnopqrstuvwxyz"[h % 36]);
    h /= 36;
  }
  return out;
}
}  // namespace

const Ramp* GroundPalette::find(std::string_view name) const {
  const auto it = ramps.find(name);
  return it == ramps.end() ? nullptr : &it->second;
}
Ramp GroundPalette::ramp(std::string_view name) const {
  const Ramp* r = find(name);
  if (!r) throw std::out_of_range("No ground ramp \"" + std::string(name) + "\".");
  return *r;
}

const Materials& ground_materials() {
  static const Materials list{
      {"wood", {{0.25, 0.68}, 0.08, 55}},   {"deck", {{0.3, 0.74}, 0.07, 62}},     {"stone", {{0.3, 0.82}, 0.02, 240}},
      {"roof", {{0.26, 0.64}, 0.12, 28}},   {"plaster", {{0.5, 0.94}, 0.035, 80}}, {"metal", {{0.25, 0.85}, 0.015, 230}},
      {"dark", {{0.12, 0.35}, 0.02, 260}},  {"glass", {{0.3, 0.85}, 0.06, 215}},   {"leaf", {{0.24, 0.72}, 0.14, 140}},
  };
  return list;
}

std::vector<RGB> ground_ramp(int n, const RampColour& c, const RampTint& tint) {
  std::vector<RGB> out;
  for (int e = 0; e < n; e += 1) {
    const double f = n == 1 ? 0.5 : static_cast<double>(e) / (n - 1);
    const double L = js::min(0.99, (c.L[0] + (c.L[1] - c.L[0]) * f) * tint.light);
    const double C = c.C * tint.chroma * (0.75 + 0.5 * dsin(kPi * f));
    out.push_back(oklch(L, C, c.h + tint.hue + (f - 0.5) * 24));
  }
  return out;
}

GroundPalette ground_palette(const TerrainTable& types, const GroundPaletteOptions& o) {
  const RampTint tint{o.biome.hue.value_or(0), o.biome.chroma.value_or(1), o.biome.light.value_or(1)};
  const Materials& materials = o.materials ? *o.materials : ground_materials();
  GroundPalette p;
  const auto add = [&](const std::string& name, const std::vector<RGB>& list) {
    p.ramps[name] = {static_cast<int>(p.colours.size()), static_cast<int>(list.size())};
    p.colours.insert(p.colours.end(), list.begin(), list.end());
  };
  for (const TerrainType& ty : types.list()) add(ty.name, ground_ramp(o.ramp_length, ty.colour, ty.glow != 0 ? RampTint{tint.hue, tint.chroma, 1} : tint));
  const double wh = o.water_hue.value_or(222), wc = o.water_chroma.value_or(0.1);
  const auto loop = [](std::initializer_list<double> ls, double C, double h) {
    std::vector<RGB> out;
    const double n = static_cast<double>(ls.size());
    int i = 0;
    for (const double L : ls) {
      out.push_back(oklch(L, C * (1 - 0.3 * std::fabs(i - n / 2) / n), h + (L - 0.5) * 20));
      i += 1;
    }
    return out;
  };
  const auto cyc = [&](const std::string& name, const std::vector<RGB>& list, double speed) {
    add(name, list);
    p.cycles.push_back({name, p.ramps[name][0], static_cast<int>(list.size()), speed});
  };
  cyc("water.shallow", loop({0.56, 0.56, 0.58, 0.62, 0.68, 0.62, 0.58, 0.56}, wc * 0.9, wh - 12), 3);
  cyc("water.deep", loop({0.4, 0.4, 0.41, 0.44, 0.5, 0.44, 0.41, 0.4}, wc, wh + 6), 2);
  cyc("foam", loop({0.72, 0.8, 0.9, 0.97, 0.9, 0.8, 0.72, 0.66}, 0.04, wh - 20), 5);
  cyc("lava.flow", loop({0.45, 0.5, 0.58, 0.7, 0.82, 0.7, 0.58, 0.5}, 0.19, 40), 2.5);
  add("water.still", ground_ramp(6, {{0.26, 0.66}, wc, wh}, {}));
  for (const auto& [name, c] : materials)
    if (!p.ramps.count(name)) add(name, ground_ramp(std::max(4, o.ramp_length - 2), c, {}));
  using js::number_text;
  std::string text = "[" + number_text(o.ramp_length) + ",{\"hue\":" + number_text(tint.hue) + ",\"chroma\":" + number_text(tint.chroma) + ",\"light\":" + number_text(tint.light) + "}," + number_text(wh) + "," + number_text(wc) + ",[";
  bool first = true;
  for (const TerrainType& ty : types.list()) {
    text += (first ? "[" : ",[") + json::quote(ty.name) + ",{\"L\":[" + number_text(ty.colour.L[0]) + "," + number_text(ty.colour.L[1]) + "],\"C\":" + number_text(ty.colour.C) + ",\"h\":" + number_text(ty.colour.h) + "}]";
    first = false;
  }
  text += "],[";
  first = true;
  for (const auto& [name, c] : materials) {
    (void)c;
    text += (first ? "" : ",") + json::quote(name);
    first = false;
  }
  p.key = "gp" + hash_text(text + "]]");
  return p;
}

std::string hash_text(std::string_view s) { return base36(fnv1a32(s)); }

}  // namespace keel::terrain
