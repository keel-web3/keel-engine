// Surface roots: over the turf, over a planter's lip, and out through its wall; and the chunks they break loose.
#include <cmath>
#include <limits>

#include "detail.hpp"

namespace keel {

using tree::clamp;
using tree::kTau;

namespace {

constexpr double kBreakFrom = 0.45, kBreakFull = 0.85, kBurstDive = 0.7, kBurstOut = 0.42, kBurstWall = 2.4;
constexpr int kHoleTone = 3;

struct RootStep {
  double s, reach, angle, radius, phase, trunk, heave;
};
struct Place {
  double r, y;
  bool gone;
  double swell = 0;
};

double unit(std::uint32_t value) { return static_cast<double>(value % 1000) / 1000; }
TreeWall wall_of(const TreeGround& ground) { return ground.wall ? *ground.wall : TreeWall{1, 0}; }
bool hard_of(const TreeGround& ground, const TreeWall& wall) { return ground.planter && ground.planter->hard ? *ground.planter->hard : wall.depth < 0.5; }
double sign_of(double x) { return x > 0 ? 1 : x < 0 ? -1 : x; }

double root_on_top(const TreeGround& ground, const RootStep& step, double lip, bool first) {
  if (first) return ground.y + step.trunk * 0.9;
  const double s = step.s, reach = step.reach, radius = step.radius, phase = step.phase, heave = step.heave;
  const double weave = jsmath::sin(s * 2.1 + phase) * 0.7 + jsmath::sin(s * 4.7 + phase * 2.3) * 0.3;
  const double proud = js::max(tree_smoothstep(0.8, 0.1, s), tree_smoothstep(lip - 0.7, lip - 0.1, reach));
  const double arch = 1.1 + 0.9 * heave;
  return ground.y + radius * (0.15 + arch * js::max(weave, proud * 0.6)) - radius * (1.3 + 0.4 * heave) * (1 - proud) * js::max(0, -weave);
}

Place root_over_lip(const TreeGround& ground, const RootStep& step, double lip) {
  const TreeWall wall = wall_of(ground);
  const double over = step.reach - lip;
  const double lift = step.heave * step.radius * 0.7;
  if (over < 0.32) {
    const double turn = (over / 0.32) * kPi * 0.5;
    return {lip + jsmath::sin(turn) * 0.3 + step.radius * 0.6, ground.y + step.radius * 0.5 + lift * jsmath::cos(turn) - (1 - jsmath::cos(turn)) * 0.3, false};
  }
  const double down = over - 0.32;
  const double y = ground.y - 0.3 - down;
  if (ground.surface) {
    const double surface = ground.surface(step.angle, y);
    return {surface + step.radius * 0.6, y, down > wall.depth * 0.92 || surface < lip * 0.45};
  }
  const double sink = clamp(down / js::max(wall.depth, 0.1), 0, 1);
  return {(lip + 0.3) * (1 + wall.flare * sink) + step.radius * 0.7, y, down > wall.depth * 0.92};
}

double wall_face(const TreeGround& ground, double angle, double lip, double y) {
  const TreeWall wall = wall_of(ground);
  if (ground.surface) return ground.surface(angle, y);
  return (lip + 0.28) * (1 + wall.flare * clamp((ground.y - y) / js::max(wall.depth, 0.1), 0, 1));
}

Place root_through_wall(const TreeGround& ground, const RootStep& step, double lip, const RootBreak& plan) {
  const TreeWall wall = wall_of(ground);
  const double depth = js::min(wall.depth, kBurstWall);
  const double out = ground.y - js::max(0.3, depth * plan.burst);
  const double over = step.reach - (lip - kBurstDive);
  if (over < kBurstDive) {
    const double t = tree_smoothstep(0, 0.6, over / kBurstDive);
    const double under = ground.y - step.radius * 1.4 - 0.08;
    const double y = under + (js::min(out, under) - under) * t;
    return {js::min(step.reach, wall_face(ground, step.angle, lip, y) - step.radius - 0.08), y, false, 0};
  }
  if (over < kBurstDive + kBurstOut) {
    const double u = (over - kBurstDive) / kBurstOut;
    const double swell = jsmath::sin(u * kPi);
    return {wall_face(ground, step.angle, lip, out) + step.radius * (0.35 + 0.45 * u) + 0.16 * swell, out + 0.08 * swell, false, swell};
  }
  const double down = over - kBurstDive - kBurstOut;
  const double foot = ground.y - depth;
  const double y = out - down;
  if (y > foot) {
    const double face = wall_face(ground, step.angle, lip, y);
    if (!ground.surface || face > lip * 0.7) return {face + step.radius * 0.6, y, false, 0};
  }
  const double top = js::max(y, foot);
  const double hang_from = wall_face(ground, step.angle, lip, top) + step.radius * 0.6;
  const double below = js::max(0, js::min(foot, out) - y);
  return {js::max(hang_from, lip * 0.7) + 0.18 * jsmath::sin(js::min(below, 1.2) * 1.3), y, below > plan.hang, 0};
}

}  // namespace

std::vector<RootBreak> root_breaks(const std::vector<TreeRoot>& roots, double trunk, const TreeGround& ground, double seed) {
  const double heave = tree_smoothstep(kBreakFrom, kBreakFull, trunk);
  if (heave <= 0 || !ground.lip) return std::vector<RootBreak>(roots.size());
  const TreeWall wall = wall_of(ground);
  const bool hard = hard_of(ground, wall);
  const double hang = js::max(0, ground.planter && ground.planter->hang ? *ground.planter->hang : wall.depth * 1.2);
  const double reach = ground.root_reach ? *ground.root_reach : ground.radius;
  const std::uint32_t seed_bits = to_u32(seed);
  const std::uint32_t tree_hash = tree_hash32(seed_bits ^ 0x7f4a7c15u);
  const bool breaker = !hard && heave > 0.15 && unit(tree_hash) < 0.83;
  const auto is_long = [&](const TreeRoot& root) { return (0.3 + trunk * 16) * root.reach >= reach * 0.92; };
  struct Pick {
    bool burst;
    double depth;
  };
  std::vector<Pick> picks;
  for (std::size_t index = 0; index < roots.size(); ++index) {
    const std::uint32_t h = tree_hash32(seed_bits ^ ((static_cast<std::uint32_t>(index) + 1) * 0x9e3779b1u));
    picks.push_back({breaker && is_long(roots[index]) && unit(h) < 0.12 + 0.2 * heave, 0.28 + unit(h >> 10) * 0.32});
  }
  bool any = false;
  for (const Pick& pick : picks) any = any || pick.burst;
  if (breaker && !any) {
    int best = -1;
    for (std::size_t index = 0; index < roots.size(); ++index)
      if (is_long(roots[index]) && (best < 0 || roots[index].reach > roots[static_cast<std::size_t>(best)].reach)) best = static_cast<int>(index);
    if (best >= 0) picks[static_cast<std::size_t>(best)].burst = true;
  }
  std::vector<RootBreak> out;
  for (const Pick& pick : picks) out.push_back({heave, pick.burst ? pick.depth : 0, hang});
  return out;
}

std::vector<RootPoint> root_path(const TreeRoot& root, double trunk, const TreeGround& ground, const RootBreak& plan) {
  const TreeWall wall = wall_of(ground);
  const bool has_lip = static_cast<bool>(ground.lip);
  const bool burst = plan.burst > 0 && has_lip;
  const double reach = ground.root_reach ? *ground.root_reach : ground.radius;
  const double length = burst ? js::max(0.5, (has_lip ? ground.lip(root.angle) : reach) - 0.12 - trunk * 0.5) + kBurstOut + js::min(wall.depth, kBurstWall) * (1 - plan.burst) + plan.hang
                              : js::min((0.3 + trunk * 16) * root.reach, reach + wall.depth * 1.4);
  const double phase = root.angle * 7.3;
  std::vector<RootPoint> points;
  for (int index = 0; index <= kRootSegments; ++index) {
    const double s = (length * index) / kRootSegments;
    const double share = s / length;
    const double radius = burst ? trunk * 0.42 * (1 - 0.5 * share) * (1 - jsmath::pow(share, 5)) + 0.035 : trunk * 0.5 * (1 - 0.55 * share) * (1 - jsmath::pow(share, 3)) + 0.03 * jsmath::pow(share, 3);
    const double angle = root.angle + 0.3 * jsmath::sin(s * 0.7 + phase) + 0.06 * jsmath::sin(s * 2.1 + phase * 1.7);
    const RootStep step{s, trunk * 0.5 + s, angle, radius, phase, trunk, plan.heave};
    const double lip = (has_lip ? ground.lip(angle) : std::numeric_limits<double>::infinity()) - 0.12;
    Place place{};
    if (burst && step.reach >= lip - kBurstDive)
      place = root_through_wall(ground, step, lip, plan);
    else if (step.reach < lip)
      place = {step.reach, root_on_top(ground, step, burst ? lip + 9 : lip, index == 0), false};
    else
      place = root_over_lip(ground, step, lip);
    points.push_back({jsmath::cos(angle) * place.r, place.y, jsmath::sin(angle) * place.r, js::max(radius * (1 + 0.6 * place.swell), 0.022), place.gone});
  }
  return points;
}

std::vector<RootShard> root_shards(const TreeRoot& root, int index, double trunk, const TreeGround& ground, const RootBreak& plan, double seed) {
  if (plan.heave < 0.2 || !ground.lip) return {};
  const std::uint32_t mixed = to_u32(seed) ^ ((static_cast<std::uint32_t>(index) + 7) * 0x85ebca6bu);
  TreeRandom random(tree_hash32(mixed) ^ 0x2545f491u);
  const TreeWall wall = wall_of(ground);
  const bool hard = hard_of(ground, wall);
  const double phase = root.angle * 7.3;
  const auto angle_at = [&](double s) { return root.angle + 0.3 * jsmath::sin(s * 0.7 + phase) + 0.06 * jsmath::sin(s * 2.1 + phase * 1.7); };
  const double size = (0.2 + 0.2 * plan.heave) * (hard ? 0.7 : 1);
  const double thick = js::max(trunk * 0.25, 0.1);
  std::vector<RootShard> shards;
  const auto add = [&](double angle, double r, double y, double side, double scale, double tilt) {
    const double s = size * scale * (0.75 + random() * 0.5);
    const double t = -jsmath::sin(angle), c = jsmath::cos(angle), n = jsmath::sin(angle);
    RootShard shard;
    shard.x = c * r + t * side;
    shard.y = y;
    shard.z = n * r + c * side;
    shard.size[0] = s * (0.9 + random() * 0.45);
    shard.size[1] = s * (0.6 + random() * 0.35);
    shard.size[2] = s * (0.7 + random() * 0.35);
    shard.angle = angle;
    shard.tilt = tilt + (random() - 0.5) * 0.3;
    shard.roll = (random() - 0.5) * 0.9 + sign_of(side) * 0.25;
    shard.tone = 1 + static_cast<int>(std::floor(random() * 2));
    shards.push_back(shard);
  };
  const double rim_s = js::max(0.1, (ground.lip(root.angle) - 0.12) - trunk * 0.5);
  const double rim_angle = angle_at(rim_s);
  const double lip = ground.lip(rim_angle) - 0.12;
  if (plan.burst <= 0) {
    if ((0.3 + trunk * 16) * root.reach < lip + 0.1) return {};
    for (const double side : {-1.0, 1.0}) {
      const double given = side * (thick + 0.14 + random() * 0.08);
      add(rim_angle, lip + 0.08, ground.y + 0.06 + size * 0.2, given, 1, 0.35 + 0.35 * plan.heave);
    }
    if (!hard && plan.heave > 0.45) {
      const double y = ground.y - 0.35 - random() * 0.4;
      const double side = (random() - 0.5) * 0.3;
      add(rim_angle, lip + 0.32, y, side, 0.7, 1.2);
    }
    return shards;
  }
  const double depth = js::min(wall.depth, kBurstWall);
  const double out = ground.y - js::max(0.3, depth * plan.burst);
  const double hole_angle = angle_at(rim_s + kBurstOut * 0.5);
  const double hole_lip = ground.lip(hole_angle) - 0.12;
  const double face = wall_face(ground, hole_angle, hole_lip, out);
  const double ring = js::min(thick, 0.22) + 0.12;
  const auto flat = [&](double y, double side, double width, double height, double roll, int tone, double push = 0.02) {
    const double t = -jsmath::sin(hole_angle), c = jsmath::cos(hole_angle), n = jsmath::sin(hole_angle);
    const double r = wall_face(ground, hole_angle, hole_lip, y) + push;
    RootShard shard;
    shard.x = c * r + t * side;
    shard.y = y;
    shard.z = n * r + c * side;
    shard.size = {width, height, 0.05};
    shard.angle = hole_angle;
    shard.roll = roll;
    shard.tone = tone;
    shards.push_back(shard);
  };
  flat(out, 0, ring * 1.9, ring * 1.7, (random() - 0.5) * 0.6, kHoleTone);
  {
    const double side = (random() - 0.5) * 0.25;
    add(hole_angle, face + 0.1, out + ring * 0.95, side, 1.4, 1.0);
  }
  add(hole_angle, face + 0.1, out - ring * 0.15, -ring * 1.1, 1.2, 0.85);
  add(hole_angle, face + 0.1, out - ring * 0.05, ring * 1.1, 1.2, 0.85);
  {
    const double r = wall_face(ground, hole_angle, hole_lip, out - 0.6) + 0.14;
    const double side = (random() - 0.5) * 0.6;
    add(hole_angle, r, out - ring - 0.45, side, 0.9, 1.35);
  }
  const double top = out + ring;
  const double rise = js::max(0, ground.y - 0.04 - top);
  if (rise > 0.12) {
    const double first = random();
    const double second = random();
    const double jog = (first < 0.5 ? -1 : 1) * (0.08 + second * 0.1);
    flat(top + rise * 0.25, jog * 0.5, 0.13, rise * 0.55, -sign_of(jog) * 0.35, kHoleTone, 0.03);
    flat(top + rise * 0.72, jog * 0.6, 0.11, rise * 0.5, sign_of(jog) * 0.3, kHoleTone, 0.03);
  }
  {
    const double side = (random() - 0.5) * 0.3;
    add(rim_angle, lip + 0.06, ground.y + 0.06 + size * 0.2, side, 1.1, 0.5);
  }
  return shards;
}

void write_shard(std::span<float> array, int index, const RootShard& shard) {
  const double c = jsmath::cos(shard.angle), n = jsmath::sin(shard.angle);
  const double ct = jsmath::cos(shard.tilt), st = jsmath::sin(shard.tilt), cr = jsmath::cos(shard.roll), sr = jsmath::sin(shard.roll);
  const TreeV3 tangent{-n, 0, c}, up{c * st, ct, n * st}, out{c * ct, -st, n * ct};
  TreeV3 x{}, y{};
  for (std::size_t i = 0; i < 3; ++i) {
    x[i] = tangent[i] * cr + up[i] * sr;
    y[i] = up[i] * cr - tangent[i] * sr;
  }
  const double sx = shard.size[0], sy = shard.size[1], sz = shard.size[2];
  const std::size_t o = static_cast<std::size_t>(index) * 16;
  const std::array<double, 16> m{x[0] * sx, x[1] * sx, x[2] * sx, 0, y[0] * sy, y[1] * sy, y[2] * sy, 0, out[0] * sz, out[1] * sz, out[2] * sz, 0, shard.x, shard.y, shard.z, 1};
  for (std::size_t i = 0; i < 16; ++i) array[o + i] = static_cast<float>(m[i]);
}

}  // namespace keel
