// packages/terrain/src/bridges.ts.
#include <algorithm>
#include <cmath>

#include "keel/terrain_cliffs.hpp"
#include "keel/terrain_water.hpp"

namespace keel::terrain {
namespace {

// A tile a bridge can stand on at its end: dry, flat, not blocked, not a deck already.
std::optional<int> end_level(const Terrain& t, int i, int j) {
  if (!t.inside(i, j)) return std::nullopt;
  const auto k = static_cast<std::size_t>(t.index(i, j));
  if (t.flags[k] & (kBlocked | kBridge | kRamp)) return std::nullopt;
  if (t.water[k] != kWaterNone && t.water[k] > t.height[k]) return std::nullopt;
  const auto c = corner_levels(t, i, j);
  if (c[0] == c[1] && c[1] == c[2] && c[2] == c[3]) return c[0];
  return std::nullopt;
}

}  // namespace

std::vector<BridgeSpan> bridge_spans(const Terrain& t, const SpanOptions& o) {
  std::vector<BridgeSpan> out;
  for (int j = 0; j < t.depth; j += 1)
    for (int i = 0; i < t.width; i += 1) {
      const auto L = end_level(t, i, j);
      if (!L) continue;
      for (int d = 0; d < 2; d += 1) {
        const int dx = kDx4[static_cast<std::size_t>(d)], dz = kDz4[static_cast<std::size_t>(d)];
        int s = 1, deep = 0;
        bool wet = false, ok = true;
        for (; s <= o.max_span + 1; s += 1) {
          const int a = i + dx * s, b = j + dz * s;
          if (!t.inside(a, b)) {
            ok = false;
            break;
          }
          const auto k = static_cast<std::size_t>(t.index(a, b));
          if (s > 1 && end_level(t, a, b) == L) break;
          if (t.flags[k] & (kBridge | kBlocked)) {
            ok = false;
            break;
          }
          const auto c = corner_levels(t, a, b);
          const int top = *std::max_element(c.begin(), c.end());
          const int w = t.water[k];
          const bool wet_here = w != kWaterNone && w > t.height[k];
          if (top > *L || (wet_here && w > *L)) {
            ok = false;
            break;
          }
          if (!wet_here && top == *L) {
            ok = false;
            break;
          }
          if (wet_here) {
            wet = true;
            if (w - t.height[k] >= 2) deep += 1;
          }
        }
        const int length = s - 1;
        if (!ok || length < o.min_span || length > o.max_span) continue;
        const std::array<int, 2> to{i + dx * s, j + dz * s};
        const bool pi = o.prefer ? o.prefer(i, j) : false, pj = o.prefer ? o.prefer(to[0], to[1]) : false;
        if (o.preferred_only && !(pi && pj)) continue;
        const bool joins = !o.regions.empty() && o.regions[static_cast<std::size_t>(t.index(i, j))] != o.regions[static_cast<std::size_t>(t.index(to[0], to[1]))];
        const double score = (joins ? 10 : 0) + (pi ? 4 : 0) + (pj ? 4 : 0) - length * 0.5 + deep * 0.1;
        out.push_back({{i, j}, to, d, length, *L, wet, deep, joins, score});
      }
    }
  std::stable_sort(out.begin(), out.end(), [](const BridgeSpan& a, const BridgeSpan& b) {
    if (a.score != b.score) return a.score > b.score;
    if (a.length != b.length) return a.length < b.length;
    if (a.from[1] != b.from[1]) return a.from[1] < b.from[1];
    if (a.from[0] != b.from[0]) return a.from[0] < b.from[0];
    return a.axis < b.axis;
  });
  return out;
}

TileList span_tiles(const BridgeSpan& s) {
  TileList out;
  const int dx = s.axis == 1 ? 1 : 0, dz = s.axis == 0 ? 1 : 0;
  for (int n = 0; n < s.length; n += 1) out.emplace_back(s.from[0] + dx * (n + 1), s.from[1] + dz * (n + 1));
  return out;
}
void apply_bridge(Terrain& t, const BridgeSpan& s) {
  t.batch([&] {
    for (const auto& [i, j] : span_tiles(s)) t.set_deck(i, j, s.level, s.axis);
  });
}
void remove_bridge(Terrain& t, const BridgeSpan& s) {
  t.batch([&] {
    for (const auto& [i, j] : span_tiles(s)) t.set_deck(i, j, std::nullopt);
  });
}
BridgePlacement bridge_placement(const Terrain& t, const BridgeSpan& s, double overlap, double width) {
  const double ts = t.tile_size;
  const double mi = (s.from[0] + s.to[0]) / 2.0 + 0.5, mj = (s.from[1] + s.to[1]) / 2.0 + 0.5;
  return {{mi * ts, s.level * t.step_height, mj * ts}, s.axis == 0 ? 0 : 3.141592653589793 / 2, (s.length + 2 * overlap) * ts, width * ts, s.level};
}

}  // namespace keel::terrain
