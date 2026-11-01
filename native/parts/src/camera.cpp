// keel/camera: the arm path a rig sweeps against the world, the bonnet crest worked out once per car, and dirOf, the small one.
#include "keel/camera.hpp"
#include "kp.hpp"

#include <vector>

namespace cam = keel::camera;
using keel::Solid;
using keel::Vec3;

namespace {
// Nine doubles a solid: c, h, yaw, wedge, lo.
std::vector<Solid> solids_of(const double* at, int n) {
  std::vector<Solid> list(static_cast<std::size_t>(n));
  for (int i = 0; i < n; i += 1, at += 9) {
    Solid& s = list[static_cast<std::size_t>(i)];
    s.c = {at[0], at[1], at[2]}; s.h = {at[3], at[4], at[5]};
    s.yaw = at[6]; s.wedge = at[7] != 0; s.lo = at[8];
  }
  return list;
}
std::vector<double> flat;
void arm_out(const cam::ArmPath& a) {
  flat.clear();
  flat.push_back(a.reach);
  for (const Vec3& p : a.points) { flat.push_back(p[0]); flat.push_back(p[1]); flat.push_back(p[2]); }
  kp::out(flat);
}
struct HeldArm {
  std::vector<Solid> boxes, wedges;
  cam::CameraWorld world;
  Vec3 from{0, 0, 0}, to{0, 0, 0};
  double radius = 0;
} arm;
std::vector<float> crest_positions;
std::vector<std::uint32_t> crest_indices;
double crest_from = 0, crest_cell = 0, crest_across = 0;
std::unique_ptr<cam::CrestBuilder> crest;
}  // namespace

KP_EXPORT void kp_dir_of(double yaw, double pitch, double* out) {
  const Vec3 d = cam::dir_of(yaw, pitch);
  out[0] = d[0]; out[1] = d[1]; out[2] = d[2];
}
KP_EXPORT double kp_dir_repeat(int n, double yaw, double pitch) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) sum += cam::dir_of(yaw + i * 1e-9, pitch)[0];
  return sum;
}

/** solids: nine doubles each, the boxes then the wedges. has_floor says if floor_y counts. */
KP_EXPORT int kp_arm_path(const double* solids, int boxes, int wedges, int has_floor, double floor_y, double fx, double fy, double fz, double tx, double ty, double tz, double radius) {
  KP_GUARD(
      const auto b = solids_of(solids, boxes);
      const auto w = solids_of(solids + boxes * 9, wedges);
      cam::CameraWorld world;
      world.boxes = b; world.wedges = w;
      if (has_floor) world.floor_y = floor_y;
      arm_out(cam::arm_path(world, {fx, fy, fz}, {tx, ty, tz}, radius));)
}
KP_EXPORT void kp_arm_prepare(const double* solids, int boxes, int wedges, int has_floor, double floor_y, double fx, double fy, double fz, double tx, double ty, double tz, double radius) {
  arm.boxes = solids_of(solids, boxes);
  arm.wedges = solids_of(solids + boxes * 9, wedges);
  arm.world = {};
  arm.world.boxes = arm.boxes; arm.world.wedges = arm.wedges;
  if (has_floor) arm.world.floor_y = floor_y;
  arm.from = {fx, fy, fz}; arm.to = {tx, ty, tz}; arm.radius = radius;
}
KP_EXPORT double kp_arm_repeat(int n) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) {
    Vec3 from = arm.from;
    from[0] += i * 1e-9;
    sum += cam::arm_path(arm.world, from, arm.to, arm.radius).reach;
  }
  return sum;
}

KP_EXPORT void kp_crest_begin(double from, double cell, double across) { crest = std::make_unique<cam::CrestBuilder>(from, cell, across); }
KP_EXPORT void kp_crest_add(const float* positions, std::size_t floats, const std::uint32_t* indices, std::size_t count) {
  crest->add({std::span<const float>(positions, floats), std::span<const std::uint32_t>(indices, count)});
}
KP_EXPORT void kp_crest_end() { kp::out(crest->points()); crest.reset(); }
KP_EXPORT void kp_crest_prepare(const float* positions, std::size_t floats, const std::uint32_t* indices, std::size_t count, double from, double cell, double across) {
  crest_positions.assign(positions, positions + floats);
  crest_indices.assign(indices, indices + count);
  crest_from = from; crest_cell = cell; crest_across = across;
}
KP_EXPORT double kp_crest_repeat(int n) {
  double sum = 0;
  const std::vector<cam::CrestMesh> meshes{{crest_positions, crest_indices}};
  for (int i = 0; i < n; i += 1) sum += cam::bonnet_crest(meshes, crest_from + i * 1e-12, crest_cell, crest_across).size();
  return sum;
}
