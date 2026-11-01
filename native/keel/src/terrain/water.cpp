// packages/terrain/src/water.ts.
#include <algorithm>
#include <limits>

#include "keel/terrain_water.hpp"

namespace keel::terrain {

std::string_view name_of(WaterClass c) { return c == WaterClass::dry ? "dry" : c == WaterClass::shallow ? "shallow" : "deep"; }
WaterClass water_class(const Terrain& t, int i, int j) {
  const int d = t.water_depth(i, j);
  return d == 0 ? WaterClass::dry : d == 1 ? WaterClass::shallow : WaterClass::deep;
}

std::optional<TileList> flood_water(Terrain& t, int i, int j, int level, const FloodOptions& options) {
  if (!t.inside(i, j) || t.height[static_cast<std::size_t>(t.index(i, j))] >= level) return TileList{};
  std::vector<std::uint8_t> seen(t.height.size());
  TileList out;
  std::vector<int> stack{t.index(i, j)};
  seen[static_cast<std::size_t>(stack[0])] = 1;
  while (!stack.empty()) {
    const int k = stack.back();
    stack.pop_back();
    const int ci = k % t.width, cj = (k - ci) / t.width;
    out.emplace_back(ci, cj);
    if (static_cast<double>(out.size()) > options.max) return std::nullopt;
    for (std::size_t d = 0; d < 4; d += 1) {
      const int ni = ci + kDx4[d], nj = cj + kDz4[d];
      if (!t.inside(ni, nj)) {
        if (!options.edges) return std::nullopt;
        continue;
      }
      const auto nk = static_cast<std::size_t>(t.index(ni, nj));
      if (seen[nk] || t.height[nk] >= level) continue;
      seen[nk] = 1;
      stack.push_back(static_cast<int>(nk));
    }
  }
  t.batch([&] {
    for (const auto& [a, b] : out) t.set_water(a, b, level);
  });
  return out;
}

int drain(Terrain& t, std::optional<int> level) {
  int n = 0;
  t.batch([&] {
    for (std::size_t k = 0; k < t.water.size(); k += 1) {
      const int w = t.water[k];
      if (w == kWaterNone || (level && w != *level)) continue;
      t.set_water(static_cast<int>(k) % t.width, static_cast<int>(k) / t.width, std::nullopt);
      n += 1;
    }
  });
  return n;
}

std::vector<WaterBody> water_bodies(const Terrain& t) {
  std::vector<std::uint8_t> seen(t.height.size());
  std::vector<WaterBody> out;
  for (std::size_t k0 = 0; k0 < seen.size(); k0 += 1) {
    if (seen[k0] || t.water[k0] == kWaterNone || t.water[k0] <= t.height[k0]) continue;
    const int level = t.water[k0];
    std::vector<int> stack{static_cast<int>(k0)};
    seen[k0] = 1;
    int tiles = 0, deep = 0, i0 = std::numeric_limits<int>::max(), j0 = std::numeric_limits<int>::max(), i1 = -1, j1 = -1;
    while (!stack.empty()) {
      const int k = stack.back();
      stack.pop_back();
      const int i = k % t.width, j = (k - i) / t.width;
      tiles += 1;
      if (level - t.height[static_cast<std::size_t>(k)] >= 2) deep += 1;
      i0 = std::min(i0, i);
      j0 = std::min(j0, j);
      i1 = std::max(i1, i);
      j1 = std::max(j1, j);
      for (std::size_t d = 0; d < 4; d += 1) {
        const int ni = i + kDx4[d], nj = j + kDz4[d];
        if (!t.inside(ni, nj)) continue;
        const auto nk = static_cast<std::size_t>(t.index(ni, nj));
        if (seen[nk] || t.water[nk] != level || t.water[nk] <= t.height[nk]) continue;
        seen[nk] = 1;
        stack.push_back(static_cast<int>(nk));
      }
    }
    out.push_back({level, tiles, {i0, j0, i1, j1}, deep, {static_cast<int>(k0) % t.width, static_cast<int>(k0) / t.width}});
  }
  std::stable_sort(out.begin(), out.end(), [](const WaterBody& a, const WaterBody& b) {
    if (a.tiles != b.tiles) return a.tiles > b.tiles;
    if (a.at[1] != b.at[1]) return a.at[1] < b.at[1];
    return a.at[0] < b.at[0];
  });
  return out;
}

std::vector<int> carve_river(Terrain& t, std::span<const std::pair<int, int>> path, const RiverOptions& options) {
  std::vector<int> levels;
  int lv = std::numeric_limits<int>::max();
  for (const auto& [i, j] : path) {
    const auto k = static_cast<std::size_t>(t.index(i, j));
    const int here = t.water[k] != kWaterNone ? t.water[k] : t.height[k];
    lv = std::min(lv, here);
    levels.push_back(lv);
  }
  const int r0 = -((options.width - 1) / 2), r1 = r0 + options.width - 1;
  t.batch([&] {
    for (std::size_t s = 0; s < path.size(); s += 1) {
      const auto [i, j] = path[s];
      const int level = levels[s];
      for (int dj = r0; dj <= r1; dj += 1)
        for (int di = r0; di <= r1; di += 1) {
          const int a = i + di, b = j + dj;
          if (!t.inside(a, b)) continue;
          const auto k = static_cast<std::size_t>(t.index(a, b));
          const int bed = level - options.depth;
          if (t.water[k] != kWaterNone && t.water[k] < level) continue;
          if (t.height[k] > bed) t.set_height(a, b, bed);
          t.set_ramp(a, b, std::nullopt);
          t.set_water(a, b, level);
          t.set_flag(a, b, options.flag, true);
        }
    }
  });
  return levels;
}

}  // namespace keel::terrain
