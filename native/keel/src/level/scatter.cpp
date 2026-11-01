// packages/level/src/scatter.ts. `**` and Math.PI as the TypeScript's host has them.
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <memory>
#include <numbers>
#include <unordered_map>

#include "keel/dmath.hpp"
#include "keel/js_math.hpp"
#include "keel/jsmath.hpp"
#include "keel/level.hpp"
#include "keel/noise.hpp"

namespace keel::level {

using namespace terrain;

std::function<double()> bulk_stream(NamedStream& S) {
  const double hi = S.int_(0, 0xffff), lo = S.int_(0, 0xffff);
  auto a = std::make_shared<std::uint32_t>((static_cast<std::uint32_t>(hi) << 16) | static_cast<std::uint32_t>(lo));
  return [a]() {
    *a = *a + 0x6d2b79f5u;
    std::uint32_t t = *a;
    t = (t ^ (t >> 15)) * (t | 1u);
    t ^= t + ((t ^ (t >> 7)) * (t | 61u));
    return static_cast<double>(t ^ (t >> 14)) / 4294967296.0;
  };
}

std::vector<std::array<double, 2>> poisson_disk(const std::array<double, 4>& rect, double radius, NamedStream& S, int k, int max) {
  const std::function<double()> f = bulk_stream(S);
  const double x0 = rect[0], z0 = rect[1], x1 = rect[2], z1 = rect[3];
  const double cell = radius / std::numbers::sqrt2;
  const int gw = static_cast<int>(js::max(1, std::ceil((x1 - x0) / cell))), gh = static_cast<int>(js::max(1, std::ceil((z1 - z0) / cell)));
  std::vector<int> grid(static_cast<std::size_t>(gw) * static_cast<std::size_t>(gh), -1);
  std::vector<std::array<double, 2>> pts;
  std::vector<int> active;
  const auto put = [&](double x, double z) {
    const int id = static_cast<int>(pts.size());
    pts.push_back({x, z});
    active.push_back(id);
    const int row = static_cast<int>(std::min<double>(gh - 1, std::floor((z - z0) / cell))), col = static_cast<int>(std::min<double>(gw - 1, std::floor((x - x0) / cell)));
    grid[static_cast<std::size_t>(row * gw + col)] = id;
  };
  {
    const double a = f(), b = f();
    put(x0 + a * (x1 - x0), z0 + b * (z1 - z0));
  }
  const double r2 = radius * radius;
  while (!active.empty() && static_cast<int>(pts.size()) < max) {
    const auto a = static_cast<std::size_t>(std::floor(f() * static_cast<double>(active.size())));
    const auto [px, pz] = pts[static_cast<std::size_t>(active[a])];
    bool found = false;
    for (int n = 0; n < k; ++n) {
      const double ang = f() * std::numbers::pi * 2, rr = radius * (1 + f());
      const double x = px + dcos(ang) * rr, z = pz + dsin(ang) * rr;
      if (x < x0 || z < z0 || x >= x1 || z >= z1) continue;
      const int gx = static_cast<int>(std::floor((x - x0) / cell)), gz = static_cast<int>(std::floor((z - z0) / cell));
      bool ok = true;
      for (int dz = -2; dz <= 2 && ok; ++dz)
        for (int dx = -2; dx <= 2; ++dx) {
          const int cx = gx + dx, cz = gz + dz;
          if (cx < 0 || cz < 0 || cx >= gw || cz >= gh) continue;
          const int q = grid[static_cast<std::size_t>(cz * gw + cx)];
          if (q >= 0) {
            const auto [qx, qz] = pts[static_cast<std::size_t>(q)];
            if (jsmath::pow(qx - x, 2) + jsmath::pow(qz - z, 2) < r2) {
              ok = false;
              break;
            }
          }
        }
      if (ok) {
        put(x, z);
        found = true;
        break;
      }
    }
    if (!found) {
      active[a] = active.back();
      active.pop_back();
    }
  }
  return pts;
}

std::vector<std::uint8_t> clear_mask(const Level& level, double clear) {
  const Terrain& t = level.terrain;
  const int W = t.width, D = t.depth;
  std::vector<std::uint8_t> hard(t.flags.size(), 0);
  const int road = t.types->has("road") ? t.types->id("road") : -1, path = t.types->has("path") ? t.types->id("path") : -1;
  for (std::size_t k = 0; k < hard.size(); ++k)
    if (t.type[k] == road || t.type[k] == path || (t.flags[k] & (kBridge | kRamp | kBlocked))) hard[k] = 1;
  const std::vector<std::uint8_t> blocked = level.blocked();
  for (std::size_t k = 0; k < hard.size(); ++k)
    if (blocked[k]) hard[k] = 1;
  for (const Spawn& s : level.spawns)
    for (int dj = -4; dj <= 4; ++dj)
      for (int di = -4; di <= 4; ++di) {
        const int i = s.at[0] + di, j = s.at[1] + dj;
        if (t.inside(i, j)) hard[static_cast<std::size_t>(j * W + i)] = 1;
      }
  if (clear <= 0) return hard;
  std::vector<std::uint8_t> out = hard;
  const int c = static_cast<int>(clear);
  for (int j = 0; j < D; ++j)
    for (int i = 0; i < W; ++i) {
      if (!hard[static_cast<std::size_t>(j * W + i)]) continue;
      for (int dj = -c; dj <= c; ++dj)
        for (int di = -c; di <= c; ++di) {
          const int a = i + di, b = j + dj;
          if (a >= 0 && b >= 0 && a < W && b < D) out[static_cast<std::size_t>(b * W + a)] = 1;
        }
    }
  return out;
}

namespace {

// Chebyshev distance to the nearest wet tile, capped (for reeds and the like).
std::vector<std::uint8_t> water_distance(const Level& level, int cap) {
  const Terrain& t = level.terrain;
  std::vector<std::uint8_t> d(t.flags.size(), static_cast<std::uint8_t>(cap));
  for (int k = 0; k < static_cast<int>(d.size()); ++k)
    if (t.water_depth(k % t.width, k / t.width) > 0) d[static_cast<std::size_t>(k)] = 0;
  for (int pass = 0; pass < cap; ++pass)
    for (int j = 0; j < t.depth; ++j)
      for (int i = 0; i < t.width; ++i) {
        const auto k = static_cast<std::size_t>(j * t.width + i);
        int v = d[k];
        for (int dj = -1; dj <= 1; ++dj)
          for (int di = -1; di <= 1; ++di) {
            const int a = i + di, b = j + dj;
            if (a >= 0 && b >= 0 && a < t.width && b < t.depth) v = std::min(v, d[static_cast<std::size_t>(b * t.width + a)] + 1);
          }
        d[k] = static_cast<std::uint8_t>(v);
      }
  return d;
}

std::vector<ScatterInstance> expand(const Level& level, const ScatterRegion& region, const std::vector<std::uint8_t>& clear, const std::vector<std::uint8_t>& wet) {
  const Terrain& t = level.terrain;
  const double ts = t.tile_size;
  const std::vector<ScatterRule>& rules = region.rules;
  NamedStream S(level.seed, "scatter:" + region.id);
  double min_spacing = std::numeric_limits<double>::infinity(), cell = -min_spacing;
  for (const ScatterRule& r : rules) {
    min_spacing = js::min(min_spacing, r.spacing);
    cell = js::max(cell, r.spacing);
  }
  const std::array<double, 4> rect{region.rect[0] * ts, region.rect[1] * ts, region.rect[2] * ts, region.rect[3] * ts};
  const auto pts = poisson_disk(rect, min_spacing, S);
  std::vector<std::vector<int>> type_ids;
  for (const ScatterRule& r : rules) {
    std::vector<int> ids;
    for (const std::string& n : r.on)
      if (t.types->has(n)) ids.push_back(t.types->id(n));
    type_ids.push_back(std::move(ids));
  }
  const int clump_seed = static_cast<int>(S.int_(0, 1 << 20));
  const std::function<double()> F = bulk_stream(S);
  std::unordered_map<double, std::vector<std::size_t>> hash;
  std::vector<ScatterInstance> out;
  const auto near = [&](double x, double z, double r) {
    const double cx = std::floor(x / cell), cz = std::floor(z / cell);
    for (double dz = -1; dz <= 1; dz += 1)
      for (double dx = -1; dx <= 1; dx += 1) {
        const auto it = hash.find((cz + dz) * 65536 + cx + dx);
        if (it == hash.end()) continue;
        for (const std::size_t n : it->second) {
          const V3& p = out[n].pos;
          if (jsmath::pow(p[0] - x, 2) + jsmath::pow(p[2] - z, 2) < r * r) return true;
        }
      }
    return false;
  };
  for (const auto& [x, z] : pts) {
    const double fi = std::floor(x / ts), fj = std::floor(z / ts);
    const int i = static_cast<int>(fi), j = static_cast<int>(fj);
    if (!t.inside(i, j)) continue;
    const auto k = static_cast<std::size_t>(j * t.width + i);
    // (Draws happen for every point, whatever is decided: a rule changed never moves another point's draws.)
    const double roll = F(), pick = F(), yaw_r = F(), scale_r = F();
    if (clear[k] || t.water_depth(i, j) > 0) continue;
    const int ty = t.type[k];
    std::vector<std::pair<std::size_t, double>> can;
    double total = 0;
    for (std::size_t n = 0; n < rules.size(); ++n) {
      const ScatterRule& r = rules[n];
      if (std::find(type_ids[n].begin(), type_ids[n].end(), ty) == type_ids[n].end()) continue;
      if (r.water && (*r.water >= 0 ? wet[k] > *r.water : wet[k] < -*r.water)) continue;
      const double clump = r.clump.value_or(0);
      const double field = clump != 0 ? js::max(0, js::min(1, (fbm2(x * 0.035, z * 0.035, clump_seed + static_cast<int>(n) * 17, 2) - 0.38) * 4)) : 1;
      const double w = r.weight * (1 - clump + clump * field);
      if (w > 0) {
        can.emplace_back(n, w);
        total += w;
      }
    }
    if (total == 0 || roll > js::min(1, total * region.density)) continue;
    double ticket = pick * total;
    auto chosen = can.back();
    for (const auto& c : can) {
      if (ticket < c.second) {
        chosen = c;
        break;
      }
      ticket -= c.second;
    }
    const ScatterRule& rule = rules[chosen.first];
    if (near(x, z, rule.spacing)) continue;
    const std::size_t n = out.size();
    // (rules.indexOf: the first rule that is this one, and each is its own object.)
    out.push_back({region.id + "#" + std::to_string(n), region.id, static_cast<double>(chosen.first), rule.pack, rule.object, {x, t.height_at(x, z), z}, yaw_r * std::numbers::pi * 2, rule.scale[0] + (rule.scale[1] - rule.scale[0]) * scale_r});
    hash[std::floor(z / cell) * 65536 + std::floor(x / cell)].push_back(n);
  }
  return out;
}

}  // namespace

std::vector<ScatterInstance> expand_scatter(const Level& level, const ScatterRegion& region) {
  if (region.rules.empty() || region.density <= 0) return {};
  return expand(level, region, clear_mask(level, region.clear), water_distance(level, 8));
}

std::vector<ScatterInstance> expand_all(const Level& level) {
  const std::vector<std::uint8_t> water = water_distance(level, 8);
  std::map<double, std::vector<std::uint8_t>> masks;
  std::vector<ScatterInstance> out;
  for (const ScatterRegion& r : level.scatter) {
    auto it = masks.find(r.clear);
    if (it == masks.end()) it = masks.emplace(r.clear, clear_mask(level, r.clear)).first;
    if (r.rules.empty() || r.density <= 0) continue;
    std::vector<ScatterInstance> list = expand(level, r, it->second, water);
    out.insert(out.end(), std::make_move_iterator(list.begin()), std::make_move_iterator(list.end()));
  }
  return out;
}

}  // namespace keel::level
