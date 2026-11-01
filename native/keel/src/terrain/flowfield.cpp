// packages/terrain/src/flowfield.ts. Dial's bucket queue over whole-number costs. The TS keeps its scratch between calls for speed;
// here it's local, so two threads can each run one.
#include <algorithm>
#include <cmath>

#include "keel/dmath.hpp"
#include "keel/plain.hpp"
#include "keel/terrain_path.hpp"

namespace keel::terrain {
namespace {

constexpr int kOrth = 5, kDiag = 7, kBuckets = 2048, kMask = kBuckets - 1;
constexpr double kInv = 1 / 1.4142135623730951;
constexpr std::array<double, 8> vectors_of(const std::array<int, 8>& a) {
  std::array<double, 8> v{};
  for (std::size_t d = 0; d < 8; d += 1) v[d] = d & 1 ? a[d] * kInv : a[d];
  return v;
}
constexpr std::array<double, 8> kVx = vectors_of(kDx8), kVz = vectors_of(kDz8);

}  // namespace

FlowField flow_field(const PathGrid& g, std::span<const int> goals_in, const FlowOptions& o) {
  const int width = g.width, depth = g.depth, n = width * depth;
  const auto within = o.within;
  FlowField f;
  f.width = width;
  f.depth = depth;
  for (const int k : goals_in)
    if (k >= 0 && k < n && g.cost[static_cast<std::size_t>(k)] > 0 && (within.empty() || within[static_cast<std::size_t>(k)] == 1)) f.goals.push_back(k);
  if (o.into && o.into->dist.size() == static_cast<std::size_t>(n)) {
    f.dist = std::move(o.into->dist);
    f.dir = std::move(o.into->dir);
  }
  f.dist.assign(static_cast<std::size_t>(n), kUnreached);
  f.dir.assign(static_cast<std::size_t>(n), kNone);
  std::vector<std::uint32_t>& dist = f.dist;
  std::vector<std::int32_t> head(kBuckets, -1), node, next;
  long long queued = 0;
  const auto push = [&](int k, long long d) {
    const auto b = static_cast<std::size_t>(d & kMask);
    node.push_back(k);
    next.push_back(head[b]);
    head[b] = static_cast<std::int32_t>(node.size()) - 1;
    queued += 1;
  };
  for (const int k : f.goals)
    if (dist[static_cast<std::size_t>(k)] != 0) {
      dist[static_cast<std::size_t>(k)] = 0;
      push(k, 0);
    }
  long long cur = 0;
  int reached = 0;
  while (queued > 0) {
    const auto b = static_cast<std::size_t>(cur & kMask);
    int e = head[b];
    while (e != -1) {
      head[b] = next[static_cast<std::size_t>(e)];
      queued -= 1;
      const int v = node[static_cast<std::size_t>(e)];
      e = head[b];
      if (dist[static_cast<std::size_t>(v)] != cur) continue;
      reached += 1;
      const int vi = v % width, vj = (v - vi) / width;
      const int lv = g.links[static_cast<std::size_t>(v)], cv = g.cost[static_cast<std::size_t>(v)];
      for (std::size_t d = 0; d < 8; d += 1) {
        if (!(lv & (1 << d))) continue;
        const int u = (vj + kDz8[d]) * width + vi + kDx8[d];
        if (!within.empty() && within[static_cast<std::size_t>(u)] != 1) continue;
        const long long nd = cur + (d & 1 ? kDiag : kOrth) * cv;
        if (nd < dist[static_cast<std::size_t>(u)] && static_cast<double>(nd) <= o.max_dist) {
          dist[static_cast<std::size_t>(u)] = static_cast<std::uint32_t>(nd);
          push(u, nd);
        }
      }
    }
    cur += 1;
  }
  // Directions: each reached tile steps to the neighbour its best way runs through.
  for (int k = 0; k < n; k += 1) {
    const std::uint32_t dk = dist[static_cast<std::size_t>(k)];
    if (dk == kUnreached) continue;
    if (dk == 0) {
      f.dir[static_cast<std::size_t>(k)] = kGoal;
      continue;
    }
    const int i = k % width, j = (k - i) / width, lk = g.links[static_cast<std::size_t>(k)];
    long long best = kUnreached, best_d = kUnreached;
    int bd = kNone;
    for (std::size_t d = 0; d < 8; d += 1) {
      if (!(lk & (1 << d))) continue;
      const auto v = static_cast<std::size_t>((j + kDz8[d]) * width + i + kDx8[d]);
      const std::uint32_t dv = dist[v];
      if (dv == kUnreached) continue;
      const long long via = static_cast<long long>(dv) + (d & 1 ? kDiag : kOrth) * g.cost[v];
      if (via < best || (via == best && dv < best_d)) {
        best = via;
        best_d = dv;
        bd = static_cast<int>(d);
      }
    }
    f.dir[static_cast<std::size_t>(k)] = static_cast<std::uint8_t>(bd);
  }
  f.reached = reached;
  return f;
}

std::vector<std::array<int, 2>> follow_field(const FlowField& f, int i, int j, std::optional<int> max) {
  std::vector<std::array<int, 2>> out;
  int k = j * f.width + i;
  if (f.dir[static_cast<std::size_t>(k)] == kNone) return out;
  const int limit = max.value_or(f.width * f.depth);
  for (int s = 0; s < limit; s += 1) {
    const int ci = k % f.width, cj = (k - ci) / f.width;
    out.push_back({ci, cj});
    const int d = f.dir[static_cast<std::size_t>(k)];
    if (d == kGoal || d == kNone) break;
    k = (cj + kDz8[static_cast<std::size_t>(d)]) * f.width + ci + kDx8[static_cast<std::size_t>(d)];
  }
  return out;
}

std::array<double, 2> steer(const FlowField& f, double x, double z, double tile_size) {
  const double fx = x / tile_size - 0.5, fz = z / tile_size - 0.5;
  const double fi = std::floor(fx), fj = std::floor(fz);
  const int i0 = static_cast<int>(fi), j0 = static_cast<int>(fj);
  const double u = fx - fi, v = fz - fj;
  double sx = 0, sz = 0;
  const double here = std::floor(z / tile_size) * f.width + std::floor(x / tile_size);
  const int hd = here >= 0 && here < static_cast<double>(f.dir.size()) ? f.dir[static_cast<std::size_t>(here)] : kNone;
  for (int c = 0; c < 4; c += 1) {
    const int i = i0 + (c & 1), j = j0 + (c >> 1);
    if (i < 0 || j < 0 || i >= f.width || j >= f.depth) continue;
    const int d = f.dir[static_cast<std::size_t>(j * f.width + i)];
    if (d >= kGoal) continue;
    const double w = (c & 1 ? u : 1 - u) * (c >> 1 ? v : 1 - v);
    sx += kVx[static_cast<std::size_t>(d)] * w;
    sz += kVz[static_cast<std::size_t>(d)] * w;
  }
  if (hd < kGoal && sx * kVx[static_cast<std::size_t>(hd)] + sz * kVz[static_cast<std::size_t>(hd)] <= 0.1) {
    sx = kVx[static_cast<std::size_t>(hd)];
    sz = kVz[static_cast<std::size_t>(hd)];
  }
  const double L = dhypot(sx, sz);
  if (L < 1e-9) return {0, 0};
  return {sx / L, sz / L};
}

std::vector<std::uint8_t> save_flow(const FlowField& f) {
  PlainWriter w;
  w.value(static_cast<std::int32_t>(f.width));
  w.value(static_cast<std::int32_t>(f.depth));
  w.value(static_cast<std::int32_t>(f.reached));
  w.array(f.dist);
  w.array(f.dir);
  w.array(f.goals);
  return w.take();
}
FlowField load_flow(std::span<const std::uint8_t> bytes) {
  PlainReader r(bytes);
  FlowField f;
  f.width = r.value<std::int32_t>();
  f.depth = r.value<std::int32_t>();
  f.reached = r.value<std::int32_t>();
  f.dist = r.array<std::uint32_t>();
  f.dir = r.array<std::uint8_t>();
  f.goals = r.array<int>();
  return f;
}

FlowCache::Field FlowCache::get(const std::string& key, const Make& make) {
  const auto it = map_.find(key);
  if (it != map_.end()) {
    hits_ += 1;
    rows_.splice(rows_.end(), rows_, it->second);
    return it->second->second;
  }
  misses_ += 1;
  std::optional<FlowField> spare;
  if (size() >= capacity_ && !rows_.empty()) {
    if (rows_.front().second.use_count() == 1) spare = *rows_.front().second;
    map_.erase(rows_.front().first);
    rows_.pop_front();
  }
  auto made = std::make_shared<const FlowField>(make(spare ? &*spare : nullptr));
  rows_.emplace_back(key, made);
  map_[key] = std::prev(rows_.end());
  return made;
}
void FlowCache::clear() {
  rows_.clear();
  map_.clear();
}

}  // namespace keel::terrain
