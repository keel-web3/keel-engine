// keel/rig.hpp: rig.ts's rotations and poseSkeleton's FK pass, operation for operation.
#include "keel/rig.hpp"

#include <stdexcept>

#include "keel/dmath.hpp"

namespace keel {

Mat3 rot_x(double a) {
  const double c = dcos(a), s = dsin(a);
  return {1, 0, 0, 0, c, -s, 0, s, c};
}
Mat3 rot_y(double a) {
  const double c = dcos(a), s = dsin(a);
  return {c, 0, s, 0, 1, 0, -s, 0, c};
}
Mat3 rot_z(double a) {
  const double c = dcos(a), s = dsin(a);
  return {c, -s, 0, s, c, 0, 0, 0, 1};
}

Mat3 mul(const Mat3& a, const Mat3& b) {
  Mat3 o{};
  for (int r = 0; r < 3; ++r)
    for (int c = 0; c < 3; ++c) o[r * 3 + c] = a[r * 3] * b[c] + a[r * 3 + 1] * b[3 + c] + a[r * 3 + 2] * b[6 + c];
  return o;
}

Vec3 apply3(const Mat3& m, const Vec3& v) {
  return {m[0] * v[0] + m[1] * v[1] + m[2] * v[2], m[3] * v[0] + m[4] * v[1] + m[5] * v[2], m[6] * v[0] + m[7] * v[1] + m[8] * v[2]};
}

Mat3 euler(double rx, double ry, double rz) {
  if (rx == 0 && ry == 0 && rz == 0) return kIdentity3;
  return mul(rot_y(ry), mul(rot_x(rx), rot_z(rz)));
}

int Rig::index_of(std::string_view name) const {
  for (std::size_t i = 0; i < bones.size(); ++i)
    if (bones[i].name == name) return static_cast<int>(i);
  return -1;
}

Rig make_rig(std::vector<Bone> bones) {
  Rig rig;
  rig.bones = std::move(bones);
  rig.parent_index.reserve(rig.bones.size());
  for (std::size_t i = 0; i < rig.bones.size(); ++i) {
    int p = -1;
    if (rig.bones[i].parent) {
      for (std::size_t j = 0; j < i; ++j)
        if (rig.bones[j].name == *rig.bones[i].parent) p = static_cast<int>(j);
      if (p < 0) throw std::invalid_argument("rig: bone " + rig.bones[i].name + " has no preceding parent " + *rig.bones[i].parent);
    }
    rig.parent_index.push_back(p);
  }
  return rig;
}

const PosedBone& Skeleton::bone(std::string_view name) const {
  const int i = index_of(name);
  if (i < 0) throw std::out_of_range("skeleton: no bone " + std::string(name));
  return bones[static_cast<std::size_t>(i)];
}

int Skeleton::index_of(std::string_view name) const {
  for (std::size_t i = 0; i < names.size(); ++i)
    if (names[i] == name) return static_cast<int>(i);
  return -1;
}

namespace {
Vec3 add(const Vec3& a, const Vec3& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
}  // namespace

Skeleton pose_skeleton(const Rig& rig, const Pose& pose, const Place& place) {
  const RootPose& R = pose.root;
  const double yaw = place.yaw;
  // (root.shift moves the whole body, feet and all, in its heading frame.)
  const Vec3 pos = R.shift ? add(place.pos, apply3(rot_y(yaw), *R.shift)) : place.pos;
  const Mat3 root_m = mul(rot_y(yaw + R.yaw), mul(rot_x(R.pitch), rot_z(R.roll)));
  Skeleton out;
  out.root_pos = pos;
  out.root_yaw = yaw;
  out.root_m = root_m;
  out.bones.resize(rig.bones.size());
  out.names.reserve(rig.bones.size());
  for (std::size_t i = 0; i < rig.bones.size(); ++i) {
    const Bone& bn = rig.bones[i];
    out.names.push_back(bn.name);
    const int pi = rig.parent_index[i];
    const Vec3& parent_p = pi >= 0 ? out.bones[static_cast<std::size_t>(pi)].p : pos;
    const Mat3& parent_m = pi >= 0 ? out.bones[static_cast<std::size_t>(pi)].m : root_m;
    const Vec3 off = pi >= 0 ? bn.off : add(bn.off, R.off.value_or(Vec3{0, 0, 0}));
    const std::optional<Vec3>* r = i < pose.rot.size() ? &pose.rot[i] : nullptr;
    PosedBone b;
    b.p = add(parent_p, apply3(parent_m, off));
    b.m = (r && r->has_value()) ? mul(parent_m, euler((**r)[0], (**r)[1], (**r)[2])) : parent_m;
    out.bones[i] = b;
  }
  return out;
}

Vec3 bone_to_world(const PosedBone& b, const Vec3& local) { return add(b.p, apply3(b.m, local)); }

}  // namespace keel
