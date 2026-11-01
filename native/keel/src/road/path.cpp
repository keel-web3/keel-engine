// packages/road/src/path.ts and polyline.ts.
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

#include "keel/colour.hpp"
#include "keel/dmath.hpp"
#include "keel/js_math.hpp"
#include "keel/plain.hpp"
#include "keel/road.hpp"

namespace keel {
namespace {

constexpr double kTau = kPi * 2;
int wrap_index(int i, int L) { return ((i % L) + L) % L; }
double wrap_length(double s, int L) { return std::fmod(std::fmod(s, L) + L, L); }

}  // namespace

double wrap_road_angle(double a) {
  a = std::fmod(a, kTau);
  return a > kPi ? a - kTau : a < -kPi ? a + kTau : a;
}

Path path_through(std::span<const double> px, std::span<const double> pz, const PathOptions& options) {
  const int n = static_cast<int>(px.size()), per = options.per;
  const bool closed = options.closed;
  if (n < 2) throw std::runtime_error("A path needs two points.");
  const auto at = [&](int i, std::span<const double> a) {
    const auto u = [](int v) { return static_cast<std::size_t>(v); };
    if (closed) return a[u(wrap_index(i, n))];
    if (i < 0) return 2 * a[0] - a[u(std::min(1, n - 1))];
    if (i >= n) return 2 * a[u(n - 1)] - a[u(std::max(0, n - 2))];
    return a[u(i)];
  };
  std::vector<double> sx, sz;
  const int spans = closed ? n : n - 1;
  for (int i = 0; i < spans; ++i) {
    for (int k = 0; k < per; ++k) {
      const double t = static_cast<double>(k) / per, t2 = t * t, t3 = t2 * t;
      const auto cr = [&](double p0, double p1, double p2, double p3) {
        return 0.5 * (2 * p1 + (-p0 + p2) * t + (2 * p0 - 5 * p1 + 4 * p2 - p3) * t2 + (-p0 + 3 * p1 - 3 * p2 + p3) * t3);
      };
      sx.push_back(cr(at(i - 1, px), at(i, px), at(i + 1, px), at(i + 2, px)));
      sz.push_back(cr(at(i - 1, pz), at(i, pz), at(i + 1, pz), at(i + 2, pz)));
    }
  }
  if (!closed) {
    sx.push_back(px.back());
    sz.push_back(pz.back());
  }
  const std::size_t m = sx.size(), segs = closed ? m : m - 1;
  std::vector<double> cum{0};
  for (std::size_t i = 0; i < segs; ++i) {
    const std::size_t j = (i + 1) % m;
    cum.push_back(cum[i] + dhypot(sx[j] - sx[i], sz[j] - sz[i]));
  }
  const double total = cum[segs];
  const int length = static_cast<int>(js::max(2.0, closed ? js_round(total) : js_round(total) + 1));
  std::vector<double> x(static_cast<std::size_t>(length)), z(static_cast<std::size_t>(length));
  std::size_t seg = 0;
  for (int k = 0; k < length; ++k) {
    const double target = closed ? (static_cast<double>(k) / length) * total : (static_cast<double>(k) / (length - 1)) * total;
    while (seg + 1 < segs && cum[seg + 1] < target) ++seg;
    const double t = (target - cum[seg]) / js::max(1e-9, cum[seg + 1] - cum[seg]);
    const std::size_t j = (seg + 1) % m, at_k = static_cast<std::size_t>(k);
    x[at_k] = sx[seg] + (sx[j] - sx[seg]) * t;
    z[at_k] = sz[seg] + (sz[j] - sz[seg]) * t;
  }
  return with_shape(std::move(x), std::move(z), closed, options.smooth);
}

Path with_shape(std::vector<double> x, std::vector<double> z, bool closed, int smooth) {
  const int L = static_cast<int>(x.size());
  const auto idx = [&](int i) { return static_cast<std::size_t>(closed ? wrap_index(i, L) : std::max(0, std::min(L - 1, i))); };
  const auto N = static_cast<std::size_t>(L);
  std::vector<double> yaw(N), curve(N), raw(N);
  for (int i = 0; i < L; ++i) {
    const std::size_t a = idx(i + 1), b = idx(i - 1);
    yaw[static_cast<std::size_t>(i)] = datan2(x[a] - x[b], z[a] - z[b]);
  }
  for (int i = 0; i < L; ++i) {
    const std::size_t a = idx(i + 2), b = idx(i - 2);
    const int gap = static_cast<int>(a) - static_cast<int>(b) + (closed && a < b ? L : 0);
    raw[static_cast<std::size_t>(i)] = a == b ? 0 : wrap_road_angle(yaw[a] - yaw[b]) / std::max(1, gap);
  }
  for (int i = 0; i < L; ++i) {
    double acc = 0;
    int n = 0;
    for (int k = -smooth; k <= smooth; ++k) {
      const std::size_t j = idx(i + k);
      if (!closed && static_cast<int>(j) != i + k) continue;
      acc += raw[j];
      ++n;
    }
    curve[static_cast<std::size_t>(i)] = acc / std::max(1, n);
  }
  return {std::move(x), std::move(z), std::move(yaw), std::move(curve), L, closed};
}

Path straight(double ax, double az, double bx, double bz) {
  const int L = static_cast<int>(js::max(2.0, js_round(dhypot(bx - ax, bz - az)) + 1));
  std::vector<double> x(static_cast<std::size_t>(L)), z(static_cast<std::size_t>(L));
  for (int i = 0; i < L; ++i) {
    const double t = static_cast<double>(i) / (L - 1);
    x[static_cast<std::size_t>(i)] = ax + (bx - ax) * t;
    z[static_cast<std::size_t>(i)] = az + (bz - az) * t;
  }
  return with_shape(std::move(x), std::move(z), false, 0);
}

PathAt locate(const Path& p, double x, double z, int hint) {
  const int L = p.length;
  int best = -1;
  double bd = std::numeric_limits<double>::infinity();
  const auto scan = [&](int from, int to) {
    for (int m = from; m <= to; ++m) {
      const int i = p.closed ? wrap_index(m, L) : m;
      if (i < 0 || i >= L) continue;
      const auto u = static_cast<std::size_t>(i);
      const double dx = x - p.x[u], dz = z - p.z[u], e = dx * dx + dz * dz;
      if (e < bd) {
        bd = e;
        best = i;
      }
    }
  };
  if (hint >= 0) scan(hint - 30, hint + 30);
  if (best < 0 || bd > 900) scan(0, L - 1);
  const auto u = static_cast<std::size_t>(best);
  const double fx = dsin(p.yaw[u]), fz = dcos(p.yaw[u]), dx = x - p.x[u], dz = z - p.z[u];
  const double along = dx * fx + dz * fz;
  const double s = p.closed ? wrap_length(best + along, L) : js::max(0.0, js::min(L - 1.0, best + along));
  return {s, dx * fz - dz * fx, best};
}

PathPoint point_at(const Path& p, double s, double d) {
  const int L = p.length;
  const double v = p.closed ? wrap_length(s, L) : js::max(0.0, js::min(L - 1.0, s));
  const int i = static_cast<int>(js::min(L - 1.0, std::floor(v))), j = p.closed ? (i + 1) % L : std::min(L - 1, i + 1);
  const double f = v - i;
  const auto a = static_cast<std::size_t>(i), b = static_cast<std::size_t>(j);
  const double yaw = p.yaw[a] + wrap_road_angle(p.yaw[b] - p.yaw[a]) * f;
  const double fx = dsin(yaw), fz = dcos(yaw);
  return {p.x[a] + (p.x[b] - p.x[a]) * f + fz * d, p.z[a] + (p.z[b] - p.z[a]) * f - fx * d, yaw, p.curve[a] + (p.curve[b] - p.curve[a]) * f};
}

std::array<double, 4> bounds_of(const Path& p) {
  const double inf = std::numeric_limits<double>::infinity();
  std::array<double, 4> b{inf, inf, -inf, -inf};
  for (std::size_t i = 0; i < p.x.size(); ++i) {
    b[0] = js::min(b[0], p.x[i]);
    b[2] = js::max(b[2], p.x[i]);
    b[1] = js::min(b[1], p.z[i]);
    b[3] = js::max(b[3], p.z[i]);
  }
  return b;
}

bool nears_itself(const Path& p, double clear, int gap, int step) {
  const int L = p.length;
  const double c2 = clear * clear;
  for (int a = 0; a < L; a += step) {
    for (int b = a + gap; b < L; b += step) {
      if (p.closed && L - (b - a) < gap) continue;
      const double dx = p.x[static_cast<std::size_t>(a)] - p.x[static_cast<std::size_t>(b)], dz = p.z[static_cast<std::size_t>(a)] - p.z[static_cast<std::size_t>(b)];
      if (dx * dx + dz * dz < c2) return true;
    }
  }
  return false;
}

double tightest(const Path& p) {
  double k = 0;
  for (const double c : p.curve) k = js::max(k, std::fabs(c));
  return k;
}

std::vector<float> path_polyline(const Path& p, int step) { return path_polyline(p, step, p.closed); }

std::vector<float> path_polyline(const Path& p, int step, bool closed) {
  if (step < 1) throw std::range_error("Polyline step must be a positive integer");
  const int n = p.length;
  if (!n) return {};
  std::vector<float> out(static_cast<std::size_t>(2 * ((n + step - 1) / step + 1)));
  std::size_t at = 0;
  for (int i = 0; i < n; i += step) {
    out[at++] = static_cast<float>(p.x[static_cast<std::size_t>(i)]);
    out[at++] = static_cast<float>(p.z[static_cast<std::size_t>(i)]);
  }
  const auto end = static_cast<std::size_t>(closed ? 0 : n - 1);
  out[at++] = static_cast<float>(p.x[end]);
  out[at] = static_cast<float>(p.z[end]);
  return out;
}

std::vector<std::uint8_t> save_path(const Path& p) {
  PlainWriter w;
  w.array(p.x);
  w.array(p.z);
  w.array(p.yaw);
  w.array(p.curve);
  w.value(static_cast<std::uint8_t>(p.closed));
  return w.take();
}

Path load_path(std::span<const std::uint8_t> bytes) {
  PlainReader r(bytes);
  Path p;
  p.x = r.array<double>();
  p.z = r.array<double>();
  p.yaw = r.array<double>();
  p.curve = r.array<double>();
  p.closed = r.value<std::uint8_t>() != 0;
  p.length = static_cast<int>(p.x.size());
  return p;
}

}  // namespace keel
