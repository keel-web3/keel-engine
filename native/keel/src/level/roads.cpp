// packages/level/src/roads.ts: A* over tiles, four ways, with straight water crossings a bridge can take.
#include <algorithm>
#include <cmath>
#include <limits>

#include "keel/dmath.hpp"
#include "keel/js_math.hpp"
#include "keel/level.hpp"
#include "keel/terrain_cliffs.hpp"

namespace keel::level {

using namespace terrain;

namespace {
constexpr double kInf = std::numeric_limits<double>::infinity();
// Flat and dry: the level it stands at, or nothing.
std::optional<int> flat_level(const Terrain& t, int i, int j) {
  const auto k = static_cast<std::size_t>(t.index(i, j));
  if (t.water_depth(i, j) > 0 || (t.flags[k] & kBlocked)) return std::nullopt;
  const auto c = corner_levels(t, i, j);
  return c[0] == c[1] && c[1] == c[2] && c[2] == c[3] ? std::optional<int>(c[0]) : std::nullopt;
}
int top(const Terrain& t, int i, int j) {
  const auto c = corner_levels(t, i, j);
  return *std::max_element(c.begin(), c.end());
}
}  // namespace

std::optional<std::vector<Tile>> road_path(const Terrain& t, Tile from, Tile to, const RoadOptions& o) {
  const int W = t.width, n = t.width * t.depth;
  const int road = t.types->has("road") ? t.types->id("road") : -1, lava = t.types->has("lava") ? t.types->id("lava") : -1;
  const auto cost = [&](int k) {
    const int ty = t.type[static_cast<std::size_t>(k)];
    if (ty == lava) return kInf;
    if (ty == road) return 0.35;
    const double c = t.types->get(ty).cost;
    return c <= 0 ? kInf : 0.6 + c * 0.35;
  };
  const auto S = static_cast<std::size_t>(n) * 5;
  std::vector<double> g(S, kInf);
  std::vector<int> prev(S, -1);
  std::vector<std::int16_t> bank(S, 0);
  std::vector<std::uint8_t> run(S, 0);
  std::vector<int> heap_k;
  std::vector<double> heap_f;
  const auto push = [&](int s, double f) {
    std::size_t i = heap_k.size();
    heap_k.push_back(s);
    heap_f.push_back(f);
    while (i > 0) {
      const std::size_t p = (i - 1) >> 1;
      if (heap_f[p] <= f) break;
      heap_k[i] = heap_k[p];
      heap_f[i] = heap_f[p];
      i = p;
    }
    heap_k[i] = s;
    heap_f[i] = f;
  };
  const auto pop = [&]() {
    const int top_k = heap_k[0];
    const int lk = heap_k.back();
    const double lf = heap_f.back();
    heap_k.pop_back();
    heap_f.pop_back();
    if (!heap_k.empty()) {
      std::size_t i = 0;
      for (;;) {
        const std::size_t l = 2 * i + 1, r = l + 1;
        std::size_t m = i;
        double mf = lf;
        if (l < heap_k.size() && heap_f[l] < mf) {
          m = l;
          mf = heap_f[l];
        }
        if (r < heap_k.size() && heap_f[r] < mf) {
          m = r;
          mf = heap_f[r];
        }
        if (m == i) break;
        heap_k[i] = heap_k[m];
        heap_f[i] = heap_f[m];
        i = m;
      }
      heap_k[i] = lk;
      heap_f[i] = lf;
    }
    return top_k;
  };
  const int goal = t.index(to[0], to[1]);
  const auto h = [&](int k) {
    const int i = k % W, j = (k - i) / W;
    return (std::abs(i - to[0]) + std::abs(j - to[1])) * 0.5;
  };
  const int start = t.index(from[0], from[1]) * 5 + 4;
  if (!flat_level(t, from[0], from[1]) && !t.is_ramp(from[0], from[1])) return std::nullopt;
  g[static_cast<std::size_t>(start)] = 0;
  push(start, h(start / 5));
  int found = -1;
  while (!heap_k.empty()) {
    const int s = pop();
    const auto su = static_cast<std::size_t>(s);
    const int k = s / 5, mode = s % 5;
    if (k == goal && mode == 4) {
      found = s;
      break;
    }
    const double gs = g[su];
    const int i = k % W, j = (k - i) / W;
    for (int d = 0; d < 4; ++d) {
      if (mode != 4 && d != mode) continue;  // (in water: straight on)
      const int ni = i + kDx4[static_cast<std::size_t>(d)], nj = j + kDz4[static_cast<std::size_t>(d)];
      if (!t.inside(ni, nj)) continue;
      const int nk = nj * W + ni;
      const auto nku = static_cast<std::size_t>(nk);
      if (o.avoid && (*o.avoid)[nku] && nk != goal) continue;
      const bool wet = t.water_depth(ni, nj) > 0;
      int ns = 0, nb = bank[su], nr = 0;
      double c = 0;
      if (mode == 4) {
        if (wet) {
          // (Off a flat dry bank into water: a crossing starts, at the bank's level; nothing under it may stand above.)
          const auto lv = flat_level(t, i, j);
          if (!lv || t.water[nku] > *lv || top(t, ni, nj) > *lv) continue;
          ns = nk * 5 + d;
          nb = *lv;
          nr = 1;
          c = o.water;
        } else {
          const auto a = edge_levels(t, i, j, d), b = edge_levels(t, ni, nj, opposite4(d));
          if (a[0] != b[0] || a[1] != b[1]) continue;  // (a cliff)
          ns = nk * 5 + 4;
          c = cost(nk);
        }
      } else {
        if (wet) {
          if (run[su] >= o.max_span || t.water[nku] > nb || top(t, ni, nj) > nb) continue;
          ns = nk * 5 + d;
          nr = run[su] + 1;
          c = o.water;
        } else {
          // (Out of the water onto a bank at the crossing's level, or not at all.)
          if (flat_level(t, ni, nj) != std::optional<int>(nb)) continue;
          ns = nk * 5 + 4;
          c = cost(nk);
        }
      }
      if (!std::isfinite(c)) continue;
      const double ng = gs + c;
      const auto nsu = static_cast<std::size_t>(ns);
      if (ng < g[nsu]) {
        g[nsu] = ng;
        prev[nsu] = s;
        bank[nsu] = static_cast<std::int16_t>(nb);
        run[nsu] = static_cast<std::uint8_t>(nr);
        push(ns, ng + h(nk));
      }
    }
  }
  if (found < 0) return std::nullopt;
  std::vector<Tile> out;
  for (int s = found; s >= 0; s = prev[static_cast<std::size_t>(s)]) {
    const int k = s / 5;
    out.push_back({k % W, k / W});
  }
  std::reverse(out.begin(), out.end());
  return out;
}

std::vector<std::array<int, 2>> road_network(const std::vector<Tile>& points, int extra) {
  const int n = static_cast<int>(points.size());
  struct Edge {
    double d;
    int a, b;
  };
  std::vector<Edge> edges;
  for (int a = 0; a < n; ++a)
    for (int b = a + 1; b < n; ++b) {
      const Tile& p = points[static_cast<std::size_t>(a)];
      const Tile& q = points[static_cast<std::size_t>(b)];
      edges.push_back({dhypot(p[0] - q[0], p[1] - q[1]), a, b});
    }
  std::stable_sort(edges.begin(), edges.end(), [](const Edge& x, const Edge& y) { return x.d != y.d ? x.d < y.d : x.a != y.a ? x.a < y.a : x.b < y.b; });
  std::vector<int> parent(static_cast<std::size_t>(n));
  for (int i = 0; i < n; ++i) parent[static_cast<std::size_t>(i)] = i;
  const auto find = [&](int x) {
    while (parent[static_cast<std::size_t>(x)] != x) {
      parent[static_cast<std::size_t>(x)] = parent[static_cast<std::size_t>(parent[static_cast<std::size_t>(x)])];
      x = parent[static_cast<std::size_t>(x)];
    }
    return x;
  };
  std::vector<std::array<int, 2>> out, rest;
  for (const Edge& e : edges) {
    const int ra = find(e.a), rb = find(e.b);
    if (ra != rb) {
      parent[static_cast<std::size_t>(ra)] = rb;
      out.push_back({e.a, e.b});
    } else rest.push_back({e.a, e.b});
  }
  out.insert(out.end(), rest.begin(), rest.begin() + std::min<std::ptrdiff_t>(extra, static_cast<std::ptrdiff_t>(rest.size())));
  return out;
}

}  // namespace keel::level
