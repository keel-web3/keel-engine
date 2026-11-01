// What tree-render's files share.
#pragma once

#include <array>
#include <cmath>

#include "keel/dmath.hpp"
#include "keel/js_math.hpp"
#include "keel/jsmath.hpp"
#include "keel/tree_render.hpp"

namespace keel::tree {

inline constexpr double kTau = kPi * 2;
inline double clamp(double value, double low, double high) { return js::min(high, js::max(low, value)); }
inline TreeV3 norm3(double x, double y, double z) {
  const double l = dhypot(x, y, z);
  return l > 1e-6 ? TreeV3{x / l, y / l, z / l} : TreeV3{0, 0, 0};
}
inline TreeV3 cross3(const TreeV3& a, const TreeV3& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
inline bool is_zero(const TreeV3& v) { return v[0] == 0 && v[1] == 0 && v[2] == 0; }
inline bool is_needle(std::string_view species) { return species == "pine" || species == "spruce" || species == "redwood"; }
/** Which nodes are in, for one limb; empty is all of them. */
using NodeMask = std::vector<std::uint8_t>;
NodeMask limb_mask(const TreeModel& model, int base);
inline bool in_mask(const NodeMask& mask, int node) { return mask.empty() || mask[static_cast<std::size_t>(node)] != 0; }

bool leafy_node(const TreeFrame& frame, int node, double tip_limit);
struct SprigPlace {
  TreeV3 p, n;
};
SprigPlace sprig_place(const TreeFrame& frame, const LeafSlots& slots, int index);

}  // namespace keel::tree
