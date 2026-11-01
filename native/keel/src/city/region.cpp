// packages/city/src/region.ts: the land round a city. Planned the way the TS plans it, in its order. What the TS's closures see growing
// (the settlements, the airport, the venues, the lakes, the roads) are the Region's own fields, so its methods read them as they grow and
// a finished or reloaded Region reads the same.
#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>

#include "keel/city.hpp"
#include "keel/hash.hpp"
#include "keel/noise.hpp"
#include "shared.hpp"

namespace keel {
using namespace city_detail;

namespace {

constexpr double kPlaceY = 1.5, kPlaceShore = 350, kCorridor = 320, kCorridorFloor = 60, kCorridorCell = 40, kBucketCell = 120;

double ramp(double v, double a, double b) { return smooth(a, b, v); }
double bearing_of(double x, double z) { return datan2(x, z); }
std::array<double, 2> at(double a, double d) { return {dsin(a) * d, dcos(a) * d}; }

struct Near {
  double d;
  int i;
  double t;
};
Near nearest_on(std::span<const double> xs, std::span<const double> zs, double x, double z) {
  double best = kInf, bt = 0;
  int bi = 0;
  for (std::size_t i = 0; i + 1 < xs.size(); ++i) {
    const double ax = xs[i], az = zs[i], dx = xs[i + 1] - ax, dz = zs[i + 1] - az, l2 = or_one(dx * dx + dz * dz);
    const double t = sat(((x - ax) * dx + (z - az) * dz) / l2), px = ax + dx * t - x, pz = az + dz * t - z, d = px * px + pz * pz;
    if (d < best) {
      best = d;
      bi = static_cast<int>(i);
      bt = t;
    }
  }
  return {std::sqrt(best), bi, bt};
}

long long bucket_key(double x, double z) {
  return (static_cast<long long>(std::floor(x / kBucketCell)) + 4096) * 8192 + (static_cast<long long>(std::floor(z / kBucketCell)) + 4096);
}
long long corridor_key(long long i, long long j) { return (i + 32768) * 65536 + (j + 32768); }

RegionLand land_of(EdgeTrait t) {
  switch (t) {
    case EdgeTrait::ocean: return RegionLand::ocean;
    case EdgeTrait::mountain: return RegionLand::mountains;
    case EdgeTrait::river: return RegionLand::valley;
    case EdgeTrait::desert: return RegionLand::desert;
    default: return RegionLand::forest;
  }
}

struct Line {
  RegionRoadKind kind = RegionRoadKind::road;
  std::vector<double> xs, zs;
  double half = 0;
  std::optional<std::vector<double>> ys;
  std::optional<RegionLink> link;
  bool access = false;
};
struct Obstacle {
  double x, z, r;
};
struct Spur {
  double x, z, b;
  bool used = false;
};

}  // namespace

std::string_view name_of(RegionLand k) {
  static constexpr std::string_view kNames[] = {"plains", "farmland", "hills", "mountains", "valley", "forest", "desert", "ocean", "sprawl"};
  return kNames[static_cast<int>(k)];
}
std::string_view name_of(SettlementKind k) {
  static constexpr std::string_view kNames[] = {"metro", "city", "town", "village", "industrial"};
  return kNames[static_cast<int>(k)];
}
std::string_view name_of(SiteKind k) {
  static constexpr std::string_view kNames[] = {"airport", "windfarm", "solar", "powerplant", "quarry", "mast", "farm", "orchard", "truckstop", "drivein", "golf", "marina", "lighthouse", "park", "trailers", "motel", "billboard", "substation", "dam", "dirttrack", "driftpark", "derby", "tankfarm"};
  return kNames[static_cast<int>(k)];
}
std::string_view name_of(RegionRoadKind k) {
  static constexpr std::string_view kNames[] = {"freeway", "road", "rail", "dirt"};
  return kNames[static_cast<int>(k)];
}
std::string_view name_of(LineKind k) {
  static constexpr std::string_view kNames[] = {"pylon", "pole", "pipe"};
  return kNames[static_cast<int>(k)];
}

double Region::noise(double s, double x, double z, double scale, int octaves) const { return fbm2((x + ox) / scale, (z + oz) / scale, to_int32(land_seed + s * 7919), octaves); }
double Region::ridged(double s, double x, double z, double scale) const {
  const double v = 1 - std::fabs(2 * noise(s, x, z, scale, 5) - 1);
  return v * v;
}

void Region::weights(double x, double z, std::vector<double>& out) const {
  const int count = static_cast<int>(sectors.size());
  const double sigma = (kTau / count) * 0.42;
  out.resize(sectors.size());
  const double a = bearing_of(x, z) + (noise(11, x, z, 2200, 3) - 0.5) * 0.9;
  double s = 0;
  for (int i = 0; i < count; ++i) {
    const double d = apart(a, sectors[idx(i)].bearing) / sigma, w = dexp(-d * d);
    out[idx(i)] = w;
    s += w;
  }
  for (int i = 0; i < count; ++i) out[idx(i)] = out[idx(i)] / or_one(s);
}

RegionLand Region::land_at_point(double x, double z) const {
  std::vector<double> w;
  weights(x, z, w);
  return sectors[static_cast<std::size_t>(std::max_element(w.begin(), w.end()) - w.begin())].land;
}

double Region::land_height(RegionLand land, double x, double z, double e, double shore) const {
  switch (land) {
    case RegionLand::plains: return 1.5 + 6 * noise(1, x, z, 700);
    case RegionLand::farmland: return 1 + 3.5 * noise(2, x, z, 900);
    case RegionLand::sprawl: return 1 + 5 * noise(3, x, z, 800);
    case RegionLand::hills: return 2 + ramp(e, 0, 900) * (8 + 85 * dpow(noise(4, x, z, 1000), 1.6));
    case RegionLand::forest: return 2 + ramp(e, 0, 700) * (6 + 45 * dpow(noise(5, x, z, 850), 1.3));
    case RegionLand::mountains: return ramp(e, 0, 1300) * (20 + 90 * noise(6, x, z, 900)) + ramp(e, 500, 3200) * 560 * ridged(7, x, z, 1700);
    case RegionLand::desert: {
      const double dunes = 5 * std::fabs(dsin((x + z) / 90 + 6 * noise(8, x, z, 400))) * noise(9, x, z, 600);
      const double m = noise(10, x, z, 1900), mesa = m > 0.6 ? js::min(1, (m - 0.6) * 12) : 0;
      return 1 + dunes + ramp(e, 300, 800) * std::floor(mesa * 3) * 28;
    }
    case RegionLand::valley: {
      const double d = river ? nearest_on(river->x, river->z, x, z).d : 1e9;
      return 0.6 + ramp(e, 0, 900) * ramp(d, 120, 700 + 500 * noise(12, x, z, 1200)) * (40 + 240 * noise(13, x, z, 1100));
    }
    default: {
      const double o = js::max(0, e - shore);
      return (shore != 0 ? 4 * (1 - ramp(e, shore - 300, shore)) : 0) - 8 * ramp(o, 0, shore != 0 ? 250 : 1) - 26 * ramp(o, 0, 1600) + 3 * noise(14, x, z, 500);
    }
  }
}

double Region::backdrop_at(double x, double z, double e) const {
  if (e < 2800) return 0;
  std::vector<double> w;
  weights(x, z, w);
  double back = 0;
  for (std::size_t i = 0; i < sectors.size(); ++i) back += w[i] * sectors[i].backdrop;
  return ramp(e, 2800, 6200) * back * (0.35 + ridged(15, x, z, 2300));
}

double Region::corridor_at(double x, double z, double h) const {
  const auto it = corridor.find(corridor_key(static_cast<long long>(std::floor(x / kCorridorCell)), static_cast<long long>(std::floor(z / kCorridorCell))));
  if (it == corridor.end()) return h;
  const CorridorCell& c = it->second;
  const double floor = c.y - 1;
  return h > floor ? floor + (h - floor) * ramp(dhypot(x - c.x, z - c.z), kCorridorFloor, kCorridor) : h;
}

double Region::base_height(double x, double z) const {
  const double r = dhypot(x, z), e = js::max(0, r - edge);
  std::vector<double> w;
  weights(x, z, w);
  double h = 0;
  for (std::size_t i = 0; i < sectors.size(); ++i) {
    const double wi = w[i];
    if (wi < 0.01) continue;
    h += wi * land_height(sectors[i].land, x, z, e, sectors[i].shore.value_or(0));
  }
  h += ground_at(site, x, z).height + backdrop_at(x, z, e);
  if (!corridor.empty()) h = corridor_at(x, z, h);
  for (const AroundPlace& p : places) {
    const double d = dhypot(x - p.x, z - p.z);
    if (d < p.land + kPlaceShore) h = kPlaceY + (h - kPlaceY) * ramp(d, p.land, p.land + kPlaceShore);
  }
  return h;
}

double Region::lake_r(const Lake& l, double x, double z) const {
  const double b = bearing_of(x - l.x, z - l.z);
  return l.r * (0.8 + 0.4 * noise(16, l.x + dsin(b) * 300, l.z + dcos(b) * 300, 260, 2));
}

double Region::wet_height(double x, double z) const {
  double h = base_height(x, z);
  for (const Lake& l : lakes) {
    const double d = dhypot(x - l.x, z - l.z);
    if (d > l.r * 1.7) continue;
    const double R = lake_r(l, x, z);
    if (d < R) h = js::min(h, l.level - 1 - 7 * (1 - d / R));
    else h = js::min(h, l.level + 0.4 + (h - l.level) * ramp(d, R, R * 1.35));
  }
  if (river) {
    const double d = nearest_on(river->x, river->z, x, z).d;
    if (d < river->width * 2.5) h = js::min(h, d < river->width / 2 ? river->level - 1.8 : river->level + 0.3 + (d - river->width / 2) * 0.12);
  }
  return h;
}

double Region::settled_height(double x, double z) const {
  double h = wet_height(x, z);
  for (const Settlement& s : settlements) {
    if (s.place) continue;
    const double d = dhypot(x - s.x, z - s.z);
    if (d < s.r * 2.2) h = s.y + (h - s.y) * ramp(d, s.r * 1.05, s.r * 2.2);
  }
  if (has_airport) {
    const double c = dcos(airport.yaw), sn = dsin(airport.yaw), dx = x - airport.x, dz = z - airport.z;
    const double along = std::fabs(dx * sn + dz * c), across = dx * c - dz * sn;
    const double w0 = -260 - airport.spacing, w1 = 520;
    const double out = js::max(js::max(along - airport.length / 2 - 250, across < w0 ? w0 - across : across > w1 ? across - w1 : 0), 0);
    if (out < 300) h = airport.y + (h - airport.y) * ramp(out, 0, 300);
  }
  for (const Venue& v : venues) {
    const auto q = venue_local(v.x, v.z, v.yaw, x, z);
    const double out = js::max(js::max(std::fabs(q[0]) - v.hw - 30, std::fabs(q[1]) - v.hd - 30), 0);
    if (out < 150) h = v.y + (h - v.y) * ramp(out, 0, 150);
  }
  return h;
}

bool Region::wet_at(double x, double z) const {
  if (sea && base_height(x, z) < sea->level + 0.5) return true;
  for (const Lake& l : lakes) {
    if (dhypot(x - l.x, z - l.z) < lake_r(l, x, z) + 60) return true;
  }
  return river && nearest_on(river->x, river->z, x, z).d < river->width + 60;
}

void Region::add_bucket(double x, double z, int id, int i) {
  std::vector<int>& l = buckets[bucket_key(x, z)];
  l.push_back(id);
  l.push_back(i);
}

double Region::height_at(double x, double z) const {
  double h = settled_height(x, z);
  struct Best {
    int id;
    double d, deck;
    int pier;
  };
  // In the order each road was first met, as the TS's Map walks them.
  std::vector<Best> best;
  for (int dx = -1; dx <= 1; ++dx) {
    for (int dz = -1; dz <= 1; ++dz) {
      const auto it = buckets.find(bucket_key(x + dx * kBucketCell, z + dz * kBucketCell));
      if (it == buckets.end()) continue;
      const std::vector<int>& l = it->second;
      for (std::size_t k = 0; k < l.size(); k += 2) {
        const int id = l[k], i = l[k + 1];
        const RegionRoad& r = roads[idx(id)];
        if (idx(i + 1) >= r.x.size()) continue;
        const double ax = r.x[idx(i)], az = r.z[idx(i)], ex = r.x[idx(i + 1)] - ax, ez = r.z[idx(i + 1)] - az, l2 = or_one(ex * ex + ez * ez);
        const double t = sat(((x - ax) * ex + (z - az) * ez) / l2), d = dhypot(ax + ex * t - x, az + ez * t - z);
        const double deck = r.y[idx(i)] + (r.y[idx(i + 1)] - r.y[idx(i)]) * t;
        const auto b = std::find_if(best.begin(), best.end(), [&](const Best& q) { return q.id == id; });
        if (b == best.end()) best.push_back({id, d, deck, r.pier[idx(i)]});
        else if (d < b->d) *b = {id, d, deck, r.pier[idx(i)]};
      }
    }
  }
  for (int pass = 0; pass < 2; ++pass) {
    for (const Best& b : best) {
      const RegionRoad& r = roads[idx(b.id)];
      const bool dirt = r.kind == RegionRoadKind::dirt;
      if (dirt != (pass == 1)) continue;
      if (b.pier && b.deck > h) continue;
      const double shoulder = r.half + 3, blend = r.kind == RegionRoadKind::road ? 18 : dirt ? 20 : 40;
      if (b.d > shoulder + blend) continue;
      h = h + (b.deck - 0.25 - h) * (1 - ramp(b.d, shoulder, shoulder + blend));
    }
  }
  return h;
}

RegionGround Region::ground(double x, double z) const {
  const RegionLand land = land_at_point(x, z);
  const double h = height_at(x, z);
  std::optional<double> water;
  if (sea && h < sea->level) water = sea->level;
  for (const Lake& l : lakes) {
    if (h < l.level && dhypot(x - l.x, z - l.z) < l.r * 1.5) water = l.level;
  }
  if (river && h < river->level && nearest_on(river->x, river->z, x, z).d < river->width) water = river->level;
  const double n = noise(40, x, z, 420, 3), m = noise(41, x, z, 1500, 2);
  double forest_base = 0;
  switch (land) {
    case RegionLand::forest: forest_base = 0.8; break;
    case RegionLand::hills: forest_base = 0.45; break;
    case RegionLand::mountains: forest_base = h < 380 ? 0.5 : 0.1; break;
    case RegionLand::valley: forest_base = 0.4; break;
    case RegionLand::plains: forest_base = 0.12; break;
    case RegionLand::sprawl: forest_base = 0.15; break;
    case RegionLand::farmland: forest_base = 0.06; break;
    default: break;
  }
  const double forest = water || h > 460 ? 0 : sat((forest_base + (n - 0.5) * 0.9 + (m - 0.5) * 0.5) * 1.4 - 0.2);
  const double rock = sat((h - 180) / 180) * (land == RegionLand::mountains || land == RegionLand::hills ? 1 : 0.6) + (land == RegionLand::desert && h > 12 ? 0.7 : 0);
  const double snow = sat((h - 430 - 60 * n) / 70);
  const double sand = land == RegionLand::desert ? 0.9 : !water && (sea ? h < sea->level + 2.2 : false) ? 1 : 0;
  int field = -1;
  if (land == RegionLand::farmland || (land == RegionLand::plains && m > 0.55) || (land == RegionLand::valley && h < 20)) {
    const double fy = 0.3 + m, c = dcos(fy), s = dsin(fy), u = x * c - z * s, v = x * s + z * c;
    field = to_int32(std::fabs(hash2(std::floor(u / 170), std::floor(v / 110), land_seed) * 1e6));
  }
  RegionGround out;
  out.land = land;
  out.water = water;
  out.forest = forest * (field >= 0 ? 0.15 : 1);
  out.rock = sat(rock);
  out.snow = snow;
  out.sand = sand;
  out.field = field;
  return out;
}

Region city_region(const City& city, const RegionAround* around) {
  const CitySite& site = city.site();
  const Draws D(site.seed, "region");
  Region R;
  R.seed = site.seed;
  R.site = site;
  if (around) R.places = around->places;
  R.land_seed = fnv1a32_signed(site.cell ? "world|" + site.cell->world : "city|" + site.seed);
  R.ox = site.cell ? site.cell->x * site.size : 0;
  R.oz = site.cell ? site.cell->z * site.size : 0;
  const RoadGraph& g = city.graph();
  {
    const auto& b = g.bounds;
    R.edge = js::max(js::max(-b[0], b[2]), js::max(-b[1], b[3])) + 80;
  }
  const double edge = R.edge, reach = kRegionReach;
  R.reach = reach;
  const double sprawl = sat(D.u("sprawl") * 1.25 - 0.1);
  R.sprawl = sprawl;
  const auto N = [&](double s, double x, double z, double scale, int oct = 4) { return R.noise(s, x, z, scale, oct); };

  // ---- the sectors
  const int count = 5 + static_cast<int>(std::floor(D.u("sectors") * 3));
  const double turn = D.u("turn") * kTau;
  std::vector<RegionLand> lands(idx(count), RegionLand::plains);
  std::vector<double> bearings;
  for (int i = 0; i < count; ++i) bearings.push_back(turn + (static_cast<double>(i) / count) * kTau + D.flat("jitter", i) * (kTau / count) * 0.2);
  std::set<int> taken;
  bool desert_edge = false;
  for (const SiteEdge& e : site.edges) {
    desert_edge = desert_edge || e.trait == EdgeTrait::desert;
    int bi = 0;
    double bd = kInf;
    for (int i = 0; i < count; ++i) {
      const double d = apart(bearings[idx(i)], e.bearing);
      if (d < bd && !taken.count(i)) {
        bd = d;
        bi = i;
      }
    }
    taken.insert(bi);
    lands[idx(bi)] = land_of(e.trait);
    bearings[idx(bi)] = e.bearing;
    if (e.trait == EdgeTrait::ocean && D.u("coast") < 0.6) {
      const int n = (bi + (D.u("coastSide") < 0.5 ? 1 : count - 1)) % count;
      if (!taken.count(n)) {
        taken.insert(n);
        lands[idx(n)] = RegionLand::ocean;
      }
    }
  }
  std::vector<std::pair<RegionLand, double>> open = {{RegionLand::farmland, 3}, {RegionLand::hills, 3}, {RegionLand::plains, 2}, {RegionLand::forest, 2.5}, {RegionLand::mountains, 1.2}, {RegionLand::desert, 0.4}, {RegionLand::sprawl, 5 * sprawl}, {RegionLand::ocean, desert_edge ? 0.5 : 2.6}};
  if (desert_edge) {
    open.emplace_back(RegionLand::desert, 3);
    open.emplace_back(RegionLand::plains, 1);
  }
  for (int i = 0; i < count; ++i) {
    if (taken.count(i)) continue;
    double total = 0;
    for (const auto& o : open) total += o.second;
    double u = D.u("land", i) * total;
    RegionLand pick = RegionLand::plains;
    for (const auto& [l, w] : open) {
      u -= w;
      if (u <= 0) {
        pick = l;
        break;
      }
    }
    lands[idx(i)] = pick;
  }
  for (int i = 0; i < count; ++i) {
    RegionSector s;
    s.bearing = bearings[idx(i)];
    s.land = lands[idx(i)];
    if (s.land == RegionLand::ocean && !taken.count(i)) s.shore = 700 + 1300 * D.u("shore", i);
    s.backdrop = s.land == RegionLand::ocean ? 0 : s.land == RegionLand::mountains ? 600 : D.u("backdropOn", i) < 0.72 ? 150 + 450 * D.u("backdrop", i) : 0;
    R.sectors.push_back(s);
  }

  // ---- the river
  for (const RegionSector& s : R.sectors) {
    if (s.land != RegionLand::valley) continue;
    const double b = s.bearing;
    River river;
    for (double d = edge - 200; d <= reach + 400; d += 180) {
      const double wob = (N(21, d, 0, 1400, 3) - 0.5) * js::min(900, (d - edge) * 0.5 + 60);
      const auto p = at(b, d);
      const double nx = dcos(b), nz = -dsin(b);
      river.x.push_back(p[0] + nx * wob);
      river.z.push_back(p[1] + nz * wob);
    }
    river.width = 35 + 45 * D.u("riverWidth");
    river.level = 0.2;
    R.river = std::move(river);
    break;
  }
  {
    int sea = -1;
    double nearest = kInf;
    for (int i = 0; i < count; ++i) {
      const RegionSector& s = R.sectors[idx(i)];
      if (s.land == RegionLand::ocean && !s.shore) {
        sea = i;
        break;
      }
    }
    if (sea < 0) {
      for (int i = 0; i < count; ++i) {
        const RegionSector& s = R.sectors[idx(i)];
        if (s.land == RegionLand::ocean && *s.shore < nearest) {
          nearest = *s.shore;
          sea = i;
        }
      }
    }
    if (sea >= 0) R.sea = Sea{R.sectors[idx(sea)].bearing, kSeaLevel};
  }
  const auto& sea = R.sea;
  const auto& lakes = R.lakes;
  const auto& river = R.river;
  auto& settlements = R.settlements;

  // ---- the corridors
  if (around) {
    const int cells = static_cast<int>(std::ceil(kCorridor / kCorridorCell)) + 1;
    for (const AroundRoad& road : around->roads) {
      if (road.bridge) continue;
      for (std::size_t k = 0; k < road.x.size(); k += 10) {
        const double sx = road.x[k], sz = road.z[k];
        const auto ci = static_cast<long long>(std::floor(sx / kCorridorCell)), cj = static_cast<long long>(std::floor(sz / kCorridorCell));
        for (int di = -cells; di <= cells; ++di) {
          for (int dj = -cells; dj <= cells; ++dj) {
            const double d = dhypot((static_cast<double>(ci + di) + 0.5) * kCorridorCell - sx, (static_cast<double>(cj + dj) + 0.5) * kCorridorCell - sz);
            if (d > kCorridor + kCorridorCell) continue;
            const long long kk = corridor_key(ci + di, cj + dj);
            const auto had = R.corridor.find(kk);
            if (had == R.corridor.end() || d < had->second.d) R.corridor[kk] = {sx, sz, road.y[k], d};
          }
        }
      }
    }
  }
  const auto on_place = [&](double x, double z, double pad) {
    for (const AroundPlace& p : R.places) {
      if (dhypot(x - p.x, z - p.z) < p.land + pad) return true;
    }
    return false;
  };

  // ---- lakes
  const int lake_count = static_cast<int>(std::floor(D.u("lakes") * 3.4));
  for (int k = 0, tries = 0; k < lake_count && tries < 40; ++tries) {
    const double b = D.u("lakeBearing", tries) * kTau, d = edge + 700 + D.u("lakeDist", tries) * 4200;
    const auto p = at(b, d);
    const double x = p[0], z = p[1];
    const RegionLand land = R.land_at_point(x, z);
    if (land == RegionLand::ocean || land == RegionLand::desert || land == RegionLand::mountains) continue;
    const double r = 160 + 520 * D.u("lakeSize", tries);
    bool close = false;
    for (const Lake& l : lakes) close = close || dhypot(l.x - x, l.z - z) < l.r + r + 300;
    if (close || on_place(x, z, r + kPlaceShore)) continue;
    R.lakes.push_back({x, z, r, R.base_height(x, z) - 0.4});
    k += 1;
  }
  const auto flat_at = [&](double x, double z, double span) {
    const double hs[] = {R.wet_height(x, z), R.wet_height(x + span, z), R.wet_height(x - span, z), R.wet_height(x, z + span), R.wet_height(x, z - span)};
    return max_of(hs) - min_of(hs);
  };

  // ---- the towns
  for (const AroundPlace& p : R.places) {
    Settlement s;
    s.kind = p.kind;
    s.x = p.x;
    s.z = p.z;
    s.y = kPlaceY;
    s.r = p.r;
    s.top = p.top;
    s.seed = p.seed;
    s.place = p.place;
    settlements.push_back(std::move(s));
  }
  const std::size_t place_count = R.places.size();
  const double want = static_cast<double>(place_count) + 3 + std::floor(D.u("towns") * 4) + js_round(sprawl * 3);
  for (int tries = 0; tries < 80 && static_cast<double>(settlements.size()) < want; ++tries) {
    const bool far = settlements.size() == place_count;
    const double b = D.u("townBearing", tries) * kTau, d = far ? 4800 + 3200 * D.u("farDist", tries) : edge + 900 + D.u("townDist", tries) * (reach - edge - 1400);
    const auto p = at(b, d);
    const double x = p[0], z = p[1];
    const RegionLand land = R.land_at_point(x, z);
    if (land == RegionLand::ocean || R.wet_at(x, z) || on_place(x, z, 900)) continue;
    const double back = R.backdrop_at(x, z, dhypot(x, z) - edge);
    const double y = R.wet_height(x, z) - back;
    if (y > 90 || flat_at(x, z, 250) - back * 0.2 > 30) continue;
    const double u = D.u("townKind", tries);
    const SettlementKind kind = far || (d > 5000 && u < 0.35) ? (u < 0.5 ? SettlementKind::metro : SettlementKind::city) : land == RegionLand::sprawl || u < 0.45 ? SettlementKind::town : SettlementKind::village;
    const double r = kind == SettlementKind::metro ? 600 + 400 * u : kind == SettlementKind::city ? 320 + 260 * u : kind == SettlementKind::town ? 140 + 160 * u : 60 + 70 * u;
    bool close = false;
    for (const Settlement& s : settlements) close = close || dhypot(s.x - x, s.z - z) < s.r + r + 900;
    if (close) continue;
    const double t = D.u("townTop", tries);
    const double top = kind == SettlementKind::metro ? 160 + 160 * t : kind == SettlementKind::city ? 60 + 80 * t : kind == SettlementKind::town ? 14 + 20 * t : 8;
    Settlement s;
    s.kind = kind;
    s.x = x;
    s.z = z;
    s.y = y;
    s.r = r;
    s.top = top;
    s.seed = site.seed + "|town|" + std::to_string(tries);
    settlements.push_back(std::move(s));
  }
  const double sprawl_towns = js_round(sprawl * 5);
  for (int k = 0, tries = 0; k < sprawl_towns && tries < 30; ++tries) {
    const double b = D.u("sprawlBearing", tries) * kTau, d = edge + 350 + 900 * D.u("sprawlDist", tries);
    const auto p = at(b, d);
    const double x = p[0], z = p[1];
    if (R.wet_at(x, z) || R.land_at_point(x, z) == RegionLand::ocean || flat_at(x, z, 150) > 18 || on_place(x, z, 500)) continue;
    bool close = false;
    for (const Settlement& s : settlements) close = close || dhypot(s.x - x, s.z - z) < s.r + 400;
    if (close) continue;
    Settlement s;
    s.kind = SettlementKind::town;
    s.x = x;
    s.z = z;
    s.y = R.wet_height(x, z);
    s.r = 180 + 200 * D.u("sprawlR", tries);
    s.top = 10 + 16 * D.u("sprawlTop", tries);
    s.seed = site.seed + "|sprawl|" + std::to_string(tries);
    settlements.push_back(std::move(s));
    k += 1;
  }

  // ---- the airport
  {
    bool metro = false;
    for (const Settlement& s : settlements) metro = metro || s.kind == SettlementKind::metro;
    const double tier_u = D.u("airTier") * 0.8 + sprawl * 0.35 + (metro ? 0.15 : 0);
    const int tier = tier_u < 0.35 ? 0 : tier_u < 0.8 ? 1 : 2;
    const double length = tier == 0 ? 1500 + 400 * D.u("airLen") : tier == 1 ? 2400 + 500 * D.u("airLen") : 3200 + 500 * D.u("airLen");
    struct Best {
      double x, z, yaw, score;
    };
    std::optional<Best> best;
    for (int t = 0; t < 60; ++t) {
      const double b = D.u("airB", t) * kTau, d = edge + 1300 + length * 0.4 + 3600 * D.u("airD", t);
      const auto p = at(b, d);
      const double x = p[0], z = p[1], yaw = D.u("airYaw", t) * kPi;
      const RegionLand land = R.land_at_point(x, z);
      if (land == RegionLand::ocean || R.wet_at(x, z) || on_place(x, z, length * 0.6 + 300)) continue;
      bool close = false;
      for (const Settlement& s : settlements) close = close || dhypot(s.x - x, s.z - z) < s.r + length * 0.6 + 300;
      if (close) continue;
      const double hx = (dsin(yaw) * length) / 2, hz = (dcos(yaw) * length) / 2;
      if (R.wet_at(x + hx, z + hz) || R.wet_at(x - hx, z - hz)) continue;
      std::vector<double> hs;
      for (const double k : {-1.0, -0.5, 0.0, 0.5, 1.0}) hs.push_back(R.wet_height(x + hx * k, z + hz * k) - R.backdrop_at(x + hx * k, z + hz * k, dhypot(x + hx * k, z + hz * k) - edge));
      const double score = max_of(hs) - min_of(hs) + (land == RegionLand::mountains ? 60 : land == RegionLand::hills ? 15 : 0) + max_of(hs) * 0.1;
      if (!best || score < best->score) best = Best{x, z, yaw, score};
    }
    if (!best) {
      const auto p = at(D.u("airFallback") * kTau, edge + 3000);
      best = Best{p[0], p[1], 0, 0};
    }
    const double hx = (dsin(best->yaw) * length) / 2, hz = (dcos(best->yaw) * length) / 2;
    double mean = 0;
    for (const double k : {-1.0, 0.0, 1.0}) mean = mean + (R.wet_height(best->x + hx * k, best->z + hz * k) - R.backdrop_at(best->x + hx * k, best->z + hz * k, dhypot(best->x + hx * k, best->z + hz * k) - edge)) / 3;
    const double y = js::max(sea ? sea->level + 3 : 0.5, mean);
    R.airport = {best->x, best->z, y, best->yaw, length, tier == 2 ? 2 : 1, tier == 2 ? 380.0 : 0.0, tier};
    R.has_airport = true;
  }
  const Airport port = R.airport;
  const auto past = [&](double x, double z) { return js::max(std::fabs(x), std::fabs(z)) - edge; };
  const double port_c = dcos(port.yaw), port_s = dsin(port.yaw);
  const auto air_out = [&](double x, double z) {
    const double dx = x - port.x, dz = z - port.z;
    const double along = std::fabs(dx * port_s + dz * port_c), across = dx * port_c - dz * port_s, w0 = -260 - port.spacing, w1 = 520;
    return js::max(js::max(along - port.length / 2 - 250, across < w0 ? w0 - across : across > w1 ? across - w1 : 0), 0);
  };
  const auto in_venue = [&](double x, double z, double pad) {
    for (const Venue& v : R.venues) {
      const double c = dcos(v.yaw), s = dsin(v.yaw), r = dhypot(v.hw, v.hd), dx = x - v.x, dz = z - v.z;
      if (std::fabs(dx) > r + pad || std::fabs(dz) > r + pad) continue;
      if (std::fabs(c * dx - s * dz) < v.hw + pad && std::fabs(s * dx + c * dz) < v.hd + pad) return true;
    }
    return false;
  };

  // ---- roads
  std::vector<Line> lines0;
  auto& exits = R.exits;
  const auto route = [&](RegionRoadKind kind, double x0, double z0, double x1, double z1, double half, double s) -> Line& {
    const double len = dhypot(x1 - x0, z1 - z0);
    const int steps = static_cast<int>(js::max(2, std::ceil(len / 20)));
    const double nx = -(z1 - z0) / len, nz = (x1 - x0) / len, amp = js::min(len * 0.12, 700);
    Line l;
    l.kind = kind;
    l.half = half;
    for (int i = 0; i <= steps; ++i) {
      const double t = static_cast<double>(i) / steps, bend = dsin(t * kPi) * (N(30 + s, t * 3000, s * 97, 1200, 2) - 0.5) * 2 * amp;
      l.xs.push_back(x0 + (x1 - x0) * t + nx * bend);
      l.zs.push_back(z0 + (z1 - z0) * t + nz * bend);
    }
    lines0.push_back(std::move(l));
    return lines0.back();
  };
  const auto from_edge = [&](double b) { return at(b, edge - 30); };
  std::vector<Settlement> big;
  for (const Settlement& s : settlements) {
    if (!s.place && (s.kind == SettlementKind::metro || s.kind == SettlementKind::city)) big.push_back(s);
  }
  std::map<int, int> deg;
  for (const RoadEdge& e : g.edges) {
    deg[e.a] += 1;
    deg[e.b] += 1;
  }
  std::vector<Spur> spurs;
  for (const RoadEdge& e : g.edges) {
    if (e.cls != RoadClass::freeway || !(deg[e.b] == 1 || deg[e.a] == 1)) continue;
    const int end = deg[e.b] == 1 ? e.b : e.a;
    for (const RoadNode& n : g.nodes) {
      if (n.id == end) {
        spurs.push_back({n.x, n.z, bearing_of(n.x, n.z)});
        break;
      }
    }
  }
  if (around) {
    for (const AroundRoad& r : around->roads) {
      const int n = static_cast<int>(r.x.size());
      Line l;
      l.kind = RegionRoadKind::freeway;
      l.half = 12;
      std::vector<double> ys;
      for (int i = 0; i < n; i += 20) {
        l.xs.push_back(r.x[idx(i)]);
        l.zs.push_back(r.z[idx(i)]);
        ys.push_back(r.y[idx(i)]);
      }
      if ((n - 1) % 20) {
        l.xs.push_back(r.x[idx(n - 1)]);
        l.zs.push_back(r.z[idx(n - 1)]);
        ys.push_back(r.y[idx(n - 1)]);
      }
      if (r.portal >= 0) {
        int best = -1;
        double bd = 40;
        for (std::size_t k = 0; k < spurs.size(); ++k) {
          const double d = dhypot(spurs[k].x - l.xs[0], spurs[k].z - l.zs[0]);
          if (!spurs[k].used && d < bd) {
            bd = d;
            best = static_cast<int>(k);
          }
        }
        if (best >= 0) spurs[idx(best)].used = true;
        exits.push_back(bearing_of(l.xs[0], l.zs[0]));
      }
      l.ys = std::move(ys);
      l.link = RegionLink{r.link, 0, r.portal};
      lines0.push_back(std::move(l));
    }
  }
  for (std::size_t i = 0; i < big.size(); ++i) {
    const Settlement& s = big[i];
    const double b = bearing_of(s.x, s.z);
    int best = -1;
    double bd = 1.3;
    for (std::size_t k = 0; k < spurs.size(); ++k) {
      const double d = apart(spurs[k].b, b);
      if (!spurs[k].used && d < bd) {
        bd = d;
        best = static_cast<int>(k);
      }
    }
    Spur* from = best >= 0 ? &spurs[idx(best)] : nullptr;
    if (from) from->used = true;
    const auto p = from ? std::array<double, 2>{from->x, from->z} : from_edge(b);
    exits.push_back(from ? from->b : b);
    route(RegionRoadKind::freeway, p[0], p[1], s.x, s.z, 12, static_cast<double>(i));
  }
  {
    int k = 0;
    for (const Spur& sp : spurs) {
      if (sp.used) continue;
      const auto f = at(sp.b + D.flat("spurBend", k) * 0.35, reach + 300);
      exits.push_back(sp.b);
      route(RegionRoadKind::freeway, sp.x, sp.z, f[0], f[1], 12, 30 + k);
      k += 1;
    }
  }
  const int outs = !spurs.empty() ? 0 : 1 + (D.u("outs") < 0.5 ? 1 : 0);
  for (int k = 0, tries = 0; k < outs && tries < 20; ++tries) {
    const double b = D.u("outBearing", tries) * kTau;
    bool close = false;
    for (const double e : exits) close = close || apart(e, b) < 0.7;
    if (close) continue;
    const auto f = at(b, reach + 300);
    if (R.land_at_point(f[0] * 0.4, f[1] * 0.4) == RegionLand::ocean) continue;
    exits.push_back(b);
    const auto p = from_edge(b);
    route(RegionRoadKind::freeway, p[0], p[1], f[0], f[1], 12, 10 + k);
    k += 1;
  }

  // ---- the industrial town
  std::optional<Settlement> industry;
  struct Through {
    double x, z, dx, dz;
  };
  std::optional<Through> through;
  {
    const Draws ID(site.seed, "industry");
    if (ID.u("has") < 0.55) {
      const double r = 200 + 140 * ID.u("r");
      const auto ok = [&](double x, double z) {
        if (past(x, z) < 500 || past(x, z) > 2300 || R.land_at_point(x, z) == RegionLand::ocean || R.wet_at(x, z)) return false;
        for (int k = 0; k < 6; ++k) {
          if (R.wet_at(x + dsin((k * kTau) / 6) * r * 1.2, z + dcos((k * kTau) / 6) * r * 1.2)) return false;
        }
        if (!(flat_at(x, z, r) < 16)) return false;
        for (const Settlement& s : settlements) {
          if (!(dhypot(s.x - x, s.z - z) > s.r + r + 500)) return false;
        }
        return air_out(x, z) > r * 2.2 + 150;
      };
      const auto works = [&](double x, double z) {
        Settlement s;
        s.kind = SettlementKind::industrial;
        s.x = x;
        s.z = z;
        s.y = R.wet_height(x, z);
        s.r = r;
        s.top = 18 + 14 * ID.u("top");
        s.seed = site.seed + "|industry";
        return s;
      };
      std::vector<std::size_t> fws;
      for (std::size_t i = 0; i < lines0.size(); ++i) {
        if (lines0[i].kind == RegionRoadKind::freeway && !lines0[i].link) fws.push_back(i);
      }
      for (int t = 0; t < 48 && !industry && !fws.empty(); ++t) {
        const Line& l = lines0[fws[static_cast<std::size_t>(std::floor(ID.u("fw", t) * static_cast<double>(fws.size())))]];
        const int i = 2 + static_cast<int>(std::floor(ID.u("fwI", t) * (static_cast<double>(l.xs.size()) - 4)));
        const double x = l.xs[idx(i)], z = l.zs[idx(i)];
        if (!ok(x, z)) continue;
        industry = works(x, z);
        const double dx = l.xs[idx(i + 1)] - l.xs[idx(i - 1)], dz = l.zs[idx(i + 1)] - l.zs[idx(i - 1)], dl = or_one(dhypot(dx, dz));
        through = Through{x, z, dx / dl, dz / dl};
      }
      for (int t = 0; t < 48 && !industry; ++t) {
        const double b = ID.u("b", t) * kTau;
        const auto p = at(b, edge + 700 + 1500 * ID.u("d", t));
        const double x = p[0], z = p[1];
        if (!ok(x, z)) continue;
        industry = works(x, z);
        const auto e = from_edge(b);
        const double dl = or_one(dhypot(x - e[0], z - e[1])), dx = (x - e[0]) / dl, dz = (z - e[1]) / dl;
        route(RegionRoadKind::road, e[0], e[1], x, z, 4.2, 90);
        route(RegionRoadKind::road, x, z, x + dx * 1800 + dz * 400 * ID.flat("on"), z + dz * 1800 - dx * 400 * ID.flat("on"), 4.2, 91);
        through = Through{x, z, dx, dz};
      }
      if (industry) settlements.push_back(*industry);
    }
  }
  R.industry = industry;
  const auto nearest_freeway = [&](double x, double z, double& bx, double& bz, double& bd) {
    for (const Line& l : lines0) {
      if (l.kind != RegionRoadKind::freeway) continue;
      const Near n = nearest_on(l.xs, l.zs, x, z);
      if (n.d < bd && n.i > 10) {
        bd = n.d;
        bx = l.xs[idx(n.i)];
        bz = l.zs[idx(n.i)];
      }
    }
  };
  {
    int i = 0;
    for (const Settlement& s : settlements) {
      if (s.kind != SettlementKind::town && s.kind != SettlementKind::village) continue;
      double bx = 0, bz = 0, bd = kInf;
      nearest_freeway(s.x, s.z, bx, bz, bd);
      const auto e = from_edge(bearing_of(s.x, s.z));
      if (dhypot(s.x - e[0], s.z - e[1]) < bd) {
        bx = e[0];
        bz = e[1];
      }
      route(RegionRoadKind::road, bx, bz, s.x, s.z, 4.2, 20 + i);
      i += 1;
    }
  }
  {
    const double tx = port.x + port_c * 380, tz = port.z - port_s * 380;
    double bx = 0, bz = 0, bd = kInf;
    nearest_freeway(tx, tz, bx, bz, bd);
    const auto e = from_edge(bearing_of(tx, tz));
    if (dhypot(tx - e[0], tz - e[1]) < bd) {
      bx = e[0];
      bz = e[1];
    }
    route(RegionRoadKind::road, bx, bz, tx, tz, 7.5, 60);
  }
  if (!big.empty() && D.u("rail") < 0.6) {
    const Settlement& s = big[0];
    const double b = bearing_of(s.x, s.z) + 0.35 * (D.u("railSide") < 0.5 ? -1 : 1);
    const auto p = from_edge(b);
    route(RegionRoadKind::rail, p[0], p[1], s.x + dcos(b) * 120, s.z - dsin(b) * 120, 4, 40);
  }
  if (industry && through) {
    const Line* rail = nullptr;
    for (const Line& l : lines0) {
      if (l.kind == RegionRoadKind::rail) {
        rail = &l;
        break;
      }
    }
    const double nx = -through->dz, nz = through->dx, off = industry->r * 0.45, sx = industry->x + nx * off, sz = industry->z + nz * off;
    std::optional<Near> n;
    if (rail) n = nearest_on(rail->xs, rail->zs, industry->x, industry->z);
    if (rail && n->d < 3000 && n->i > 3) {
      const double x0 = rail->xs[idx(n->i)], z0 = rail->zs[idx(n->i)];
      route(RegionRoadKind::rail, x0, z0, sx, sz, 4, 92);
    } else {
      route(RegionRoadKind::rail, sx - through->dx * industry->r * 0.9, sz - through->dz * industry->r * 0.9, sx + through->dx * industry->r * 0.9, sz + through->dz * industry->r * 0.9, 4, 93);
    }
  }

  // ---- the venues
  {
    const Draws VD(site.seed, "venues");
    static constexpr VenueKind kKinds[] = {VenueKind::dirt, VenueKind::drift, VenueKind::derby};
    static constexpr VenueSurface kSurfaces[] = {VenueSurface::dirt, VenueSurface::tarmac, VenueSurface::mud};
    for (int k = 0; k < 3; ++k) {
      const VenueKind kind = kKinds[k];
      const std::string name(name_of(kind));
      const auto box_of = venue_box(kind);
      const double hw = box_of[0], hd = box_of[1], Rr = dhypot(hw, hd);
      const auto frame = [](double x, double z, double yaw, double a, double b) -> std::array<double, 2> { return {x + dcos(yaw) * a + dsin(yaw) * b, z - dsin(yaw) * a + dcos(yaw) * b}; };
      struct Best {
        double x, z, yaw, score, y;
      };
      std::optional<Best> best;
      const bool by_works = industry.has_value() && kind != VenueKind::derby && VD.u(name + "Works") < 0.75;
      for (const bool strict : {true, false}) {
        for (int t = 0; t < 48 + (by_works ? 24 : 0); ++t) {
          const int w = by_works && t >= 48 ? t - 48 : -1;
          const double b = VD.u(name + "B", t) * kTau, d = edge + 400 + Rr * 0.7 + (2100 - Rr * 0.7) * VD.u(name + "D", t), yaw = VD.u(name + "Yaw", t) * kPi;
          std::array<double, 2> p;
          if (w >= 0) {
            const double a = VD.u(name + "WA", w) * kTau, o = industry->r + Rr * 0.9 + 40 + 260 * VD.u(name + "WD", w);
            p = {industry->x + dsin(a) * o, industry->z + dcos(a) * o};
          } else {
            p = at(b, d);
          }
          const double x = p[0], z = p[1];
          if (past(x, z) > 2500) continue;
          std::vector<std::array<double, 2>> box;
          for (const double a : {-1.0, -0.5, 0.0, 0.5, 1.0}) {
            for (const double c : {-1.0, -0.5, 0.0, 0.5, 1.0}) box.push_back(frame(x, z, yaw, a * (hw + 30), c * (hd + 30)));
          }
          bool skip = false;
          for (const auto& q : box) skip = skip || past(q[0], q[1]) < 400;
          if (skip) continue;
          if (R.land_at_point(x, z) == RegionLand::ocean) continue;
          for (std::size_t i = 0; i < box.size() && !skip; i += 2) skip = R.wet_at(box[i][0], box[i][1]);
          if (skip) continue;
          for (const Venue& v : R.venues) skip = skip || dhypot(v.x - x, v.z - z) < dhypot(v.hw, v.hd) + Rr + 150;
          if (skip) continue;
          if (strict) {
            for (const Settlement& s : settlements) skip = skip || dhypot(s.x - x, s.z - z) < (s.kind == SettlementKind::industrial ? s.r * 1.05 + Rr + 30 : s.r * 1.6 + Rr + 100);
            if (skip || air_out(x, z) < Rr + 200) continue;
            for (const Line& l : lines0) skip = skip || nearest_on(l.xs, l.zs, x, z).d < Rr + l.half + 80;
            if (skip) continue;
          }
          std::vector<double> hs;
          double sum = 0;
          for (const auto& q : box) {
            hs.push_back(R.settled_height(q[0], q[1]) - R.backdrop_at(q[0], q[1], dhypot(q[0], q[1]) - edge));
            sum = sum + hs.back();
          }
          const RegionLand land = R.land_at_point(x, z);
          const double score = max_of(hs) - min_of(hs) + (land == RegionLand::mountains ? 40 : land == RegionLand::hills ? 8 : 0) + past(x, z) * 0.003 - (w >= 0 ? 12 : 0);
          if (!best || score < best->score) best = Best{x, z, yaw, score, sum / static_cast<double>(hs.size())};
        }
        if (best) break;
      }
      if (!best) {
        const double b = (sea ? sea->bearing + kPi : 0) + (k - 1) * 0.6;
        const auto p = at(b, edge * 1.42 + 400 + Rr);
        best = Best{p[0], p[1], 0, 0, R.wet_height(p[0], p[1])};
      }
      const double x = best->x, z = best->z, yaw = best->yaw, y = js::max(sea ? sea->level + 3 : 0.5, best->y);
      const VenueLayout layout = venue_layout(kind, Draws(site.seed, "venue|" + name));
      struct Target {
        double x, z, d;
      };
      std::vector<Target> targets;
      for (const Line& l : lines0) {
        if (l.kind == RegionRoadKind::rail || l.access) continue;
        const Near n = nearest_on(l.xs, l.zs, x, z);
        if (l.kind == RegionRoadKind::road || n.i > 10) targets.push_back({l.xs[idx(n.i)], l.zs[idx(n.i)], n.d});
      }
      {
        const auto e = from_edge(bearing_of(x, z));
        targets.push_back({e[0], e[1], dhypot(e[0] - x, e[1] - z)});
      }
      std::stable_sort(targets.begin(), targets.end(), [](const Target& p, const Target& q) { return p.d < q.d; });
      const std::array<double, 2> sides[] = {frame(x, z, yaw, hw, 0), frame(x, z, yaw, -hw, 0), frame(x, z, yaw, 0, hd), frame(x, z, yaw, 0, -hd)};
      const auto side_for = [&](const Target& tg) {
        std::array<double, 2> m = sides[0];
        for (int i = 1; i < 4; ++i) {
          if (dhypot(sides[i][0] - tg.x, sides[i][1] - tg.z) < dhypot(m[0] - tg.x, m[1] - tg.z)) m = sides[i];
        }
        return m;
      };
      const auto off_venues = [&](const Line& l, double gx, double gz) {
        for (std::size_t i = 0; i < l.xs.size(); ++i) {
          const double px = l.xs[i], pz = l.zs[i];
          for (const Venue& v : R.venues) {
            const auto q = venue_local(v.x, v.z, v.yaw, px, pz);
            if (!(std::fabs(q[0]) > v.hw + 12 || std::fabs(q[1]) > v.hd + 12)) return false;
          }
          if (dhypot(px - gx, pz - gz) < 30) continue;
          const auto q = venue_local(x, z, yaw, px, pz);
          if (!(std::fabs(q[0]) > hw + 12 || std::fabs(q[1]) > hd + 12)) return false;
        }
        return true;
      };
      std::optional<std::array<double, 2>> gate;
      for (int t = 0; t < std::min(6, static_cast<int>(targets.size())) && !gate; ++t) {
        const Target& tg = targets[idx(t)];
        const auto q = side_for(tg);
        for (int b = 0; b < 3; ++b) {
          Line& line = route(RegionRoadKind::road, tg.x, tg.z, q[0], q[1], 4.2, 70 + k + b * 10);
          if (off_venues(line, q[0], q[1])) {
            line.access = true;
            gate = q;
            break;
          }
          lines0.pop_back();
        }
      }
      if (!gate) {
        const Target& tg = targets[0];
        const auto q = side_for(tg);
        route(RegionRoadKind::road, tg.x, tg.z, q[0], q[1], 4.2, 70 + k).access = true;
        gate = q;
      }
      Venue v;
      v.kind = kind;
      v.seed = site.seed + "|venue|" + name;
      v.x = x;
      v.z = z;
      v.y = y;
      v.yaw = yaw;
      v.hw = hw;
      v.hd = hd;
      v.surface = kSurfaces[k];
      v.gate = {(*gate)[0], (*gate)[1], datan2(x - (*gate)[0], z - (*gate)[1])};
      for (const VenueLayoutCourse& c : layout.courses) v.courses.push_back(place_course(c.name, c.surface, c.local, x, z, yaw));
      v.bowl = layout.bowl;
      R.venues.push_back(std::move(v));
    }
  }

  // ---- obstacles
  std::vector<Obstacle> obstacles;
  for (const Settlement& s : settlements) obstacles.push_back({s.x, s.z, s.r + 120});
  for (const Venue& v : R.venues) obstacles.push_back({v.x, v.z, dhypot(v.hw, v.hd) + 50});
  {
    const double ax = port_s, az = port_c, cx = port_c, cz = -port_s, mid = 130 - port.spacing / 2, half = port.length / 2 + 250;
    for (double a = -half; a <= half + 1; a += 300) obstacles.push_back({port.x + ax * a + cx * mid, port.z + az * a + cz * mid, 490 + port.spacing / 2});
  }
  const auto push_out = [&](std::vector<double>& xs, std::vector<double>& zs, int keep, double pad) {
    const int n = static_cast<int>(xs.size());
    for (int it = 0; it < 4; ++it) {
      for (int i = keep; i < n - keep; ++i) {
        for (const Obstacle& o : obstacles) {
          const double d = dhypot(xs[idx(i)] - o.x, zs[idx(i)] - o.z), r = o.r + pad;
          if (d < r) {
            const double k = (r + 1) / or_one(d);
            xs[idx(i)] = o.x + (xs[idx(i)] - o.x) * k;
            zs[idx(i)] = o.z + (zs[idx(i)] - o.z) * k;
          }
        }
      }
    }
  };
  const auto in_obstacle = [&](double x, double z, double pad) {
    for (const Settlement& s : settlements) {
      if (dhypot(s.x - x, s.z - z) < s.r + pad) return true;
    }
    return in_venue(x, z, pad) || air_out(x, z) < pad;
  };
  const auto sea_or_lake = [&](double x, double z) {
    if (sea && R.base_height(x, z) < sea->level + 0.5) return true;
    for (const Lake& l : lakes) {
      if (dhypot(x - l.x, z - l.z) < R.lake_r(l, x, z) + 15) return true;
    }
    return false;
  };

  // ---- the rally stage
  const Draws RD(site.seed, "rally");
  struct Stage {
    std::vector<double> x, z;
  };
  std::optional<Stage> stage;
  {
    struct End {
      double x, z;
    };
    std::vector<End> ends;
    for (const Line& l : lines0) {
      if (l.kind != RegionRoadKind::road && l.kind != RegionRoadKind::freeway) continue;
      for (std::size_t i = 2; i + 2 < l.xs.size(); i += 4) {
        const double x = l.xs[i], z = l.zs[i];
        if (past(x, z) < 250 || past(x, z) > 5200 || R.wet_at(x, z) || in_obstacle(x, z, 150)) continue;
        ends.push_back({x, z});
      }
    }
    const auto wild = [](RegionLand l) { return l == RegionLand::forest || l == RegionLand::hills || l == RegionLand::farmland || l == RegionLand::valley || l == RegionLand::plains || l == RegionLand::mountains; };
    std::optional<Stage> fallback;
    for (int t = 0; t < 60 && !stage && ends.size() > 1; ++t) {
      const End S = ends[static_cast<std::size_t>(std::floor(RD.u("s", t) * static_cast<double>(ends.size())))];
      std::vector<End> far;
      for (const End& e : ends) {
        const double d = dhypot(e.x - S.x, e.z - S.z);
        if (d > 2800 && d < 6000) far.push_back(e);
      }
      if (far.empty()) continue;
      const End E = far[static_cast<std::size_t>(std::floor(RD.u("e", t) * static_cast<double>(far.size())))];
      RallyControls c = rally_controls(RD, t, S.x, S.z, E.x, E.z);
      push_out(c.xs, c.zs, 1, 60);
      bool rough = false;
      const int cn = static_cast<int>(c.xs.size());
      for (int k = 0; k + 1 < cn && !rough; ++k) {
        const double L = dhypot(c.xs[idx(k + 1)] - c.xs[idx(k)], c.zs[idx(k + 1)] - c.zs[idx(k)]);
        const int m = static_cast<int>(js::max(1, std::ceil(L / 40)));
        for (int q = 0; q < m && !rough; ++q) {
          const double px = c.xs[idx(k)] + ((c.xs[idx(k + 1)] - c.xs[idx(k)]) * q) / m, pz = c.zs[idx(k)] + ((c.zs[idx(k + 1)] - c.zs[idx(k)]) * q) / m;
          if ((k > 0 && k < cn - 2 && in_obstacle(px, pz, 10)) || sea_or_lake(px, pz)) rough = true;
        }
      }
      if (rough) continue;
      Fillet p = fillet_path(c.xs, c.zs, c.rs);
      const int n = p.length;
      bool bad = false;
      int wild_n = 0, all = 0;
      for (int i = 0; i < n && !bad; i += 6) {
        const bool near_end = i < 60 || i > n - 60;
        if ((!near_end && in_obstacle(p.x[idx(i)], p.z[idx(i)], 30)) || sea_or_lake(p.x[idx(i)], p.z[idx(i)])) bad = true;
        if (i % 120 == 0) {
          all += 1;
          if (wild(R.land_at_point(p.x[idx(i)], p.z[idx(i)]))) wild_n += 1;
        }
      }
      if (!fallback && !bad) fallback = Stage{p.x, p.z};
      if (bad || p.rmin < 9 || wild_n < all * 0.5 || nears_self(p.x, p.z, 14, 70, 6)) continue;
      stage = Stage{std::move(p.x), std::move(p.z)};
    }
    if (!stage) stage = fallback;
    if (!stage) {
      const double b = sea ? sea->bearing + kPi : RD.u("fb") * kTau;
      const auto p0 = from_edge(b), p1 = at(b + 0.4, edge + 4200);
      RallyControls c = rally_controls(RD, 99, p0[0], p0[1], p1[0], p1[1]);
      push_out(c.xs, c.zs, 1, 60);
      Fillet p = fillet_path(c.xs, c.zs, c.rs);
      stage = Stage{std::move(p.x), std::move(p.z)};
    }
    Line l;
    l.kind = RegionRoadKind::dirt;
    l.half = 4;
    for (std::size_t i = 0; i < stage->x.size(); i += 5) {
      l.xs.push_back(stage->x[i]);
      l.zs.push_back(stage->z[i]);
    }
    if ((stage->x.size() - 1) % 5) {
      l.xs.push_back(stage->x.back());
      l.zs.push_back(stage->z.back());
    }
    lines0.push_back(std::move(l));
  }
  const int stage_road = static_cast<int>(lines0.size()) - 1;
  const auto ford = [&](double x, double z) { return river.has_value() && nearest_on(river->x, river->z, x, z).d < river->width / 2 + 4; };

  // ---- decks
  const auto deck_of = [&](const Line& l, int id, const std::function<double(double, double)>& base) {
    const int n = static_cast<int>(l.xs.size());
    std::vector<double> ground(idx(n)), y(idx(n));
    std::vector<std::uint8_t> pier(idx(n)), fords(idx(n));
    const bool dirt = l.kind == RegionRoadKind::dirt;
    RegionRoad out;
    out.kind = l.kind;
    out.x = l.xs;
    out.z = l.zs;
    out.half = l.half;
    if (l.ys) {
      for (int i = 0; i < n; ++i) {
        y[idx(i)] = (*l.ys)[idx(i)];
        if (y[idx(i)] - R.settled_height(l.xs[idx(i)], l.zs[idx(i)]) > 5 || R.wet_at(l.xs[idx(i)], l.zs[idx(i)])) pier[idx(i)] = 1;
        R.add_bucket(l.xs[idx(i)], l.zs[idx(i)], id, i);
      }
      out.y = std::move(y);
      out.pier = std::move(pier);
      return out;
    }
    for (int i = 0; i < n; ++i) {
      double h = base(l.xs[idx(i)], l.zs[idx(i)]);
      if (dirt) {
        if (ford(l.xs[idx(i)], l.zs[idx(i)])) {
          fords[idx(i)] = 1;
          h = js::min(h, river->level - 0.1);
        }
      } else if (R.wet_at(l.xs[idx(i)], l.zs[idx(i)])) {
        h = js::max(h, (sea ? sea->level : 0) + 9);
        for (const Lake& k : lakes) h = js::max(h, k.level + 9);
        h = js::max(h, river ? river->level + 9 : -kInf);
      }
      ground[idx(i)] = h;
    }
    const int win = dirt ? 8 : l.kind == RegionRoadKind::road ? 6 : 12;
    const double grade = dirt ? 0.15 * 5 : (l.kind == RegionRoadKind::rail ? 0.02 : l.kind == RegionRoadKind::freeway ? 0.045 : 0.08) * 20;
    for (int i = 0; i < n; ++i) {
      double s = 0, c = 0;
      for (int k = std::max(0, i - win); k <= std::min(n - 1, i + win); ++k) {
        s += ground[idx(k)];
        c += 1;
      }
      y[idx(i)] = s / c;
    }
    for (int i = 1; i < n; ++i) y[idx(i)] = js::min(js::max(y[idx(i)], y[idx(i - 1)] - grade), y[idx(i - 1)] + grade);
    for (int i = n - 2; i >= 0; --i) y[idx(i)] = js::min(js::max(y[idx(i)], y[idx(i + 1)] - grade), y[idx(i + 1)] + grade);
    if (dirt) {
      for (int i = 0; i < n; ++i) {
        if (fords[idx(i)]) y[idx(i)] = js::min(y[idx(i)], river->level - 0.1);
      }
    }
    for (int i = 0; i < n; ++i) {
      if (!dirt && (y[idx(i)] - R.settled_height(l.xs[idx(i)], l.zs[idx(i)]) > 5 || R.wet_at(l.xs[idx(i)], l.zs[idx(i)]))) pier[idx(i)] = 1;
      R.add_bucket(l.xs[idx(i)], l.zs[idx(i)], id, i);
    }
    out.y = std::move(y);
    out.pier = std::move(pier);
    return out;
  };
  for (int id = 0; id < stage_road; ++id) {
    RegionRoad road = deck_of(lines0[idx(id)], id, [&](double x, double z) { return R.settled_height(x, z); });
    R.roads.push_back(std::move(road));
  }
  {
    RegionRoad road = deck_of(lines0[idx(stage_road)], stage_road, [&](double x, double z) { return R.height_at(x, z); });
    R.roads.push_back(std::move(road));
  }
  const auto& roads = R.roads;

  // ---- sites
  auto& sites = R.sites;
  const auto place = [&](SiteKind kind, double x, double z, double yaw, double size, const std::string& tag) {
    RegionSite s;
    s.kind = kind;
    s.x = x;
    s.z = z;
    s.y = R.height_at(x, z);
    s.yaw = yaw;
    s.size = size;
    s.seed = site.seed + "|" + std::string(name_of(kind)) + "|" + tag;
    sites.push_back(std::move(s));
  };
  const auto clear = [&](double x, double z, double r) {
    if (!(dhypot(x, z) > edge + r * 0.6) || R.wet_at(x, z)) return false;
    for (const Venue& v : R.venues) {
      if (!(dhypot(v.x - x, v.z - z) > dhypot(v.hw, v.hd) + r)) return false;
    }
    for (const Settlement& s : settlements) {
      if (!(dhypot(s.x - x, s.z - z) > s.r + r)) return false;
    }
    for (const RegionSite& q : sites) {
      if (!(dhypot(q.x - x, q.z - z) > q.size * 0.6 + r)) return false;
    }
    for (const RegionRoad& rd : roads) {
      if (!(nearest_on(rd.x, rd.z, x, z).d > rd.half + r * 0.5 + 10)) return false;
    }
    return true;
  };
  using Ok = std::function<bool(double, double)>;
  const auto find_spot = [&](const std::string& tag, double from, double to, double r, const Ok& ok) -> std::optional<std::array<double, 2>> {
    for (int t = 0; t < 40; ++t) {
      const double b = D.u(tag + "B", t) * kTau, d = from + (to - from) * D.u(tag + "D", t);
      const auto p = at(b, d);
      if (clear(p[0], p[1], r) && ok(p[0], p[1])) return p;
    }
    return std::nullopt;
  };
  const auto open_land = [&](std::initializer_list<RegionLand> ls) -> Ok {
    std::vector<RegionLand> list(ls);
    return [&R, list](double x, double z) { return std::find(list.begin(), list.end(), R.land_at_point(x, z)) != list.end(); };
  };
  struct Node {
    double x, z;
  };
  std::vector<Node> grid;
  std::array<double, 2> i_centre;
  {
    const CityPlan& plan = *city.plan;
    std::set<int> industrial_blocks;
    for (const Lot& l : city.lots) {
      if (plan.districts[idx(l.district)].kind == DistrictKind::industrial) industrial_blocks.insert(l.block);
    }
    std::vector<const Block*> industrial;
    for (const Block& b : plan.blocks) {
      if (industrial_blocks.count(b.id)) industrial.push_back(&b);
    }
    if (!industrial.empty()) {
      i_centre = {0, 0};
      const double n = static_cast<double>(industrial.size());
      for (const Block* b : industrial) {
        const auto c = block_centre(*b);
        i_centre[0] = i_centre[0] + c[0] / n;
        i_centre[1] = i_centre[1] + c[1] / n;
      }
    } else {
      i_centre = at(D.u("plantBearing") * kTau, 1);
    }
  }
  const double plant_b = bearing_of(or_one(i_centre[0]), i_centre[1]);
  const auto pylons = [&](std::span<const double> xs, std::span<const double> zs, double every, LineKind kind, bool feed) {
    RegionLine line;
    line.kind = kind;
    line.feed = feed;
    double run = 0;
    const auto ok = [&](double x, double z) {
      if (in_venue(x, z, 20) || !(air_out(x, z) > 20) || R.wet_at(x, z)) return false;
      for (const Settlement& s : settlements) {
        if (!(dhypot(s.x - x, s.z - z) > s.r * 0.95)) return false;
      }
      return true;
    };
    for (std::size_t i = 0; i + 1 < xs.size(); ++i) {
      const double seg = dhypot(xs[i + 1] - xs[i], zs[i + 1] - zs[i]);
      while (run <= seg) {
        const double t = run / or_one(seg), x = xs[i] + (xs[i + 1] - xs[i]) * t, z = zs[i] + (zs[i + 1] - zs[i]) * t;
        if (ok(x, z)) {
          line.x.push_back(x);
          line.z.push_back(z);
          line.y.push_back(R.height_at(x, z));
        }
        run += every;
      }
      run -= seg;
    }
    if (line.x.size() > 1) (kind == LineKind::pipe ? R.pipes : R.lines).push_back(std::move(line));
  };
  struct Course {
    std::vector<double> xs, zs;
  };
  const auto survey = [&](double ax, double az, double bx, double bz, int tag) {
    const double L = dhypot(bx - ax, bz - az);
    Course c;
    for (const RegionRoad& r : roads) {
      if (r.kind == RegionRoadKind::rail || r.kind == RegionRoadKind::dirt) continue;
      const Near na = nearest_on(r.x, r.z, ax, az), nb = nearest_on(r.x, r.z, bx, bz);
      const double span = std::abs(nb.i - na.i) * 20.0;
      if (na.d > 450 || nb.d > 450 || span < L * 0.5 || span > L * 1.7) continue;
      const double side = D.u("lineSide", tag) < 0.5 ? -1 : 1;
      const int step = na.i < nb.i ? 4 : -4, last = static_cast<int>(r.x.size()) - 1;
      c.xs = {ax};
      c.zs = {az};
      for (int i = na.i; step > 0 ? i < nb.i : i > nb.i; i += step) {
        const int j = std::min(last, i + 1), p = std::max(0, j - 1);
        const double dx = r.x[idx(j)] - r.x[idx(p)], dz = r.z[idx(j)] - r.z[idx(p)], l = or_one(dhypot(dx, dz));
        c.xs.push_back(r.x[idx(i)] + (dz / l) * side * 60);
        c.zs.push_back(r.z[idx(i)] - (dx / l) * side * 60);
      }
      c.xs.push_back(bx);
      c.zs.push_back(bz);
      break;
    }
    if (c.xs.empty()) {
      const int k = static_cast<int>(js::max(4, std::ceil(L / 250)));
      const double bow = D.flat("lineBow", tag) * js::min(400, L * 0.12), nx = -(bz - az) / or_one(L), nz = (bx - ax) / or_one(L);
      for (int i = 0; i <= k; ++i) {
        const double t = static_cast<double>(i) / k, s2 = dsin(t * kPi) * bow;
        c.xs.push_back(ax + (bx - ax) * t + nx * s2);
        c.zs.push_back(az + (bz - az) * t + nz * s2);
      }
    }
    push_out(c.xs, c.zs, 1, 40);
    return c;
  };
  if (D.u("plant") < 0.8) {
    for (int t = 0; t < 30; ++t) {
      const double b = plant_b + D.flat("plantB", t) * 0.8, d = edge + 900 + 1800 * D.u("plantD", t);
      const auto p = at(b, d);
      const double x = p[0], z = p[1];
      if (!clear(x, z, 260) || flat_at(x, z, 200) > 14) continue;
      place(SiteKind::powerplant, x, z, D.u("plantYaw") * kTau, 380, "main");
      const auto e = at(b + 0.15, edge + 40);
      const double ex = e[0], ez = e[1], mx = (x + ex) / 2 + dcos(b) * 300, mz = (z + ez) / 2 - dsin(b) * 300;
      std::vector<double> xs, zs;
      for (int k = 0; k <= 20; ++k) {
        const double u = k / 20.0, a = (1 - u) * (1 - u), c = 2 * u * (1 - u), e2 = u * u;
        xs.push_back(a * x + c * mx + e2 * ex);
        zs.push_back(a * z + c * mz + e2 * ez);
      }
      push_out(xs, zs, 1, 40);
      pylons(xs, zs, 320, LineKind::pylon, true);
      place(SiteKind::substation, ex * 1.01, ez * 1.01, b, 70, "edge");
      grid.push_back({ex * 1.01, ez * 1.01});
      grid.push_back({x, z});
      break;
    }
  }
  const RegionRoad* fw = nullptr;
  for (const RegionRoad& r : roads) {
    if (r.kind == RegionRoadKind::freeway) {
      fw = &r;
      break;
    }
  }
  if (fw && D.u("fwLine") < 0.7) {
    const double side = D.u("fwSide") < 0.5 ? -1 : 1;
    std::vector<double> xs, zs;
    const int n = static_cast<int>(fw->x.size());
    for (int i = 0; i < n; i += 8) {
      const int j = std::min(n - 1, i + 1);
      const double dx = fw->x[idx(j)] - fw->x[idx(i)], dz = fw->z[idx(j)] - fw->z[idx(i)], l = or_one(dhypot(dx, dz));
      xs.push_back(fw->x[idx(i)] + (dz / l) * side * 70);
      zs.push_back(fw->z[idx(i)] - (dx / l) * side * 70);
    }
    push_out(xs, zs, 1, 40);
    pylons(xs, zs, 300, LineKind::pylon, true);
  }
  {
    RegionSite s;
    s.kind = SiteKind::airport;
    s.x = port.x;
    s.z = port.z;
    s.y = port.y;
    s.yaw = port.yaw;
    s.size = port.length;
    s.seed = site.seed + "|airport";
    s.tier = port.tier;
    sites.push_back(std::move(s));
  }
  for (const Venue& v : R.venues) {
    RegionSite s;
    s.kind = v.kind == VenueKind::dirt ? SiteKind::dirttrack : v.kind == VenueKind::drift ? SiteKind::driftpark : SiteKind::derby;
    s.x = v.x;
    s.z = v.z;
    s.y = v.y;
    s.yaw = v.yaw;
    s.size = 2 * dhypot(v.hw, v.hd);
    s.seed = v.seed;
    sites.push_back(std::move(s));
  }
  const Draws PD(site.seed, "power");
  if (grid.empty()) {
    const auto p = at(PD.u("gridB") * kTau, edge + 40);
    place(SiteKind::substation, p[0], p[1], PD.u("gridB") * kTau, 70, "grid");
    grid.push_back({p[0], p[1]});
  }
  const auto dry_around = [&](double x, double z, double r) {
    for (int k = 0; k < 8; ++k) {
      if (R.wet_at(x + dsin((k * kTau) / 8) * r, z + dcos((k * kTau) / 8) * r)) return false;
    }
    return true;
  };
  const auto connect = [&](double x, double z, LineKind kind, int tag) {
    Node to = grid[0];
    for (const Node& q : grid) {
      if (dhypot(q.x - x, q.z - z) < dhypot(to.x - x, to.z - z)) to = q;
    }
    const Course c = survey(x, z, to.x, to.z, tag);
    pylons(c.xs, c.zs, kind == LineKind::pylon ? 300 : 110, kind, false);
    grid.push_back({x, z});
  };
  const auto feed_farm = [&](double x, double z, double size, int tag) {
    const double b = bearing_of(x, z), sx = x - dsin(b) * (size * 0.5 + 50), sz = z - dcos(b) * (size * 0.5 + 50);
    if (R.wet_at(sx, sz) || in_obstacle(sx, sz, 30)) {
      grid.push_back({x, z});
      return;
    }
    place(SiteKind::substation, sx, sz, b, 50, "farm" + std::to_string(tag));
    connect(sx, sz, LineKind::pylon, 200 + tag);
  };
  bool desert = false;
  for (const RegionSector& s : R.sectors) desert = desert || s.land == RegionLand::desert;
  const int n_solar = desert ? 2 + static_cast<int>(std::floor(PD.u("solarN") * 3)) : static_cast<int>(std::floor(PD.u("solarN") * 3.3));
  const int n_wind = static_cast<int>(std::floor(PD.u("windN") * 3.6));
  const Ok sunny = open_land({RegionLand::desert, RegionLand::plains, RegionLand::farmland, RegionLand::sprawl});
  const Ok windy = open_land({RegionLand::hills, RegionLand::plains, RegionLand::farmland, RegionLand::mountains, RegionLand::valley});
  for (int k = 0, t = 0; k < n_solar && t < 50; ++t) {
    const double size = 300 + 420 * PD.u("solarSize", t);
    const auto p = at(PD.u("solarB", t) * kTau, edge + 700 + 4800 * PD.u("solarD", t));
    const double x = p[0], z = p[1];
    if (!clear(x, z, size * 0.6) || !sunny(x, z) || flat_at(x, z, size * 0.45) > 6 || !dry_around(x, z, size * 0.6) || air_out(x, z) < size * 0.7 || in_venue(x, z, size * 0.6)) continue;
    place(SiteKind::solar, x, z, PD.u("solarYaw", t) * kTau, size, "s" + std::to_string(k));
    feed_farm(x, z, size, k);
    k += 1;
  }
  for (int k = 0, t = 0; k < n_wind && t < 50; ++t) {
    const double size = 900 + 700 * PD.u("windSize", t);
    const auto p = at(PD.u("windB", t) * kTau, edge + 1300 + 5200 * PD.u("windD", t));
    const double x = p[0], z = p[1];
    if (!clear(x, z, size * 0.5) || !windy(x, z) || !dry_around(x, z, size * 0.5) || air_out(x, z) < size * 0.6 || in_venue(x, z, size * 0.5)) continue;
    place(SiteKind::windfarm, x, z, PD.u("windYaw", t) * kTau, size, "w" + std::to_string(k));
    feed_farm(x, z, size, 10 + k);
    k += 1;
  }
  {
    struct Fed {
      const Settlement* s;
      int i;
      double d;
    };
    std::vector<Fed> fed;
    for (const Settlement& s : settlements) {
      if (s.kind != SettlementKind::metro && s.kind != SettlementKind::city && dhypot(s.x, s.z) < 7000) fed.push_back({&s, static_cast<int>(fed.size()), dhypot(s.x, s.z)});
    }
    std::stable_sort(fed.begin(), fed.end(), [](const Fed& a, const Fed& b) { return a.d != b.d ? a.d < b.d : a.i < b.i; });
    for (const Fed& f : fed) {
      const Settlement& s = *f.s;
      const double b = bearing_of(s.x, s.z), sx = s.x - dsin(b) * (s.r + 60), sz = s.z - dcos(b) * (s.r + 60);
      if (R.wet_at(sx, sz) || in_venue(sx, sz, 30) || air_out(sx, sz) < 30) continue;
      place(SiteKind::substation, sx, sz, b, 40, "town" + std::to_string(f.i));
      connect(sx, sz, s.kind == SettlementKind::industrial ? LineKind::pylon : LineKind::pole, 300 + f.i);
    }
  }
  {
    std::optional<std::array<double, 2>> host;
    if (industry) {
      host = std::array<double, 2>{industry->x, industry->z};
    } else {
      for (const RegionSite& q : sites) {
        if (q.kind == SiteKind::powerplant) {
          host = std::array<double, 2>{q.x, q.z};
          break;
        }
      }
    }
    const double hr = industry ? industry->r : host ? 200 : 0;
    for (int t = 0; t < 30; ++t) {
      const double b = PD.u("tankB", t) * kTau, u = PD.u("tankD", t);
      const auto p = host ? std::array<double, 2>{(*host)[0] + dsin(b) * (hr + 160 + 200 * u), (*host)[1] + dcos(b) * (hr + 160 + 200 * u)} : at(plant_b + PD.flat("tankB", t) * 0.6, edge + 400 + 900 * u);
      const double x = p[0], z = p[1];
      if (!clear(x, z, 110) || !dry_around(x, z, 110) || air_out(x, z) < 120 || past(x, z) < 150) continue;
      place(SiteKind::tankfarm, x, z, PD.u("tankYaw") * kTau, 180, "t");
      const auto to = host ? *host : from_edge(bearing_of(x, z));
      const Course a = survey(x, z, to[0], to[1], 400);
      pylons(a.xs, a.zs, 30, LineKind::pipe, false);
      const auto f = at(bearing_of(x, z) + PD.flat("pipeOut") * 0.7, js::min(reach - 200, dhypot(x, z) + 3500));
      const Course o = survey(x, z, f[0], f[1], 401);
      pylons(o.xs, o.zs, 30, LineKind::pipe, false);
      break;
    }
  }
  const Ok rough_land = open_land({RegionLand::mountains, RegionLand::hills});
  if (D.u("quarry") < 0.6) {
    const auto p = find_spot("quarry", edge + 700, 4500, 260, rough_land);
    if (p) place(SiteKind::quarry, (*p)[0], (*p)[1], D.u("quarryYaw") * kTau, 420, "q");
  }
  const int masts = 2 + static_cast<int>(std::floor(D.u("masts") * 4));
  {
    std::vector<std::array<double, 3>> cands;
    for (int t = 0; t < 60; ++t) {
      const auto p = at(D.u("mastB", t) * kTau, edge + 600 + 5000 * D.u("mastD", t));
      if (!R.wet_at(p[0], p[1])) cands.push_back({p[0], p[1], R.height_at(p[0], p[1])});
    }
    std::stable_sort(cands.begin(), cands.end(), [](const auto& p, const auto& q) { return q[2] < p[2]; });
    for (const auto& c : cands) {
      int have = 0;
      for (const RegionSite& s : sites) have += s.kind == SiteKind::mast ? 1 : 0;
      if (have >= masts) break;
      if (clear(c[0], c[1], 60)) {
        const double rx = js_round(c[0]);
        place(SiteKind::mast, c[0], c[1], 0, 90 + 90 * D.u("mastH", rx), std::to_string(static_cast<long long>(rx)));
      }
    }
  }
  std::vector<const RegionRoad*> freeways;
  for (const RegionRoad& r : roads) {
    if (r.kind == RegionRoadKind::freeway) freeways.push_back(&r);
  }
  for (int k = 0; k < static_cast<int>(freeways.size()); ++k) {
    const RegionRoad& r = *freeways[idx(k)];
    const int n = static_cast<int>(r.x.size());
    for (int i = 40 + static_cast<int>(std::floor(D.u("cellFrom", k) * 40)); i < n - 2; i += 170) {
      const int j = i + 1;
      const double dx = r.x[idx(j)] - r.x[idx(i)], dz = r.z[idx(j)] - r.z[idx(i)], l = or_one(dhypot(dx, dz)), s2 = D.u("cellSide", k, i) < 0.5 ? -1 : 1;
      const double x = r.x[idx(i)] + (dz / l) * s2 * (r.half + 40), z = r.z[idx(i)] - (dx / l) * s2 * (r.half + 40);
      if (dhypot(x, z) < reach - 300 && clear(x, z, 12) && air_out(x, z) > 100) place(SiteKind::mast, x, z, 0, 32 + 14 * D.u("cellH", k, i), "cell" + std::to_string(k) + ":" + std::to_string(i));
    }
  }
  for (double gx = -reach; gx <= reach; gx += 520) {
    for (double gz = -reach; gz <= reach; gz += 520) {
      const double jx = gx + D.flat("farmX", gx, gz) * 180, jz = gz + D.flat("farmZ", gx, gz) * 180, r = dhypot(jx, jz);
      if (r < edge + 250 || r > 6500) continue;
      const RegionLand land = R.land_at_point(jx, jz);
      const double p = land == RegionLand::farmland ? 0.7 : land == RegionLand::plains ? 0.25 : land == RegionLand::valley ? 0.3 : land == RegionLand::hills ? 0.12 : 0;
      if (D.u("farm", gx, gz) > p || !clear(jx, jz, 60) || flat_at(jx, jz, 60) > 8) continue;
      place(D.u("orchard", gx, gz) < 0.2 ? SiteKind::orchard : SiteKind::farm, jx, jz, D.u("farmYaw", gx, gz) * kTau, 120, std::to_string(static_cast<long long>(gx)) + "," + std::to_string(static_cast<long long>(gz)));
    }
  }
  for (int k = 0; k < static_cast<int>(freeways.size()); ++k) {
    const RegionRoad& r = *freeways[idx(k)];
    const int n = static_cast<int>(r.x.size());
    const auto side = [&](int i, double s, double off) -> std::array<double, 3> {
      const int j = std::min(n - 1, i + 1);
      const double dx = r.x[idx(j)] - r.x[idx(i)], dz = r.z[idx(j)] - r.z[idx(i)], l = or_one(dhypot(dx, dz));
      return {r.x[idx(i)] + (dz / l) * s * off, r.z[idx(i)] - (dx / l) * s * off, datan2((-dz / l) * s, (dx / l) * s) + kPi / 2};
    };
    const std::string ks = std::to_string(k);
    for (int i = 20; i < std::min(n - 1, 180); i += 18) {
      if (r.pier[idx(i)]) continue;
      const double m = std::fmod(i / 18.0, 2), s = m != 0 ? 1 : -1;
      const auto q = side(i, s, r.half + 22);
      if (!R.wet_at(q[0], q[1]) && dhypot(q[0], q[1]) > edge + 20) place(SiteKind::billboard, q[0], q[1], q[2], 14, ks + ":" + std::to_string(i));
    }
    const auto pick = [&](const std::string& tag, SiteKind kind, int from, double off, double size) {
      for (int t = 0; t < 12; ++t) {
        const int i = std::min(n - 2, from + static_cast<int>(std::floor(D.u(tag + ks, t) * 80)));
        if (r.pier[idx(i)]) continue;
        const double s = D.u(tag + "S" + ks, t) < 0.5 ? -1 : 1;
        const auto q = side(i, s, r.half + off);
        if (clear(q[0], q[1], size * 0.5)) {
          place(kind, q[0], q[1], q[2], size, ks + ":" + std::to_string(t));
          return;
        }
      }
    };
    if (k == 0) pick("truck", SiteKind::truckstop, 45, 90, 160);
    if (D.u("motel", k) < 0.6) pick("motel", SiteKind::motel, 25, 50, 70);
    if (k == 0 && D.u("drivein") < 0.35) pick("drivein", SiteKind::drivein, 70, 120, 160);
  }
  const auto near_edge = [&](const std::string& tag, SiteKind kind, double size, double chance, const Ok& ok) {
    if (D.u(tag) >= chance) return;
    const auto p = find_spot(tag, edge + size * 0.7, edge + 2200, size * 0.55, [&](double x, double z) { return ok(x, z) && flat_at(x, z, size * 0.4) < 22; });
    if (p) place(kind, (*p)[0], (*p)[1], D.u(tag + "Yaw") * kTau, size, tag);
  };
  near_edge("golf", SiteKind::golf, 520, 0.45 + 0.3 * sprawl, open_land({RegionLand::hills, RegionLand::plains, RegionLand::sprawl, RegionLand::forest}));
  near_edge("park", SiteKind::park, 600, 0.9, open_land({RegionLand::forest, RegionLand::hills, RegionLand::plains, RegionLand::valley, RegionLand::farmland}));
  near_edge("park2", SiteKind::park, 420, 0.5, open_land({RegionLand::forest, RegionLand::hills, RegionLand::valley}));
  near_edge("trailers", SiteKind::trailers, 160, 0.45, open_land({RegionLand::plains, RegionLand::desert, RegionLand::sprawl, RegionLand::farmland}));
  if (sea || !lakes.empty()) {
    const Lake* shore = lakes.empty() ? nullptr : &lakes[0];
    for (int t = 0; t < 40; ++t) {
      const double b = sea ? sea->bearing + D.flat("marinaB", t) * 0.9 : bearing_of(shore->x, shore->z);
      const double d = sea ? edge + 200 + 1500 * D.u("marinaD", t) : dhypot(shore->x, shore->z) - shore->r * (0.8 + 0.3 * D.u("marinaD", t));
      const auto p = at(b, d);
      const double x = p[0], z = p[1], level = sea ? sea->level : shore->level;
      if (R.wet_at(x, z) || R.height_at(x, z) > level + 2.5 || in_venue(x, z, 300)) continue;
      bool piers = true;
      for (const double k : {30.0, 60.0, 90.0}) {
        const auto q = at(b, d + k);
        piers = piers && R.height_at(q[0], q[1]) < level - 0.5;
        if (!piers) break;
      }
      if (!piers) continue;
      place(SiteKind::marina, x, z, b, 180, std::to_string(t));
      if (sea) {
        const auto l = at(b + 0.25, d + 250);
        place(SiteKind::lighthouse, l[0], l[1], 0, 24, "l");
      }
      break;
    }
  }

  // ---- the rally stage as data
  {
    const std::vector<double>& x = stage->x;
    const std::vector<double>& z = stage->z;
    const int n = static_cast<int>(x.size());
    const RegionRoad& r = roads[idx(stage_road)];
    const int last = static_cast<int>(r.y.size()) - 1;
    std::vector<double> y(idx(n));
    for (int i = 0; i < n; ++i) {
      const int j = std::min(last, i / 5), k = std::min(last, j + 1);
      const double t = (i - j * 5) / 5.0;
      y[idx(i)] = r.y[idx(j)] + (r.y[idx(k)] - r.y[idx(j)]) * js::min(1, t);
    }
    RallyProfile prof = rally_profile(RD, x, z, y, [&](int i) { return ford(x[idx(i)], z[idx(i)]); });
    double length = 0;
    for (int i = 0; i + 1 < n; ++i) length += dhypot(x[idx(i + 1)] - x[idx(i)], z[idx(i + 1)] - z[idx(i)]);
    const auto line = [&](int i) { return VenueGate{x[idx(i)], z[idx(i)], datan2(x[idx(i + 1)] - x[idx(i - 1)], z[idx(i + 1)] - z[idx(i - 1)])}; };
    RallyStage s;
    s.course.name = CourseName::stage;
    s.course.surface = VenueSurface::dirt;
    s.course.closed = false;
    s.course.x = x;
    s.course.z = z;
    s.course.half.assign(idx(n), 4);
    s.course.crest = std::move(prof.crest);
    s.course.jumps = std::move(prof.jumps);
    s.course.length = length;
    s.seed = site.seed + "|rally";
    s.y = std::move(y);
    s.splashes = std::move(prof.splashes);
    s.hairpins = std::move(prof.hairpins);
    s.start = line(std::min(40, n - 2));
    s.finish = line(std::max(1, n - 41));
    s.road = stage_road;
    R.rally = std::move(s);
  }

  // ---- the sky
  const double cover = D.u("cover") < 0.15 ? 0.05 : 0.25 + 0.65 * D.u("coverAmt");
  const double wind_a = D.u("windA") * kTau, wind_s = 3 + 9 * D.u("windS");
  const double base = 700 + 900 * D.u("cloudBase");
  R.sky.cover = cover;
  R.sky.wind = {dsin(wind_a) * wind_s, dcos(wind_a) * wind_s};
  for (int k = 0; k < js_round(40 + 220 * cover); ++k) {
    const auto p = at(D.u("cloudB", k) * kTau, std::sqrt(D.u("cloudD", k)) * reach * 1.1);
    R.sky.clouds.push_back({p[0], p[1], base + 250 * D.u("cloudY", k), 120 + 380 * D.u("cloudR", k), to_int32(D.u("cloudS", k) * 1e9)});
  }
  for (std::size_t road = 0; road < lines0.size(); ++road) {
    if (lines0[road].link) R.links.push_back({lines0[road].link->link, static_cast<int>(road), lines0[road].link->portal});
  }
  return R;
}

std::shared_ptr<const Region> region_of(std::shared_ptr<const City> city, const RegionAround* around) {
  static std::mutex lock;
  static std::map<const City*, std::weak_ptr<const Region>> held;
  {
    const std::lock_guard<std::mutex> guard(lock);
    if (auto hit = held[city.get()].lock()) return hit;
  }
  auto made = std::make_shared<const Region>(city_region(*city, around));
  const std::lock_guard<std::mutex> guard(lock);
  if (auto raced = held[city.get()].lock()) return raced;
  held[city.get()] = made;
  return made;
}

std::vector<CityPart> region_parts(const Region& region) {
  std::vector<CityPart> out;
  const auto add = [&](std::string path, std::string kind, std::string tag, std::string on, int id) { out.push_back({std::move(path), std::move(kind), std::move(tag), std::move(on), id}); };
  for (std::size_t i = 0; i < region.settlements.size(); ++i) add("settlement[" + std::to_string(i) + "]", std::string(name_of(region.settlements[i].kind)), "settlement", "region", kPartSettlement + static_cast<int>(i));
  for (std::size_t i = 0; i < region.roads.size(); ++i) add("road[" + std::to_string(i) + "]", std::string(name_of(region.roads[i].kind)), "structure", "region", kPartRegionRoad + static_cast<int>(i));
  for (std::size_t i = 0; i < region.sites.size(); ++i) add("site." + std::string(name_of(region.sites[i].kind)) + "[" + std::to_string(i) + "]", std::string(name_of(region.sites[i].kind)), "site", "region", kPartSite + static_cast<int>(i));
  for (std::size_t i = 0; i < region.lines.size(); ++i) add("line[" + std::to_string(i) + "]", std::string(name_of(region.lines[i].kind)), "line", "region", kPartLine + static_cast<int>(i));
  for (std::size_t i = 0; i < region.pipes.size(); ++i) add("pipe[" + std::to_string(i) + "]", std::string(name_of(region.pipes[i].kind)), "line", "region", kPartPipe + static_cast<int>(i));
  for (std::size_t i = 0; i < region.venues.size(); ++i) {
    const Venue& v = region.venues[i];
    const std::string path = "venue." + std::string(name_of(v.kind));
    add(path, std::string(name_of(v.kind)), "venue", "region", kPartVenue + static_cast<int>(i) * 10);
    for (std::size_t c = 0; c < v.courses.size(); ++c) add(path + "." + std::string(name_of(v.courses[c].name)), std::string(name_of(v.courses[c].name)), "course", path, kPartVenue + static_cast<int>(i) * 10 + 1 + static_cast<int>(c));
  }
  add("rally.stage", "stage", "course", "road[" + std::to_string(region.rally.road) + "]", kPartRally);
  return out;
}

}  // namespace keel
