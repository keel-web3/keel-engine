// Skeletons: bone trees with rest offsets in the thing's own frame (+z front, +x its right, +y up), posed by forward kinematics.
// The parts of KEEL's packages/entity/src/rig.ts a specimen's skeleton uses: rotX/Y/Z, mul, apply, euler, poseSkeleton's FK
// pass (the two-bone IK the humanoid and quadruped rigs add is not ported) and boneToWorld.
//
// Rotations are 3x3 row-major, local -> world. A bone's rotation is [rx, ry, rz] in RADIANS, applied Ry * Rx * Rz (yaw, then
// pitch, then roll) on top of its parent's; trig is keel::dcos / dsin, and every product and sum is in the TypeScript's order,
// so a posed bone matches it to the bit (native/vectors/meshes.json's frames[].bones).
#pragma once

#include <stdexcept>
#include <array>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace keel {

using Vec3 = std::array<double, 3>;
using Mat3 = std::array<double, 9>;

inline constexpr Mat3 kIdentity3{1, 0, 0, 0, 1, 0, 0, 0, 1};

Mat3 rot_x(double a);
Mat3 rot_y(double a);
Mat3 rot_z(double a);
/** a * b (row-major). */
Mat3 mul(const Mat3& a, const Mat3& b);
/** m * v (rig.ts apply; named apply3 so argument-dependent lookup never reaches std::apply). */
Vec3 apply3(const Mat3& m, const Vec3& v);
/** Ry(ry) * Rx(rx) * Rz(rz); exactly the identity (not a product) when all three are 0. */
Mat3 euler(double rx = 0, double ry = 0, double rz = 0);

/** One bone: its parent (none for the root) and its joint's offset from the parent's joint (rest, the parent's frame). */
struct Bone {
  std::string name;
  std::optional<std::string> parent;
  Vec3 off{};
};

/** A bone tree. Bones are listed parents first; `parent_index` is filled by make_rig. */
struct Rig {
  std::vector<Bone> bones;
  std::vector<int> parent_index;  // -1 for a root
  /** The bone's index, or -1. */
  int index_of(std::string_view name) const;
};
/** A rig over `bones` (parents must come before their children). Throws std::invalid_argument otherwise. */
Rig make_rig(std::vector<Bone> bones);

/** The whole body about its ground point (RootPose). */
struct RootPose {
  double yaw = 0, pitch = 0, roll = 0;
  std::optional<Vec3> off;    // moves the top bone
  std::optional<Vec3> shift;  // moves everything, in the heading frame
};

/** A pose: the root, and per bone (by index; empty = unrotated) [rx, ry, rz]. */
struct Pose {
  RootPose root;
  std::vector<std::optional<Vec3>> rot;  // indexed like rig.bones (may be shorter)
};

/** Where the thing stands: its ground point and heading. */
struct Place {
  Vec3 pos{};
  double yaw = 0;
};

/** A bone in the world: its joint and its rotation (local -> world). */
struct PosedBone {
  Vec3 p{};
  Mat3 m{};
};

struct Skeleton {
  Vec3 root_pos{};
  double root_yaw = 0;
  Mat3 root_m{};
  /** Indexed like the rig's bones. */
  std::vector<PosedBone> bones;
  /** Bone names, indexed like `bones`. */
  std::vector<std::string> names;
  /** A bone by name; throws std::out_of_range when absent. */
  const PosedBone& bone(std::string_view name) const;
  int index_of(std::string_view name) const;
};

/** poseSkeleton's forward kinematics: every bone's world joint and rotation. */
Skeleton pose_skeleton(const Rig& rig, const Pose& pose = {}, const Place& place = {});

/** A point in a bone's frame -> the world: p + m * local. */
Vec3 bone_to_world(const PosedBone& bone, const Vec3& local);
inline Vec3 bone_to_world(const Skeleton& skel, std::string_view name, const Vec3& local) { return bone_to_world(skel.bone(name), local); }

}  // namespace keel
