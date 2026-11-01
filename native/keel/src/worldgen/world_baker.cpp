// packages/worldgen/src/world-baker.ts.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <map>
#include <set>

#include "keel/dmath.hpp"
#include "keel/js_math.hpp"
#include "keel/sprite_store.hpp"
#include "keel/terrain_autotile.hpp"
#include "keel/terrain_palette.hpp"
#include "keel/worldgen_pipeline.hpp"
#include "worldgen_private.hpp"

namespace keel::worldgen {

using detail::at;
using terrain::AutoTiles;
using terrain::ChunkBakeInput;
using terrain::ChunkBakeJob;
using terrain::GroundLayer;
using terrain::GroundPalette;
using terrain::GroundStyle;
using terrain::GroundSurface;
using terrain::GroundView;
using terrain::PlanView;

namespace {

constexpr int APRON = 2;
std::string key_of(int cx, int cz) { return std::to_string(cx) + "," + std::to_string(cz); }
double now_ms() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
std::string base36(std::uint32_t x) {
  if (!x) return "0";
  std::string out;
  for (; x; x /= 36) out.insert(out.begin(), "0123456789abcdefghijklmnopqrstuvwxyz"[x % 36]);
  return out;
}
struct Wanted {
  int cx, cz, ring;
  double dist;
};
struct Baked {
  std::string bake_key;
  GroundLayer layer;
  double k;
};
struct Job {
  int cx, cz;
  std::string bake_key;
  double k;
  GroundPalette palette;
  GroundStyle style;
  GroundSurface surface;
  AutoTiles auto_tiles;
  std::unique_ptr<ChunkBakeJob> work;
};
struct Painted {
  int type, biome;
};

}  // namespace

struct WorldBaker::State {
  std::shared_ptr<WorldStream> stream;
  int C, prefetch, keep, seed;
  Biomes table;
  Types types;
  std::vector<terrain::SurfaceBiome> biomes;
  GroundPalette palette;
  GroundStyle style;
  std::optional<double> floor;
  /** In the order they were made. */
  std::vector<std::unique_ptr<WorldChunkState>> order;
  std::map<std::string, WorldChunkState*> chunks;
  std::map<std::string, Baked> baked;
  std::map<std::string, Painted> overlay;
  std::optional<PlanView> view;
  std::vector<Wanted> wanted;
  std::unique_ptr<Job> job;
  int generated = 0, baked_n = 0, painted = 0;
  double gen_ms = 0, bake_ms = 0, last_bake_ms = 0;
  int ground_seed;

  explicit State(WorldBakerOptions& o)
      : stream(o.stream), C(o.stream->chunk_size()), prefetch(o.prefetch), keep(o.keep), seed(o.seed), table(o.stream->table()), types(o.stream->types()), biomes(table->surface_biomes()), palette(o.palette ? std::move(*o.palette) : terrain::surface_palette(*types, biomes)), style(std::move(o.style)), floor(o.floor), ground_seed(seed_of(o.stream->recipe().seed, "paint:ground")) {}

  WorldChunkState* find(const std::string& k) const {
    const auto it = chunks.find(k);
    return it == chunks.end() ? nullptr : it->second;
  }
  void apply_overlay(TileLayers& L) const {
    if (overlay.empty()) return;
    for (int j = 0; j < L.d; ++j)
      for (int i = 0; i < L.w; ++i) {
        const auto it = overlay.find(key_of(L.i0 + i, L.j0 + j));
        if (it == overlay.end()) continue;
        const std::size_t k = at(j * L.w + i);
        L.type[k] = static_cast<std::uint8_t>(it->second.type);
        L.biome[k] = static_cast<std::uint8_t>(it->second.biome);
      }
  }
  WorldChunkState& chunk(int cx, int cz) {
    const std::string kk = key_of(cx, cz);
    if (WorldChunkState* s = find(kk)) return *s;
    const double t0 = now_ms();
    WorldChunk c = stream->chunk(cx, cz, APRON);
    apply_overlay(c.layers);
    ToTerrainOptions to;
    to.types = types;
    to.chunk = C + 2 * APRON;
    to.id = "world:" + kk;
    auto s = std::make_unique<WorldChunkState>();
    s->terrain = std::make_unique<terrain::Terrain>(to_terrain(c.layers, to));
    const double ms = now_ms() - t0;
    s->cx = cx;
    s->cz = cz;
    s->layers = std::move(c.layers);
    s->things = std::move(c.things);
    s->gen_ms = ms;
    const TileLayers& L = s->layers;
    s->hash = hash_layers(L, L.i0, L.j0, L.i0 + L.w, L.j0 + L.d);
    WorldChunkState* raw = s.get();
    order.push_back(std::move(s));
    chunks[kk] = raw;
    generated += 1;
    gen_ms += ms;
    return *raw;
  }
  std::string bake_key_of(const WorldChunkState& s, const GroundView& v) const {
    return "wg|" + std::to_string(s.cx) + "," + std::to_string(s.cz) + "|" + base36(s.hash) + "|k" + json::number_text(v.pixels_per_metre) + "|p" + js_to_fixed(v.pitch, 4) + "|y" + js_to_fixed(v.yaw, 4) + "|" + terrain::ground_style_key(style) + "|" + palette.key;
  }
  GroundSurface surface_of(const WorldChunkState& s) const {
    GroundSurface spec;
    spec.biomes = biomes;
    spec.biome = s.layers.biome;
    if (std::any_of(s.layers.light.begin(), s.layers.light.end(), [](std::uint8_t x) { return x != 255; })) spec.light = s.layers.light;
    spec.key = biome_surface_key(*table);
    return spec;
  }
  ChunkBakeInput input_of(const WorldChunkState& s, const GroundView& v, const AutoTiles& tiles, const GroundPalette& pal, const GroundStyle& sty, const GroundSurface& surface) const {
    ChunkBakeInput in;
    in.terrain = s.terrain.get();
    in.auto_tiles = &tiles;
    in.chunk = 0;
    in.rect = std::array<int, 4>{APRON, APRON, APRON + C, APRON + C};
    in.origin = {s.layers.i0, s.layers.j0};
    in.view = v;
    in.palette = &pal;
    in.style = &sty;
    in.surface = &surface;
    in.seed = seed;
    return in;
  }
  double cs() const { return C * stream->recipe().tile_size.value_or(2); }
};

WorldBaker::WorldBaker(WorldBakerOptions options) : state_(std::make_unique<State>(options)) {}
WorldBaker::~WorldBaker() = default;
void WorldBaker::set_palette(GroundPalette palette) { state_->palette = std::move(palette); }
void WorldBaker::set_style(GroundStyle style) { state_->style = std::move(style); }
void WorldBaker::set_floor(std::optional<double> floor) { state_->floor = floor; }
WorldChunkState& WorldBaker::chunk(int cx, int cz) { return state_->chunk(cx, cz); }

std::vector<std::array<int, 2>> WorldBaker::plan(const PlanView& v) {
  State& s = *state_;
  s.view = v;
  const std::array<double, 4> rect = terrain::ground_rect_for(v, -6, 24);
  const double cs = s.cs();
  const int a0 = static_cast<int>(std::floor(rect[0] / cs)), a1 = static_cast<int>(std::floor(rect[2] / cs)), b0 = static_cast<int>(std::floor(rect[1] / cs)), b1 = static_cast<int>(std::floor(rect[3] / cs));
  s.wanted.clear();
  for (int cz = b0 - s.prefetch; cz <= b1 + s.prefetch; ++cz)
    for (int cx = a0 - s.prefetch; cx <= a1 + s.prefetch; ++cx) s.wanted.push_back({cx, cz, std::max({0, a0 - cx, cx - a1, b0 - cz, cz - b1}), dhypot((cx + 0.5) * cs - v.center[0], (cz + 0.5) * cs - v.center[2])});
  std::stable_sort(s.wanted.begin(), s.wanted.end(), [](const Wanted& x, const Wanted& y) { return x.ring != y.ring ? x.ring < y.ring : x.dist - y.dist < 0; });
  if (s.chunks.size() > s.wanted.size() + at(s.keep)) {
    std::set<std::string> near;
    for (const Wanted& w : s.wanted) near.insert(key_of(w.cx, w.cz));
    std::vector<WorldChunkState*> far;
    for (const auto& c : s.order)
      if (!near.count(key_of(c->cx, c->cz))) far.push_back(c.get());
    const auto dist = [&](const WorldChunkState* c) { return dhypot((c->cx + 0.5) * cs - v.center[0], (c->cz + 0.5) * cs - v.center[2]); };
    std::stable_sort(far.begin(), far.end(), [&](const WorldChunkState* x, const WorldChunkState* y) { return dist(y) - dist(x) < 0; });
    const std::size_t drop = s.chunks.size() - s.wanted.size() - at(s.keep);
    for (std::size_t n = 0; n < drop && n < far.size(); ++n) {
      const std::string kk = key_of(far[n]->cx, far[n]->cz);
      s.chunks.erase(kk);
      s.baked.erase(kk);
      WorldChunkState* gone = far[n];
      s.order.erase(std::find_if(s.order.begin(), s.order.end(), [gone](const auto& c) { return c.get() == gone; }));
    }
  }
  if (s.job && std::none_of(s.wanted.begin(), s.wanted.end(), [&s](const Wanted& w) { return w.cx == s.job->cx && w.cz == s.job->cz; })) s.job.reset();
  if (s.floor)
    for (const Wanted& w : s.wanted) {
      if (w.ring > 0 || s.baked.count(key_of(w.cx, w.cz))) continue;
      const WorldChunkState& c = s.chunk(w.cx, w.cz);
      GroundView fv;
      fv.yaw = v.yaw;
      fv.pitch = v.pitch;
      fv.pixels_per_metre = *s.floor;
      const GroundSurface surface = s.surface_of(c);
      const AutoTiles tiles = terrain::auto_tile(*c.terrain);
      GroundLayer L = terrain::bake_chunk(s.input_of(c, fv, tiles, s.palette, s.style, surface));
      s.bake_ms += 0;
      s.baked[key_of(w.cx, w.cz)] = {s.bake_key_of(c, fv), std::move(L), *s.floor};
      s.baked_n += 1;
    }
  std::vector<std::array<int, 2>> out;
  for (const Wanted& w : s.wanted)
    if (w.ring == 0) out.push_back({w.cx, w.cz});
  return out;
}

int WorldBaker::bake(double ms) {
  State& s = *state_;
  if (!s.view) return 0;
  const GroundView view = *s.view;
  const double until = now_ms() + ms;
  int done = 0;
  for (bool first = true; first || now_ms() < until; first = false) {
    if (!s.job) {
      const Wanted* next = nullptr;
      std::string next_key;
      for (const Wanted& w : s.wanted) {
        const WorldChunkState* c = s.find(key_of(w.cx, w.cz));
        if (!c) {
          next = &w;
          break;
        }
        const std::string bk = s.bake_key_of(*c, view);
        const auto have = s.baked.find(key_of(w.cx, w.cz));
        if (have == s.baked.end() || have->second.bake_key != bk) {
          next = &w;
          next_key = bk;
          break;
        }
      }
      if (!next) break;
      const WorldChunkState& c = s.chunk(next->cx, next->cz);
      if (next_key.empty()) next_key = s.bake_key_of(c, view);
      auto job = std::make_unique<Job>(Job{next->cx, next->cz, next_key, view.pixels_per_metre, s.palette, s.style, s.surface_of(c), terrain::auto_tile(*c.terrain), nullptr});
      job->work = std::make_unique<ChunkBakeJob>(s.input_of(c, view, job->auto_tiles, job->palette, job->style, job->surface));
      s.job = std::move(job);
      if (now_ms() >= until) break;
    }
    if (!s.job->work->step(256)) continue;
    GroundLayer L = s.job->work->result();
    s.baked[key_of(s.job->cx, s.job->cz)] = {s.job->bake_key, std::move(L), s.job->k};
    s.baked_n += 1;
    done += 1;
    s.job.reset();
  }
  return done;
}

std::vector<WorldLayerToDraw> WorldBaker::layers() const {
  const State& s = *state_;
  std::vector<WorldLayerToDraw> out;
  if (!s.view) return out;
  for (const Wanted& w : s.wanted) {
    if (w.ring > 0) continue;
    const auto b = s.baked.find(key_of(w.cx, w.cz));
    if (b != s.baked.end()) out.push_back({b->second.bake_key, &b->second.layer, static_cast<double>(w.cx) * 65536 + w.cz, b->second.k});
  }
  return out;
}

std::vector<std::array<int, 2>> WorldBaker::paint(std::span<const std::array<int, 2>> tiles, std::string_view name) {
  State& s = *state_;
  const int b = s.table->index(name);
  std::vector<std::array<int, 2>> touched;
  const auto floor_div = [](int a, int c) { return static_cast<int>(std::floor(static_cast<double>(a) / c)); };
  for (const auto& [i, j] : tiles) {
    const int ty = ground_type_at(*s.table, *s.types, b, i, j, s.ground_seed);
    for (int dz = -1; dz <= 1; ++dz)
      for (int dx = -1; dx <= 1; ++dx) {
        const int cx = floor_div(i + dx * APRON, s.C), cz = floor_div(j + dz * APRON, s.C);
        WorldChunkState* c = s.find(key_of(cx, cz));
        if (!c) continue;
        TileLayers& L = c->layers;
        const int li = i - L.i0, lj = j - L.j0;
        if (li < 0 || lj < 0 || li >= L.w || lj >= L.d) continue;
        const std::size_t k = at(lj * L.w + li);
        if (L.water[k] != -32768 && L.water[k] > L.height[k]) continue;
        const auto& type = s.types->get(L.type[k]);
        if (type.cost == 0 || type.name == "road" || type.name == "path" || type.name == "flagstone") continue;
        L.type[k] = static_cast<std::uint8_t>(ty);
        L.biome[k] = static_cast<std::uint8_t>(b);
        c->terrain->type[k] = static_cast<std::uint8_t>(ty);
        c->version += 1;
        if (std::find(touched.begin(), touched.end(), std::array<int, 2>{cx, cz}) == touched.end()) touched.push_back({cx, cz});
      }
    s.overlay[key_of(i, j)] = {ty, b};
    s.painted += 1;
  }
  for (const auto& [cx, cz] : touched) {
    WorldChunkState& c = *s.find(key_of(cx, cz));
    const TileLayers& L = c.layers;
    c.hash = hash_layers(L, L.i0, L.j0, L.i0 + L.w, L.j0 + L.d);
  }
  return touched;
}

int WorldBaker::biome_at(int i, int j) const {
  const State& s = *state_;
  const auto o = s.overlay.find(key_of(i, j));
  if (o != s.overlay.end()) return o->second.biome;
  const int cx = static_cast<int>(std::floor(static_cast<double>(i) / s.C)), cz = static_cast<int>(std::floor(static_cast<double>(j) / s.C));
  if (const WorldChunkState* c = s.find(key_of(cx, cz))) {
    const TileLayers& L = c->layers;
    return L.biome[at((j - L.j0) * L.w + (i - L.i0))];
  }
  return s.stream->overworld() ? s.stream->overworld()->column(i, j).biome : 0;
}

bool WorldBaker::ready() const {
  const State& s = *state_;
  if (!s.view) return false;
  for (const Wanted& w : s.wanted) {
    if (w.ring > 0) continue;
    const WorldChunkState* c = s.find(key_of(w.cx, w.cz));
    const auto b = s.baked.find(key_of(w.cx, w.cz));
    if (!c || b == s.baked.end() || b->second.bake_key != s.bake_key_of(*c, *s.view)) return false;
  }
  return true;
}

WorldBakerStats WorldBaker::stats() const {
  const State& s = *state_;
  WorldBakerStats out;
  out.generated = s.generated;
  out.gen_ms = s.gen_ms;
  out.baked = s.baked_n;
  out.bake_ms = s.bake_ms;
  out.last_bake_ms = s.last_bake_ms;
  out.layers = static_cast<int>(s.baked.size());
  out.painted = s.painted;
  for (const Wanted& w : s.wanted) {
    const WorldChunkState* c = s.find(key_of(w.cx, w.cz));
    const auto b = s.baked.find(key_of(w.cx, w.cz));
    if (!c || !s.view || b == s.baked.end() || b->second.bake_key != s.bake_key_of(*c, *s.view)) out.queued += 1;
  }
  return out;
}

}  // namespace keel::worldgen
