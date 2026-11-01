// A grown tree fits tree-mechanics as the TS's does ("Keel tree models fit as they are"). C++ has two sets of types, and neither
// module needs the other, so the fit is here, in a header, for a build that has both.
#pragma once

#include <memory>

#include "keel/tree_growth.hpp"
#include "keel/tree_mechanics.hpp"

namespace keel {

inline std::shared_ptr<const TreeShape> tree_shape_of(const TreeModel& model) {
  auto shape = std::make_shared<TreeShape>();
  shape->count = model.count;
  shape->parent.assign(model.parent.begin(), model.parent.end());
  shape->order.assign(model.order.begin(), model.order.end());
  TreeLeaves leaves;
  leaves.count = model.leaves.count;
  leaves.node.assign(model.leaves.node.begin(), model.leaves.node.end());
  leaves.size.assign(model.leaves.size.begin(), model.leaves.size.end());
  shape->leaves = std::move(leaves);
  return shape;
}

inline std::shared_ptr<const TreePose> tree_pose_of(const TreeFrame& f) {
  auto pose = std::make_shared<TreePose>();
  pose->grow = f.grow;
  pose->radius = f.radius;
  pose->dead = f.dead;
  pose->fall = f.fall;
  pose->rot = f.rot;
  pose->x = f.x;
  pose->y = f.y;
  pose->z = f.z;
  pose->base_x = f.base_x;
  pose->base_y = f.base_y;
  pose->base_z = f.base_z;
  return pose;
}

}  // namespace keel
