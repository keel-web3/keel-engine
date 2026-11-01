// The engine's one projection contract (@keel-engine/bake project.ts, view.ts) and the paint filters' ready looks
// (filters.ts), operation for operation: every number the mesh pass uploads is made by the same double arithmetic the
// TypeScript makes before WebGL rounds it to a float.
//
// (Trig is the C library's. The TypeScript uses core's fdlibm ports (dcos, dsin) for a pixel view's yaw and pitch and V8's
// Math for the rest; keel/dmath.hpp has the same fdlibm, bit for bit -- see the report: keel_gpu doesn't link keel_core yet.
// A one-ulp difference in a double is gone once it is a float uniform.)

#include <algorithm>
#include <cmath>

#include "keel/gpu/mesh_pass.hpp"

namespace keel::gpu {
namespace {

double dot(const Vec3d& a, const Vec3d& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Vec3d cross(const Vec3d& a, const Vec3d& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
Vec3d norm(const Vec3d& v) {
  double l = std::hypot(v[0], v[1], v[2]);
  if (!(l != 0)) l = 1;
  return {v[0] / l, v[1] / l, v[2] / l};
}

struct Axes {
  Vec3d right, up, forward;
};

Axes axes_of(const Shot& shot) {
  if (const auto* o = std::get_if<OrthoShot>(&shot)) {
    const double cy = std::cos(o->yaw), sy = std::sin(o->yaw), cp = std::cos(o->pitch), sp = std::sin(o->pitch);
    const Vec3d forward{sy * cp, -sp, cy * cp};
    const Vec3d right{cy, 0, -sy};
    return {right, cross(forward, right), forward};
  }
  const auto& p = std::get<PerspShot>(shot);
  const Vec3d delta{p.target[0] - p.eye[0], p.target[1] - p.eye[1], p.target[2] - p.eye[2]};
  const Vec3d forward = std::hypot(delta[0], delta[1], delta[2]) > 1e-12 ? norm(delta) : Vec3d{0, 0, 1};
  const Vec3d reference_up = std::hypot(forward[0], forward[2]) < 1e-8 ? Vec3d{0, 0, 1} : Vec3d{0, 1, 0};
  const Vec3d right = norm(cross(reference_up, forward));
  return {right, cross(forward, right), forward};
}

}  // namespace

std::array<double, 3> Projection::project(const Vec3d& p) const {
  const Vec3d d{p[0] - origin[0], p[1] - origin[1], p[2] - origin[2]};
  const double fd = dot(d, forward);
  const double depth = std::max(0.0, std::min(1.0, 0.5 + fd / depth_range));
  const double w = width, h = height;
  if (!persp) return {w / 2 + dot(d, right) * k, h / 2 - dot(d, up) * k, depth};
  const double z = std::max(1e-4, fd);
  return {w / 2 + (dot(d, right) / (z * tan_half_fov * (w / h))) * (w / 2), h / 2 - (dot(d, up) / (z * tan_half_fov)) * (h / 2), depth};
}

OrthoShot shot_of_view(const PixelView& view) { return {view.center, view.yaw, view.pitch, view.pixels_per_metre}; }

Projection projection_of(const Shot& shot, int width, int height, double far, std::optional<double> focal, ClipPlanes clip) {
  const Axes a = axes_of(shot);
  const auto* ps = std::get_if<PerspShot>(&shot);
  const bool persp = ps != nullptr;
  const Vec3d origin = persp ? ps->eye : std::get<OrthoShot>(shot).center;
  const double dist = persp ? (focal ? *focal : std::max(1.0, std::hypot(ps->target[0] - ps->eye[0], ps->target[1] - ps->eye[1], ps->target[2] - ps->eye[2]))) : 0;
  const double tan = persp ? std::tan(ps->fov / 2) : 0;
  const double k = persp ? height / 2.0 / (tan * dist) : std::get<OrthoShot>(shot).k;
  Projection P;
  P.persp = persp;
  P.origin = origin, P.right = a.right, P.up = a.up, P.forward = a.forward;
  auto& m = P.clip;
  m.fill(0);
  if (!persp) {
    const double sx = (2 * k) / width, sy = (2 * k) / height, sz = 2 / (clip.far ? *clip.far : far);
    for (int c = 0; c < 3; c++) {
      m[c * 4] = static_cast<float>(a.right[c] * sx);
      m[c * 4 + 1] = static_cast<float>(a.up[c] * sy);
      m[c * 4 + 2] = static_cast<float>(a.forward[c] * sz);
      m[c * 4 + 3] = 0;
    }
    m[12] = static_cast<float>(-dot(origin, a.right) * sx);
    m[13] = static_cast<float>(-dot(origin, a.up) * sy);
    m[14] = static_cast<float>(-dot(origin, a.forward) * sz);
    m[15] = 1;
  } else {
    const double aspect = static_cast<double>(width) / height;
    const double fx = 1 / (tan * aspect), fy = 1 / tan;
    const double near = clip.near ? *clip.near : kNear, hw = clip.far ? *clip.far : far;
    const double fz = (hw + near) / (hw - near), fw = (-2 * hw * near) / (hw - near);
    for (int c = 0; c < 3; c++) {
      m[c * 4] = static_cast<float>(a.right[c] * fx);
      m[c * 4 + 1] = static_cast<float>(a.up[c] * fy);
      m[c * 4 + 2] = static_cast<float>(a.forward[c] * fz);
      m[c * 4 + 3] = static_cast<float>(a.forward[c]);
    }
    m[12] = static_cast<float>(-dot(origin, a.right) * fx);
    m[13] = static_cast<float>(-dot(origin, a.up) * fy);
    m[14] = static_cast<float>(-dot(origin, a.forward) * fz + fw);
    m[15] = static_cast<float>(-dot(origin, a.forward));
  }
  if (clip.near && persp) P.clip_near = clip.near;
  if (clip.far) P.clip_far = clip.far;
  P.depth_range = far;
  P.k = k;
  P.tan_half_fov = tan;
  P.width = width, P.height = height;
  return P;
}

Vec3d default_mesh_sun(const Projection& view, std::optional<double> yaw) {
  const double y = yaw ? *yaw : std::atan2(view.forward[0], view.forward[2]);
  return {view.right[0] * -.5 - std::sin(y) * .45, .75, view.right[2] * -.5 - std::cos(y) * .45};
}

std::optional<MeshFilter> filter_named(std::string_view name) {
  MeshFilter f;
  if (name == "soft") {
    f.kind = MeshFilter::Kind::cel;
    f.cel = {4, 0.46, 0.55, 0.4, 0.6, {}, 0.18, {}, 1, {}};
  } else if (name == "toon") {
    f.kind = MeshFilter::Kind::cel;
    f.cel = {3, 0.5, 1, 0.8, 1, {}, 0.26, {}, 2, {}};
  } else if (name == "comic") {
    f.kind = MeshFilter::Kind::cel;
    f.cel = {2, 0.54, 1, 1.2, 1.4, 0.45, 0.36, {}, 3, {}};
  } else if (name == "ghost") {
    f.kind = MeshFilter::Kind::ghost;
    f.ghost = {0.3, 1, 0.8, {}, 2, 0.7, 1, {}};
  } else if (name == "wraith") {
    f.kind = MeshFilter::Kind::ghost;
    f.ghost = {0.14, 0.8, 1, {}, 3, 1.2, 1, {}};
  } else {
    return std::nullopt;
  }
  return f;
}

}  // namespace keel::gpu
