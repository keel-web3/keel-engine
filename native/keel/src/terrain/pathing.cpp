// packages/terrain/src/pathing.ts.
#include <algorithm>
#include <cmath>

#include "keel/colour.hpp"
#include "keel/js_math.hpp"
#include "keel/plain.hpp"
#include "keel/terrain_cliffs.hpp"
#include "keel/terrain_path.hpp"

namespace keel::terrain {
namespace {

// A Uint8Array write.
std::uint8_t to_u8(double v) { return static_cast<std::uint8_t>(static_cast<long long>(std::trunc(v)) & 255); }

constexpr std::array<std::array<int, 2>, 4> kEdge{{{2, 3}, {1, 3}, {0, 1}, {0, 2}}};

// Large units: a tile stays only when all 8 round it are linked to it.
void shrink(int width, int depth, std::vector<std::uint8_t>& cost, std::vector<std::uint8_t>& links) {
  std::vector<std::uint8_t> keep(cost.size());
  for (std::size_t k = 0; k < cost.size(); k += 1) keep[k] = cost[k] && links[k] == 255 ? 1 : 0;
  for (int j = 0; j < depth; j += 1)
    for (int i = 0; i < width; i += 1) {
      const auto k = static_cast<std::size_t>(j * width + i);
      if (!keep[k]) {
        cost[k] = 0;
        links[k] = 0;
        continue;
      }
      int m = links[k];
      for (std::size_t d = 0; d < 8; d += 1)
        if ((m & (1 << d)) && !keep[static_cast<std::size_t>((j + kDz8[d]) * width + i + kDx8[d])]) m &= ~(1 << d);
      links[k] = static_cast<std::uint8_t>(m);
    }
}

}  // namespace

std::string_view name_of(MoveClass c) {
  static constexpr std::array<std::string_view, 4> names{"ground", "large", "hover", "amphibious"};
  return names[static_cast<std::size_t>(c)];
}

bool PathGrid::passable(int i, int j) const { return i >= 0 && j >= 0 && i < width && j < depth && cost[static_cast<std::size_t>(j * width + i)] > 0; }
bool PathGrid::linked(int i, int j, int d) const { return i >= 0 && j >= 0 && i < width && j < depth && (links[static_cast<std::size_t>(j * width + i)] & (1 << d)) != 0; }

PathGrid build_path_grid(const Terrain& t, const PathOptions& o) {
  const int width = t.width, depth = t.depth;
  const auto n = static_cast<std::size_t>(width) * static_cast<std::size_t>(depth);
  PathGrid g;
  g.width = width;
  g.depth = depth;
  g.move_class = o.move_class;
  g.cost.assign(n, 0);
  g.links.assign(n, 0);
  g.level.assign(n, 0);
  auto& cost = g.cost;
  auto& links = g.links;
  std::vector<std::int16_t> corners(n * 4);
  std::vector<double> type_cost;
  for (const TerrainType& ty : t.types->list()) {
    const auto it = o.costs.find(ty.name);
    type_cost.push_back(js::max(0, js::min(255, js_round(it != o.costs.end() ? it->second : ty.cost))));
  }
  const auto is_blocked = [&](int i, int j) {
    if (o.blocked_at) return o.blocked_at(i, j);
    return !o.blocked.empty() && o.blocked[static_cast<std::size_t>(j * width + i)] == 1;
  };
  const bool on_water = o.move_class == MoveClass::hover || o.move_class == MoveClass::amphibious;
  const double water_cost = o.move_class == MoveClass::hover ? 1 : o.move_class == MoveClass::amphibious ? 4 : o.ford;

  for (int j = 0; j < depth; j += 1)
    for (int i = 0; i < width; i += 1) {
      const auto k = static_cast<std::size_t>(j * width + i);
      const int f = t.flags[k];
      double c = 0;
      std::optional<int> flat;
      if (f & kBridge) {
        c = o.bridge;
        flat = t.deck[k];
      } else {
        const int w = t.water[k];
        const int wet = w != kWaterNone ? w - t.height[k] : 0;
        if (wet > 0) {
          if (on_water || wet == 1) {
            c = js::max(water_cost, on_water ? 0 : type_cost[t.type[k]]);
            flat = w;
          }
        } else {
          c = type_cost[t.type[k]];
        }
      }
      if (c > 0 && is_blocked(i, j)) c = 0;
      cost[k] = to_u8(c);
      if (flat) {
        for (std::size_t q = 0; q < 4; q += 1) corners[k * 4 + q] = static_cast<std::int16_t>(*flat);
        g.level[k] = static_cast<std::int16_t>(*flat);
      } else {
        const auto cl = corner_levels(t, i, j);
        for (std::size_t q = 0; q < 4; q += 1) corners[k * 4 + q] = static_cast<std::int16_t>(cl[q]);
        g.level[k] = t.height[k];
      }
    }
  // Orthogonal links: both passable, their tops meeting along the shared edge, a bridge only along its axis.
  const auto along = [&](std::size_t k, int d) { return !(t.flags[k] & kBridge) || (t.dir[k] == 0 ? (d & 1) == 0 : (d & 1) == 1); };
  for (int j = 0; j < depth; j += 1)
    for (int i = 0; i < width; i += 1) {
      const auto k = static_cast<std::size_t>(j * width + i);
      if (!cost[k]) continue;
      int m = 0;
      for (int d = 0; d < 4; d += 1) {
        const int ni = i + kDx4[static_cast<std::size_t>(d)], nj = j + kDz4[static_cast<std::size_t>(d)];
        if (ni < 0 || nj < 0 || ni >= width || nj >= depth) continue;
        const auto nk = static_cast<std::size_t>(nj * width + ni);
        if (!cost[nk] || !along(k, d) || !along(nk, d)) continue;
        const auto& a = kEdge[static_cast<std::size_t>(d)];
        const auto& b = kEdge[static_cast<std::size_t>(opposite4(d))];
        if (corners[k * 4 + static_cast<std::size_t>(a[0])] == corners[nk * 4 + static_cast<std::size_t>(b[0])] && corners[k * 4 + static_cast<std::size_t>(a[1])] == corners[nk * 4 + static_cast<std::size_t>(b[1])]) m |= 1 << (d * 2);
      }
      links[k] = static_cast<std::uint8_t>(m);
    }
  // Diagonals: both orthogonal steps round them, both ways.
  for (int j = 0; j < depth; j += 1)
    for (int i = 0; i < width; i += 1) {
      const auto k = static_cast<std::size_t>(j * width + i);
      const int m = links[k];
      if (!m) continue;
      int add = 0;
      for (int d = 1; d < 8; d += 2) {
        const int a = (d + 7) & 7, b = (d + 1) & 7;
        if (!(m & (1 << a)) || !(m & (1 << b))) continue;
        const auto ak = static_cast<std::size_t>((j + kDz8[static_cast<std::size_t>(a)]) * width + (i + kDx8[static_cast<std::size_t>(a)]));
        const auto bk = static_cast<std::size_t>((j + kDz8[static_cast<std::size_t>(b)]) * width + (i + kDx8[static_cast<std::size_t>(b)]));
        if ((links[ak] & (1 << b)) && (links[bk] & (1 << a))) add |= 1 << d;
      }
      links[k] = static_cast<std::uint8_t>(m | add);
    }
  if (o.move_class == MoveClass::large) shrink(width, depth, cost, links);
  g.version = t.version();
  return g;
}

PathGrid path_grid_of(int width, int depth, std::vector<std::uint8_t> cost, std::vector<std::uint8_t> links, MoveClass move_class, std::vector<std::int16_t> level) {
  PathGrid g;
  g.width = width;
  g.depth = depth;
  g.move_class = move_class;
  g.cost = std::move(cost);
  g.links = std::move(links);
  g.level = level.empty() ? std::vector<std::int16_t>(static_cast<std::size_t>(width * depth)) : std::move(level);
  return g;
}

Regions regions(const PathGrid& g) {
  Regions out;
  out.label.assign(static_cast<std::size_t>(g.width) * static_cast<std::size_t>(g.depth), -1);
  std::vector<int> stack;
  for (std::size_t s = 0; s < out.label.size(); s += 1) {
    if (out.label[s] != -1 || !g.cost[s]) continue;
    const int id = static_cast<int>(out.sizes.size());
    int size = 0;
    out.label[s] = id;
    stack.push_back(static_cast<int>(s));
    while (!stack.empty()) {
      const int k = stack.back();
      stack.pop_back();
      size += 1;
      const int i = k % g.width, j = (k - i) / g.width;
      const int m = g.links[static_cast<std::size_t>(k)];
      for (std::size_t d = 0; d < 8; d += 2) {
        if (!(m & (1 << d))) continue;
        const int nk = (j + kDz8[d]) * g.width + i + kDx8[d];
        if (out.label[static_cast<std::size_t>(nk)] == -1) {
          out.label[static_cast<std::size_t>(nk)] = id;
          stack.push_back(nk);
        }
      }
    }
    out.sizes.push_back(size);
  }
  out.count = static_cast<int>(out.sizes.size());
  return out;
}

std::vector<std::uint8_t> clearance(const PathGrid& g) {
  const int width = g.width, depth = g.depth;
  std::vector<std::uint8_t> c(static_cast<std::size_t>(width * depth));
  for (std::size_t k = 0; k < c.size(); k += 1) {
    if (!g.cost[k]) continue;
    c[k] = (g.links[k] & 0x55) == 0x55 ? 255 : 1;
  }
  const auto at = [&](int k) { return static_cast<int>(c[static_cast<std::size_t>(k)]); };
  for (int j = 0; j < depth; j += 1)
    for (int i = 0; i < width; i += 1) {
      const int k = j * width + i;
      if (at(k) <= 1) continue;
      int v = at(k);
      if (i > 0) v = std::min(v, at(k - 1) + 1);
      if (j > 0) {
        v = std::min(v, at(k - width) + 1);
        if (i > 0) v = std::min(v, at(k - width - 1) + 1);
        if (i < width - 1) v = std::min(v, at(k - width + 1) + 1);
      }
      c[static_cast<std::size_t>(k)] = static_cast<std::uint8_t>(v);
    }
  for (int j = depth - 1; j >= 0; j -= 1)
    for (int i = width - 1; i >= 0; i -= 1) {
      const int k = j * width + i;
      if (at(k) <= 1) continue;
      int v = at(k);
      if (i < width - 1) v = std::min(v, at(k + 1) + 1);
      if (j < depth - 1) {
        v = std::min(v, at(k + width) + 1);
        if (i < width - 1) v = std::min(v, at(k + width + 1) + 1);
        if (i > 0) v = std::min(v, at(k + width - 1) + 1);
      }
      c[static_cast<std::size_t>(k)] = static_cast<std::uint8_t>(v);
    }
  return c;
}

std::vector<std::uint8_t> save_path_grid(const PathGrid& g) {
  PlainWriter w;
  w.value(static_cast<std::int32_t>(g.width));
  w.value(static_cast<std::int32_t>(g.depth));
  w.value(static_cast<std::uint8_t>(g.move_class));
  w.value(g.version);
  w.array(g.cost);
  w.array(g.links);
  w.array(g.level);
  return w.take();
}
PathGrid load_path_grid(std::span<const std::uint8_t> bytes) {
  PlainReader r(bytes);
  PathGrid g;
  g.width = r.value<std::int32_t>();
  g.depth = r.value<std::int32_t>();
  g.move_class = static_cast<MoveClass>(r.value<std::uint8_t>());
  g.version = r.value<std::uint32_t>();
  g.cost = r.array<std::uint8_t>();
  g.links = r.array<std::uint8_t>();
  g.level = r.array<std::int16_t>();
  return g;
}

}  // namespace keel::terrain
