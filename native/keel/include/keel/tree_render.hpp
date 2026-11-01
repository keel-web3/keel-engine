// A grown tree as CPU render data: keel-modules' tree-render (public, MIT). Shapes, one-tree instance poses and paint, the roots a
// tree throws over a planter, and the forest's baked levels, all plain arrays. What's left in the TS is the GL side: materials,
// shaders, live instanced objects and impostor cards. Presentation maths, as the TS's is: keel::jsmath, not dmath.
//
// Instances are indexed by the tree's own ids: wood by node, then 18 pieces a root; leaves, flowers and fruit by slot. A baked mesh
// lists its pieces, each with the node it came from, and tree_growth's node_parts takes a node to its limb. One limb is posed or
// baked alone with the bits the whole has. Baked levels save and reload, bake a few pieces at a time, and are shared per arguments.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "keel/tree_growth.hpp"

namespace keel {

struct TreeFeatures {
  bool roots = true, leaves = true, flowers = true, fruit = true, deadwood = true, litter = true, snow = true, fallers = true, sway = true, shadows = true, crown_shade = true, bark = true, sprays = true, clumps = true, root_sink = true, root_break = true;
};
/** A plugin string: "-roots,-fruit", "roots=off", or a bare name or "name=on" to turn one on. Unknown names are ignored. */
TreeFeatures tree_features(std::string_view text = "");

/** The species' colours as "#rrggbb", three of each, darkest first. */
struct TreeColors {
  std::vector<std::string> trunk, leaves, spring, autumn;
  double leaf_scale = 1;
  bool blossom = false;
};
struct TreeWall {
  double depth = 1, flare = 0;
};
struct TreePlanter {
  std::vector<std::string> colors;
  std::optional<bool> hard;
  std::optional<double> hang;
};
/** Where the tree stands. `lip`, `wall` and `surface` are a planter's top reach at an angle, its side, and a carved wall. */
struct TreeGround {
  double y = 0, radius = 4.4;
  std::optional<double> root_reach;
  std::function<double(double)> lip;
  std::optional<TreeWall> wall;
  std::function<double(double, double)> surface;
  std::optional<TreePlanter> planter;
};
/** A material skin: the crown takes these colours and this leaf size. */
struct TreeSkin {
  std::vector<std::string> leaves;
  std::optional<double> leaf_size;
};

double tree_smoothstep(double edge0, double edge1, double value);
std::uint32_t tree_hash32(double value);

struct Offset {
  double x = 0, z = 0;
};
struct Breeze {
  double wind = 0, dir = 0;
};
struct Flutter {
  double droop = 0, twist = 0, nod = 0;
};
Breeze breeze_at(double elapsed, double base, double seed = 0);
/** One wind field over space, so a joint moves as both internodes that meet there. */
Offset sway_at(double x, double y, double z, double elapsed, double wind, double height, double dir = 0);
Flutter leaf_flutter(double elapsed, double wind, double rank, double phase, std::optional<double> along = std::nullopt);

using TreeV3 = std::array<double, 3>;
// Column-major instance matrices, written in place.
void clear_slot(std::span<float> array, int index);
void write_box(std::span<float> array, int index, double x, double y, double z, double sx, double sy, double sz, double yaw);
void write_slab(std::span<float> array, int index, double x, double y, double z, double dx, double dy, double dz, double radius, double width, double depth, double long_);
void write_voxel(std::span<float> array, int index, double x, double y, double z, double size, double yaw, double flat = 1);
void write_segment(std::span<float> array, int index, const TreeV3& a, const TreeV3& b, double radius);
void write_blade(std::span<float> array, int index, const TreeV3& p, const TreeV3& n, double size, const Flutter& motion, double long_ = 1);

// ---------------------------------------------------------------- shapes

/** Arrays as the keel/lit geometry holds them; `index` is empty on a non-indexed one. */
struct ShapeMesh {
  std::vector<float> position, normal, color;
  std::vector<std::uint32_t> index;
};
using LeafOutline = std::vector<std::array<double, 2>>;
const LeafOutline& leaf_outline();
const LeafOutline& palm_leaflet();
ShapeMesh blade_geometry(const LeafOutline& outline = leaf_outline(), double fold = 0.1, double bend = 0);
ShapeMesh soft_blade_geometry();
ShapeMesh spray_geometry();
/** "pine", "spruce", anything else is a redwood's. */
ShapeMesh needle_geometry(std::string_view kind);
ShapeMesh light_sprig(std::string_view kind, double count);
struct TreeShapes {
  ShapeMesh wood, leaf, blade, bud, box, soft_blade, spray;
};
/** The shared shapes: one copy while anyone holds it. */
std::shared_ptr<const TreeShapes> tree_shapes();
/** The blade a species grows: needles, a palm's strap, or the broad leaf. One copy a kind. */
std::shared_ptr<const ShapeMesh> species_blade(std::string_view species);

struct OrnamentLook {
  std::array<double, 3> size{1, 1, 1};
  double lift = 0;
  std::vector<std::string> colors;
  std::string green;
  double fall = 0;
};
const OrnamentLook& ornament_look(std::string_view kind, std::string_view species = "");

// ---------------------------------------------------------------- roots

inline constexpr int kRootSegments = 18;
inline constexpr int kRootShards = 8;
struct RootPoint {
  double x = 0, y = 0, z = 0, radius = 0;
  bool gone = false;
};
struct RootBreak {
  double heave = 0, burst = 0, hang = 0;
};
struct RootShard {
  double x = 0, y = 0, z = 0;
  std::array<double, 3> size{};
  double angle = 0, tilt = 0, roll = 0;
  int tone = 0;
};
std::vector<RootBreak> root_breaks(const std::vector<TreeRoot>& roots, double trunk, const TreeGround& ground, double seed = 1);
std::vector<RootPoint> root_path(const TreeRoot& root, double trunk, const TreeGround& ground, const RootBreak& plan = {});
std::vector<RootShard> root_shards(const TreeRoot& root, int index, double trunk, const TreeGround& ground, const RootBreak& plan, double seed = 1);
void write_shard(std::span<float> array, int index, const RootShard& shard);

// ---------------------------------------------------------------- one tree's instances

/** How lit each leaf is by its place in the crown. */
std::vector<float> crown_shade(const TreeFrame& frame, const LeafSlots& slots, const std::function<double(int)>& jitter = nullptr);

struct TreeMotion {
  double elapsed = 0, wind = 0;
  std::optional<double> wind_dir;
  /** How much the sway field moves it; 0 is a host that moves the tree itself. */
  std::optional<double> field;
  double snow = 0;
  bool dead = false;
};
struct TreeDraw {
  TreeColors colors;
  TreeGround ground;
  TreeFeatures features;
  std::optional<TreeSkin> skin;
  double seed = 1;
  /** False is the voxel form: boxes for wood, lumps for leaves. */
  bool smooth = true;
};
/** 16 floats an instance; colours 3. Flowers and fruit are cleared while out of season, and snow while there's none. */
struct TreeInstances {
  std::vector<float> wood, leaves, flowers, fruit, snow, shards;
  std::vector<float> wood_color, leaves_color, shard_color;
};
TreeInstances pose_tree(const TreeModel& model, const TreeFrame& frame, const YearState& year, const TreeMotion& motion, const TreeDraw& draw);

/** One limb's instances, with the bits the whole has: `nodes` and `slots` are its ids in the tree. */
struct TreeLimbInstances {
  int base = 0;
  std::vector<int> nodes, slots;
  std::vector<float> wood, leaves, wood_color, leaves_color;
};
TreeLimbInstances pose_limb(const TreeModel& model, const TreeFrame& frame, const YearState& year, const TreeMotion& motion, const TreeDraw& draw, int base);

// ---------------------------------------------------------------- the forest's baked levels

struct ForestPlace {
  double x = 0, y = 0, z = 0, yaw = 0, scale = 1;
  int variant = 0;
  double tint = 1;
};
struct ForestPlacesInput {
  double seed = 0;
  int count = 0;
  double inner = 0, outer = 0;
  int variants = 1;
  /** Ground height, or nothing where no tree may stand. */
  std::function<std::optional<double>(double, double)> height;
  double gap = 2.2, low = 0.9, high = 1.5, clump = 0.6;
};
std::vector<ForestPlace> forest_places(const ForestPlacesInput& input);

/** A level: real wood down to `wood`, up to `leaves` leaves (`fill` blades each when few), and `clumps` cells of crown masses. */
struct RungSpec {
  double wood = 0, sides = 6, leaves = 0, fill = 1;
  std::optional<double> leaf_size;
  double needles = 10, clumps = 0;
};
/** The forest's levels, nearest first: 0, 1, 2. */
RungSpec forest_rung(int level, std::optional<double> min_radius = std::nullopt, std::optional<double> max_leaves = std::nullopt);

enum class BakedKind : std::uint8_t { wood, clump, leaf };
/** A run of a baked mesh's vertices. `id` is the node, the slot, or the mass; `node` is -1 on a clump, which is the crown's, no limb's. */
struct BakedPiece {
  BakedKind kind = BakedKind::wood;
  std::int32_t id = 0, node = 0, first = 0, count = 0;
};
struct BakedTree {
  std::vector<float> position, normal, color, leaf, stalk, wind;
  std::vector<BakedPiece> pieces;
};
BakedTree baked_tree(const TreeModel& model, const TreeFrame& frame, const TreeColors& colors, const RungSpec& spec);
/** One limb baked alone: its wood and leaves, no clumps. The whole's vertices, in the whole's order. */
BakedTree baked_limb(const TreeModel& model, const TreeFrame& frame, const TreeColors& colors, const RungSpec& spec, int base);
/** Baking a piece at a time: the same bits as baked_tree. It reads the tree, so they must outlive it. */
class TreeBaker {
 public:
  TreeBaker(const TreeModel& model, const TreeFrame& frame, const TreeColors& colors, const RungSpec& spec);
  ~TreeBaker();
  /** Up to `pieces` nodes or slots. False when none are left. */
  bool step(int pieces = 256);
  BakedTree finish();

 private:
  friend BakedTree baked_limb(const TreeModel&, const TreeFrame&, const TreeColors&, const RungSpec&, int);
  struct State;
  std::unique_ptr<State> s_;
};
std::vector<std::uint8_t> save_baked(const BakedTree& baked);
BakedTree load_baked(std::span<const std::uint8_t> bytes);
/** One level, one copy, while anyone holds it: by the frame it was cut from, the spec, trunk colours and leaf scale. */
std::shared_ptr<const BakedTree> shared_baked(const std::shared_ptr<const TreeModel>& model, const std::shared_ptr<const TreeFrame>& frame, const TreeColors& colors, const RungSpec& spec);

}  // namespace keel
