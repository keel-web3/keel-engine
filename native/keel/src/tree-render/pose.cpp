// One tree's instances and paint: wood and roots, leaves, flowers and fruit, snow on the limbs. It holds no state: the TS's tree
// object, read straight after making it with nothing fallen.
#include <algorithm>
#include <cmath>
#include <limits>

#include "detail.hpp"
#include "keel/lit_math.hpp"

namespace keel {

using tree::at;
using tree::clamp;
using tree::cross3;
using tree::in_mask;
using tree::is_needle;
using tree::is_zero;
using tree::kTau;
using tree::NodeMask;
using tree::norm3;

namespace tree {

bool leafy_node(const TreeFrame& frame, int node, double tip_limit) { return at(frame.grow, node) > 0.25 && at(frame.dead, node) < 0.25 && at(frame.fall, node) == 0 && at(frame.tips, node) <= tip_limit; }

NodeMask limb_mask(const TreeModel& model, int base) {
  NodeMask mask(static_cast<std::size_t>(model.count), 0);
  for (const int node : limb_nodes(model, base)) mask[static_cast<std::size_t>(node)] = 1;
  return mask;
}

SprigPlace sprig_place(const TreeFrame& frame, const LeafSlots& slots, int index) {
  const int node = static_cast<int>(at(slots.node, index));
  const TreeV3 tip{at(frame.x, node), at(frame.y, node), at(frame.z, node)};
  const TreeV3 base{at(frame.base_x, node), at(frame.base_y, node), at(frame.base_z, node)};
  const double rank = at(slots.rank, index);
  const double along = 0.15 + 0.7 * std::fmod(rank * 7.31, 1);
  const double jitter = 0.35;
  TreeV3 n = norm3(tip[0] - base[0] + at(slots.dx, index) * jitter, tip[1] - base[1] + at(slots.dy, index) * jitter, tip[2] - base[2] + at(slots.dz, index) * jitter);
  if (is_zero(n)) n = {0, 1, 0};
  return {{base[0] + (tip[0] - base[0]) * along, base[1] + (tip[1] - base[1]) * along, base[2] + (tip[2] - base[2]) * along}, n};
}

}  // namespace tree

namespace {

constexpr double kRootSink = 0.06, kRootOld = 0.45;
constexpr std::array<const char*, 3> kShardColors{"#5e4a3a", "#7a634f", "#958068"};

struct FrondLayout {
  std::vector<float> along, side, out, pieces;
};

struct Tree {
  const TreeModel& model;
  const TreeFrame& frame;
  const YearState& year;
  const TreeMotion& motion;
  const TreeDraw& draw;
  const TreeFeatures& features;
  const NodeMask& mask;
  bool blades, needles, still;
  std::optional<FrondLayout> fronds;
  Offset offset;
};

struct LeafPass {
  std::span<float> array;
  double height, size, spread;
  bool bare;
  double wind, field, dir, elapsed;
};

const std::string& color_at(const std::vector<std::string>& list, std::size_t index, const std::string& fallback) { return index < list.size() ? list[index] : fallback; }

std::uint32_t clump_of(const TreeModel& model, int node) {
  const double shoot = node < model.count ? js::max(0, at(model.parent, node)) : node;
  return tree_hash32((static_cast<std::uint32_t>(to_u32(shoot + 1)) * 2654435761U) ^ 0x9e3779b9U);
}

FrondLayout frond_layout(const TreeModel& model) {
  const auto n = static_cast<std::size_t>(model.count);
  std::vector<float> depth(n, 0), pieces(n, 0);
  std::vector<std::int32_t> base(n, -1);
  for (int node = 0; node < model.count; ++node) {
    const int up = static_cast<int>(at(model.parent, node));
    if (at(model.order, node) == 0) continue;
    const bool from_trunk = up < 0 || at(model.order, up) == 0;
    depth[static_cast<std::size_t>(node)] = from_trunk ? 0.0F : static_cast<float>(at(depth, up) + 1);
    base[static_cast<std::size_t>(node)] = from_trunk ? node : static_cast<std::int32_t>(at(base, up));
    const int root = static_cast<int>(at(base, node));
    pieces[static_cast<std::size_t>(root)] = static_cast<float>(js::max(at(pieces, root), at(depth, node) + 1));
  }
  const LeafSlots& slots = model.leaves;
  const auto count = static_cast<std::size_t>(slots.count);
  FrondLayout layout{std::vector<float>(count, 0), std::vector<float>(count, 0), std::vector<float>(count, 0), std::vector<float>(count, 0)};
  int first = 0;
  for (int index = 1; index <= slots.count; ++index) {
    if (index < slots.count && at(slots.node, index) == at(slots.node, first)) continue;
    const int node = static_cast<int>(at(slots.node, first));
    const double length = js::max(1, at(pieces, static_cast<int>(js::max(0, at(base, node)))));
    const double pairs = std::ceil(static_cast<double>(index - first) / 2);
    for (int k = 0; k < index - first; ++k) {
      const double along = (std::floor(static_cast<double>(k) / 2) + 0.5 + (k % 2) * 0.2) / pairs;
      const auto place = static_cast<std::size_t>(first + k);
      layout.along[place] = static_cast<float>(along);
      layout.side[place] = k % 2 == 0 ? 1.0F : -1.0F;
      layout.out[place] = static_cast<float>((at(depth, node) + along) / length);
      layout.pieces[place] = static_cast<float>(length);
    }
    first = index;
  }
  return layout;
}

void pose_root_path(std::span<float> array, int first, const std::vector<RootPoint>& path, double sink, int parts, double reach) {
  for (int part = 0; part < parts; ++part) {
    const RootPoint& p = path[static_cast<std::size_t>(part)];
    const RootPoint& q = path[static_cast<std::size_t>(part) + 1];
    if (p.gone) continue;
    if (part > 1 && (p.radius < sink || dhypot(p.x, p.z) > reach)) break;
    write_segment(array, first + part, {p.x, p.y, p.z}, {q.x, q.y, q.z}, (p.radius + q.radius) / 2);
  }
}

void pose_shards(const Tree& tree, double trunk, const std::vector<RootBreak>& plans, TreeInstances& out) {
  const TreeGround& ground = tree.draw.ground;
  if (!tree.features.root_break || !tree.features.roots || !tree.draw.smooth || !ground.lip || tree.model.species.palm) return;
  const int total = static_cast<int>(tree.model.roots.size()) * kRootShards;
  out.shards.assign(static_cast<std::size_t>(js::max(1, total)) * 16, 0);
  out.shard_color.assign(static_cast<std::size_t>(js::max(1, total)) * 3, 1);
  for (int index = 0; index < js::max(1, total); ++index) clear_slot(out.shards, index);
  const std::vector<std::string> fallback{kShardColors.begin(), kShardColors.end()};
  const std::vector<std::string>& colors = ground.planter && !ground.planter->colors.empty() ? ground.planter->colors : fallback;
  lit::Color a;
  for (std::size_t index = 0; index < tree.model.roots.size(); ++index) {
    const RootBreak plan = index < plans.size() ? plans[index] : RootBreak{};
    const std::vector<RootShard> shards = root_shards(tree.model.roots[index], static_cast<int>(index), trunk, ground, plan, tree.draw.seed);
    for (std::size_t slot = 0; slot < static_cast<std::size_t>(kRootShards); ++slot) {
      const int place = static_cast<int>(index * kRootShards + slot);
      if (slot >= shards.size()) {
        clear_slot(out.shards, place);
        continue;
      }
      const RootShard& shard = shards[slot];
      write_shard(out.shards, place, shard);
      const bool hole = shard.tone == 3;
      a.set(std::string_view(hole ? colors[0] : colors[static_cast<std::size_t>(js::min(shard.tone, static_cast<double>(colors.size()) - 1))]));
      if (hole) a.multiplyScalar(0.28);
      out.shard_color[static_cast<std::size_t>(place) * 3] = static_cast<float>(a.r);
      out.shard_color[static_cast<std::size_t>(place) * 3 + 1] = static_cast<float>(a.g);
      out.shard_color[static_cast<std::size_t>(place) * 3 + 2] = static_cast<float>(a.b);
    }
  }
}

void pose_roots(Tree& tree, TreeInstances& out) {
  const TreeModel& model = tree.model;
  const TreeGround& ground = tree.draw.ground;
  const double trunk = at(tree.frame.radius, 0);
  const bool on = tree.features.root_break && tree.features.roots && tree.draw.smooth && !model.species.palm;
  std::vector<RootBreak> plans;
  if (on) {
    plans = root_breaks(model.roots, trunk, ground, tree.draw.seed);
    pose_shards(tree, trunk, plans, out);
  }
  for (std::size_t index = 0; index < model.roots.size(); ++index) {
    const TreeRoot& root = model.roots[index];
    const int first = model.count + static_cast<int>(index) * kRootSegments;
    if (!tree.features.roots || trunk < 0.06) continue;
    if (!tree.draw.smooth) {
      const double reach = (0.25 + trunk * 2.4) * root.reach;
      const double c = jsmath::cos(root.angle), s = jsmath::sin(root.angle);
      write_segment(out.wood, first, {c * trunk * 0.5, ground.y + trunk * 0.9, s * trunk * 0.5}, {c * reach, ground.y + 0.02, s * reach}, trunk * 0.42);
      continue;
    }
    const int parts = tree.features.root_sink && model.species.palm ? 4 : kRootSegments;
    const double infinite = std::numeric_limits<double>::infinity();
    const double reach = tree.features.root_sink && trunk < kRootOld ? (ground.root_reach ? *ground.root_reach : ground.radius) * 0.42 : infinite;
    const RootBreak plan = index < plans.size() ? plans[index] : RootBreak{};
    pose_root_path(out.wood, first, root_path(root, trunk, ground, plan), tree.features.root_sink ? kRootSink : 0, parts, plan.heave > 0 ? infinite : reach);
  }
}

void pose_wood(Tree& tree, TreeInstances& out) {
  const TreeModel& model = tree.model;
  const TreeFrame& frame = tree.frame;
  const TreeMotion& motion = tree.motion;
  const double height = js::max(frame.height, 0.5);
  const double wind = tree.features.sway ? motion.wind * motion.field.value_or(1) : 0;
  const double dir = motion.wind_dir.value_or(0);
  for (int node = 0; node < model.count; ++node) {
    if (!in_mask(tree.mask, node)) continue;
    const bool fallen = at(frame.fall, node) > 0;
    if (at(frame.grow, node) <= 0 || at(frame.rot, node) >= 1 || (fallen && !tree.features.deadwood)) continue;
    const double radius = at(frame.radius, node) * (1 - at(frame.rot, node) * 0.7);
    TreeV3 a{at(frame.base_x, node), at(frame.base_y, node), at(frame.base_z, node)};
    TreeV3 b{at(frame.x, node), at(frame.y, node), at(frame.z, node)};
    if (!fallen && !tree.still) {
      const Offset first = sway_at(a[0], a[1], a[2], motion.elapsed, wind, height, dir);
      const Offset second = sway_at(b[0], b[1], b[2], motion.elapsed, wind, height, dir);
      a[0] += first.x;
      a[2] += first.z;
      b[0] += second.x;
      b[2] += second.z;
    }
    write_segment(out.wood, node, a, b, radius);
  }
  if (tree.mask.empty()) pose_roots(tree, out);
}

void drift(Tree& tree, const LeafPass& pass, double x, double y, double z) {
  if (tree.still) {
    tree.offset = {};
    return;
  }
  tree.offset = sway_at(x, y, z, pass.elapsed, pass.field, pass.height, pass.dir);
}

double downwind(const LeafPass& pass, double x, double z) { return x * jsmath::cos(pass.dir) + z * jsmath::sin(pass.dir); }

void pose_leaflet(Tree& tree, int index, const LeafPass& pass, double leaf_size, double swing) {
  const TreeFrame& frame = tree.frame;
  const FrondLayout& fronds = *tree.fronds;
  const LeafSlots& slots = tree.model.leaves;
  const int node = static_cast<int>(at(slots.node, index));
  const TreeV3 tip{at(frame.x, node), at(frame.y, node), at(frame.z, node)};
  const TreeV3 base{at(frame.base_x, node), at(frame.base_y, node), at(frame.base_z, node)};
  const double t = at(fronds.along, index);
  const TreeV3 p{base[0] + (tip[0] - base[0]) * t, base[1] + (tip[1] - base[1]) * t, base[2] + (tip[2] - base[2]) * t};
  TreeV3 fw = norm3(tip[0] - base[0], tip[1] - base[1], tip[2] - base[2]);
  if (is_zero(fw)) fw = {0, 1, 0};
  const TreeV3 crossed = cross3(fw, {0, 1, 0});
  TreeV3 side = norm3(crossed[0], crossed[1], crossed[2]);
  if (is_zero(side)) side = {1, 0, 0};
  const TreeV3 under = cross3(fw, side);
  const TreeV3 down = norm3(under[0], under[1], under[2]);
  const double s = at(fronds.out, index);
  const double sign = at(fronds.side, index);
  const double rank = at(slots.rank, index);
  const double shiver = pass.wind * 0.35 * jsmath::sin(pass.elapsed * (6 + rank * 3) + rank * 40 + downwind(pass, p[0], p[2]) * 0.8);
  const double forward = 0.5 + 0.15 * s;
  const double vee = 0.3 + 0.45 * s + shiver * 0.5;
  const TreeV3 n{sign * side[0] * jsmath::cos(forward) + fw[0] * jsmath::sin(forward) + down[0] * vee, sign * side[1] * jsmath::cos(forward) + fw[1] * jsmath::sin(forward) + down[1] * vee, sign * side[2] * jsmath::cos(forward) + fw[2] * jsmath::sin(forward) + down[2] * vee};
  const double piece = dhypot(tip[0] - base[0], tip[1] - base[1], tip[2] - base[2]);
  const double frond = piece * at(fronds.pieces, index);
  const double profile = jsmath::pow(jsmath::sin(kPi * (0.08 + 0.88 * s)), 0.7);
  const double grown = clamp(leaf_size / js::max(pass.size, 1e-6), 0, 1.4);
  const double length = frond * 0.3 * (0.25 + 0.75 * profile) * grown * (0.85 + 0.3 * at(slots.size, index));
  drift(tree, pass, p[0], p[1], p[2]);
  write_blade(pass.array, index, {p[0] + tree.offset.x + swing, p[1], p[2] + tree.offset.z + swing * 0.4}, norm3(n[0], n[1], n[2]), length, {0.04, sign * 0.35 + shiver * 0.6, 0});
}

void pose_sprig(Tree& tree, int index, const LeafPass& pass, double leaf_size, double swing) {
  const LeafSlots& slots = tree.model.leaves;
  const int node = static_cast<int>(at(slots.node, index));
  const tree::SprigPlace place = tree::sprig_place(tree.frame, slots, index);
  const TreeV3& p = place.p;
  drift(tree, pass, p[0], p[1], p[2]);
  const Flutter motion = leaf_flutter(pass.elapsed, pass.wind, at(slots.rank, index), at(tree.model.phase, node), downwind(pass, p[0], p[2]));
  const Flutter stiff{motion.droop * 0.12, at(slots.rank, index) * kTau + motion.twist * 0.2, motion.nod * 0.3};
  write_blade(pass.array, index, {p[0] + tree.offset.x + swing * 0.3, p[1], p[2] + tree.offset.z + swing * 0.12}, place.n, leaf_size * 1.9, stiff);
}

void pose_blade(Tree& tree, int index, const LeafPass& pass, double leaf_size, double swing) {
  if (tree.fronds) {
    pose_leaflet(tree, index, pass, leaf_size, swing);
    return;
  }
  if (tree.needles) {
    pose_sprig(tree, index, pass, leaf_size, swing);
    return;
  }
  const TreeFrame& frame = tree.frame;
  const LeafSlots& slots = tree.model.leaves;
  const int node = static_cast<int>(at(slots.node, index));
  const double dx = at(slots.dx, index), dy = at(slots.dy, index), dz = at(slots.dz, index);
  const double reach = dhypot(dx, dy, dz) * pass.spread;
  const double out = js::min(reach * 0.3, 0.22);
  const double scale = lit::or1(reach / pass.spread);
  const TreeV3 n{dx / scale, dy / scale, dz / scale};
  const double x = at(frame.x, node) + n[0] * out + (dx / scale) * 0;
  const double y = at(frame.y, node) + n[1] * out - 0;
  const double z = at(frame.z, node) + n[2] * out + (dz / scale) * 0;
  drift(tree, pass, x, y, z);
  const Flutter motion = leaf_flutter(pass.elapsed, pass.wind, at(slots.rank, index), at(tree.model.phase, node), downwind(pass, x, z));
  write_blade(pass.array, index, {x + tree.offset.x + swing, y, z + tree.offset.z + swing * 0.4}, n, leaf_size * 1.9, motion, 1);
}

void pose_lump(Tree& tree, int index, const LeafPass& pass, double leaf_size, double swing) {
  const TreeFrame& frame = tree.frame;
  const LeafSlots& slots = tree.model.leaves;
  const int node = static_cast<int>(at(slots.node, index));
  const double rank = at(slots.rank, index);
  const double x = at(frame.x, node) + at(slots.dx, index) * pass.spread;
  const double y = at(frame.y, node) + at(slots.dy, index) * pass.spread - 0;
  const double z = at(frame.z, node) + at(slots.dz, index) * pass.spread;
  drift(tree, pass, x, y, z);
  const double flutter = pass.wind * 0.012 * jsmath::sin(pass.elapsed * 6.3 + rank * 40);
  const double fx = flutter * jsmath::cos(pass.dir);
  const double fz = flutter * jsmath::sin(pass.dir);
  write_voxel(pass.array, index, x + tree.offset.x + fx + swing * jsmath::cos(pass.dir), y + flutter * 0.4, z + tree.offset.z + fz + swing * jsmath::sin(pass.dir), leaf_size, rank * kTau + flutter * 6);
}

double young_leaf(const Tree& tree) {
  if (!tree.features.clumps) return tree.frame.visible <= 4 ? 0.8 : 1;
  return 1 + 0.9 * clamp(1 - (tree.frame.visible - 4) / 90.0, 0, 1);
}

/** Sprays on: does this model bear a blossom set drawn as sprays? */
bool flowers_spray(const Tree& tree) {
  const auto& flower = tree.model.species.flower;
  return flower && tree.model.blossoms.count > 0 && tree.features.flowers && tree.features.sprays && tree.draw.smooth && flower->kind == "blossom";
}

void pose_leaves(Tree& tree, std::span<float> array) {
  const TreeModel& model = tree.model;
  const TreeFrame& frame = tree.frame;
  const YearState& year = tree.year;
  const LeafSlots& slots = model.leaves;
  const bool seedling = frame.visible <= 4;
  const double tip_limit = tree.needles ? 40 : model.species.evergreen ? 7 : 2.6;
  if (tree.motion.dead) return;
  const bool bare = year.leaf <= 0;
  const double grand = jsmath::pow(js::max(1, frame.scale), 0.75);
  const double skin_size = tree.draw.skin && tree.draw.skin->leaf_size ? *tree.draw.skin->leaf_size : 1;
  const LeafPass pass{array,
                      js::max(frame.height, 0.5),
                      tree.draw.colors.leaf_scale * young_leaf(tree) * skin_size * grand,
                      (bare ? 0.15 : 0.35 + 0.65 * year.leaf) * grand,
                      bare,
                      tree.features.sway ? tree.motion.wind : 0,
                      tree.features.sway ? tree.motion.wind * tree.motion.field.value_or(1) : 0,
                      tree.motion.wind_dir.value_or(0),
                      tree.motion.elapsed};
  const double flowering = tree.features.sprays && flowers_spray(tree) ? clamp(year.bloom * 1.6, 0, 1) * (1 - clamp(year.petals * 1.2, 0, 1)) : 0;
  const double hush = flowering > 0 && tree.draw.colors.blossom ? 1 - 0.55 * flowering : 1;
  for (int index = 0; index < slots.count; ++index) {
    const int node = static_cast<int>(at(slots.node, index));
    if (!in_mask(tree.mask, node)) continue;
    const bool resting = year.leaf <= 0;
    const bool leafy = seedling || tree::leafy_node(frame, node, tip_limit);
    if (!(leafy && at(frame.grow, node) > 0 && at(slots.rank, index) >= year.drop) || (resting && index % 4 != 0)) continue;
    const double leaf_size = resting ? pass.size * 0.24 : pass.size * hush * at(slots.size, index) * (0.2 + 0.8 * year.leaf) * (0.45 + 0.55 * at(frame.grow, node));
    const double swing = js::max(0, -at(slots.dy, index)) * pass.wind * 0.35 * jsmath::sin(pass.elapsed * 1.4 + at(model.phase, node));
    if (tree.blades)
      pose_blade(tree, index, pass, leaf_size, swing);
    else
      pose_lump(tree, index, pass, leaf_size, swing);
  }
}

bool bearing_node(const Tree& tree, const OrnamentSpec& spec, int node) {
  const TreeFrame& frame = tree.frame;
  if (frame.cycle < spec.from || at(frame.fall, node) > 0 || at(frame.dead, node) >= 0.2) return false;
  if (spec.tip) return tree::leafy_node(frame, node, tree.model.species.evergreen ? 7 : 2.6);
  return at(frame.grow, node) >= 1 && at(frame.tips, node) <= 9 && frame.cycle - at(tree.model.birth, node) > 0.5;
}

void pose_ornaments(Tree& tree, const OrnamentSpec& spec, const LeafSlots& slots, bool fruit, std::vector<float>& out) {
  const TreeFrame& frame = tree.frame;
  const TreeMotion& motion = tree.motion;
  const double open = fruit ? tree.year.fruit : tree.year.bloom;
  const double fallen = fruit ? tree.year.fruit_drop : tree.year.petals;
  const OrnamentLook& look = ornament_look(spec.kind, tree.model.species.id);
  out.resize(static_cast<std::size_t>(js::max(1, slots.count)) * 16);
  for (int index = 0; index < js::max(1, slots.count); ++index) clear_slot(out, index);
  if (motion.dead || open <= 0 || fallen >= 1 || frame.cycle < spec.from) return;
  const bool spray = !fruit && flowers_spray(tree);
  const int thin = spray && slots.count > 900 ? 2 : 1;
  const double spray_grow = spray ? (slots.count > 900 ? 2 : 1.5) : 1;
  const double height = js::max(frame.height, 0.5);
  const double wind = tree.features.sway ? motion.wind : 0;
  const double dir = motion.wind_dir.value_or(0);
  const double grow = 1 + (spray_grow - 1) * clamp(frame.visible / 1500.0, 0.2, 1);
  for (int index = 0; index < slots.count; index += thin) {
    const int node = static_cast<int>(at(slots.node, index));
    const double rank = at(slots.rank, index);
    if (rank >= open || rank < fallen || !bearing_node(tree, spec, node)) continue;
    const double unit = tree.draw.colors.leaf_scale * at(slots.size, index) * grow * (0.35 + 0.65 * clamp((open - rank) * 8, 0, 1));
    const double x = at(frame.x, node) + at(slots.dx, index);
    const double z = at(frame.z, node) + at(slots.dz, index);
    const double y = at(frame.y, node) + at(slots.dy, index) * 0.5 + look.lift * unit;
    tree.offset = tree.still ? Offset{} : sway_at(x, y, z, motion.elapsed, wind * motion.field.value_or(1), height, dir);
    const double swing = look.lift < 0 ? wind * 0.04 * (0.6 + jsmath::sin(motion.elapsed * 2.1 + rank * 30)) : 0;
    write_box(out, index, x + tree.offset.x + swing * jsmath::cos(dir), y, z + tree.offset.z + swing * jsmath::sin(dir), look.size[0] * unit, look.size[1] * unit, look.size[2] * unit, rank * kTau);
  }
}

void pose_snow(Tree& tree, std::vector<float>& out) {
  const TreeFrame& frame = tree.frame;
  const TreeMotion& motion = tree.motion;
  const int count = tree.model.count;
  out.resize(static_cast<std::size_t>(js::max(1, count)) * 16);
  for (int index = 0; index < js::max(1, count); ++index) clear_slot(out, index);
  const double cover = motion.snow;
  if (cover <= 0) return;
  const double height = js::max(frame.height, 0.5);
  const double wind = tree.features.sway ? motion.wind : 0;
  const double dir = motion.wind_dir.value_or(0);
  for (int node = 0; node < count; ++node) {
    const double radius = at(frame.radius, node);
    const double dx = at(frame.x, node) - at(frame.base_x, node);
    const double dy = at(frame.y, node) - at(frame.base_y, node);
    const double dz = at(frame.z, node) - at(frame.base_z, node);
    const double level = dhypot(dx, dz);
    if (at(frame.grow, node) < 1 || radius < 0.035 || at(frame.rot, node) > 0.5 || level < std::fabs(dy) * 0.7) continue;
    const double depth = (0.03 + radius * 0.35) * cover;
    const double mx = (at(frame.x, node) + at(frame.base_x, node)) / 2;
    const double my = (at(frame.y, node) + at(frame.base_y, node)) / 2;
    const double mz = (at(frame.z, node) + at(frame.base_z, node)) / 2;
    tree.offset = tree.still ? Offset{} : sway_at(mx, my, mz, motion.elapsed, (at(frame.fall, node) > 0 ? 0 : wind) * motion.field.value_or(1), height, dir);
    write_slab(out, node, mx + tree.offset.x, my, mz + tree.offset.z, dx, dy, dz, radius, radius * 2.1, depth, dhypot(level, dy) + radius);
  }
}

// ---------------------------------------------------------------- paint

void put_color(std::vector<float>& array, int index, const lit::Color& color) {
  const auto o = static_cast<std::size_t>(index) * 3;
  array[o] = static_cast<float>(color.r);
  array[o + 1] = static_cast<float>(color.g);
  array[o + 2] = static_cast<float>(color.b);
}

void paint_wood(const Tree& tree, std::vector<float>& array) {
  const TreeModel& model = tree.model;
  const TreeFrame& frame = tree.frame;
  const TreeColors& colors = tree.draw.colors;
  const bool dead = tree.motion.dead;
  const std::string bark_default = "#6b4a33", leaf_default = "#6c9a54";
  const int total = model.count + static_cast<int>(model.roots.size()) * kRootSegments;
  lit::Color a, b;
  for (int node = 0; node < total; ++node) {
    const bool is_node = node < model.count;
    if (is_node && !in_mask(tree.mask, node)) continue;
    if (!is_node && !tree.mask.empty()) continue;
    const double radius = is_node ? at(frame.radius, node) : 1;
    const auto hash = tree_hash32(static_cast<double>(node) * 2654435761.0) % 100;
    std::size_t tone = 0;
    if (model.species.id == "birch")
      tone = hash < 18 && radius > 0.05 ? 2 : radius > 0.05 ? 0 : 1;
    else
      tone = radius > 0.2 ? 0 : radius > 0.07 ? 1 : 2;
    a.set(std::string_view(color_at(colors.trunk, tone, bark_default)));
    if (is_node) {
      const bool fresh = at(frame.grow, node) < 1 || frame.cycle - at(model.birth, node) < 1;
      if (fresh && !dead) a.lerp(b.set(std::string_view(color_at(colors.leaves, 0, leaf_default))), 0.45);
      a.lerp(b.set(std::string_view("#8e897f")), at(frame.dead, node) * 0.85);
      if (at(frame.fall, node) > 0) a.lerp(b.set(std::string_view("#4a3b2f")), 0.55 + at(frame.rot, node) * 0.35);
    }
    if (dead) a.lerp(b.set(std::string_view("#8e897f")), 0.7);
    put_color(array, node, a);
  }
}

void season_leaf_color(const Tree& tree, lit::Color& a, lit::Color& b, std::size_t tone, double rank, double turn_rank) {
  const YearState& year = tree.year;
  const TreeColors& colors = tree.draw.colors;
  const TreeModel& model = tree.model;
  const std::string leaf_default = "#6c9a54", flush_default = "#a6ce6f", autumn_default = "#cf6b4e";
  a.set(std::string_view(color_at(colors.leaves, tone, leaf_default)));
  if (year.flush > 0) a.lerp(b.set(std::string_view(colors.blossom ? color_at(colors.leaves, 2, flush_default) : color_at(colors.spring, tone, flush_default))), year.flush * 0.7);
  const double old_needles = model.species.evergreen ? model.species.phenology.drop_max * 1.4 : 2;
  const double turn = rank < old_needles ? clamp(year.color * 1.5 - turn_rank * 0.5, 0, 1) : 0;
  if (turn > 0) a.lerp(b.set(std::string_view(color_at(colors.autumn, (tone + static_cast<std::size_t>(std::floor(turn_rank * 3))) % colors.autumn.size(), autumn_default))), turn);
  if (year.withered) a.set(std::string_view(color_at(colors.autumn, tone, autumn_default))).lerp(b.set(std::string_view("#7d5c3a")), 0.6);
}

void leaf_color(const Tree& tree, lit::Color& a, lit::Color& b, int index) {
  const TreeModel& model = tree.model;
  const TreeFrame& frame = tree.frame;
  const LeafSlots& slots = model.leaves;
  const TreeColors& colors = tree.draw.colors;
  const YearState& year = tree.year;
  const int node = static_cast<int>(at(slots.node, index));
  if (tree.draw.skin) {
    const double rank = at(slots.rank, index);
    const double dead = at(frame.dead, node);
    a.set(std::string_view(color_at(tree.draw.skin->leaves, static_cast<std::size_t>(at(slots.tone, index)) % 3, "#ffffff"))).offsetHSL((std::fmod(rank * 7.3, 1) - 0.5) * 0.04, 0, (std::fmod(rank * 3.1, 1) - 0.5) * 0.1);
    if (dead > 0.05) a.lerp(b.set(std::string_view("#6e6a66")), clamp(dead * 3, 0, 0.8));
    return;
  }
  if (year.leaf <= 0) {
    a.set(std::string_view(color_at(colors.trunk, 2, "#9a6946"))).lerp(b.set(std::string_view(color_at(colors.leaves, 0, "#6c9a54"))), 0.25);
    return;
  }
  const double rank = at(slots.rank, index);
  if (!tree.features.clumps) {
    season_leaf_color(tree, a, b, static_cast<std::size_t>(at(slots.tone, index)), rank, rank);
  } else {
    const std::uint32_t clump = clump_of(model, node);
    season_leaf_color(tree, a, b, index % 11 == 0 ? 2 : clump % 3, rank, (static_cast<double>((clump >> 8) % 1000) / 1000) * 0.7 + rank * 0.3);
  }
  const double dead = at(frame.dead, node);
  if (dead > 0.05) a.lerp(b.set(std::string_view("#8a6b45")), clamp(dead * 4, 0, 1));
  if (tree.motion.snow > 0 && model.species.evergreen && at(slots.dy, index) > -0.02) a.lerp(b.set(std::string_view("#f2f6fb")), 0.75 * tree.motion.snow);
}

void paint_leaves(const Tree& tree, std::vector<float>& array) {
  const TreeModel& model = tree.model;
  const LeafSlots& slots = model.leaves;
  std::function<double(int)> jitter;
  if (tree.features.clumps) jitter = [&](int index) { return static_cast<double>(clump_of(model, static_cast<int>(at(slots.node, index))) % 1000) / 1000; };
  const bool shaded = tree.draw.smooth && tree.features.crown_shade && !tree.draw.skin;
  const std::vector<float> shade = shaded ? crown_shade(tree.frame, slots, jitter) : std::vector<float>{};
  lit::Color a, b;
  for (int index = 0; index < slots.count; ++index) {
    if (!in_mask(tree.mask, static_cast<int>(at(slots.node, index)))) continue;
    leaf_color(tree, a, b, index);
    if (shaded && tree.year.leaf > 0) a.multiplyScalar(at(shade, index));
    put_color(array, index, a);
  }
}

Tree tree_of(const TreeModel& model, const TreeFrame& frame, const YearState& year, const TreeMotion& motion, const TreeDraw& draw, const NodeMask& mask) {
  const bool needle = draw.smooth && is_needle(model.species.id);
  Tree tree{model, frame, year, motion, draw, draw.features, mask, draw.smooth, needle, motion.field && *motion.field == 0, std::nullopt, {}};
  if (draw.smooth && model.species.palm) tree.fronds = frond_layout(model);
  return tree;
}

void pose_core(Tree& tree, TreeInstances& out) {
  const TreeModel& model = tree.model;
  const int wood = js::max(1, model.count + static_cast<int>(model.roots.size()) * kRootSegments);
  out.wood.resize(static_cast<std::size_t>(wood) * 16);
  for (int index = 0; index < wood; ++index) clear_slot(out.wood, index);
  out.wood_color.assign(static_cast<std::size_t>(wood) * 3, 1);
  paint_wood(tree, out.wood_color);
  if (tree.features.leaves) {
    const int leaves = js::max(1, model.leaves.count);
    out.leaves.resize(static_cast<std::size_t>(leaves) * 16);
    for (int index = 0; index < leaves; ++index) clear_slot(out.leaves, index);
    out.leaves_color.assign(static_cast<std::size_t>(leaves) * 3, 1);
    paint_leaves(tree, out.leaves_color);
  }
  pose_wood(tree, out);
  if (tree.features.leaves) pose_leaves(tree, out.leaves);
}

}  // namespace

std::vector<float> crown_shade(const TreeFrame& frame, const LeafSlots& slots, const std::function<double(int)>& jitter) {
  std::vector<float> shade(static_cast<std::size_t>(slots.count), 1);
  std::vector<int> live;
  for (int index = 0; index < slots.count; ++index)
    if (at(frame.grow, static_cast<int>(at(slots.node, index))) > 0) live.push_back(index);
  if (live.empty()) return shade;
  const auto n = static_cast<double>(live.size());
  double cx = 0, cy = 0, cz = 0;
  for (const int index : live) {
    const int node = static_cast<int>(at(slots.node, index));
    cx += at(frame.x, node) / n;
    cy += at(frame.y, node) / n;
    cz += at(frame.z, node) / n;
  }
  const auto outward = [&](int index) {
    const int node = static_cast<int>(at(slots.node, index));
    const double px = at(frame.x, node) + at(slots.dx, index), py = at(frame.y, node) + at(slots.dy, index), pz = at(frame.z, node) + at(slots.dz, index);
    return dhypot(px - cx, pz - cz, (py - cy) * 1.3);
  };
  double low = std::numeric_limits<double>::infinity(), high = -low, reach = 0.001;
  for (const int index : live) {
    const double y = at(frame.y, static_cast<int>(at(slots.node, index)));
    low = js::min(low, y);
    high = js::max(high, y);
    reach = js::max(reach, outward(index));
  }
  for (int index = 0; index < slots.count; ++index) {
    const double up = clamp((at(frame.y, static_cast<int>(at(slots.node, index))) - low) / js::max(high - low, 0.5), 0, 1);
    shade[static_cast<std::size_t>(index)] = static_cast<float>((0.55 + 0.5 * jsmath::pow(clamp(outward(index) / reach, 0, 1), 0.8)) * (0.85 + 0.25 * up) * (0.9 + 0.2 * (jitter ? jitter(index) : at(slots.rank, index))));
  }
  return shade;
}

TreeInstances pose_tree(const TreeModel& model, const TreeFrame& frame, const YearState& year, const TreeMotion& motion, const TreeDraw& draw) {
  const NodeMask all;
  Tree tree = tree_of(model, frame, year, motion, draw, all);
  TreeInstances out;
  pose_core(tree, out);
  if (model.species.flower && model.blossoms.count > 0 && draw.features.flowers) pose_ornaments(tree, *model.species.flower, model.blossoms, false, out.flowers);
  if (model.species.fruit && model.fruit.count > 0 && draw.features.fruit) pose_ornaments(tree, *model.species.fruit, model.fruit, true, out.fruit);
  if (draw.features.snow) pose_snow(tree, out.snow);
  return out;
}

TreeLimbInstances pose_limb(const TreeModel& model, const TreeFrame& frame, const YearState& year, const TreeMotion& motion, const TreeDraw& draw, int base) {
  const NodeMask mask = tree::limb_mask(model, base);
  Tree tree = tree_of(model, frame, year, motion, draw, mask);
  TreeInstances whole;
  pose_core(tree, whole);
  TreeLimbInstances out;
  out.base = base;
  out.nodes = limb_nodes(model, base);
  std::sort(out.nodes.begin(), out.nodes.end());
  for (const int node : out.nodes) {
    const auto at16 = whole.wood.begin() + static_cast<std::ptrdiff_t>(node) * 16;
    out.wood.insert(out.wood.end(), at16, at16 + 16);
    const auto at3 = whole.wood_color.begin() + static_cast<std::ptrdiff_t>(node) * 3;
    out.wood_color.insert(out.wood_color.end(), at3, at3 + 3);
  }
  if (draw.features.leaves)
    for (int index = 0; index < model.leaves.count; ++index) {
      if (!in_mask(mask, static_cast<int>(at(model.leaves.node, index)))) continue;
      out.slots.push_back(index);
      const auto at16 = whole.leaves.begin() + static_cast<std::ptrdiff_t>(index) * 16;
      out.leaves.insert(out.leaves.end(), at16, at16 + 16);
      const auto at3 = whole.leaves_color.begin() + static_cast<std::ptrdiff_t>(index) * 3;
      out.leaves_color.insert(out.leaves_color.end(), at3, at3 + 3);
    }
  return out;
}

}  // namespace keel
