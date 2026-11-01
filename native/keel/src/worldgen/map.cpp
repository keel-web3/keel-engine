// packages/worldgen/src/map.ts.
#include <algorithm>
#include <cstring>

#include "keel/plain.hpp"
#include "worldgen_private.hpp"

namespace keel::worldgen {

using detail::at;
using terrain::kBlocked;
using terrain::kBridge;
using terrain::kNoBuild;
using terrain::kRamp;
using terrain::kRiver;
using terrain::kWaterNone;

Value to_json(const WorldThing& t) {
  Value v(json::Object{});
  v.set("id", t.id);
  v.set("kind", t.kind);
  if (t.pack) v.set("pack", *t.pack);
  if (t.object) v.set("object", *t.object);
  v.set("pos", Value(json::Array{t.pos[0], t.pos[1], t.pos[2]}));
  v.set("yaw", t.yaw);
  v.set("scale", t.scale);
  if (t.footprint) {
    const Rect& f = *t.footprint;
    v.set("footprint", Value(json::Array{f[0], f[1], f[2], f[3]}));
  } else {
    v.set("footprint", nullptr);
  }
  v.set("tags", detail::strings_json(t.tags));
  if (t.data) v.set("data", *t.data);
  return v;
}

WorldThing world_thing_of(const Value& v) {
  WorldThing t;
  t.id = v["id"].as_string();
  t.kind = v["kind"].as_string();
  t.pack = detail::opt_string(v, "pack");
  t.object = detail::opt_string(v, "object");
  for (std::size_t i = 0; i < 3; ++i) t.pos[i] = v["pos"][i].as_number();
  t.yaw = v["yaw"].as_number();
  t.scale = v["scale"].as_number();
  if (const Value* f = v.find("footprint"); f && !f->is_null()) {
    Rect r{};
    for (std::size_t i = 0; i < 4; ++i) r[i] = static_cast<int>((*f)[i].as_number());
    t.footprint = r;
  }
  t.tags = detail::strings_of(v["tags"]);
  if (const Value* d = v.find("data")) t.data = *d;
  return t;
}

Value to_json(const MapRegion& r) {
  Value v(json::Object{});
  v.set("id", r.id);
  v.set("kind", r.kind);
  v.set("rect", Value(json::Array{r.rect[0], r.rect[1], r.rect[2], r.rect[3]}));
  v.set("tags", detail::strings_json(r.tags));
  return v;
}

TileLayers create_layers(int i0, int j0, int w, int d, const TerrainTable& types, std::string_view fill, int level) {
  const auto n = static_cast<std::size_t>(w) * static_cast<std::size_t>(d);
  TileLayers L;
  L.i0 = i0;
  L.j0 = j0;
  L.w = w;
  L.d = d;
  L.height.assign(n, static_cast<std::int16_t>(level));
  L.type.assign(n, static_cast<std::uint8_t>(types.id(fill)));
  L.water.assign(n, static_cast<std::int16_t>(kWaterNone));
  L.flags.assign(n, 0);
  L.dir.assign(n, 0);
  L.biome.assign(n, 0);
  L.light.assign(n, 255);
  L.under.assign(n, 0);
  L.ore.assign(n, 0);
  L.zone.assign(n, 0);
  return L;
}

WorldMap create_map(const MapSpec& spec) {
  Types types = spec.types ? spec.types : terrain::default_terrain_table();
  WorldMap m;
  static_cast<TileLayers&>(m) = create_layers(spec.i0, spec.j0, spec.width, spec.depth, *types, spec.fill, spec.level);
  m.seed = spec.seed;
  m.types = std::move(types);
  m.tile_size = spec.tile_size;
  m.step_height = spec.step_height;
  return m;
}

int blit(const TileLayers& src, TileLayers& dst, const TileFilter& where) {
  const int a0 = std::max(src.i0, dst.i0), a1 = std::min(src.i0 + src.w, dst.i0 + dst.w);
  const int b0 = std::max(src.j0, dst.j0), b1 = std::min(src.j0 + src.d, dst.j0 + dst.d);
  int n = 0;
  for (int j = b0; j < b1; ++j)
    for (int i = a0; i < a1; ++i) {
      const int s = (j - src.j0) * src.w + (i - src.i0), t = (j - dst.j0) * dst.w + (i - dst.i0);
      if (where && !where(s)) continue;
      dst.height[at(t)] = src.height[at(s)];
      dst.type[at(t)] = src.type[at(s)];
      dst.water[at(t)] = src.water[at(s)];
      dst.flags[at(t)] = src.flags[at(s)];
      dst.dir[at(t)] = src.dir[at(s)];
      dst.biome[at(t)] = src.biome[at(s)];
      dst.light[at(t)] = src.light[at(s)];
      dst.under[at(t)] = src.under[at(s)];
      dst.ore[at(t)] = src.ore[at(s)];
      dst.zone[at(t)] = src.zone[at(s)];
      n += 1;
    }
  return n;
}

TileLayers crop_layers(const TileLayers& src, int i0, int j0, int w, int d, const TerrainTable& types) {
  TileLayers out = create_layers(i0, j0, w, d, types);
  blit(src, out);
  return out;
}

std::uint32_t hash_layers(const TileLayers& L, int i0, int j0, int i1, int j1) {
  std::uint32_t h = 0x811c9dc5u;
  const auto mix = [&h](std::uint32_t v) {
    h = (h ^ (v & 0xffu)) * 0x01000193u;
    h = (h ^ ((v >> 8) & 0xffu)) * 0x01000193u;
  };
  const int j_end = std::min(L.j0 + L.d, j1), i_end = std::min(L.i0 + L.w, i1);
  for (int j = std::max(L.j0, j0); j < j_end; ++j)
    for (int i = std::max(L.i0, i0); i < i_end; ++i) {
      const int k = (j - L.j0) * L.w + (i - L.i0);
      mix(static_cast<std::uint32_t>(static_cast<std::int32_t>(L.height[at(k)])));
      mix(L.type[at(k)]);
      mix(static_cast<std::uint32_t>(L.flags[at(k)]) | (static_cast<std::uint32_t>(L.dir[at(k)]) << 8));
      mix(static_cast<std::uint32_t>(static_cast<std::int32_t>(L.water[at(k)])));
      mix(static_cast<std::uint32_t>(L.biome[at(k)]) | (static_cast<std::uint32_t>(L.light[at(k)]) << 8));
    }
  return h;
}

terrain::Terrain to_terrain(const TileLayers& L, const ToTerrainOptions& o) {
  terrain::TerrainSpec spec;
  spec.width = L.w;
  spec.depth = L.d;
  spec.tile_size = o.tile_size;
  spec.step_height = o.step_height;
  spec.chunk = o.chunk;
  spec.types = o.types ? o.types : terrain::default_terrain_table();
  spec.id = o.id;
  terrain::Terrain t(spec);
  t.height = L.height;
  t.type = L.type;
  t.water = L.water;
  t.flags = L.flags;
  t.dir = L.dir;
  for (int k = 0; k < L.w * L.d; ++k)
    if (L.flags[at(k)] & kBridge) t.flags[at(k)] = static_cast<std::uint8_t>(L.flags[at(k)] & ~kBridge);
  return t;
}

int write_terrain(const TileLayers& L, terrain::Terrain& t, const TileFilter& where) {
  int n = 0;
  t.batch([&] {
    for (int j = 0; j < L.d; ++j)
      for (int i = 0; i < L.w; ++i) {
        const int wi = L.i0 + i, wj = L.j0 + j;
        if (!t.inside(wi, wj)) continue;
        const int k = j * L.w + i;
        if (where && !where(k)) continue;
        t.set_height(wi, wj, L.height[at(k)]);
        t.set_type(wi, wj, static_cast<int>(L.type[at(k)]));
        t.set_water(wi, wj, L.water[at(k)] == kWaterNone ? std::nullopt : std::optional<int>(L.water[at(k)]));
        t.set_ramp(wi, wj, L.flags[at(k)] & kRamp ? std::optional<int>(L.dir[at(k)]) : std::nullopt);
        for (const int f : {kBlocked, kNoBuild, kRiver}) t.set_flag(wi, wj, f, (L.flags[at(k)] & f) != 0);
        n += 1;
      }
  });
  return n;
}

std::vector<std::uint8_t> save_layers(const TileLayers& L) {
  PlainWriter w;
  w.value(L.i0);
  w.value(L.j0);
  w.value(L.w);
  w.value(L.d);
  w.array(L.height);
  w.array(L.type);
  w.array(L.water);
  w.array(L.flags);
  w.array(L.dir);
  w.array(L.biome);
  w.array(L.light);
  w.array(L.under);
  w.array(L.ore);
  w.array(L.zone);
  return w.take();
}

TileLayers load_layers(std::span<const std::uint8_t> bytes) {
  PlainReader r(bytes);
  TileLayers L;
  L.i0 = r.value<int>();
  L.j0 = r.value<int>();
  L.w = r.value<int>();
  L.d = r.value<int>();
  L.height = r.array<std::int16_t>();
  L.type = r.array<std::uint8_t>();
  L.water = r.array<std::int16_t>();
  L.flags = r.array<std::uint8_t>();
  L.dir = r.array<std::uint8_t>();
  L.biome = r.array<std::uint8_t>();
  L.light = r.array<std::uint8_t>();
  L.under = r.array<std::uint8_t>();
  L.ore = r.array<std::uint8_t>();
  L.zone = r.array<std::uint8_t>();
  return L;
}

}  // namespace keel::worldgen
