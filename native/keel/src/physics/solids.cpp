// packages/physics/src/solids.ts.
#include <cmath>
#include <limits>

#include "keel/dmath.hpp"
#include "keel/js_math.hpp"
#include "keel/physics.hpp"

namespace keel {
namespace {

double dot(const Vec3& a, const Vec3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
/** Math.sign keeps -0 and NaN. */
double sign(double x) { return x > 0 ? 1 : x < 0 ? -1 : x; }
double or_one(double x) { return x == 0 || std::isnan(x) ? 1 : x; }
double unit(double lo) { return js::max(0.0, js::min(0.98, lo)); }

struct Section {
  double d, gu, gv;
};
template <std::size_t N>
Section poly_distance(double u, double v, const std::array<std::array<double, 2>, N>& P) {
  double best = std::numeric_limits<double>::infinity(), gu = 0, gv = 0, far = -best, fu = 0, fv = 0;
  bool inside = true;
  for (std::size_t i = 0; i < N; ++i) {
    const double au = P[i][0], av = P[i][1], bu = P[(i + 1) % N][0], bv = P[(i + 1) % N][1];
    const double eu = bu - au, ev = bv - av, L2 = eu * eu + ev * ev;
    if (L2 < 1e-18) continue;
    const double t = js::max(0.0, js::min(1.0, ((u - au) * eu + (v - av) * ev) / L2));
    const double du = u - (au + eu * t), dv = v - (av + ev * t), d = dhypot(du, dv);
    if (d < best) {
      best = d;
      gu = du;
      gv = dv;
    }
    const double L = std::sqrt(L2), s = ((u - au) * ev - (v - av) * eu) / L;
    if (s > 0) inside = false;
    if (s > far) {
      far = s;
      fu = ev / L;
      fv = -eu / L;
    }
  }
  if (inside) return {far, fu, fv};
  return {best, gu / or_one(best), gv / or_one(best)};
}

}  // namespace

Hit box_distance(const Vec3& p, const Solid& b) {
  const double c = dcos(b.yaw), s = dsin(b.yaw);
  const double x = p[0] - b.c[0], y = p[1] - b.c[1], z = p[2] - b.c[2];
  const Vec3 l{c * x - s * z, y, s * x + c * z};
  const Vec3 q{std::fabs(l[0]) - b.h[0], std::fabs(l[1]) - b.h[1], std::fabs(l[2]) - b.h[2]};
  const Vec3 o{js::max(q[0], 0.0), js::max(q[1], 0.0), js::max(q[2], 0.0)};
  const double out = dhypot(o[0], o[1], o[2]);
  Vec3 n{0, 0, 0};
  double d;
  if (out > 0) {
    d = out;
    n = {sign(l[0]) * o[0] / out, sign(l[1]) * o[1] / out, sign(l[2]) * o[2] / out};
  } else {
    const std::size_t k = q[0] > q[1] ? (q[0] > q[2] ? 0 : 2) : q[1] > q[2] ? 1 : 2;
    d = q[k];
    n[k] = or_one(sign(l[k]));
  }
  return {d, {c * n[0] + s * n[2], n[1], -s * n[0] + c * n[2]}};
}

std::array<std::array<double, 2>, 4> wedge_section(const Solid& w) {
  const double f = unit(w.lo);
  return {{{-w.h[2], -w.h[1]}, {w.h[2], -w.h[1]}, {w.h[2], -w.h[1] + 2 * w.h[1] * f}, {-w.h[2], w.h[1]}}};
}

double slope_of(const Solid& w) { return datan2(2 * w.h[1] * (1 - unit(w.lo)), 2 * w.h[2]); }

Hit wedge_distance(const Vec3& p, const Solid& w) {
  const double c = dcos(w.yaw), s = dsin(w.yaw);
  const double x = p[0] - w.c[0], y = p[1] - w.c[1], z = p[2] - w.c[2];
  const double lx = c * x - s * z, lz = s * x + c * z;
  const double a = std::fabs(lx) - w.h[0];
  const Section sec = poly_distance(lz, y, wedge_section(w));
  const double b = sec.d;
  Vec3 n;
  double d;
  if (a > 0 && b > 0) {
    d = dhypot(a, b);
    n = {(sign(lx) * a) / d, (sec.gv * b) / d, (sec.gu * b) / d};
  } else if (a > b) {
    d = a;
    n = {or_one(sign(lx)), 0, 0};
  } else {
    d = b;
    n = {0, sec.gv, sec.gu};
  }
  return {d, {c * n[0] + s * n[2], n[1], -s * n[0] + c * n[2]}};
}

Hit solid_distance(const Vec3& p, const Solid& b) { return b.wedge ? wedge_distance(p, b) : box_distance(p, b); }

std::optional<RailPoint> nearest_on_rail(const Vec3& p, const Rail& rail) {
  std::optional<RailPoint> best;
  for (std::size_t i = 0; i + 1 < rail.size(); ++i) {
    const Vec3& a = rail[i];
    const Vec3& b = rail[i + 1];
    const Vec3 ab{b[0] - a[0], b[1] - a[1], b[2] - a[2]};
    const double L2 = dot(ab, ab);
    const double t = js::max(0.0, js::min(1.0, dot({p[0] - a[0], p[1] - a[1], p[2] - a[2]}, ab) / L2));
    const Vec3 q{a[0] + ab[0] * t, a[1] + ab[1] * t, a[2] + ab[2] * t};
    const double d = dhypot(p[0] - q[0], p[1] - q[1], p[2] - q[2]);
    if (!best || d < best->d) {
      const double l = std::sqrt(L2);
      best = RailPoint{d, static_cast<int>(i), t, q, {ab[0] / l, ab[1] / l, ab[2] / l}, l};
    }
  }
  return best;
}

}  // namespace keel
