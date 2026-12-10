// packages/core/src/sdf.ts.
#include "keel/sdf.hpp"

#include <cmath>
#include <limits>

#include "keel/dmath.hpp"
#include "keel/js_math.hpp"
#include "keel/jsmath.hpp"

namespace keel {

double sd_sphere(double x, double y, double z, double r) { return std::sqrt(x * x + y * y + z * z) - r; }

double sd_box(double x, double y, double z, double bx, double by, double bz, double round) {
  const double qx = std::fabs(x) - bx + round, qy = std::fabs(y) - by + round, qz = std::fabs(z) - bz + round;
  const double ox = qx > 0 ? qx : 0, oy = qy > 0 ? qy : 0, oz = qz > 0 ? qz : 0;
  const double inside = js::min(js::max(qx, qy, qz), 0.0);
  return std::sqrt(ox * ox + oy * oy + oz * oz) + inside - round;
}

double sd_torus(double x, double y, double z, double R, double r) {
  const double q = std::sqrt(x * x + z * z) - R;
  return std::sqrt(q * q + y * y) - r;
}

double sd_cylinder(double x, double y, double z, double r, double h, double round) {
  const double dx = std::sqrt(x * x + z * z) - r + round, dy = std::fabs(y) - h + round;
  const double ox = dx > 0 ? dx : 0, oy = dy > 0 ? dy : 0;
  return js::min(js::max(dx, dy), 0.0) + std::sqrt(ox * ox + oy * oy) - round;
}

double sd_capsule(double x, double y, double z, double ax, double ay, double az, double bx, double by, double bz, double r) {
  const double px = x - ax, py = y - ay, pz = z - az, ex = bx - ax, ey = by - ay, ez = bz - az;
  const double ee = ex * ex + ey * ey + ez * ez;
  double h = ee > 0 ? (px * ex + py * ey + pz * ez) / ee : 0;
  h = h < 0 ? 0 : h > 1 ? 1 : h;
  const double dx = px - ex * h, dy = py - ey * h, dz = pz - ez * h;
  return std::sqrt(dx * dx + dy * dy + dz * dz) - r;
}

double sd_hex_prism(double x, double y, double z, double r, double h) {
  const double kx = -0.8660254, ky = 0.5, kz = 0.57735;
  double px = std::fabs(x), pz = std::fabs(z);
  const double d0 = 2 * js::min(kx * px + ky * pz, 0.0);
  px -= d0 * kx;
  pz -= d0 * ky;
  const double cx = js::min(js::max(px, -kz * r), kz * r);
  const double lx = px - cx, lz = pz - r;
  const double sign = lz > 0 ? 1 : lz < 0 ? -1 : lz;  // Math.sign keeps -0 and NaN.
  const double dxz = std::sqrt(lx * lx + lz * lz) * sign;
  const double dy = std::fabs(y) - h;
  return js::min(js::max(dxz, dy), 0.0) + dhypot(js::max(dxz, 0.0), js::max(dy, 0.0));
}

double sd_ellipsoid(double x, double y, double z, double rx, double ry, double rz) {
  const double k0 = std::sqrt(jsmath::pow(x / rx, 2) + jsmath::pow(y / ry, 2) + jsmath::pow(z / rz, 2));
  const double k1 = std::sqrt(jsmath::pow(x / (rx * rx), 2) + jsmath::pow(y / (ry * ry), 2) + jsmath::pow(z / (rz * rz), 2));
  return k1 < 1e-9 ? -js::min(rx, ry, rz) : (k0 * (k0 - 1)) / k1;
}

double smin(double a, double b, double k) {
  const double h = js::max(k - std::fabs(a - b), 0.0) / k;
  return js::min(a, b) - h * h * k * 0.25;
}

double sd_polygon(double px, double py, std::span<const double> xs, std::span<const double> ys) {
  const std::size_t n = xs.size();
  const double dx = px - xs[0], dy = py - ys[0];
  double d = dx * dx + dy * dy, s = 1;
  for (std::size_t i = 0, j = n - 1; i < n; j = i, ++i) {
    const double ex = xs[j] - xs[i], ey = ys[j] - ys[i], wx = px - xs[i], wy = py - ys[i];
    double h = (wx * ex + wy * ey) / (ex * ex + ey * ey);
    h = h < 0 ? 0 : h > 1 ? 1 : h;
    const double bx = wx - ex * h, by = wy - ey * h, dd = bx * bx + by * by;
    if (dd < d) d = dd;
    const bool c1 = py >= ys[i], c2 = py < ys[j], c3 = ex * wy > ey * wx;
    if ((c1 && c2 && c3) || (!c1 && !c2 && !c3)) s = -s;
  }
  return s * std::sqrt(d);
}

Profile profile(std::span<const std::pair<double, double>> points) {
  Profile p;
  p.ymin = std::numeric_limits<double>::infinity();
  p.ymax = -p.ymin;
  for (const auto& [r, y] : points) {
    p.xs.push_back(r);
    p.ys.push_back(y);
    if (r > p.rmax) p.rmax = r;
    if (y < p.ymin) p.ymin = y;
    if (y > p.ymax) p.ymax = y;
  }
  return p;
}

double sd_lathe(double x, double y, double z, const Profile& prof, double round) {
  const double r = std::sqrt(x * x + z * z);
  const double out = js::max(r - prof.rmax, prof.ymin - y, y - prof.ymax);
  if (out > 0.15) return out;
  return sd_polygon(r, y, prof.xs, prof.ys) - round;
}

double sd_planes(double x, double y, double z, std::span<const double> planes) {
  double d = -std::numeric_limits<double>::infinity();
  for (std::size_t i = 0; i + 3 < planes.size(); i += 4) {
    const double v = planes[i] * x + planes[i + 1] * y + planes[i + 2] * z - planes[i + 3];
    if (v > d) d = v;
  }
  return d;
}

}  // namespace keel
