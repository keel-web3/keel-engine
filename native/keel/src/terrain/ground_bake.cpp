// packages/terrain/src/ground-bake.ts: which chunk layers a view needs, their keys, and a baker working through them.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>

#include "keel/dmath.hpp"
#include "keel/jsmath.hpp"
#include "keel/js_math.hpp"
#include "keel/js_number.hpp"
#include "keel/json.hpp"
#include "keel/terrain_ground.hpp"

namespace keel::terrain {
namespace {
constexpr double kTierSpan = 1e9;
constexpr double kInf = std::numeric_limits<double>::infinity();
std::string f4(double v) { return js_to_fixed(v, 4); }
std::string base36(std::uint32_t h) {
  if (!h) return "0";
  std::string out;
  while (h) {
    out.insert(out.begin(), "0123456789abcdefghijklmnopqrstuvwxyz"[h % 36]);
    h /= 36;
  }
  return out;
}
double now_ms() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
}  // namespace

double tier_priority(BakeTier tier, double p) {
  const double rank = tier == BakeTier::main ? 2 : tier == BakeTier::foreground ? 1 : 0;
  return rank * kTierSpan + js::max(-kTierSpan / 2 + 1, js::min(kTierSpan / 2 - 1, p));
}

std::string ground_key(const Terrain& t, int chunk, const GroundView& view, const GroundStyle& style, std::string_view palette_key, std::string_view extras_key, std::string_view surface_key) {
  const auto [i0, j0, i1, j1] = t.chunk_rect(chunk);
  const std::uint32_t h = hash_tiles(t, i0 - 2, j0 - 2, i1 + 2, j1 + 2);
  std::string key = "ground|" + t.id + "|" + std::to_string(chunk) + "|" + base36(h) + "|k" + js::number_text(view.pixels_per_metre) + "|p" + f4(view.pitch) + "|y" + f4(view.yaw) + "|" + ground_style_key(style) + "|" + std::string(palette_key) + "|" + std::string(extras_key);
  if (!surface_key.empty()) key += "|" + std::string(surface_key);
  return key;
}

std::string surface_chunk_key(const Terrain& t, int chunk, const GroundSurface* surface) {
  if (!surface) return "";
  const auto [i0, j0, i1, j1] = t.chunk_rect(chunk);
  return surface->key + "." + base36(hash_biome(t, surface->biome, i0 - 2, j0 - 2, i1 + 2, j1 + 2, surface->light));
}

GroundJob ground_job(const Terrain& t, int chunk, const GroundView& view, const GroundStyle& style, std::string_view palette_key, std::string_view extras_key, std::string_view surface_key) {
  const auto [i0, j0, i1, j1] = t.chunk_rect(chunk);
  const double size = (i1 - i0) * t.tile_size * view.pixels_per_metre;
  GroundJob job;
  job.key = ground_key(t, chunk, view, style, palette_key, extras_key, surface_key);
  job.design = "ground:" + t.id + ":" + std::to_string(chunk);
  job.clip = "ground";
  job.w = static_cast<int>(std::ceil(size));
  job.h = static_cast<int>(std::ceil(size * jsmath::sin(view.pitch)));
  job.pixels_per_metre = view.pixels_per_metre;
  job.pitch = view.pitch;
  job.style = ground_style_key(style);
  job.chunk = chunk;
  job.hash = hash_tiles(t, i0 - 2, j0 - 2, i1 + 2, j1 + 2);
  job.yaw = view.yaw;
  return job;
}

std::vector<ChunkNear> chunks_in(const Terrain& t, const std::array<double, 4>& rect, int pad, std::optional<std::array<double, 2>> from_in) {
  const std::array<double, 2> from = from_in ? *from_in : std::array<double, 2>{(rect[0] + rect[2]) / 2, (rect[1] + rect[3]) / 2};
  const double cs = t.chunk * t.tile_size;
  std::vector<ChunkNear> out;
  const double a0 = std::floor(rect[0] / cs), a1 = std::floor(rect[2] / cs), b0 = std::floor(rect[1] / cs), b1 = std::floor(rect[3] / cs);
  for (double cj = js::max(0, b0 - pad); cj <= js::min(t.chunks_z - 1, b1 + pad); cj += 1)
    for (double ci = js::max(0, a0 - pad); ci <= js::min(t.chunks_x - 1, a1 + pad); ci += 1) {
      const double ring = js::max(js::max(0, a0 - ci), js::max(ci - a1, js::max(b0 - cj, cj - b1)));
      out.push_back({static_cast<int>(cj) * t.chunks_x + static_cast<int>(ci), dhypot((ci + 0.5) * cs - from[0], (cj + 0.5) * cs - from[1]), static_cast<int>(ring)});
    }
  std::stable_sort(out.begin(), out.end(), [](const ChunkNear& x, const ChunkNear& y) {
    if (x.ring != y.ring) return x.ring < y.ring;
    if (x.dist != y.dist) return x.dist < y.dist;
    return x.chunk < y.chunk;
  });
  return out;
}

double ground_priority(double dist, int ring) { return tier_priority(BakeTier::background, ring == 0 ? 1e6 - dist : 1e3 - ring * 100 - dist * 0.01); }

std::array<double, 4> ground_rect_for(const PlanView& view, double lo, double hi) {
  const ViewAxes a = view_axes(view);
  double x0 = kInf, z0 = kInf, x1 = -kInf, z1 = -kInf;
  for (const auto& corner : {std::array<double, 2>{0, 0}, {view.width, 0}, {0, view.height}, {view.width, view.height}})
    for (const double y : {lo, hi}) {
      const double u = (corner[0] - view.width / 2) / view.pixels_per_metre, v = (view.height / 2 - corner[1]) / view.pixels_per_metre;
      const V3 o{view.center[0] + a.right[0] * u + a.up[0] * v, view.center[1] + a.up[1] * v, view.center[2] + a.right[2] * u + a.up[2] * v};
      const double tt = (y - o[1]) / a.forward[1];
      const double cx = o[0] + a.forward[0] * tt, cz = o[2] + a.forward[2] * tt;
      x0 = js::min(x0, cx);
      z0 = js::min(z0, cz);
      x1 = js::max(x1, cx);
      z1 = js::max(z1, cz);
    }
  return {x0, z0, x1, z1};
}

std::shared_ptr<const BakedSprite> sprite_of_layer(const std::string& key, const GroundLayer& L) {
  if (L.sprite->key == key) return L.sprite;
  auto s = std::make_shared<BakedSprite>(*L.sprite);
  s->key = key;
  return s;
}
GroundLayer layer_of_sprite(const Terrain& t, std::shared_ptr<const BakedSprite> s, int chunk, const GroundView& view) {
  GroundLayer L;
  L.chunk = chunk;
  L.w = s->w;
  L.h = s->h;
  L.gx0 = -s->ax;
  L.gy0 = -s->ay;
  L.stats = {0, s->w * s->h, 0};
  L.sprite = std::move(s);
  L.depth_ref = depth_ref_of(t, chunk, view_axes(view));
  L.depth_step = depth_step_of(t);
  return L;
}

struct GroundBaker::Impl {
  Terrain& t;
  std::shared_ptr<const GroundPalette> palette;
  GroundStyle style;
  std::function<std::vector<GroundExtra>(int)> extras;
  std::function<std::string(int)> extras_key;
  std::shared_ptr<SpriteCache> cache;
  int prefetch, keep_scales, seed;
  std::shared_ptr<const GroundSurface> surface;
  std::optional<double> floor;
  BakeQueue<GroundJob> queue;
  AutoTiles auto_tiles;
  struct Held {
    std::shared_ptr<const GroundLayer> layer;
    double k = 0;
    int at = 0;
  };
  std::map<std::string, Held> layers;
  struct Slot {
    int chunk = 0;
    double k = 0;
    std::string key;
  };
  std::vector<Slot> current;  // in the order first set, as a Map keeps them
  std::optional<PlanView> view;
  std::vector<int> visible;
  std::map<int, GroundJob> wanted;
  struct Working {
    GroundJob job;
    GroundStyle style;  // what the bake reads for as long as it runs
    std::shared_ptr<const GroundPalette> palette;
    std::shared_ptr<const GroundSurface> surface;
    std::unique_ptr<ChunkBakeJob> work;
  };
  std::unique_ptr<Working> job;
  int baked = 0;
  std::vector<double> recent_scales;
  double lo = 0, hi = 0;
  std::uint32_t seen_version;
  std::optional<std::array<int, 4>> pending;
  int bake_seq = 0, listener;

  explicit Impl(GroundBakerOptions&& o)
      : t(*o.terrain), palette(std::move(o.palette)), style(std::move(o.style)), extras(std::move(o.extras)), extras_key(std::move(o.extras_key)), cache(o.cache ? std::move(o.cache) : std::make_shared<SpriteCache>()),
        prefetch(o.prefetch), keep_scales(o.keep_scales), seed(o.seed), surface(std::move(o.surface)), floor(o.floor) {
    AutoOptions ao;
    ao.seed = seed;
    auto_tiles = auto_tile(t, ao);
    bounds();
    seen_version = t.version();
    listener = t.on_change([this](const TerrainChange& c) {
      if (pending) pending = std::array<int, 4>{std::min((*pending)[0], c.rect[0]), std::min((*pending)[1], c.rect[1]), std::max((*pending)[2], c.rect[2]), std::max((*pending)[3], c.rect[3])};
      else pending = c.rect;
    });
  }
  ~Impl() { t.off_change(listener); }
  void bounds() {
    double a = kInf, b = -kInf;
    for (const std::int16_t v : t.height) {
      if (v < a) a = v;
      if (v > b) b = v;
    }
    lo = (a - 2) * t.step_height;
    hi = (b + 2) * t.step_height + 12;
  }
  std::string key_of_extras(int chunk) const { return extras_key ? extras_key(chunk) : ""; }
  GroundJob job_for(int chunk, const GroundView& v) const { return ground_job(t, chunk, v, style, palette->key, key_of_extras(chunk), surface_chunk_key(t, chunk, surface.get())); }
  ChunkBakeInput input_for(int chunk, const GroundView& v, const std::string& key, const GroundStyle& s, const GroundPalette& p, const GroundSurface* sf) const {
    ChunkBakeInput in;
    in.terrain = &t;
    in.auto_tiles = &auto_tiles;
    in.chunk = chunk;
    in.view = v;
    in.palette = &p;
    in.style = &s;
    if (extras) in.extras = extras(chunk);
    in.seed = seed;
    in.surface = sf;
    in.key = key;
    return in;
  }
  void drop(const std::string& key) {
    layers.erase(key);
    cache->drop([&](const std::string& kk) { return kk == key; });
  }
  void store(const std::string& key, GroundLayer L, int chunk, double k) {
    auto layer = std::make_shared<const GroundLayer>(std::move(L));
    bake_seq += 1;
    layers[key] = {layer, k, bake_seq};
    const std::shared_ptr<const BakedSprite> sprite = layer->sprite;
    cache->add(std::span<const std::shared_ptr<const BakedSprite>>(&sprite, 1));
    for (Slot& s : current)
      if (s.chunk == chunk && s.k == k) {
        if (s.key != key) drop(s.key);
        s.key = key;
        return;
      }
    current.push_back({chunk, k, key});
  }
  std::vector<int> plan(const PlanView& v) {
    if (pending) {
      const auto p = *pending;
      pending.reset();
      refresh(p);
    } else if (t.version() != seen_version) refresh({0, 0, t.width, t.depth});
    view = v;
    if (std::find(recent_scales.begin(), recent_scales.end(), v.pixels_per_metre) == recent_scales.end()) {
      recent_scales.push_back(v.pixels_per_metre);
      if (static_cast<int>(recent_scales.size()) > keep_scales + 1) recent_scales.erase(recent_scales.begin());
    }
    const auto rect = ground_rect_for(v, lo, hi);
    const auto list = chunks_in(t, rect, prefetch, std::array<double, 2>{v.center[0], v.center[2]});
    visible.clear();
    for (const ChunkNear& c : list)
      if (c.ring == 0) visible.push_back(c.chunk);
    wanted.clear();
    const std::string style_key = ground_style_key(style);
    queue.clear([&](const GroundJob& j) { return j.pixels_per_metre != v.pixels_per_metre || j.yaw != v.yaw || j.pitch != v.pitch || j.style != style_key; });
    for (const ChunkNear& c : list) {
      GroundJob j = job_for(c.chunk, v);
      wanted[c.chunk] = j;
      if (layers.count(j.key) || (job && job->job.key == j.key)) continue;
      if (!queue.has(j.key)) queue.enqueue(std::span<const GroundJob>(&j, 1), ground_priority(c.dist, c.ring));
      queue.prioritise(j.design, ground_priority(c.dist, c.ring));
    }
    queue.clear([&](const GroundJob& j) {
      const auto it = wanted.find(j.chunk);
      return it == wanted.end() || it->second.key != j.key;
    });
    const std::string pose = "|p" + f4(v.pitch) + "|y" + f4(v.yaw) + "|";
    std::map<int, std::pair<std::string, int>> last_of;
    for (const auto& [key, held] : layers) {
      if (key.find(pose) == std::string::npos) continue;
      const auto have = last_of.find(held.layer->chunk);
      if (have == last_of.end() || held.at > have->second.second) last_of[held.layer->chunk] = {key, held.at};
    }
    std::vector<std::string> gone;
    for (const auto& [key, held] : layers) {
      const double k = held.k;
      const auto last = last_of.find(held.layer->chunk);
      if (std::find(recent_scales.begin(), recent_scales.end(), k) != recent_scales.end() || (floor && k == *floor) || (last != last_of.end() && last->second.first == key)) continue;
      gone.push_back(key);
    }
    for (const std::string& key : gone) {
      const int chunk = layers[key].layer->chunk;
      const double k = layers[key].k;
      drop(key);
      current.erase(std::remove_if(current.begin(), current.end(), [&](const Slot& s) { return s.chunk == chunk && s.k == k; }), current.end());
    }
    return visible;
  }
  void begin_next() {
    auto next = queue.take(1);
    if (next.empty()) return;
    job = std::make_unique<Working>();
    job->job = std::move(next[0]);
    job->style = style;
    job->palette = palette;
    job->surface = surface;
    const GroundView v{job->job.yaw, job->job.pitch, job->job.pixels_per_metre};
    job->work = std::make_unique<ChunkBakeJob>(input_for(job->job.chunk, v, job->job.key, job->style, *job->palette, job->surface.get()));
  }
  void finish() {
    GroundLayer L = job->work->result();
    const GroundJob j = job->job;
    store(j.key, std::move(L), j.chunk, j.pixels_per_metre);
    baked += 1;
    job.reset();
  }
  int bake(double ms) {
    const double until = now_ms() + ms;
    int finished = 0;
    for (bool first = true; first || now_ms() < until; first = false) {
      if (!job) begin_next();
      if (!job) break;
      if (!job->work->step(32)) continue;
      finish();
      finished += 1;
    }
    return finished;
  }
  int bake_units(int units) {
    int finished = 0;
    while (units > 0) {
      if (!job) begin_next();
      if (!job) break;
      const int slice = std::min(units, 32);
      units -= slice;
      if (!job->work->step(slice)) continue;
      finish();
      finished += 1;
    }
    return finished;
  }
  std::vector<LayerToDraw> draw() const {
    std::vector<LayerToDraw> out;
    if (!view) return out;
    const std::string pose = "|p" + f4(view->pitch) + "|y" + f4(view->yaw) + "|";
    for (const int chunk : visible) {
      const auto want = wanted.find(chunk);
      if (want != wanted.end()) {
        const auto it = layers.find(want->second.key);
        if (it != layers.end()) {
          out.push_back({want->second.key, it->second.layer, chunk, view->pixels_per_metre});
          continue;
        }
      }
      const Slot* best = nullptr;
      for (const Slot& s : current) {
        if (s.chunk != chunk || !layers.count(s.key)) continue;
        if (!best || std::fabs(std::log(s.k / view->pixels_per_metre)) < std::fabs(std::log(best->k / view->pixels_per_metre))) best = &s;
      }
      if (best && best->key.find(pose) != std::string::npos) out.push_back({best->key, layers.at(best->key).layer, chunk, best->k});
    }
    return out;
  }
  void refresh(const std::array<int, 4>& r) {
    AutoOptions ao;
    ao.rect = std::array<int, 4>{r[0] - 2, r[1] - 2, r[2] + 3, r[3] + 3};
    ao.seed = seed;
    auto_tile_into(t, auto_tiles, ao);
    bounds();
    seen_version = t.version();
  }
};

GroundBaker::GroundBaker(GroundBakerOptions options) : impl_(std::make_unique<Impl>(std::move(options))) {}
GroundBaker::~GroundBaker() = default;
SpriteCache& GroundBaker::cache() { return *impl_->cache; }
BakeQueue<GroundJob>& GroundBaker::queue() { return impl_->queue; }
const AutoTiles& GroundBaker::auto_tiles() const { return impl_->auto_tiles; }
void GroundBaker::set_style(GroundStyle style) { impl_->style = std::move(style); }
void GroundBaker::set_surface(std::shared_ptr<const GroundSurface> surface) { impl_->surface = std::move(surface); }
void GroundBaker::set_palette(std::shared_ptr<const GroundPalette> palette) { impl_->palette = std::move(palette); }
std::vector<int> GroundBaker::plan(const PlanView& view) { return impl_->plan(view); }
int GroundBaker::bake(double ms) { return impl_->bake(ms); }
int GroundBaker::bake_units(int units) { return impl_->bake_units(units); }
std::vector<LayerToDraw> GroundBaker::layers() const { return impl_->draw(); }
bool GroundBaker::ready() const {
  for (const int c : impl_->visible) {
    const auto w = impl_->wanted.find(c);
    if (w == impl_->wanted.end() || !impl_->layers.count(w->second.key)) return false;
  }
  return true;
}
bool GroundBaker::covered() const { return impl_->draw().size() >= impl_->visible.size(); }
BakerStats GroundBaker::stats() const { return {impl_->baked, static_cast<int>(impl_->queue.size()), static_cast<int>(impl_->layers.size()), impl_->cache->bytes()}; }
void GroundBaker::refresh() { impl_->refresh({0, 0, impl_->t.width, impl_->t.depth}); }
void GroundBaker::refresh(const std::array<int, 4>& rect) { impl_->refresh(rect); }
int GroundBaker::bake_floor(const GroundView& v) {
  Impl& s = *impl_;
  if (!s.floor) return 0;
  int n = 0;
  const GroundView fv{v.yaw, v.pitch, *s.floor};
  for (int c = 0; c < s.t.chunks_x * s.t.chunks_z; c += 1) {
    const GroundJob j = s.job_for(c, fv);
    if (s.layers.count(j.key)) continue;
    s.store(j.key, bake_chunk(s.input_for(c, fv, j.key, s.style, *s.palette, s.surface.get())), c, *s.floor);
    n += 1;
  }
  return n;
}

std::string extras_hash(std::span<const GroundExtra> list) {
  if (list.empty()) return "";
  using js::number_text;
  const auto v3 = [](const V3& v) { return "[" + number_text(v[0]) + "," + number_text(v[1]) + "," + number_text(v[2]) + "]"; };
  std::string text = "[";
  bool first = true;
  for (const GroundExtra& e : list) {
    text += (first ? "{\"c\":" : ",{\"c\":") + v3(e.c) + ",\"h\":" + v3(e.h);
    first = false;
    if (e.yaw) text += ",\"yaw\":" + number_text(*e.yaw);
    if (e.wedge) text += ",\"kind\":\"wedge\"";
    if (e.lo) text += ",\"lo\":" + number_text(*e.lo);
    text += ",\"mat\":" + json::quote(e.mat) + "}";
  }
  return hash_text(text + "]");
}

}  // namespace keel::terrain
