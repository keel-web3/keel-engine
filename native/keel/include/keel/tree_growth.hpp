// Trees grown from a seed: keel-modules' tree-growth (public, MIT). Buds compete for light in a shadow grid, vigor flows back up the
// branches, the pipe model thickens the wood; then a frame poses the graph at any moment of the tree's life. Presentation maths, as
// the TS's is: keel::jsmath, not dmath. Float32 fields stay float, the sums in between stay double.
//
// A TreeModel is plain data: save_tree and load_tree round-trip it, shared_tree gives one pointer per arguments, TreeGrower makes it
// a growth cycle at a time. Light is a whole-tree competition, so a limb can't be simulated without the tree around it: tree_limb
// grows the tree and hands back the one limb, with the bits the whole has. Names live in tree_parts, apart from the arrays; numeric
// ids underneath are nodes and slots.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace keel {

namespace tree {
/** `values[index] ?? 0`: out of range reads as 0, -1 included. */
template <class T>
double at(const std::vector<T>& values, int index) {
  return index >= 0 && static_cast<std::size_t>(index) < values.size() ? static_cast<double>(values[static_cast<std::size_t>(index)]) : 0.0;
}
inline int at(const std::vector<int>& values, int index) { return index >= 0 && static_cast<std::size_t>(index) < values.size() ? values[static_cast<std::size_t>(index)] : 0; }
}  // namespace tree

struct PhenologySpec {
  std::array<double, 2> leaf{}, color{}, drop{};
  double drop_max = 0;
  std::array<double, 2> flush{};
  double marcescent = 0;
};
struct OrnamentSpec {
  std::string kind;
  /** "tip" on this year's twigs, else "spur" on older wood. */
  bool tip = false;
  double per_node = 0;
  std::array<double, 4> window{};
  double from = 0;
  double above = 0;
};
struct PalmSpec {
  double fronds = 0, frond = 0, frond_life = 0, trunk = 0, lean = 0;
};
struct Species {
  std::string id;
  double cycles, height, apical, vigor, max_shoot, side_shoot, angle, divergence, whorl, straight, light, up, lateral_up, weep, flat, crown_at, lift, spread, cone, ceiling, shed, leaf_slots, leaf_spread, hang;
  std::optional<OrnamentSpec> flower, fruit;
  bool evergreen;
  std::optional<PalmSpec> palm;
  double radius_tip, pipe;
  PhenologySpec phenology;
};

/** Every species, in the TS's order. */
const std::vector<Species>& species_table();
/** An id; anything else is a cherry. */
const Species& species_of(std::string_view id);
/** mixShares: largest share first, unknown ids and weights <= 0 dropped, summing to 1. */
std::vector<std::pair<std::string, double>> mix_shares(const std::map<std::string, double>& mix);
Species blend_species(const std::map<std::string, double>& mix);

/** mulberry32, as createRandom: draws in [0, 1). */
class TreeRandom {
 public:
  explicit TreeRandom(std::uint32_t seed) : state_(seed) {}
  double operator()();
  std::uint32_t state() const { return state_; }
  void state(std::uint32_t value) { state_ = value; }

 private:
  std::uint32_t state_;
};
/** ToUint32 of a double, as `>>> 0`. */
std::uint32_t to_u32(double value);

struct LeafSlots {
  int count = 0;
  std::vector<std::int32_t> node;
  std::vector<float> dx, dy, dz, rank, size;
  std::vector<std::uint8_t> tone;
};
struct TreeRoot {
  double angle = 0, reach = 0;
};
struct TreeModel {
  Species species;
  std::uint32_t seed = 0;
  double cycles = 0, mature_at = 0;
  int count = 0;
  std::vector<std::int32_t> parent;
  std::vector<float> x, y, z;
  std::vector<std::uint8_t> order;
  std::vector<float> birth, span, dead_at, shed_at, phase;
  LeafSlots leaves, blossoms, fruit;
  std::vector<TreeRoot> roots;
};
struct GrowInput {
  std::string species = "cherry";
  double seed = 0;
  std::optional<double> max_nodes;
  /** A hybrid: `species` is ignored when set. */
  std::optional<std::map<std::string, double>> mix;
};

TreeModel grow_tree(const GrowInput& input);
/** The same arguments give the same pointer while anyone holds it. */
std::shared_ptr<const TreeModel> shared_tree(const GrowInput& input);

/** Growth one cycle at a time: the same bits as grow_tree. Saved between steps and loaded into a new one, it goes on the same. */
class TreeGrower {
 public:
  explicit TreeGrower(const GrowInput& input);
  ~TreeGrower();
  TreeGrower(TreeGrower&&) noexcept;
  TreeGrower& operator=(TreeGrower&&) noexcept;
  /** One cycle. False when none are left. */
  bool step();
  double cycle() const;
  TreeModel finish();
  std::vector<std::uint8_t> save() const;
  static TreeGrower load(std::span<const std::uint8_t> bytes);

 private:
  TreeGrower();
  struct State;
  std::unique_ptr<State> s_;
};

std::vector<std::uint8_t> save_tree(const TreeModel& model);
TreeModel load_tree(std::span<const std::uint8_t> bytes);

/** The strain of every internode: whole limbs to each share. */
std::vector<std::uint8_t> sectors(const TreeModel& model, std::span<const double> shares, std::optional<std::uint32_t> seed = std::nullopt);
struct KindOrnament {
  OrnamentSpec spec;
  LeafSlots slots;
};
struct KindOrnaments {
  std::optional<KindOrnament> flower, fruit;
};
KindOrnaments kind_ornaments(const TreeModel& model, std::string_view species, std::span<const std::uint8_t> kinds, int kind);

struct Pace {
  double prime, quick, old;
};
struct Grand {
  double up, out;
};
Pace pace_of(std::string_view id);
Grand grand_of(std::string_view id);
/** The growth cycle at an age: the tree's `age` argument. */
double cycle_at(const TreeModel& model, double age_years, double lifespan_years);

struct TreeFrame {
  double cycle = 0;
  std::vector<float> grow, radius, dead, fall, rot, tips, x, y, z, base_x, base_y, base_z;
  int visible = 0;
  double height = 0, scale = 1;
};
struct FrameOptions {
  double ground = 0;
  /** How far past life a grand tree goes: `grand: true` is 1. Nothing is a natural tree. */
  std::optional<double> grand;
};
struct Grandeur {
  double up = 1, out = 1, girth = 1;
};
Grandeur grand_at(const TreeModel& model, double cycle, double grand = 1);
TreeFrame tree_frame(const TreeModel& model, double cycle, const FrameOptions& options = {});

struct LimbLoad {
  int node = 0;
  double weight = 0;
};
inline constexpr double kWoodSag = 6e-6;
TreeFrame bend_frame(const TreeModel& model, const TreeFrame& frame, std::span<const LimbLoad> loads, double sag = kWoodSag);

struct YearInput {
  std::string species = "cherry";
  double day = 1;
  double year = 2026;
  std::string hemisphere = "north", climate = "temperate";
};
struct YearState {
  double bloom = 0, petals = 0, fruit = 0, fruit_drop = 0;
  bool withered = false;
  double leaf = 0, color = 0, drop = 0, litter = 0, flush = 0;
  bool dormant = false;
};
YearState year_state(const YearInput& input);

// ---------------------------------------------------------------- parts

/** A tree's parts by name. id is the base node, or the slot for a leaf, blossom or fruit, or the root's index. */
struct TreePart {
  std::string path;
  std::string kind;  // trunk, limb, frond, branch, leaf, blossom, fruit, root
  int id = 0;
  int base = 0;  // the node it starts on; a root has none: -1
  int nodes = 0;
};
/** trunk, limb[b] (frond[b] on a palm), limb[b].branch[c], ...; with `slots`, each node's leaf[i], blossom[i], fruit[i] too. Roots are root[i]. */
std::vector<TreePart> tree_parts(const TreeModel& model, bool slots = false);
/** The part every node is in, as a base node: lower levels map back through this. The trunk is 0. */
std::vector<int> node_parts(const TreeModel& model);
/** Which nodes a limb or branch holds, its base first: everything that grows from it. */
std::vector<int> limb_nodes(const TreeModel& model, int base);

/** One limb's arrays, cut from the whole. `nodes` are its ids in the tree; parents stay the tree's. Slots are those on its nodes. */
struct TreeLimb {
  int base = 0;
  std::vector<int> nodes;
  std::vector<std::int32_t> parent;
  std::vector<float> x, y, z;
  std::vector<std::uint8_t> order;
  std::vector<float> birth, span, dead_at, shed_at, phase;
  std::vector<int> leaf_slots, blossom_slots, fruit_slots;
  LeafSlots leaves, blossoms, fruit;
};
TreeLimb cut_limb(const TreeModel& model, int base);
/** One limb from its seed: the tree is grown (or shared) and the limb cut from it. */
TreeLimb tree_limb(const GrowInput& input, int base);

}  // namespace keel
