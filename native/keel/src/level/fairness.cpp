// packages/level/src/fairness.ts.
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

#include "keel/dmath.hpp"
#include "keel/js_math.hpp"
#include "keel/level.hpp"

namespace keel::level {

using namespace terrain;

namespace {
constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kPi = std::numbers::pi;
}

std::array<double, 2> canonical(double x, double z, double cx, double cz, std::string_view sym, double n) {
  const double dx = x - cx, dz = z - cz;
  if (sym == "mirror") return {cx - std::fabs(dx), z};
  if (sym == "rot2") return dz < 0 || (dz == 0 && dx < 0) ? std::array<double, 2>{cx - dx, cz - dz} : std::array<double, 2>{x, z};
  if (sym == "rot4") {
    // (Quarter turns until the point is in the wedge between -45 and 45 degrees above the middle.)
    double a = dx, b = dz;
    for (int q = 0; q < 4; ++q) {
      if (b >= std::fabs(a) && !(b == -a && b != 0)) break;
      const double next = -b;
      b = a;
      a = next;
    }
    return {cx + a, cz + b};
  }
  if (sym == "wedges") {
    if (n < 2) return {x, z};
    const double r = dhypot(dx, dz);
    const double w = (kPi * 2) / n;
    double th = datan2(dx, dz);
    th = std::fmod(std::fmod(th, w) + w, w);
    return {cx + dsin(th) * r, cz + dcos(th) * r};
  }
  return {x, z};
}

std::vector<std::array<double, 2>> symmetric_positions(int n, std::string_view sym, int width, int depth, double radius, double turn) {
  const double cx = width / 2.0, cz = depth / 2.0;
  const double R = radius * js::min(cx, cz);
  const auto at = [&](double th) { return std::array<double, 2>{cx + dsin(th) * R, cz + dcos(th) * R}; };
  std::vector<std::array<double, 2>> out;
  if (sym == "mirror") {
    // (Pairs across the middle line: player 2k on the left, 2k+1 mirrored on the right.)
    const int pairs = (n + 1) / 2;
    for (int p = 0; p < pairs; ++p) {
      const double z = depth * ((p + 0.5) / pairs) * 0.8 + depth * 0.1;
      out.push_back({cx - R, z});
      out.push_back({cx + R, z});
    }
    if (static_cast<int>(out.size()) > n) out.resize(static_cast<std::size_t>(n));
    return out;
  }
  if (sym == "rot2") {
    for (int p = 0; p < n; ++p) out.push_back(at(turn + kPi * (p % 2) + std::floor(p / 2.0) * ((kPi * 2) / js::max(2, n))));
    return out;
  }
  const bool rot4 = sym == "rot4";
  const int k = rot4 ? 4 : n;
  for (int p = 0; p < n; ++p) out.push_back(at(turn + (kPi * 2 * (rot4 ? p % 4 : p)) / k + (rot4 ? std::floor(p / 4.0) * (kPi / 4) : 0)));
  return out;
}

FairnessReport fairness(const Level& level, const FairnessOptions& o) {
  const Terrain& t = level.terrain;
  PathGrid own;
  if (!o.grid) {
    PathOptions po;
    po.move_class = o.move_class;
    const std::vector<std::uint8_t> blocked = level.blocked();
    po.blocked = blocked;
    own = build_path_grid(t, po);
  }
  const PathGrid& grid = o.grid ? *o.grid : own;
  const int W = t.width;
  // The middle: the tiles round the map's centre (a 2 x 2 block on an even map: symmetric under every symmetry), or one given.
  std::vector<int> mids;
  if (o.middle) mids.push_back((*o.middle)[1] * W + (*o.middle)[0]);
  else
    for (int j = (t.depth - 1) / 2; j <= t.depth / 2; ++j)
      for (int i = (t.width - 1) / 2; i <= t.width / 2; ++i) mids.push_back(j * W + i);
  const std::vector<std::uint8_t> clear = clearance(grid);
  // (Units of path cost: an orthogonal step onto a cost-1 tile is 5; report tiles.)
  const auto tiles = [](std::uint32_t d) { return d == kUnreached ? kInf : d / 5.0; };
  std::vector<int> goals;
  for (const int k : mids)
    if (grid.cost[static_cast<std::size_t>(k)]) goals.push_back(k);
  const FlowField to_mid = flow_field(grid, goals);
  FairnessReport report;
  report.tolerance = o.tolerance;
  std::vector<FlowField> fields;
  for (const Spawn& s : level.spawns) {
    const int goal = s.at[1] * W + s.at[0];
    fields.push_back(flow_field(grid, std::span<const int>(&goal, 1)));
  }
  const auto at_of = [&](const Tile& a) { return static_cast<std::size_t>(a[1] * W + a[0]); };
  for (std::size_t p = 0; p < level.spawns.size(); ++p) {
    const Spawn& s = level.spawns[p];
    const FlowField& f = fields[p];
    const double natural = s.natural ? tiles(f.dist[at_of(*s.natural)]) : 0;
    double enemy = kInf;
    for (std::size_t q = 0; q < level.spawns.size(); ++q) {
      const Spawn& other = level.spawns[q];
      if (q != p && other.team != s.team) {
        const double d = tiles(f.dist[at_of(other.at)]);
        if (d == kInf) report.connected = false;
        enemy = js::min(enemy, d);
      }
    }
    const double to_middle = tiles(to_mid.dist[at_of(s.at)]);
    // Choke: the narrowest clearance on the walk from the main to the middle.
    double choke = kInf;
    if (to_middle != kInf)
      for (const auto& step : follow_field(to_mid, s.at[0], s.at[1])) choke = js::min(choke, clear[static_cast<std::size_t>(step[1] * W + step[0])]);
    double resources = 0;
    for (const Resource& r : level.resources)
      if (tiles(f.dist[at_of(r.at)]) <= 20) resources += 1;
    report.players.push_back({s.player, natural, enemy, to_middle, choke == kInf ? 0 : choke * 2 - 1, resources, static_cast<double>(t.height[at_of(s.at)])});
  }
  static constexpr std::array<std::string_view, 6> keys{"toNatural", "toEnemy", "toMiddle", "choke", "resources", "height"};
  const auto value = [](const PlayerMetrics& m, std::size_t key) {
    const std::array<double, 6> all{m.to_natural, m.to_enemy, m.to_middle, m.choke, m.resources, m.height};
    return all[key];
  };
  for (std::size_t key = 0; key < keys.size(); ++key) {
    const auto& ps = report.players;
    bool finite = true;
    for (const PlayerMetrics& m : ps)
      if (!std::isfinite(value(m, key))) finite = false;
    if (ps.empty() || !finite) {
      report.spread[key] = ps.empty() ? 0 : kInf;
      continue;
    }
    double sum = 0, lo = kInf, hi = -kInf;
    for (const PlayerMetrics& m : ps) {
      const double v = value(m, key);
      sum += v;
      lo = js::min(lo, v);
      hi = js::max(hi, v);
    }
    const double mean = sum / static_cast<double>(ps.size());
    const double range = hi - lo;
    // (Heights are levels: any difference is a real advantage; spread them over the map's relief instead of the mean.)
    report.spread[key] = range == 0 ? 0 : keys[key] == "height" ? range / js::max(1, mean) : range / js::max(1e-9, std::fabs(mean));
  }
  for (std::size_t key = 0; key < keys.size(); ++key)
    if (report.spread[key] > report.worst_spread) {
      report.worst_metric = keys[key];
      report.worst_spread = report.spread[key];
    }
  report.pass = report.connected && report.worst_spread <= o.tolerance;
  return report;
}

}  // namespace keel::level
