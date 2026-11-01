// packages/bake/src/view.ts, project.ts, cull.ts, draw-bounds.ts and screen-bounds.ts.
#include <algorithm>
#include <cmath>
#include <limits>

#include "keel/bake_view.hpp"
#include "keel/colour.hpp"
#include "keel/dmath.hpp"
#include "keel/js_math.hpp"
#include "keel/jsmath.hpp"

namespace keel {
namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();

double dot(const V3d& a, const V3d& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
V3d cross(const V3d& a, const V3d& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
V3d diff(const V3d& a, const V3d& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
V3d unit(const V3d& v) {
  double l = dhypot(v[0], v[1], v[2]);
  if (l == 0 || std::isnan(l)) l = 1;
  return {v[0] / l, v[1] / l, v[2] / l};
}

}  // namespace

PixelView pixel_view(const PixelViewSpec& spec) {
  PixelView v;
  static_cast<PixelViewSpec&>(v) = spec;
  const double cy = dcos(spec.yaw), sy = dsin(spec.yaw), cp = dcos(spec.pitch), sp = dsin(spec.pitch);
  v.forward = {sy * cp, -sp, cy * cp};
  v.right = {cy, 0, -sy};
  v.up = cross(v.forward, v.right);
  return v;
}

V3d PixelView::project(const V3d& p) const {
  const V3d d = diff(p, center);
  return {width / 2 + dot(d, right) * pixels_per_metre, height / 2 - dot(d, up) * pixels_per_metre, -dot(d, forward)};
}

V3d PixelView::ground(double px, double py) const {
  const double a = (px - width / 2) / pixels_per_metre, b = (height / 2 - py) / pixels_per_metre;
  const V3d o{center[0] + right[0] * a + up[0] * b, center[1] + right[1] * a + up[1] * b, center[2] + right[2] * a + up[2] * b};
  const double t = forward[1] == 0 ? 0 : -o[1] / forward[1];
  return {o[0] + forward[0] * t, 0, o[2] + forward[2] * t};
}

std::array<double, 4> PixelView::ground_rect(double pad) const {
  const V3d c[4] = {ground(0, 0), ground(width, 0), ground(0, height), ground(width, height)};
  double x0 = kInf, z0 = kInf, x1 = -kInf, z1 = -kInf;
  for (const V3d& q : c) {
    x0 = js::min(x0, q[0]);
    x1 = js::max(x1, q[0]);
    z0 = js::min(z0, q[2]);
    z1 = js::max(z1, q[2]);
  }
  return {x0 - pad, z0 - pad, x1 + pad, z1 + pad};
}

Axes axes_of(const Shot& shot) {
  if (!shot.persp) {
    const double cy = dcos(shot.yaw), sy = dsin(shot.yaw), cp = dcos(shot.pitch), sp = dsin(shot.pitch);
    const V3d forward{sy * cp, -sp, cy * cp}, right{cy, 0, -sy};
    return {right, cross(forward, right), forward};
  }
  const V3d delta = diff(shot.target, shot.eye);
  const V3d forward = dhypot(delta[0], delta[1], delta[2]) > 1e-12 ? unit(delta) : V3d{0, 0, 1};
  const V3d reference = dhypot(forward[0], forward[2]) < 1e-8 ? V3d{0, 0, 1} : V3d{0, 1, 0};
  const V3d right = unit(cross(reference, forward));
  return {right, cross(forward, right), forward};
}

V3d default_mesh_sun(const Projection& view, double yaw) {
  return {view.right[0] * -.5 - jsmath::sin(yaw) * .45, .75, view.right[2] * -.5 - jsmath::cos(yaw) * .45};
}
V3d default_mesh_sun(const Projection& view) { return default_mesh_sun(view, jsmath::atan2(view.forward[0], view.forward[2])); }

Projection projection_of(const Shot& shot, double width, double height, double far_plane, std::optional<double> focal, const ClipPlanes* clip) {
  const Axes axes = axes_of(shot);
  const V3d& right = axes.right;
  const V3d& up = axes.up;
  const V3d& forward = axes.forward;
  const bool persp = shot.persp;
  Projection out;
  const V3d origin = persp ? shot.eye : shot.center;
  const double dist = persp ? (focal ? *focal : js::max(1, dhypot(shot.target[0] - shot.eye[0], shot.target[1] - shot.eye[1], shot.target[2] - shot.eye[2]))) : 0;
  const double tan = persp ? jsmath::tan(shot.fov / 2) : 0;
  const double k = persp ? height / 2 / (tan * dist) : shot.k;
  std::array<float, 16>& m = out.clip;
  const double hw_far = clip && clip->far_plane ? *clip->far_plane : far_plane;
  if (!persp) {
    const double sx = (2 * k) / width, sy = (2 * k) / height, sz = 2 / hw_far;
    for (std::size_t c = 0; c < 3; c += 1) {
      m[c * 4] = static_cast<float>(right[c] * sx);
      m[c * 4 + 1] = static_cast<float>(up[c] * sy);
      m[c * 4 + 2] = static_cast<float>(forward[c] * sz);
      m[c * 4 + 3] = 0;
    }
    m[12] = static_cast<float>(-dot(origin, right) * sx);
    m[13] = static_cast<float>(-dot(origin, up) * sy);
    m[14] = static_cast<float>(-dot(origin, forward) * sz);
    m[15] = 1;
  } else {
    const double aspect = width / height;
    const double fx = 1 / (tan * aspect), fy = 1 / tan;
    const double near_plane = clip && clip->near_plane ? *clip->near_plane : kNear;
    const double fz = (hw_far + near_plane) / (hw_far - near_plane), fw = (-2 * hw_far * near_plane) / (hw_far - near_plane);
    for (std::size_t c = 0; c < 3; c += 1) {
      m[c * 4] = static_cast<float>(right[c] * fx);
      m[c * 4 + 1] = static_cast<float>(up[c] * fy);
      m[c * 4 + 2] = static_cast<float>(forward[c] * fz);
      m[c * 4 + 3] = static_cast<float>(forward[c]);
    }
    m[12] = static_cast<float>(-dot(origin, right) * fx);
    m[13] = static_cast<float>(-dot(origin, up) * fy);
    m[14] = static_cast<float>(-dot(origin, forward) * fz + fw);
    m[15] = static_cast<float>(-dot(origin, forward));
  }
  out.persp = persp;
  out.origin = origin;
  out.right = right;
  out.up = up;
  out.forward = forward;
  out.depth_range = far_plane;
  if (clip && clip->near_plane && persp) out.clip_near = clip->near_plane;
  if (clip && clip->far_plane) out.clip_far = clip->far_plane;
  out.k = k;
  out.tan_half_fov = tan;
  out.width = width;
  out.height = height;
  return out;
}

V3d Projection::project(const V3d& p) const {
  const V3d d = diff(p, origin);
  const double fd = dot(d, forward);
  const double depth = js::max(0, js::min(1, 0.5 + fd / depth_range));
  if (!persp) return {width / 2 + dot(d, right) * k, height / 2 - dot(d, up) * k, depth};
  const double z = js::max(1e-4, fd);
  return {width / 2 + (dot(d, right) / (z * tan_half_fov * (width / height))) * (width / 2), height / 2 - (dot(d, up) / (z * tan_half_fov)) * (height / 2), depth};
}

std::array<double, 2> Projection::anchor_pixel(const V3d& p) const {
  const V3d q = project(p);
  return {std::floor(q[0] + 0.5), std::floor(q[1] + 0.5)};
}

Shot shot_of_view(const PixelView& view) {
  Shot s;
  s.center = view.center;
  s.yaw = view.yaw;
  s.pitch = view.pitch;
  s.k = view.pixels_per_metre;
  return s;
}

double ortho_depth_range(const PixelView& view, double scene_top, double margin) {
  const double span = js::max(view.width, view.height) / view.pixels_per_metre;
  const double sp = std::fabs(dsin(view.pitch)), cp = js::max(0.05, std::fabs(dcos(view.pitch)));
  return js::max(4 * span, 2 * (js::max(0, scene_top) * sp + (span * cp) / js::max(0.05, sp)) + margin);
}

Planes frustum_of(const Projection& p) {
  std::array<double, 16> m{};
  for (std::size_t i = 0; i < 16; i += 1) m[i] = p.clip[i];
  Planes out{};
  const auto row = [&](std::size_t r) { return std::array<double, 4>{m[r], m[4 + r], m[8 + r], m[12 + r]}; };
  const auto x = row(0), y = row(1), z = row(2), w = row(3);
  const auto set = [&](std::size_t i, double a, double b, double c, double d) {
    double l = dhypot(a, b, c);
    if (l == 0 || std::isnan(l)) l = 1;
    out[i * 4] = static_cast<float>(a / l);
    out[i * 4 + 1] = static_cast<float>(b / l);
    out[i * 4 + 2] = static_cast<float>(c / l);
    out[i * 4 + 3] = static_cast<float>(d / l);
  };
  set(0, w[0] + x[0], w[1] + x[1], w[2] + x[2], w[3] + x[3]);
  set(1, w[0] - x[0], w[1] - x[1], w[2] - x[2], w[3] - x[3]);
  set(2, w[0] + y[0], w[1] + y[1], w[2] + y[2], w[3] + y[3]);
  set(3, w[0] - y[0], w[1] - y[1], w[2] - y[2], w[3] - y[3]);
  set(4, w[0] + z[0], w[1] + z[1], w[2] + z[2], w[3] + z[3]);
  set(5, w[0] - z[0], w[1] - z[1], w[2] - z[2], w[3] - z[3]);
  return out;
}

std::array<float, 24> box_corners(Span lo, Span hi, Span m) {
  std::array<float, 24> out{};
  for (std::size_t c = 0; c < 8; c += 1) {
    const double x = (c & 1 ? hi : lo)[0], y = (c & 2 ? hi : lo)[1], z = (c & 4 ? hi : lo)[2];
    out[c * 3] = static_cast<float>(m[0] * x + m[4] * y + m[8] * z + m[12]);
    out[c * 3 + 1] = static_cast<float>(m[1] * x + m[5] * y + m[9] * z + m[13]);
    out[c * 3 + 2] = static_cast<float>(m[2] * x + m[6] * y + m[10] * z + m[14]);
  }
  return out;
}

bool visible(const Planes& planes, Span lo, Span hi, Span m, double pad) {
  const double x = (lo[0] + hi[0]) * 0.5, y = (lo[1] + hi[1]) * 0.5, z = (lo[2] + hi[2]) * 0.5;
  const double hx = (hi[0] - lo[0]) * 0.5, hy = (hi[1] - lo[1]) * 0.5, hz = (hi[2] - lo[2]) * 0.5;
  const double cx = m[0] * x + m[4] * y + m[8] * z + m[12];
  const double cy = m[1] * x + m[5] * y + m[9] * z + m[13];
  const double cz = m[2] * x + m[6] * y + m[10] * z + m[14];
  for (std::size_t p = 0; p < 6; p += 1) {
    const double a = planes[p * 4], b = planes[p * 4 + 1], cc = planes[p * 4 + 2], d = static_cast<double>(planes[p * 4 + 3]) + pad;
    const double radius = std::fabs(a * m[0] + b * m[1] + cc * m[2]) * hx + std::fabs(a * m[4] + b * m[5] + cc * m[6]) * hy + std::fabs(a * m[8] + b * m[9] + cc * m[10]) * hz;
    const double margin = 1e-6 * (1 + std::fabs(cx) + std::fabs(cy) + std::fabs(cz) + radius);
    if (a * cx + b * cy + cc * cz + d + radius < -margin) return false;
  }
  return true;
}

std::array<float, 6> bounds_of(std::span<const PlacedBox> items) {
  constexpr float inf = std::numeric_limits<float>::infinity();
  std::array<float, 6> b{inf, inf, inf, -inf, -inf, -inf};
  for (const PlacedBox& it : items) {
    const auto c = box_corners(it.lo, it.hi, it.m);
    for (std::size_t i = 0; i < 8; i += 1) {
      for (std::size_t a = 0; a < 3; a += 1) {
        const float v = c[i * 3 + a];
        if (v < b[a]) b[a] = v;
        if (v > b[a + 3]) b[a + 3] = v;
      }
    }
  }
  return b;
}

namespace {
Bounds empty_bounds() { return {kInf, kInf, kInf, -kInf, -kInf, -kInf}; }
}  // namespace

PartBounds part_bounds(const LookMesh& mesh) {
  PartBounds parts;
  std::vector<std::size_t> at;
  for (std::size_t v = 0; v < mesh.positions.size() / 3; v += 1) {
    const int id = static_cast<int>(js_round(mesh.attrs[v * 4 + 3]));
    const auto i = static_cast<std::size_t>(id);
    if (i >= at.size()) at.resize(i + 1, static_cast<std::size_t>(-1));
    if (at[i] == static_cast<std::size_t>(-1)) {
      at[i] = parts.size();
      parts.emplace_back(id, empty_bounds());
    }
    Bounds& b = parts[at[i]].second;
    for (std::size_t a = 0; a < 3; a += 1) {
      const double p = mesh.positions[v * 3 + a];
      b[a] = js::min(b[a], p);
      b[a + 3] = js::max(b[a + 3], p);
    }
  }
  return parts;
}

Bounds transformed_bounds(const Bounds& b, Span m, std::size_t offset) {
  Bounds out = empty_bounds();
  const double x = (b[0] + b[3]) * .5, y = (b[1] + b[4]) * .5, z = (b[2] + b[5]) * .5;
  const double hx = (b[3] - b[0]) * .5, hy = (b[4] - b[1]) * .5, hz = (b[5] - b[2]) * .5;
  for (std::size_t a = 0; a < 3; a += 1) {
    const std::size_t i = offset + a;
    const double center = m[i] * x + m[i + 4] * y + m[i + 8] * z + m[i + 12];
    const double radius = std::fabs(m[i]) * hx + std::fabs(m[i + 4]) * hy + std::fabs(m[i + 8]) * hz;
    out[a] = center - radius;
    out[a + 3] = center + radius;
  }
  return out;
}

Bounds posed_bounds(const PartBounds& parts, std::span<const float> matrices) {
  Bounds result = empty_bounds();
  std::array<double, 16> m{};
  for (const auto& [id, b] : parts) {
    for (std::size_t i = 0; i < 16; i += 1) m[i] = matrices[static_cast<std::size_t>(id) * 16 + i];
    const Bounds p = transformed_bounds(b, m);
    for (std::size_t a = 0; a < 3; a += 1) {
      result[a] = js::min(result[a], p[a]);
      result[a + 3] = js::max(result[a + 3], p[a + 3]);
    }
  }
  return result;
}

std::array<double, 4> screen_bounds(const Projection& view, Span lo, Span hi, Span model, double pad) {
  double left = kInf, bottom = kInf, right = -kInf, top = -kInf;
  std::array<double, 16> clip{};
  for (std::size_t i = 0; i < 16; i += 1) clip[i] = view.clip[i];
  for (std::size_t c = 0; c < 8; c += 1) {
    const double x = (c & 1 ? hi : lo)[0], y = (c & 2 ? hi : lo)[1], z = (c & 4 ? hi : lo)[2];
    const double wx = model[0] * x + model[4] * y + model[8] * z + model[12];
    const double wy = model[1] * x + model[5] * y + model[9] * z + model[13];
    const double wz = model[2] * x + model[6] * y + model[10] * z + model[14];
    const double w = clip[3] * wx + clip[7] * wy + clip[11] * wz + clip[15];
    if (!(w > 1e-6)) return {0, 0, view.width, view.height};
    const double px = ((clip[0] * wx + clip[4] * wy + clip[8] * wz + clip[12]) / w * .5 + .5) * view.width;
    const double py = ((clip[1] * wx + clip[5] * wy + clip[9] * wz + clip[13]) / w * .5 + .5) * view.height;
    left = js::min(left, px);
    right = js::max(right, px);
    bottom = js::min(bottom, py);
    top = js::max(top, py);
  }
  left = js::max(0, js::min(view.width, std::floor(left - pad)));
  bottom = js::max(0, js::min(view.height, std::floor(bottom - pad)));
  right = js::max(left, js::min(view.width, std::ceil(right + pad)));
  top = js::max(bottom, js::min(view.height, std::ceil(top + pad)));
  return {left, bottom, right - left, top - bottom};
}

}  // namespace keel
