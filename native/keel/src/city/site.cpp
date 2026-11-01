// packages/city/src/site.ts, terrain.ts, climate.ts, sidewalks.ts.
#include <algorithm>
#include <cmath>
#include <string>

#include "keel/city.hpp"
#include "keel/hash.hpp"
#include "keel/noise.hpp"
#include "shared.hpp"

namespace keel {
using namespace city_detail;

namespace {

constexpr EdgeTrait kTraits[] = {EdgeTrait::ocean, EdgeTrait::mountain, EdgeTrait::river, EdgeTrait::desert, EdgeTrait::forest};
constexpr double kEdgeFrom = 130;

std::string cat(std::string_view a, std::string_view b, std::string_view c, std::string_view d = {}) {
  std::string out(a);
  out += b;
  out += c;
  out += d;
  return out;
}
std::string number(double n) { return std::to_string(static_cast<long long>(n)); }

}  // namespace

std::string_view name_of(EdgeTrait trait) {
  constexpr std::string_view names[] = {"ocean", "mountain", "river", "desert", "forest"};
  return names[static_cast<int>(trait)];
}
std::string_view name_of(LotUse use) {
  constexpr std::string_view names[] = {"tower", "block", "shop", "garage", "yard"};
  return names[static_cast<int>(use)];
}
std::string_view name_of(DistrictKind kind) {
  constexpr std::string_view names[] = {"core", "midtown", "oldtown", "industrial", "docks", "strip", "suburb"};
  return names[static_cast<int>(kind)];
}
std::string_view name_of(Biome biome) {
  constexpr std::string_view names[] = {"city", "ocean", "mountain", "river", "desert", "forest"};
  return names[static_cast<int>(biome)];
}
std::string_view name_of(Climate climate) {
  constexpr std::string_view names[] = {"temperate", "boreal", "subtropical", "mediterranean", "arid"};
  return names[static_cast<int>(climate)];
}

Draws::Draws(std::string_view seed, std::string_view part) : base_(fnv1a32_signed(cat("keel-city|", seed, "|", part))) {}

double Draws::u(std::string_view tag, double i, double j) const {
  const auto mixed = static_cast<std::uint32_t>(to_int32(i)) * 0x2c1b3c6du;
  const std::int32_t x = static_cast<std::int32_t>(fnv1a32(tag) ^ mixed);
  return hash2(x, j, base_);
}

std::vector<Gate> gates_of(const CellRef& cell, double size) {
  const auto border = [&](const std::string& key) {
    const Draws D(cell.world, "border|" + key);
    const int count = D.u("count") < 0.6 ? 1 : 2;
    if (count == 1) return std::vector<double>{D.flat("at0") * 0.3};
    return std::vector<double>{-0.12 - 0.2 * D.u("at0"), 0.12 + 0.2 * D.u("at1")};
  };
  const double h = size / 2;
  std::vector<Gate> out;
  const auto key = [](std::string_view side, double x, double z) { return std::string(side) + "|" + number(x) + "|" + number(z); };
  for (const double t : border(key("v", cell.x, cell.z))) out.push_back({-h, t * size, GateSide::west});
  for (const double t : border(key("v", cell.x + 1, cell.z))) out.push_back({h, t * size, GateSide::east});
  for (const double t : border(key("h", cell.x, cell.z))) out.push_back({t * size, -h, GateSide::south});
  for (const double t : border(key("h", cell.x, cell.z + 1))) out.push_back({t * size, h, GateSide::north});
  return out;
}

CitySite site_of(std::string_view seed, double size, const std::optional<CellRef>& cell) {
  const Draws D(seed, "site");
  CitySite site;
  site.seed = std::string(seed);
  site.size = size;
  site.core = size * 0.5 * (0.72 + 0.1 * D.u("core"));
  site.yaw = D.flat("yaw") * 0.5;
  site.spacing = 170 + 70 * D.u("spacing");
  const int count = D.u("edges") < 0.55 ? 1 : 2;
  const int first = static_cast<int>(std::floor(D.u("trait0") * 5));
  site.edges.push_back({kTraits[first], D.u("bearing0") * kPi * 2});
  if (count == 2) {
    const int second = (first + 1 + static_cast<int>(std::floor(D.u("trait1") * 4))) % 5;
    site.edges.push_back({kTraits[second], site.edges[0].bearing + kPi * (0.6 + 0.8 * D.u("bearing1"))});
  }
  site.cell = cell;
  return site;
}

Ground ground_at(const CitySite& site, double x, double z) {
  const double r = std::sqrt(x * x + z * z);
  const double t = js::max(0, js::min(1, (r - site.core - kEdgeFrom) / 220));
  if (t <= 0) return {0, Biome::city};
  std::optional<EdgeTrait> best;
  double weight = 0;
  for (const SiteEdge& e : site.edges) {
    const double w = js::max(0, (x * dsin(e.bearing) + z * dcos(e.bearing)) / js::max(1, r));
    if (w > weight) {
      weight = w;
      best = e.trait;
    }
  }
  if (!best || weight < 0.35) return {0, Biome::city};
  const double k = t * js::min(1, (weight - 0.35) / 0.4);
  const EdgeTrait b = *best;
  const double rise = b == EdgeTrait::mountain ? 140 * k * k : b == EdgeTrait::ocean || b == EdgeTrait::river ? -6 * k : b == EdgeTrait::forest ? 8 * k : 2 * k;
  constexpr Biome biomes[] = {Biome::ocean, Biome::mountain, Biome::river, Biome::desert, Biome::forest};
  return {rise, k > 0.25 ? biomes[static_cast<int>(b)] : Biome::city};
}

ClimateAltitude climate_altitude(Climate c) {
  constexpr ClimateAltitude table[] = {{200, 420}, {0, 380}, {260, 440}, {240, 430}, {300, 450}};
  return table[static_cast<int>(c)];
}

Climate climate_of(const CitySite& site) {
  const Draws D(site.seed, "climate");
  const double u = D.u("zone");
  const auto has = [&](EdgeTrait t) { return std::any_of(site.edges.begin(), site.edges.end(), [&](const SiteEdge& e) { return e.trait == t; }); };
  if (has(EdgeTrait::ocean)) {
    if (has(EdgeTrait::desert)) return u < 0.45 ? Climate::subtropical : u < 0.7 ? Climate::mediterranean : Climate::arid;
    if (has(EdgeTrait::forest)) return u < 0.35 ? Climate::subtropical : u < 0.8 ? Climate::temperate : Climate::boreal;
    if (has(EdgeTrait::mountain)) return u < 0.55 ? Climate::subtropical : u < 0.85 ? Climate::mediterranean : Climate::temperate;
    return u < 0.8 ? Climate::subtropical : u < 0.93 ? Climate::mediterranean : Climate::temperate;
  }
  if (has(EdgeTrait::desert)) return u < 0.2 ? Climate::subtropical : Climate::arid;
  if (has(EdgeTrait::river)) return u < 0.35 ? Climate::subtropical : u < 0.8 ? Climate::temperate : Climate::mediterranean;
  if (has(EdgeTrait::mountain)) return u < 0.55 ? Climate::temperate : Climate::boreal;
  if (has(EdgeTrait::forest)) return u < 0.6 ? Climate::temperate : Climate::boreal;
  return Climate::temperate;
}

Sidewalk sidewalk_of(RoadClass cls) {
  constexpr Sidewalk table[] = {{0.6, 0}, {0.45, 4.5}, {0.4, 3.2}, {0, 1}, {0.6, 0}, {0.6, 1.6}};
  return table[static_cast<int>(cls)];
}

double junction_radius(const RoadGraph& g, int node) {
  int i = -1;
  for (std::size_t k = 0; k < g.nodes.size(); ++k) {
    if (g.nodes[k].id == node) {
      i = static_cast<int>(k);
      break;
    }
  }
  if (i < 0 || g.at[idx(i)].empty()) return 0;
  double m = -kInf;
  for (const int id : g.at[idx(i)]) m = js::max(m, g.edges[idx(id)].half);
  return m + 1.5;
}

}  // namespace keel
