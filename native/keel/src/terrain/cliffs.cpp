// packages/terrain/src/cliffs.ts.
#include <algorithm>

#include "keel/terrain_cliffs.hpp"

namespace keel::terrain {
namespace {
// Which corners lie on each dir4 edge, in world order.
constexpr std::array<std::array<int, 2>, 4> kEdgeCorners{{{2, 3}, {1, 3}, {0, 1}, {0, 2}}};
}

std::array<int, 4> corner_levels(const Terrain& t, int i, int j) {
  const auto k = static_cast<std::size_t>(t.index(i, j));
  const int h = t.height[k];
  if (!(t.flags[k] & kRamp)) return {h, h, h, h};
  switch (t.dir[k]) {
    case 0: return {h, h, h + 1, h + 1};
    case 1: return {h, h + 1, h, h + 1};
    case 2: return {h + 1, h + 1, h, h};
    default: return {h + 1, h, h + 1, h};
  }
}

std::array<int, 2> edge_levels(const Terrain& t, int i, int j, int d) {
  const auto c = corner_levels(t, i, j);
  const auto& e = kEdgeCorners[static_cast<std::size_t>(d)];
  return {c[static_cast<std::size_t>(e[0])], c[static_cast<std::size_t>(e[1])]};
}

bool meets(const Terrain& t, int i, int j, int d) {
  const int ni = i + kDx4[static_cast<std::size_t>(d)], nj = j + kDz4[static_cast<std::size_t>(d)];
  if (!t.inside(ni, nj)) return false;
  return edge_levels(t, i, j, d) == edge_levels(t, ni, nj, opposite4(d));
}

std::optional<CliffFace> cliff_face(const Terrain& t, int i, int j, int d, std::optional<int> floor) {
  const int ni = i + kDx4[static_cast<std::size_t>(d)], nj = j + kDz4[static_cast<std::size_t>(d)];
  const auto high = edge_levels(t, i, j, d);
  std::array<int, 2> low{};
  if (t.inside(ni, nj)) low = edge_levels(t, ni, nj, opposite4(d));
  else if (!floor) return std::nullopt;
  else low = {*floor, *floor};
  if (high[0] < low[0] || high[1] < low[1]) return std::nullopt;
  const int drop = std::max(high[0] - low[0], high[1] - low[1]);
  if (drop <= 0) return std::nullopt;
  return CliffFace{i, j, d, low, high, drop};
}

std::vector<CliffFace> cliff_faces(const Terrain& t) { return cliff_faces(t, {0, 0, t.width, t.depth}); }
std::vector<CliffFace> cliff_faces(const Terrain& t, const std::array<int, 4>& rect) {
  std::vector<CliffFace> out;
  for (int j = rect[1]; j < rect[3]; j += 1)
    for (int i = rect[0]; i < rect[2]; i += 1)
      for (int d = 0; d < 4; d += 1)
        if (auto f = cliff_face(t, i, j, d)) out.push_back(*f);
  return out;
}

bool can_ramp(const Terrain& t, int i, int j, int d) {
  if (!t.inside(i, j)) return false;
  const auto k = static_cast<std::size_t>(t.index(i, j));
  if (t.flags[k] & (kRamp | kBridge | kBlocked)) return false;
  if (t.water_depth(i, j) > 0) return false;
  const int h = t.height[k];
  const int dx = kDx4[static_cast<std::size_t>(d)], dz = kDz4[static_cast<std::size_t>(d)];
  const int ti = i + dx, tj = j + dz, bi = i - dx, bj = j - dz;
  if (!t.inside(ti, tj) || !t.inside(bi, bj)) return false;
  const auto top = edge_levels(t, ti, tj, opposite4(d));
  const auto back = edge_levels(t, bi, bj, d);
  if (t.water_depth(ti, tj) > 0 || t.water_depth(bi, bj) > 0) return false;
  return top[0] == h + 1 && top[1] == h + 1 && back[0] == h && back[1] == h;
}

std::vector<RampSite> ramp_sites(const Terrain& t) { return ramp_sites(t, {0, 0, t.width, t.depth}); }
std::vector<RampSite> ramp_sites(const Terrain& t, const std::array<int, 4>& rect) {
  std::vector<RampSite> out;
  for (int j = rect[1]; j < rect[3]; j += 1)
    for (int i = rect[0]; i < rect[2]; i += 1)
      for (int d = 0; d < 4; d += 1)
        if (can_ramp(t, i, j, d)) out.push_back({i, j, d, t.height[static_cast<std::size_t>(t.index(i, j))]});
  return out;
}

std::vector<std::pair<int, int>> lay_ramp(Terrain& t, int i, int j, int d, int width) {
  std::vector<std::pair<int, int>> made;
  const int ax = kDz4[static_cast<std::size_t>(d)], az = kDx4[static_cast<std::size_t>(d)];
  const int half = (width - 1) / 2;  // (width >= 1: Math.floor)
  t.batch([&] {
    for (int s = -half; s < width - half; s += 1) {
      const int ri = i + ax * s, rj = j + az * s;
      if (can_ramp(t, ri, rj, d)) {
        t.set_ramp(ri, rj, d);
        made.emplace_back(ri, rj);
      }
    }
  });
  return made;
}

}  // namespace keel::terrain
