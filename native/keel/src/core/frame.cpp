// packages/core/src/frame.ts.
#include "keel/frame.hpp"

#include <cmath>

#include "keel/dmath.hpp"

namespace keel {
namespace {
double or_one(double x) { return x == 0 || std::isnan(x) ? 1 : x; }
}  // namespace

double wrap_angle(double a) { return datan2(dsin(a), dcos(a)); }
Vec3 front_of(double yaw) { return {dsin(yaw), 0, dcos(yaw)}; }
Vec3 right_of(double yaw) { return {dcos(yaw), 0, -dsin(yaw)}; }
double yaw_of(const Vec3& d) { return datan2(d[0], d[2]); }
double yaw_to(const Vec3& from, const Vec3& to) { return datan2(to[0] - from[0], to[2] - from[2]); }

Vec3 local_to_world(const Vec3& pos, double yaw, const Vec3& l) {
  const double c = dcos(yaw), s = dsin(yaw);
  return {pos[0] + l[0] * c + l[2] * s, pos[1] + l[1], pos[2] - l[0] * s + l[2] * c};
}

Vec3 world_to_local(const Vec3& pos, double yaw, const Vec3& p) {
  const double c = dcos(yaw), s = dsin(yaw), dx = p[0] - pos[0], dz = p[2] - pos[2];
  return {dx * c - dz * s, p[1] - pos[1], dx * s + dz * c};
}

CameraBasis camera_basis(const Vec3& eye, const Vec3& target) {
  Vec3 f{target[0] - eye[0], target[1] - eye[1], target[2] - eye[2]};
  const double fl = or_one(dhypot(f[0], f[1], f[2]));
  f = {f[0] / fl, f[1] / fl, f[2] / fl};
  Vec3 r{f[2], 0, -f[0]};
  const double rl = or_one(dhypot(r[0], r[1], r[2]));
  r = rl < 1e-6 ? Vec3{1, 0, 0} : Vec3{r[0] / rl, r[1] / rl, r[2] / rl};
  return {f, r, {f[1] * r[2] - f[2] * r[1], f[2] * r[0] - f[0] * r[2], f[0] * r[1] - f[1] * r[0]}};
}

std::pair<double, double> move_from_view(double view_yaw, double forward, double strafe) {
  const Vec3 f = front_of(view_yaw), r = right_of(view_yaw);
  double x = f[0] * forward + r[0] * strafe, z = f[2] * forward + r[2] * strafe;
  const double l = dhypot(x, z);
  if (l > 1) {
    x /= l;
    z /= l;
  }
  return {x, z};
}

}  // namespace keel
