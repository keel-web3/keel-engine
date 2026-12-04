// The engine's one frame convention: packages/core/src/frame.ts. World y is up; a thing's own +z is its front, +x its right. Every
// angle goes through dmath, so a frame is the same bits on every host.
#pragma once

#include <array>
#include <utility>

namespace keel {

using Vec3 = std::array<double, 3>;

struct CameraBasis {
  Vec3 forward, right, up;
};

double wrap_angle(double a);
Vec3 front_of(double yaw);
Vec3 right_of(double yaw);
double yaw_of(const Vec3& dir);
double yaw_to(const Vec3& from, const Vec3& to);
Vec3 local_to_world(const Vec3& pos, double yaw, const Vec3& local);
Vec3 world_to_local(const Vec3& pos, double yaw, const Vec3& p);
/** Right = up x forward, so looking along +z, +x is right. */
CameraBasis camera_basis(const Vec3& eye, const Vec3& target);
/** A horizontal world direction [x, z], length at most 1, from a stick relative to a view yaw. */
std::pair<double, double> move_from_view(double view_yaw, double forward, double strafe);

}  // namespace keel
