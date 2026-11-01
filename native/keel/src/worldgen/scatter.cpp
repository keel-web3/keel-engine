// packages/worldgen/src/scatter.ts.
#include <algorithm>
#include <cmath>

#include "keel/dmath.hpp"
#include "keel/js_math.hpp"
#include "keel/jsmath.hpp"
#include "worldgen_private.hpp"

namespace keel::worldgen {

using detail::at;
using terrain::kBlocked;
using terrain::kBridge;
using terrain::kRamp;

Value to_json(const PlantInstance& p) {
  Value v(json::Object{});
  v.set("layer", name_of(p.layer));
  v.set("pack", p.pack);
  v.set("object", p.object);
  v.set("x", p.x);
  v.set("y", p.y);
  v.set("z", p.z);
  v.set("scale", p.scale);
  v.set("yaw", p.yaw);
  v.set("age", p.age);
  v.set("seed", static_cast<double>(p.seed));
  v.set("biome", p.biome);
  if (p.pins) v.set("pins", *p.pins);
  return v;
}

namespace {
bool never_grows(const terrain::TerrainType& t) { return t.name == "road" || t.name == "path" || t.name == "flagstone" || t.name == "brick" || t.name == "lava" || t.name == "ice" || t.cost == 0; }
double smoothstep(double a, double b, double v) {
  const double t = js::max(0, js::min(1, (v - a) / (b - a)));
  return t * t * (3 - 2 * t);
}
double square(double v) { return jsmath::pow(v, 2); }
struct Candidate {
  double x, z, p;
};
}  // namespace

std::vector<PlantInstance> scatter_in(const TileLayers& L, const std::array<double, 4>& rect, const ScatterOptions& o) {
  const BiomeTable& table = *o.table;
  const TerrainTable& types = *o.types;
  const double ts = o.tile_size, sh = o.step_height, dens = o.density;
  const auto emits = [&o](FoliageLayer l) { return !o.layers || std::find(o.layers->begin(), o.layers->end(), l) != o.layers->end(); };
  const int base = seed_of(o.seed, "scatter");
  std::vector<std::uint8_t> paved(types.list().size());
  for (std::size_t i = 0; i < types.list().size(); ++i)
    if (never_grows(types.list()[i])) paved[i] = 1;
  const auto tile_at = [&L](int i, int j) { return i >= L.i0 && j >= L.j0 && i < L.i0 + L.w && j < L.j0 + L.d ? (j - L.j0) * L.w + (i - L.i0) : -1; };
  const int size = L.w * L.d;
  std::vector<std::uint8_t> wd(at(size), 4);
  for (int k = 0; k < size; ++k)
    if (detail::is_wet(L, k)) wd[at(k)] = 0;
  for (int pass = 0; pass < 4; ++pass)
    for (int j = 0; j < L.d; ++j)
      for (int i = 0; i < L.w; ++i) {
        const int k = j * L.w + i;
        int v = wd[at(k)];
        if (i > 0) v = std::min<int>(v, wd[at(k - 1)] + 1);
        if (i < L.w - 1) v = std::min<int>(v, wd[at(k + 1)] + 1);
        if (j > 0) v = std::min<int>(v, wd[at(k - L.w)] + 1);
        if (j < L.d - 1) v = std::min<int>(v, wd[at(k + L.w)] + 1);
        wd[at(k)] = static_cast<std::uint8_t>(v);
      }
  const auto level = [&L](int k) {
    const int i = k % L.w, j = (k - i) / L.w, h = L.height[at(k)];
    return (i == 0 || L.height[at(k - 1)] == h) && (i == L.w - 1 || L.height[at(k + 1)] == h) && (j == 0 || L.height[at(k - L.w)] == h) && (j == L.d - 1 || L.height[at(k + L.w)] == h);
  };
  NoiseSpec forest, grove;
  forest.freq = 1.0 / 70;
  forest.octaves = 3;
  grove.freq = 1.0 / 46;
  grove.octaves = 2;
  std::vector<PlantInstance> out;
  std::vector<std::array<double, 2>> canopy;
  const auto [x0, z0, x1, z1] = rect;
  for (const FoliageLayer layer : FOLIAGE_LAYERS) {
    const bool is_canopy = layer == FoliageLayer::canopy;
    if (!emits(layer) && !is_canopy) continue;
    const double r = layer_spacing(layer);
    const int ls = seed_of(o.seed, "layer:" + std::string(name_of(layer)));
    const auto cand = [r, ls](double cx, double cz) { return Candidate{(cx + 0.15 + hash2(cx, cz, ls) * 0.7) * r, (cz + 0.15 + hash2(cx, cz, wrap(ls, 1)) * 0.7) * r, hash2(cx, cz, wrap(ls, 2))}; };
    const double c0 = std::floor(x0 / r) - (is_canopy ? 2 : 0), c1 = std::floor((x1 - 1e-9) / r) + (is_canopy ? 2 : 0);
    const double d0 = std::floor(z0 / r) - (is_canopy ? 2 : 0), d1 = std::floor((z1 - 1e-9) / r) + (is_canopy ? 2 : 0);
    const bool emit = emits(layer);
    for (double cz = d0; cz <= d1; cz += 1)
      for (double cx = c0; cx <= c1; cx += 1) {
        const auto [x, z, p] = cand(cx, cz);
        const bool inside = x >= x0 && x < x1 && z >= z0 && z < z1;
        if (!inside && !is_canopy) continue;
        bool top = true;
        for (int dz = -1; dz <= 1 && top; ++dz)
          for (int dx = -1; dx <= 1; ++dx) {
            if (!dx && !dz) continue;
            const Candidate q = cand(cx + dx, cz + dz);
            if (q.p > p && square(q.x - x) + square(q.z - z) < r * r) {
              top = false;
              break;
            }
          }
        if (!top) continue;
        const int ti = static_cast<int>(std::floor(x / ts)), tj = static_cast<int>(std::floor(z / ts));
        const int k = tile_at(ti, tj);
        if (k < 0) continue;
        if (detail::is_wet(L, k) || paved[L.type[at(k)]] || (L.flags[at(k)] & (kBlocked | kBridge | kRamp)) || L.zone[at(k)] >= 200 || L.light[at(k)] < 200) continue;
        if (o.exclude && o.exclude(ti, tj)) continue;
        const bool tall = is_canopy || layer == FoliageLayer::understory || layer == FoliageLayer::shrub || layer == FoliageLayer::rock;
        if (tall && !level(k)) continue;
        int b = L.biome[at(k)];
        if (o.biome_of) b = o.biome_of(ti, tj, b);
        if (b < 0 || at(b) >= table.list().size()) continue;
        const BiomeDef& bd = table.list()[at(b)];
        std::vector<const FoliageRule*> rules;
        for (const FoliageRule& ru : bd.foliage)
          if (ru.layer == layer) rules.push_back(&ru);
        if (rules.empty()) continue;
        if (!is_canopy && layer != FoliageLayer::grass && layer != FoliageLayer::flower) {
          bool close = false;
          for (const auto& c : canopy)
            if (square(c[0] - x) + square(c[1] - z) < 1.6 * 1.6) {
              close = true;
              break;
            }
          if (close) continue;
        }
        const double cover = bd.forest.value_or(0.3);
        const double F = fbm(forest, x, z, wrap(base, 1));
        const double fc = smoothstep(1 - cover - 0.1, 1 - cover + 0.1, F);
        const double edge = 1 - std::fabs(2 * fc - 1);
        double total = 0;
        std::vector<double> ws;
        for (const FoliageRule* ru : rules) {
          double w = ru->weight;
          const std::string_view where = ru->where ? std::string_view(*ru->where) : std::string_view(is_canopy ? "core" : "any");
          if (where == "core") w *= fc * fc;
          else if (where == "edge") w *= 0.25 + edge * 1.5;
          else if (where == "open") w *= 1 - fc * 0.85;
          if (ru->grove && *ru->grove != 0) w *= 1 - *ru->grove + *ru->grove * smoothstep(0.35, 0.65, fbm(grove, x, z, seed_of(o.seed, "grove:" + ru->object))) * 2;
          if (ru->on && std::find(ru->on->begin(), ru->on->end(), types.list()[L.type[at(k)]].name) == ru->on->end()) w = 0;
          if (ru->water && (*ru->water >= 0 ? wd[at(k)] > *ru->water : wd[at(k)] < -*ru->water)) w = 0;
          ws.push_back(w);
          total += w;
        }
        if (total <= 0) continue;
        double ticket = hash2(cx, cz, wrap(ls, 3)) * total;
        std::size_t pick = 0;
        for (; pick + 1 < rules.size(); ++pick) {
          ticket -= ws[pick];
          if (ticket < 0) break;
        }
        const FoliageRule& rule = *rules[pick];
        double weights = 0;
        for (const FoliageRule* ru : rules) weights += ru->weight;
        const double suit = js::min(1, total / weights * 1.4);
        if (hash2(cx, cz, wrap(ls, 4)) >= rule.density * dens * suit) continue;
        if (is_canopy) canopy.push_back({x, z});
        if (!emit || !inside) continue;
        const double age = is_canopy || layer == FoliageLayer::understory ? js::max(0.15, js::min(1, 0.25 + fc * 0.55 + (hash2(cx, cz, wrap(ls, 5)) - 0.5) * 0.5)) : hash2(cx, cz, wrap(ls, 5));
        const std::array<double, 2> sc = rule.scale.value_or(std::array<double, 2>{0.85, 1.15});
        PlantInstance plant;
        plant.layer = layer;
        plant.pack = rule.pack.value_or("packs/foliage");
        plant.object = rule.object;
        plant.x = x;
        plant.y = L.height[at(k)] * sh;
        plant.z = z;
        plant.scale = sc[0] + (sc[1] - sc[0]) * age;
        plant.yaw = hash2(cx, cz, wrap(ls, 6)) * kPi * 2;
        plant.age = age;
        plant.seed = hash_u32(cx, cz, wrap(ls, 7));
        plant.biome = b;
        plant.pins = rule.pins;
        out.push_back(std::move(plant));
      }
  }
  return out;
}

std::vector<FoliageLayer> draw_layers_for(double k) {
  std::vector<FoliageLayer> out;
  for (const FoliageLayer l : FOLIAGE_LAYERS) {
    const bool keep = l == FoliageLayer::grass || l == FoliageLayer::flower ? k >= 6 : l == FoliageLayer::shrub ? k >= 3 : l == FoliageLayer::understory || l == FoliageLayer::rock ? k >= 2 : true;
    if (keep) out.push_back(l);
  }
  return out;
}

}  // namespace keel::worldgen
