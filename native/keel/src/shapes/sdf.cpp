// packages/shapes/src/sdf.ts: signed distances, every shape in its own frame, negative inside.
#include "js.hpp"
#include "keel/shapes.hpp"

namespace keel::shapes::sd {
namespace {

double clamp(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }
double len2(double x, double y) { return js::sqrt(x * x + y * y); }

}  // namespace

double sphere(double x, double y, double z, double r) { return js::sqrt(x * x + y * y + z * z) - r; }

double ellipsoid(double x, double y, double z, double rx, double ry, double rz) {
  const double k0 = js::sqrt(js::pow(x / rx, 2) + js::pow(y / ry, 2) + js::pow(z / rz, 2));
  const double k1 = js::sqrt(js::pow(x / (rx * rx), 2) + js::pow(y / (ry * ry), 2) + js::pow(z / (rz * rz), 2));
  return k1 == 0 ? -js::min({rx, ry, rz}) : (k0 * (k0 - 1)) / k1;
}

double box(double x, double y, double z, double hx, double hy, double hz, double round) {
  const double qx = js::abs(x) - hx + round, qy = js::abs(y) - hy + round, qz = js::abs(z) - hz + round;
  const double outside = js::sqrt(js::pow(js::max(qx, 0), 2) + js::pow(js::max(qy, 0), 2) + js::pow(js::max(qz, 0), 2));
  return outside + js::min(js::max({qx, qy, qz}), 0) - round;
}

double extrusion(double d2, double w, double h) {
  const double ax = d2, ay = js::abs(w) - h;
  return js::min(js::max(ax, ay), 0) + len2(js::max(ax, 0), js::max(ay, 0));
}

double frustum(double x, double y, double z, double h, double r0, double r1) {
  const double qx = len2(x, z), qy = y;
  const double k1x = r1, k1y = h, k2x = r1 - r0, k2y = 2 * h;
  const double cax = qx - js::min(qx, qy < 0 ? r0 : r1), cay = js::abs(qy) - h;
  const double t = clamp(((k1x - qx) * k2x + (k1y - qy) * k2y) / (k2x * k2x + k2y * k2y), 0, 1);
  const double cbx = qx - k1x + k2x * t, cby = qy - k1y + k2y * t;
  const double s = cbx < 0 && cay < 0 ? -1 : 1;
  return s * js::sqrt(js::min(cax * cax + cay * cay, cbx * cbx + cby * cby));
}

double round_cone(double x, double y, double z, double r0, double r1, double h) {
  const double qx = len2(x, z), qy = y + h / 2;
  const double b = (r0 - r1) / h, a = js::sqrt(js::max(0, 1 - b * b));
  const double k = -qx * b + qy * a;
  if (k < 0) return len2(qx, qy) - r0;
  if (k > a * h) return len2(qx, qy - h) - r1;
  return qx * a + qy * b - r0;
}

double capsule(double x, double y, double z, double r, double h) {
  return js::sqrt(x * x + js::pow(js::max(js::abs(y) - h, 0), 2) + z * z) - r;
}

double segment(double x, double y, double z, const V3& a, const V3& b, double r) {
  const double px = x - a[0], py = y - a[1], pz = z - a[2], ex = b[0] - a[0], ey = b[1] - a[1], ez = b[2] - a[2];
  const double ee = ex * ex + ey * ey + ez * ez;
  const double t = ee > 0 ? clamp((px * ex + py * ey + pz * ez) / ee, 0, 1) : 0;
  return js::sqrt(js::pow(px - ex * t, 2) + js::pow(py - ey * t, 2) + js::pow(pz - ez * t, 2)) - r;
}

double torus(double x, double y, double z, double R, double r) { return len2(len2(x, z) - R, y) - r; }

double polygon(double px, double py, const std::vector<V2>& pts) {
  const std::size_t n = pts.size();
  double d = js::INF, s = 1;
  for (std::size_t i = 0, j = n - 1; i < n; j = i, i += 1) {
    const double ax = pts[i][0], ay = pts[i][1], bx = pts[j][0], by = pts[j][1];
    const double ex = bx - ax, ey = by - ay, wx = px - ax, wy = py - ay;
    const double t = clamp((wx * ex + wy * ey) / js::or1(ex * ex + ey * ey), 0, 1);
    d = js::min(d, js::pow(wx - ex * t, 2) + js::pow(wy - ey * t, 2));
    const bool c1 = py >= ay, c2 = py < by, c3 = ex * wy > ey * wx;
    if ((c1 && c2 && c3) || (!c1 && !c2 && !c3)) s = -s;
  }
  return s * js::sqrt(d);
}

double planes(double x, double y, double z, const std::vector<std::array<double, 4>>& planes) {
  double d = -js::INF;
  for (const auto& [nx, ny, nz, o] : planes) d = js::max(d, nx * x + ny * y + nz * z - o);
  return d;
}

double superquadric(double x, double y, double z, double rx, double ry, double rz, double e1, double e2) {
  const double ax = js::abs(x) / rx, ay = js::abs(y) / ry, az = js::abs(z) / rz;
  const double around = js::pow(js::pow(ax, 2 / e2) + js::pow(az, 2 / e2), e2 / e1);
  const double f = js::pow(around + js::pow(ay, 2 / e1), e1 / 2);
  return (f - 1) * js::min({rx, ry, rz});
}

double helix(double x, double y, double z, double R, double r, double pitch, double turns) {
  const double angle = js::atan2(z, x), half = turns / 2;
  double best = js::INF;
  // (The nearest point is on the turn at about the point's own height: try that turn and its neighbours, each refined.)
  const double k0 = js::round(y / pitch - angle / (2 * js::PI));
  for (double k = k0 - 1; k <= k0 + 1; k += 1) {
    double t = clamp(angle / (2 * js::PI) + k, -half, half);
    for (int i = 0; i < 4; i += 1) {
      const double a = t * 2 * js::PI, cx = R * js::cos(a), cz = R * js::sin(a), cy = t * pitch;
      const double dx = -R * js::sin(a) * 2 * js::PI, dz = R * js::cos(a) * 2 * js::PI, dy = pitch;
      t = clamp(t + ((x - cx) * dx + (y - cy) * dy + (z - cz) * dz) / (dx * dx + dy * dy + dz * dz), -half, half);
    }
    const double a = t * 2 * js::PI;
    best = js::min(best, js::sqrt(js::pow(x - R * js::cos(a), 2) + js::pow(y - t * pitch, 2) + js::pow(z - R * js::sin(a), 2)));
  }
  return best - r;
}

double union_of(double a, double b) { return js::min(a, b); }
double cut(double a, double b) { return js::max(a, -b); }
double intersect(double a, double b) { return js::max(a, b); }
double smooth_union(double a, double b, double k) {
  if (k <= 0) return js::min(a, b);
  const double h = js::max(k - js::abs(a - b), 0) / k;
  return js::min(a, b) - h * h * k * 0.25;
}

}  // namespace keel::shapes::sd
