// A tree's wood as it really carries itself: packages/tree-mechanics. Limbs bend in one mode each, stiffness and inertia from the
// wood and leaves they carry; drag, snow and animals load them; a joint past its strength breaks and the piece falls, lands and
// rots. Presentation maths, as the TS's is: keel::jsmath, not dmath. A TreePose is plain data and a frame is known by its pointer,
// as the TS's object is. A limb is a part: limb_parts names each one with its full path, numeric ids stay its base node.
#pragma once

#include <array>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace keel {

struct TreeLeaves {
  int count = 0;
  std::vector<int> node;
  /** Empty means every leaf is size 1. */
  std::vector<double> size;
};
struct TreeShape {
  int count = 0;
  std::vector<int> parent, order;
  std::optional<TreeLeaves> leaves;
};
struct TreePose {
  std::vector<float> grow, radius, dead, fall, rot, x, y, z, base_x, base_y, base_z;
};
/** Positions, fall and rot written fresh. */
struct MovedPose {
  std::vector<float> x, y, z, base_x, base_y, base_z, fall, rot;
};
struct TreeLoad {
  int node = 0;
  double mass = 0;
};
struct TreeForces {
  double elapsed = 0, dt = 0, wind = 0, dir = 0, snow = 0, foliage = 1;
  std::vector<TreeLoad> loads;
};
struct WoodSpec {
  double density = 850, stiffness = 8e9, strength = 2.6e6, dead_strength = 0.15;
};
struct BreakOptions {
  double protect = 0.45, cooldown = 3;
  int most = 16;
  double lie_for = 120, rot_for = 30;
  bool live = true;
};
struct MechanicsOptions {
  WoodSpec wood;
  double gale = 18, drag = 0.35, leaf_area = 0.012, leaf_mass = 0.004, leaf_per_tip = 8;
  std::array<double, 2> band{0.28, 3.2};
  double damping = 0.07, max_bend = 0.6, pliancy = 1, sail = 1, wood_sail = 1, limp = 0.5, creep = 0, snow_depth = 0.06, snow_density = 160, ground = 0;
  double ground_radius = std::numeric_limits<double>::infinity();
  /** Nothing means storm breaks are off. */
  std::optional<BreakOptions> breaks = BreakOptions{};
  std::uint32_t seed = 1;
};
struct StormStrike {
  double gust = 1.3;
  std::int32_t seed = 0;
};
enum class BreakCause : std::uint8_t { wind, snow, load };
std::string_view name_of(BreakCause cause);
struct TreeBreak {
  int node = 0;
  double at = 0;
  BreakCause cause = BreakCause::wind;
  double radius = 0;
  std::array<double, 3> p{};
  int pieces = 0;
};
struct WoodCapsule {
  int node = 0, parent = 0, order = 0;
  std::array<double, 3> a{}, b{};
  double r = 0, carry = 0;
};
struct WoodPoint {
  std::array<double, 3> p{};
  double r = 0;
};
/** One limb: `limb[b]` for a root, then `.limb[b]` per limb it rides, b being its base node. */
struct LimbPart {
  std::string path;
  int base = 0, parent_base = -1, order = 0, nodes = 0;
};

double gust_at(double elapsed, double along);

class TreeMechanics {
 public:
  explicit TreeMechanics(std::shared_ptr<const TreeShape> shape, MechanicsOptions options = {});
  ~TreeMechanics();
  TreeMechanics(TreeMechanics&&) noexcept;
  TreeMechanics& operator=(TreeMechanics&&) noexcept;

  const MovedPose& update(std::shared_ptr<const TreePose> frame, const TreeForces& forces);
  const std::vector<TreeBreak>& breaks() const;
  std::vector<WoodCapsule> capsules(double min_radius = 0.03) const;
  std::vector<WoodPoint> wood_path(int node) const;
  double carry(int node) const;
  int limb_of(int node) const;
  double frequency(int node) const;
  double strain(int node) const;
  std::vector<TreeBreak> storm(std::shared_ptr<const TreePose> frame, const TreeForces& forces, const StormStrike& how = {});
  void heal();
  /** The limbs as of the last update; lower levels have none, a node's part is limb_of. */
  std::vector<LimbPart> limb_parts() const;
  /** Every moving thing as plain bytes. The frame isn't in them: load is given it again, and goes on with the same bits. */
  std::vector<std::uint8_t> save() const;
  void load(std::shared_ptr<const TreePose> frame, std::span<const std::uint8_t> bytes);

 private:
  struct State;
  std::unique_ptr<State> s_;
};

}  // namespace keel
