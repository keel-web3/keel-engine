// packages/terrain/src/colliders.ts.
#include <algorithm>
#include <cmath>
#include <limits>

#include "keel/plain.hpp"
#include "keel/terrain_colliders.hpp"

namespace keel::terrain {
namespace {
constexpr double kPi = 3.141592653589793;
void save_list(PlainWriter& w, const std::vector<Collider>& list) {
  w.value(static_cast<std::uint32_t>(list.size()));
  for (const Collider& c : list) {
    w.value(c.solid.c);
    w.value(c.solid.h);
    w.value(c.solid.yaw);
    w.value(c.solid.lo);
    w.value(static_cast<std::uint8_t>(c.solid.wedge));
    w.value(static_cast<std::int32_t>(c.mat));
  }
}
std::vector<Collider> load_list(PlainReader& r) {
  std::vector<Collider> list(r.value<std::uint32_t>());
  for (Collider& c : list) {
    c.solid.c = r.value<Vec3>();
    c.solid.h = r.value<Vec3>();
    c.solid.yaw = r.value<double>();
    c.solid.lo = r.value<double>();
    c.solid.wedge = r.value<std::uint8_t>() != 0;
    c.mat = r.value<std::int32_t>();
  }
  return list;
}
}  // namespace

const std::array<double, 4> kRampYaw{kPi, -kPi / 2, 0, kPi / 2};

ChunkColliders chunk_colliders(const Terrain& t, int c, const ColliderOptions& options) {
  const auto [i0, j0, i1, j1] = t.chunk_rect(c);
  const double ts = t.tile_size, sh = t.step_height;
  const int w = i1 - i0, d = j1 - j0;
  int low = std::numeric_limits<int>::max();
  for (int j = std::max(0, j0 - 1); j < std::min(t.depth, j1 + 1); j += 1)
    for (int i = std::max(0, i0 - 1); i < std::min(t.width, i1 + 1); i += 1) low = std::min(low, static_cast<int>(t.height[static_cast<std::size_t>(t.index(i, j))]));
  const double bottom = options.floor.value_or(low - 1) * sh;
  ChunkColliders out;
  out.chunk = c;
  const auto cell = [&](int a, int b) { return static_cast<std::size_t>(b * w + a); };
  const auto tile = [&](int a, int b) { return static_cast<std::size_t>(t.index(i0 + a, j0 + b)); };
  // Columns: every tile's ground top (a ramp's lower level), merged greedily.
  std::vector<int> top(static_cast<std::size_t>(w * d));
  for (int j = 0; j < d; j += 1)
    for (int i = 0; i < w; i += 1) top[cell(i, j)] = t.height[tile(i, j)];
  std::vector<std::uint8_t> used(static_cast<std::size_t>(w * d));
  for (int j = 0; j < d; j += 1)
    for (int i = 0; i < w; i += 1) {
      if (used[cell(i, j)]) continue;
      const int lv = top[cell(i, j)];
      int iw = 1;
      while (i + iw < w && !used[cell(i + iw, j)] && top[cell(i + iw, j)] == lv) iw += 1;
      int jd = 1;
      for (bool grow = true; grow && j + jd < d;) {
        for (int a = 0; a < iw; a += 1)
          if (used[cell(i + a, j + jd)] || top[cell(i + a, j + jd)] != lv) {
            grow = false;
            break;
          }
        if (grow) jd += 1;
      }
      for (int b = 0; b < jd; b += 1) std::fill_n(used.begin() + static_cast<std::ptrdiff_t>(cell(i, j + b)), iw, std::uint8_t{1});
      const double y1 = lv * sh;
      if (y1 <= bottom) continue;
      Collider box;
      box.solid.c = {(i0 + i + iw / 2.0) * ts, (bottom + y1) / 2, (j0 + j + jd / 2.0) * ts};
      box.solid.h = {(iw * ts) / 2, (y1 - bottom) / 2, (jd * ts) / 2};
      box.mat = t.type[tile(i, j)];
      out.boxes.push_back(box);
    }
  // Ramps: a wedge each, side-by-side ones (same level, same way) merged across their rise.
  std::vector<std::uint8_t> done(static_cast<std::size_t>(w * d));
  for (int j = 0; j < d; j += 1)
    for (int i = 0; i < w; i += 1) {
      const auto k = tile(i, j);
      if (done[cell(i, j)] || !(t.flags[k] & kRamp)) continue;
      const int dir = t.dir[k], h = t.height[k];
      const bool along_z = dir == 0 || dir == 2;
      const auto same = [&](int a, int b) {
        if (a >= w || b >= d || done[cell(a, b)]) return false;
        const auto kk = tile(a, b);
        return (t.flags[kk] & kRamp) != 0 && t.dir[kk] == dir && t.height[kk] == h;
      };
      int n = 1;
      while (along_z ? same(i + n, j) : same(i, j + n)) n += 1;
      for (int s = 0; s < n; s += 1) done[cell(along_z ? i + s : i, along_z ? j : j + s)] = 1;
      const double cx = along_z ? (i0 + i + n / 2.0) * ts : (i0 + i + 0.5) * ts;
      const double cz = along_z ? (j0 + j + 0.5) * ts : (j0 + j + n / 2.0) * ts;
      Collider wedge;
      wedge.solid.c = {cx, (h + 0.5) * sh, cz};
      wedge.solid.h = {(n * ts) / 2, sh / 2, ts / 2};
      wedge.solid.yaw = kRampYaw[static_cast<std::size_t>(dir)];
      wedge.solid.wedge = true;
      wedge.solid.lo = 0;
      wedge.mat = t.type[k];
      out.wedges.push_back(wedge);
    }
  // Decks: slabs along their spans.
  if (options.decks) {
    std::vector<std::uint8_t> seen(static_cast<std::size_t>(w * d));
    for (int j = 0; j < d; j += 1)
      for (int i = 0; i < w; i += 1) {
        const auto k = tile(i, j);
        if (seen[cell(i, j)] || !(t.flags[k] & kBridge)) continue;
        const int axis = t.dir[k], lv = t.deck[k];
        const auto same = [&](int a, int b) {
          if (a >= w || b >= d || seen[cell(a, b)]) return false;
          const auto kk = tile(a, b);
          return (t.flags[kk] & kBridge) != 0 && t.dir[kk] == axis && t.deck[kk] == lv;
        };
        int n = 1;
        while (axis == 1 ? same(i + n, j) : same(i, j + n)) n += 1;
        for (int s = 0; s < n; s += 1) seen[cell(axis == 1 ? i + s : i, axis == 1 ? j : j + s)] = 1;
        const double y1 = lv * sh, thick = options.deck_thickness;
        Collider box;
        box.solid.c = {axis == 1 ? (i0 + i + n / 2.0) * ts : (i0 + i + 0.5) * ts, y1 - thick / 2, axis == 1 ? (j0 + j + 0.5) * ts : (j0 + j + n / 2.0) * ts};
        box.solid.h = {axis == 1 ? (n * ts) / 2 : ts / 2, thick / 2, axis == 1 ? ts / 2 : (n * ts) / 2};
        box.mat = kDeckMat;
        out.boxes.push_back(box);
      }
  }
  out.version = t.chunk_version[static_cast<std::size_t>(c)];
  return out;
}

TerrainColliders terrain_colliders(const Terrain& t, const ColliderOptions& options) {
  TerrainColliders out;
  for (int c = 0; c < t.chunks_x * t.chunks_z; c += 1) out.chunks.push_back(chunk_colliders(t, c, options));
  for (const ChunkColliders& x : out.chunks) {
    out.boxes.insert(out.boxes.end(), x.boxes.begin(), x.boxes.end());
    out.wedges.insert(out.wedges.end(), x.wedges.begin(), x.wedges.end());
  }
  return out;
}

NearColliders colliders_near(const Terrain& t, double x, double z, double radius, std::map<int, ChunkColliders>* cache, const ColliderOptions& options) {
  const double cs = t.chunk * t.tile_size;
  NearColliders out;
  const auto cj0 = static_cast<int>(std::max(0.0, std::floor((z - radius) / cs))), cj1 = static_cast<int>(std::min<double>(t.chunks_z - 1, std::floor((z + radius) / cs)));
  const auto ci0 = static_cast<int>(std::max(0.0, std::floor((x - radius) / cs))), ci1 = static_cast<int>(std::min<double>(t.chunks_x - 1, std::floor((x + radius) / cs)));
  for (int cj = cj0; cj <= cj1; cj += 1)
    for (int ci = ci0; ci <= ci1; ci += 1) {
      const int c = cj * t.chunks_x + ci;
      ChunkColliders local;
      const ChunkColliders* cc = nullptr;
      if (cache) {
        const auto it = cache->find(c);
        if (it != cache->end() && it->second.version == t.chunk_version[static_cast<std::size_t>(c)]) cc = &it->second;
      }
      if (!cc) {
        local = chunk_colliders(t, c, options);
        cc = &local;
        if (cache) cc = &(*cache)[c], (*cache)[c] = std::move(local);
      }
      out.boxes.insert(out.boxes.end(), cc->boxes.begin(), cc->boxes.end());
      out.wedges.insert(out.wedges.end(), cc->wedges.begin(), cc->wedges.end());
    }
  return out;
}

std::vector<Solid> solids_of(std::span<const Collider> list) {
  std::vector<Solid> out;
  out.reserve(list.size());
  for (const Collider& c : list) out.push_back(c.solid);
  return out;
}
std::array<int, 2> collider_tile(const Terrain& t, double x, double z) { return t.tile_at(x, z); }

std::vector<std::uint8_t> save_colliders(const ChunkColliders& c) {
  PlainWriter w;
  w.value(static_cast<std::int32_t>(c.chunk));
  w.value(c.version);
  save_list(w, c.boxes);
  save_list(w, c.wedges);
  return w.take();
}
ChunkColliders load_colliders(std::span<const std::uint8_t> bytes) {
  PlainReader r(bytes);
  ChunkColliders c;
  c.chunk = r.value<std::int32_t>();
  c.version = r.value<std::uint32_t>();
  c.boxes = load_list(r);
  c.wedges = load_list(r);
  return c;
}

}  // namespace keel::terrain
