// packages/worldgen/src/structures.ts.
#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>

#include "keel/colour.hpp"
#include "keel/dmath.hpp"
#include "keel/js_math.hpp"
#include "keel/worldgen_overworld.hpp"
#include "worldgen_private.hpp"

namespace keel::worldgen {

using detail::at;
using terrain::kBlocked;
using terrain::kNoBuild;
using terrain::kRamp;
using terrain::kRiver;
using terrain::kWaterNone;

namespace {

constexpr int APRON = 4;
constexpr double TS = 2;

PlanThing thing(std::string kind, std::array<double, 2> where, double yaw, double scale, std::vector<std::string> tags) {
  PlanThing t;
  t.kind = std::move(kind);
  t.at = where;
  t.yaw = yaw;
  t.scale = scale;
  t.tags = std::move(tags);
  return t;
}
PlanThing object(std::string kind, std::string pack, std::string name, std::array<double, 2> where, double yaw, double scale, std::vector<std::string> tags) {
  PlanThing t = thing(std::move(kind), where, yaw, scale, std::move(tags));
  t.pack = std::move(pack);
  t.object = std::move(name);
  return t;
}
PlanTile tile(int di, int dj, std::string type, std::optional<int> dh = std::nullopt, int flags = 0) {
  PlanTile t;
  t.di = di;
  t.dj = dj;
  t.dh = dh;
  t.type = std::move(type);
  t.flags = flags;
  return t;
}
int whole(double v) { return static_cast<int>(v); }

StructurePlan build_village(const StructureContext& c) {
  Rng& R = *c.rng;
  StructurePlan plan;
  const std::string pave = c.biome == "desert" ? "sandstone" : "flagstone", lane = c.biome == "desert" || c.biome == "savanna" ? "clay" : "path";
  const auto set = [&plan](int di, int dj, const std::string& type) { plan.tiles.push_back(tile(di, dj, type)); };
  for (int dj = -3; dj <= 3; ++dj)
    for (int di = -3; di <= 3; ++di)
      if (dhypot(di, dj) < 2.8) set(di, dj, pave);
  plan.things.push_back(object("prop", "packs/buildings", "path-stones", {0.5, 0.5}, 0, 1, {"well"}));
  plan.things.push_back(thing("light", {2.5, 2.5}, 0, 1, {"lantern"}));
  plan.things.push_back(thing("light", {-1.5, -1.5}, 0, 1, {"lantern"}));
  static constexpr std::array<double, 4> DX{0, 1, 0, -1}, DZ{1, 0, -1, 0};
  static constexpr std::array<std::string_view, 6> houses{"cottage", "cottage", "hall", "workshop", "shop", "tower"};
  int n = 0;
  for (std::size_t d = 0; d < 4; ++d) {
    if (d > 1 && R.chance(0.25)) continue;
    double side = 0;
    const double len = R.int_(9, 12);
    for (double s = 3; s <= len; s += 1) {
      if (s > 5 && R.chance(0.18)) side = js::max(-1, js::min(1, side + (R.chance(0.5) ? 1 : -1)));
      const double ax = DZ[d], az = DX[d];
      const int ci = whole(DX[d] * s + ax * side), cj = whole(DZ[d] * s + az * side);
      set(ci, cj, lane);
      if (s < 6) set(whole(ci + ax), whole(cj + az), lane);
    }
    for (double s = 5; s <= len - 1; s += R.int_(3, 4)) {
      if (!R.chance(0.78)) continue;
      const double side_sign = (n & 1) ? 1 : -1;
      // (Doubles: a zero times -1 is -0, and atan2 tells them apart.)
      const double ax = DZ[d] * side_sign, az = DX[d] * side_sign;
      const int hi = whole(DX[d] * s + ax * 3), hj = whole(DZ[d] * s + az * 3);
      const std::string house(R.pick(houses));
      const double yaw = datan2(-ax, -az);
      PlanThing b = object("building", "packs/buildings", house, {hi + 0.5, hj + 0.5}, yaw, 1, {"house", "village"});
      b.foot = Rect{hi - 1, hj - 1, hi + 2, hj + 2};
      plan.things.push_back(std::move(b));
      for (int dj = -1; dj <= 1; ++dj)
        for (int di = -1; di <= 1; ++di) plan.tiles.push_back(tile(hi + di, hj + dj, "dirt", std::nullopt, kBlocked | kNoBuild));
      if (R.chance(0.45))
        for (int q = 0; q < 3; ++q)
          for (int p = -1; p <= 1; ++p) set(whole(hi + ax * (2 + q) + az * p), whole(hj + az * (2 + q) + ax * p), (q & 1) ? "moss" : "dirt");
      n += 1;
    }
  }
  for (int f = 0; f < R.int_(1, 2); ++f) {
    const double ang = R.between(0, kPi * 2);
    const int fi = whole(js_round(dcos(ang) * 9)), fj = whole(js_round(dsin(ang) * 9));
    for (int dj = -2; dj <= 2; ++dj)
      for (int di = -3; di <= 3; ++di) set(fi + di, fj + dj, (dj & 1) ? "moss" : "dirt");
  }
  return plan;
}

StructurePlan build_ruin(const StructureContext& c) {
  Rng& R = *c.rng;
  StructurePlan plan;
  const std::string floor = c.biome == "desert" || c.biome == "badlands" ? "sandstone" : "flagstone";
  const int hw = whole(R.int_(3, 4)), hd = whole(R.int_(2, 3));
  for (int dj = -hd; dj <= hd; ++dj)
    for (int di = -hw; di <= hw; ++di) {
      const bool rim = std::abs(di) == hw || std::abs(dj) == hd;
      if (rim) {
        const double h = R.f();
        if (h < 0.34) plan.tiles.push_back(tile(di, dj, floor));
        else plan.tiles.push_back(tile(di, dj, "brick", h > 0.85 ? 2 : 1));
      } else {
        plan.tiles.push_back(tile(di, dj, R.chance(0.22) ? "moss" : floor));
      }
    }
  for (int q = 0; q < R.int_(2, 4); ++q) {
    const std::string name = R.chance(0.2) ? "crystal" : "rock";
    const double x = R.between(-hw + 1, hw - 1), z = R.between(-hd + 1, hd - 1), yaw = R.between(0, 6.28), scale = R.between(0.4, 0.8);
    plan.things.push_back(object("prop", "packs/foliage", name, {x, z}, yaw, scale, {"rubble"}));
  }
  plan.things.push_back(thing("marker", {0.5, 0.5}, 0, 1, {"ruin", "loot"}));
  return plan;
}

StructurePlan build_entrance(const StructureContext& c) {
  Rng& R = *c.rng;
  StructurePlan plan;
  for (int dj = -3; dj <= 3; ++dj)
    for (int di = -3; di <= 3; ++di) {
      const double r = dhypot(di + 0.5, dj + 0.5);
      if (r > 3.3) continue;
      const bool pit = di >= -1 && di <= 0 && dj >= -1 && dj <= 0;
      const bool rim = !pit && js::max(std::fabs(di + 0.5), std::fabs(dj + 0.5)) <= 2 && dj != -2;
      if (pit) plan.tiles.push_back(tile(di, dj, "brick", -4, kBlocked));
      else if (rim) plan.tiles.push_back(tile(di, dj, "brick", 1));
      else plan.tiles.push_back(tile(di, dj, R.chance(0.2) ? "moss" : "flagstone"));
    }
  PlanThing e = thing("entrance", {0, 0}, 0, 1, {"dungeon"});
  e.dh = 0;
  Value data(json::Object{});
  data.set("seed", json::number_text(static_cast<double>(static_cast<std::uint32_t>(c.seed))));
  data.set("rooms", R.int_(8, 14));
  e.data = std::move(data);
  plan.things.push_back(std::move(e));
  plan.things.push_back(thing("light", {-2.5, -2.5}, 0, 1, {"torch"}));
  plan.things.push_back(thing("light", {2.5, -2.5}, 0, 1, {"torch"}));
  return plan;
}

std::shared_ptr<const StructureDef> def(std::string id, int spacing, int separation, int radius, int salt, double relief, double chance, std::optional<std::vector<std::string>> biomes, StructurePlan (*build)(const StructureContext&)) {
  auto d = std::make_shared<StructureDef>();
  d->id = std::move(id);
  d->spacing = spacing;
  d->separation = separation;
  d->radius = radius;
  d->salt = salt;
  d->max_relief = relief;
  d->chance = chance;
  d->biomes = std::move(biomes);
  d->build = build;
  return d;
}

struct PlacedCache {
  std::mutex lock;
  std::map<std::string, Placed> entries;
};
PlacedCache& placed_cache() {
  static PlacedCache c;
  return c;
}

double floor_div(int a, int b) { return std::floor(static_cast<double>(a) / b); }

Placed place_at(const std::shared_ptr<const StructureDef>& d, std::string_view seed, double a, double b, double ci, double cj, const ColumnAt& column, const BiomeTable& table, const BiomeSet* allowed) {
  std::string key(seed);
  key += '|' + d->id + '|' + json::number_text(a) + '|' + json::number_text(b) + '|';
  if (allowed) {
    bool first = true;
    for (const int x : allowed->list()) {
      if (!first) key += ',';
      first = false;
      key += std::to_string(x);
    }
  }
  key += '|' + std::to_string(table.list().size());
  PlacedCache& cache = placed_cache();
  {
    const std::lock_guard<std::mutex> guard(cache.lock);
    const auto it = cache.entries.find(key);
    if (it != cache.entries.end()) return it->second;
  }
  const Column c = column(ci, cj);
  bool ok = c.height >= 1 && (c.water == kWaterNone || c.water <= c.height);
  const BiomeDef& biome = table.list()[at(c.biome)];
  if (ok && biome.kind_or_land() != "land") ok = false;
  if (ok && d->biomes && std::find(d->biomes->begin(), d->biomes->end(), biome.id) == d->biomes->end()) ok = false;
  if (ok) {
    int lo = c.height, hi = c.height;
    for (int q = 0; q < 12 && ok; ++q) {
      const double ang = (static_cast<double>(q) / 12) * kPi * 2;
      const Column s = column(js_round(ci + dcos(ang) * d->radius), js_round(cj + dsin(ang) * d->radius));
      if (s.water != kWaterNone && s.water > s.height) ok = false;
      lo = std::min(lo, s.height);
      hi = std::max(hi, s.height);
    }
    if (hi - lo > d->max_relief.value_or(3)) ok = false;
  }
  Placed out;
  if (ok) {
    const int sd = seed_of(seed, "structure:" + d->id + ":" + json::number_text(a) + ":" + json::number_text(b));
    Rng rng(sd);
    StructureContext ctx;
    ctx.rng = &rng;
    ctx.seed = sd;
    ctx.level = c.height;
    ctx.biome = biome.id;
    ctx.radius = d->radius;
    auto st = std::make_shared<PlacedStructure>();
    st->def = d;
    st->id = d->id + "@" + json::number_text(a) + "," + json::number_text(b);
    st->ci = whole(ci);
    st->cj = whole(cj);
    st->level = c.height;
    st->biome = biome.id;
    st->seed = sd;
    st->plan = d->build(ctx);
    for (std::size_t n = 0; n < st->plan.things.size(); ++n) {
      const PlanThing& th = st->plan.things[n];
      WorldThing w;
      w.id = st->id + "#" + std::to_string(n);
      w.kind = th.kind;
      w.pack = th.pack;
      w.object = th.object;
      w.pos = {(ci + th.at[0]) * TS, (c.height + th.dh.value_or(0)) * 1, (cj + th.at[1]) * TS};
      w.yaw = th.yaw;
      w.scale = th.scale;
      if (th.foot) w.footprint = Rect{st->ci + (*th.foot)[0], st->cj + (*th.foot)[1], st->ci + (*th.foot)[2], st->cj + (*th.foot)[3]};
      w.tags = th.tags;
      Value data = th.data ? *th.data : Value(json::Object{});
      data.set("structure", st->id);
      w.data = std::move(data);
      st->things.push_back(std::move(w));
    }
    const int R = d->radius + APRON;
    st->rect = {st->ci - R - 1, st->cj - R - 1, st->ci + R + 2, st->cj + R + 2};
    out = std::move(st);
  }
  const std::lock_guard<std::mutex> guard(cache.lock);
  if (cache.entries.size() > 8192) cache.entries.clear();
  cache.entries[key] = out;
  return out;
}

}  // namespace

const StructureList& structures() {
  static const StructureList list{
      def("village", 180, 70, 13, 11, 3, 0.85, std::vector<std::string>{"plains", "savanna", "desert", "taiga", "forest", "birch-forest", "tundra", "jungle"}, build_village),
      def("ruin", 120, 36, 6, 23, 3, 0.9, std::nullopt, build_ruin),
      def("entrance", 100, 30, 4, 37, 2, 0.8, std::nullopt, build_entrance),
  };
  return list;
}

std::vector<Placed> structures_in(const StructureList& defs, std::string_view seed, int i0, int j0, int i1, int j1, const ColumnAt& column, const BiomeTable& table, const BiomeSet* allowed) {
  std::vector<Placed> out;
  for (const auto& d : defs) {
    const int reach = d->radius + APRON + 1;
    const double a0 = floor_div(i0 - reach, d->spacing), a1 = floor_div(i1 + reach, d->spacing);
    const double b0 = floor_div(j0 - reach, d->spacing), b1 = floor_div(j1 + reach, d->spacing);
    const int salt = seed_of(seed, "structure:" + d->id + ":" + std::to_string(d->salt));
    for (double b = b0; b <= b1; b += 1)
      for (double a = a0; a <= a1; a += 1) {
        if (hash2(a, b, salt) >= d->chance.value_or(1)) continue;
        const int room = d->spacing - d->separation;
        const double ci = a * d->spacing + std::floor(hash2(a, b, wrap(salt, 1)) * room), cj = b * d->spacing + std::floor(hash2(a, b, wrap(salt, 2)) * room);
        if (ci + reach < i0 || ci - reach >= i1 || cj + reach < j0 || cj - reach >= j1) continue;
        if (Placed p = place_at(d, seed, a, b, ci, cj, column, table, allowed)) out.push_back(std::move(p));
      }
  }
  return out;
}

void stamp_structure(const PlacedStructure& st, TileLayers& L, const TerrainTable& T) {
  const int ci = st.ci, cj = st.cj, level = st.level, R = st.def->radius;
  const auto in_l = [&L](int i, int j) { return i >= L.i0 && j >= L.j0 && i < L.i0 + L.w && j < L.j0 + L.d ? (j - L.j0) * L.w + (i - L.i0) : -1; };
  for (int j = cj - R - APRON; j <= cj + R + APRON; ++j)
    for (int i = ci - R - APRON; i <= ci + R + APRON; ++i) {
      const int k = in_l(i, j);
      if (k < 0) continue;
      const int d = std::max(0, static_cast<int>(std::ceil(dhypot(i + 0.5 - (ci + 0.5), j + 0.5 - (cj + 0.5)) - 0.5)) - R);
      if (d > APRON) continue;
      const int h = L.height[at(k)];
      const int nh = d == 0 ? level : std::max(level - d, std::min(level + d, h));
      if (nh != h || d == 0) {
        L.height[at(k)] = static_cast<std::int16_t>(nh);
        L.flags[at(k)] = static_cast<std::uint8_t>(L.flags[at(k)] & ~(kRamp | kRiver));
        if (L.water[at(k)] != kWaterNone && L.water[at(k)] <= nh + (d == 0 ? 99 : 0)) L.water[at(k)] = static_cast<std::int16_t>(kWaterNone);
      }
      if (d == 0) L.zone[at(k)] = 255;
    }
  for (const PlanTile& tile : st.plan.tiles) {
    const int k = in_l(ci + tile.di, cj + tile.dj);
    if (k < 0) continue;
    L.height[at(k)] = static_cast<std::int16_t>(level + tile.dh.value_or(0));
    if (!tile.type.empty() && T.has(tile.type)) L.type[at(k)] = static_cast<std::uint8_t>(T.id(tile.type));
    if (tile.flags) L.flags[at(k)] = static_cast<std::uint8_t>(L.flags[at(k)] | tile.flags);
    L.water[at(k)] = static_cast<std::int16_t>(kWaterNone);
    L.zone[at(k)] = 255;
  }
}

Value to_json(const PlacedStructure& st) {
  Value v(json::Object{});
  json::Array things;
  for (const WorldThing& t : st.things) things.push_back(to_json(t));
  v.set("id", st.id);
  v.set("ci", st.ci);
  v.set("cj", st.cj);
  v.set("level", st.level);
  v.set("biome", st.biome);
  v.set("seed", st.seed);
  v.set("rect", Value(json::Array{st.rect[0], st.rect[1], st.rect[2], st.rect[3]}));
  v.set("tiles", static_cast<int>(st.plan.tiles.size()));
  v.set("things", Value(std::move(things)));
  return v;
}

}  // namespace keel::worldgen
