// packages/city/src/venues.ts: the venues' shapes and the rally stage's, in the venue's own frame or in world metres.
#include <algorithm>
#include <cmath>
#include <set>

#include "keel/city.hpp"
#include "shared.hpp"

namespace keel {
using namespace city_detail;

namespace {

struct Sampled {
  std::vector<double> u, v;
};
Sampled resample(std::span<const double> us, std::span<const double> vs, bool closed) {
  const int n = static_cast<int>(us.size()), segs = closed ? n : n - 1;
  std::vector<double> cum{0};
  for (int i = 0; i < segs; ++i) {
    const int j = (i + 1) % n;
    cum.push_back(cum[idx(i)] + dhypot(us[idx(j)] - us[idx(i)], vs[idx(j)] - vs[idx(i)]));
  }
  const double total = cum[idx(segs)];
  const int count = static_cast<int>(js::max(2, js_round(total)));
  const double step = total / count;
  Sampled out;
  int k = 0;
  for (int s = 0; s < (closed ? count : count + 1); ++s) {
    const double at = js::min(total, s * step);
    while (k < segs - 1 && cum[idx(k + 1)] < at) k += 1;
    const int j = (k + 1) % n;
    const double t = (at - cum[idx(k)]) / js::max(1e-9, cum[idx(k + 1)] - cum[idx(k)]);
    out.u.push_back(us[idx(k)] + (us[idx(j)] - us[idx(k)]) * t);
    out.v.push_back(vs[idx(k)] + (vs[idx(j)] - vs[idx(k)]) * t);
  }
  return out;
}

void jump(std::vector<double>& crest, int i, double h, int up, int down, bool closed) {
  const int n = static_cast<int>(crest.size());
  for (int k = -up; k <= down; ++k) {
    const int j = closed ? (((i + k) % n) + n) % n : i + k;
    if (j < 0 || j >= n) continue;
    const double t = k <= 0 ? 1 + static_cast<double>(k) / up : 1 - static_cast<double>(k) / down;
    crest[idx(j)] = crest[idx(j)] + h * t;
  }
}

std::vector<double> filled(std::size_t n, double v) { return std::vector<double>(n, v); }

VenueLocal oval(const Draws& D, double vc, double Ls, double R, double half) {
  std::vector<double> us, vs;
  for (int k = 0; k <= 20; ++k) {
    us.push_back(R);
    vs.push_back(vc - Ls / 2 + (Ls * k) / 20);
  }
  for (int k = 1; k < 40; ++k) {
    const double a = (k / 40.0) * kPi;
    us.push_back(R * dcos(a));
    vs.push_back(vc + Ls / 2 + R * dsin(a));
  }
  for (int k = 0; k <= 20; ++k) {
    us.push_back(-R);
    vs.push_back(vc + Ls / 2 - (Ls * k) / 20);
  }
  for (int k = 1; k < 40; ++k) {
    const double a = kPi + (k / 40.0) * kPi;
    us.push_back(R * dcos(a));
    vs.push_back(vc - Ls / 2 + R * dsin(a));
  }
  Sampled s = resample(us, vs, true);
  const double ph = D.u("ovalBumps") * kTau;
  VenueLocal out;
  for (std::size_t i = 0; i < s.u.size(); ++i) {
    const double n = static_cast<double>(i);
    out.crest.push_back(0.1 + 0.05 * dsin(n * 1.7 + ph) + 0.04 * dsin(n * 0.43 + ph * 2));
  }
  out.half = filled(s.u.size(), half);
  out.u = std::move(s.u);
  out.v = std::move(s.v);
  out.closed = true;
  return out;
}

VenueLocal figure_eight(const Draws& D, double vc, double A, double B, double half) {
  std::vector<double> us, vs;
  constexpr int n = 32;
  for (int k = 0; k < n; ++k) {
    const double t = (static_cast<double>(k) / n) * kTau;
    us.push_back(A * dsin(t));
    vs.push_back(vc + B * dsin(2 * t));
  }
  PathOptions o;
  o.closed = true;
  o.per = 24;
  const Path p = path_through(us, vs, o);
  VenueLocal out;
  out.u = p.x;
  out.v = p.z;
  const int L = static_cast<int>(out.u.size());
  for (int i = 0; i < L; ++i) out.crest.push_back(0.1 + 0.08 * dsin(i * 1.1 + D.u("rallyBumps") * kTau) * dsin(i * 0.21));
  static constexpr double kAt[] = {0.1, 0.4, 0.6, 0.9};
  const int count = 3 + (D.u("rallyJumps") < 0.5 ? 1 : 0);
  for (int k = 0; k < count; ++k) {
    const int pick = (k + static_cast<int>(std::floor(D.u("rallyJump0") * 4))) % 4;
    const int i = static_cast<int>(js_round(kAt[pick] * L)) % L;
    const double h = 1.2 + D.u("rallyJumpH", k) * 1;
    jump(out.crest, i, h, 10, 12, true);
    out.jumps.push_back({i, h});
  }
  std::stable_sort(out.jumps.begin(), out.jumps.end(), [](const CourseJump& a, const CourseJump& b) { return a.i < b.i; });
  for (int i = 0; i < L; ++i) out.half.push_back(half + 1.5 * std::fabs(dsin((static_cast<double>(i) / L) * kTau * 2)));
  out.closed = true;
  return out;
}

VenueLocal skid_pad(double vc, double R, double half) {
  std::vector<double> us, vs;
  for (int k = 0; k < 96; ++k) {
    const double a = (k / 96.0) * kTau;
    us.push_back(R * dsin(a));
    vs.push_back(vc + R * dcos(a));
  }
  Sampled s = resample(us, vs, true);
  VenueLocal out;
  out.half = filled(s.u.size(), half);
  out.crest = filled(s.u.size(), 0);
  out.u = std::move(s.u);
  out.v = std::move(s.v);
  out.closed = true;
  return out;
}

VenueLocal from_path(const Path& p, double half) {
  VenueLocal out;
  out.u = p.x;
  out.v = p.z;
  out.half = filled(p.x.size(), half);
  out.crest = filled(p.x.size(), 0);
  out.closed = true;
  return out;
}

VenueLocal technical(const Draws& D, double u0, double u1, double v0, double v1, double half) {
  const double cu = (u0 + u1) / 2, cv = (v0 + v1) / 2, au = (u1 - u0) / 2 - half - 3, av = (v1 - v0) / 2 - half - 3;
  const auto fits = [&](const Path& p) {
    for (int i = 0; i < p.length; ++i) {
      if (std::fabs(p.x[idx(i)] - cu) > au + 2 || std::fabs(p.z[idx(i)] - cv) > av + 2) return false;
    }
    return true;
  };
  PathOptions closed;
  closed.closed = true;
  for (int n = 0; n < 120; ++n) {
    const int count = 9 + static_cast<int>(std::floor(D.u("techCount", n) * 4)), hair = static_cast<int>(std::floor(D.u("techHair", n) * count));
    const int chic = (hair + 2 + static_cast<int>(std::floor(D.u("techChic", n) * (count - 4)))) % count;
    std::vector<double> us, vs;
    for (int i = 0; i < count; ++i) {
      const double a = (static_cast<double>(i) / count) * kTau + D.flat("techAng", n, i) * (0.3 / count) * kTau;
      const bool pinch = i == hair || D.u("techPinch", n, i) < 0.15;
      const double r = pinch ? 0.3 + 0.15 * D.u("techPr", n, i) : 0.8 + 0.2 * D.u("techR", n, i);
      us.push_back(cu + dsin(a) * au * r);
      vs.push_back(cv + dcos(a) * av * r);
      if (i == chic) {
        const double b = a + (0.5 / count) * kTau, dir = D.u("techChicSide", n) < 0.5 ? 1 : -1;
        us.push_back(cu + dsin(b) * au * (r - 0.18 * dir));
        vs.push_back(cv + dcos(b) * av * (r - 0.18 * dir));
      }
    }
    const Path p = path_through(us, vs, closed);
    if (p.length < 300 || !fits(p) || tightest(p) > 1.0 / 9 || nears_itself(p, half * 2 + 4, 40, 3)) continue;
    return from_path(p, half);
  }
  std::vector<double> us, vs;
  for (int k = 0; k < 16; ++k) {
    const double a = (k / 16.0) * kTau;
    us.push_back(cu + dsin(a) * au);
    vs.push_back(cv + dcos(a) * av);
  }
  return from_path(path_through(us, vs, closed), half);
}

}  // namespace

std::string_view name_of(VenueKind k) {
  static constexpr std::string_view kNames[] = {"dirt", "drift", "derby"};
  return kNames[static_cast<int>(k)];
}
std::string_view name_of(VenueSurface k) {
  static constexpr std::string_view kNames[] = {"dirt", "tarmac", "mud"};
  return kNames[static_cast<int>(k)];
}
std::string_view name_of(CourseName k) {
  static constexpr std::string_view kNames[] = {"oval", "rally", "skidpad", "technical", "stage"};
  return kNames[static_cast<int>(k)];
}

std::array<double, 2> venue_box(VenueKind kind) {
  switch (kind) {
    case VenueKind::dirt: return {120, 185};
    case VenueKind::drift: return {115, 160};
    default: return {75, 80};
  }
}

VenueLayout venue_layout(VenueKind kind, const Draws& D) {
  const auto [hw, hd] = venue_box(kind);
  VenueLayout out;
  if (kind == VenueKind::dirt) {
    const double Ls = 90 + 30 * D.u("ovalLs"), R = 34 + 8 * D.u("ovalR"), half = 7.5 + 1.5 * D.u("ovalHalf");
    const double vo = hd - 20 - (Ls / 2 + R + half);
    const double B = 30 + 6 * D.u("rallyB"), A = 62 + 18 * D.u("rallyA"), rh = 5 + D.u("rallyHalf");
    const double vf = -hd + 20 + B + rh + 2;
    out.courses.push_back({CourseName::oval, VenueSurface::dirt, oval(D, vo, Ls, R, half)});
    out.courses.push_back({CourseName::rally, VenueSurface::dirt, figure_eight(D, vf, A, B, rh)});
    return out;
  }
  if (kind == VenueKind::drift) {
    const double R = 30 + 6 * D.u("padR"), vp = hd - 20 - R - 14;
    out.courses.push_back({CourseName::skidpad, VenueSurface::tarmac, skid_pad(vp, R, 14)});
    out.courses.push_back({CourseName::technical, VenueSurface::tarmac, technical(D, -hw + 12, hw - 12, -hd + 12, vp - R - 14 - 16, 5.5 + D.u("techHalf"))});
    return out;
  }
  out.bowl = VenueBowl{-10, 22.5 + 3 * D.u("bowlW"), 35 + 4 * D.u("bowlL")};
  return out;
}

VenueCourse place_course(CourseName name, VenueSurface surface, const VenueLocal& l, double x, double z, double yaw) {
  const double c = dcos(yaw), s = dsin(yaw);
  const int n = static_cast<int>(l.u.size());
  VenueCourse out;
  out.x.resize(idx(n));
  out.z.resize(idx(n));
  for (int i = 0; i < n; ++i) {
    out.x[idx(i)] = x + c * l.u[idx(i)] + s * l.v[idx(i)];
    out.z[idx(i)] = z - s * l.u[idx(i)] + c * l.v[idx(i)];
  }
  double length = 0;
  for (int i = 0; i < (l.closed ? n : n - 1); ++i) {
    const int j = (i + 1) % n;
    length += dhypot(out.x[idx(j)] - out.x[idx(i)], out.z[idx(j)] - out.z[idx(i)]);
  }
  out.name = name;
  out.surface = surface;
  out.closed = l.closed;
  out.half = l.half;
  out.crest = l.crest;
  out.jumps = l.jumps;
  out.length = length;
  return out;
}

std::array<double, 2> venue_local(double vx, double vz, double vyaw, double x, double z) {
  const double c = dcos(vyaw), s = dsin(vyaw), dx = x - vx, dz = z - vz;
  return {c * dx - s * dz, s * dx + c * dz};
}

RallyControls rally_controls(const Draws& D, int t, double sx, double sz, double ex, double ez) {
  const double L = dhypot(ex - sx, ez - sz), ux = (ex - sx) / L, uz = (ez - sz) / L, nx = -uz, nz = ux;
  const int K = 5 + static_cast<int>(std::floor(L / 650));
  const double amp = js::min(480, L * 0.13);
  std::set<int> switches{1 + static_cast<int>(std::floor(D.u("rallySw", t) * (K - 2)))};
  if (D.u("rallySw2", t) < 0.6) switches.insert(1 + static_cast<int>(std::floor(D.u("rallySw3", t) * (K - 2))));
  RallyControls c;
  c.xs = {sx};
  c.zs = {sz};
  c.rs = {0};
  for (int k = 1; k < K; ++k) {
    const double off = D.flat("rallyOff", t, k) * amp * (k % 2 ? 1 : -0.7);
    const double px = sx + (ux * (L * k)) / K + nx * off, pz = sz + (uz * (L * k)) / K + nz * off;
    c.xs.push_back(px);
    c.zs.push_back(pz);
    c.rs.push_back(60 + 140 * D.u("rallyR", t, k));
    if (switches.count(k)) {
      const double side = D.u("rallySwSide", t, k) < 0.5 ? 1 : -1, run = 130, R = 11 + 6 * D.u("rallySwR", t, k), w = 2 * R * side;
      const double pairs[4][2] = {{run, 0}, {run, w}, {0, w}, {0, 2 * w}};
      for (const auto& q : pairs) {
        c.xs.push_back(px + ux * q[0] + nx * q[1]);
        c.zs.push_back(pz + uz * q[0] + nz * q[1]);
        c.rs.push_back(R);
      }
    }
  }
  c.xs.push_back(ex);
  c.zs.push_back(ez);
  c.rs.push_back(0);
  return c;
}

Fillet fillet_path(std::span<const double> xs, std::span<const double> zs, std::span<const double> rs) {
  const int n = static_cast<int>(xs.size());
  std::vector<double> px{xs[0]}, pz{zs[0]};
  double rmin = kInf;
  const auto leg = [&](int i) { return dhypot(xs[idx(i + 1)] - xs[idx(i)], zs[idx(i + 1)] - zs[idx(i)]); };
  for (int i = 1; i < n - 1; ++i) {
    const double l0 = leg(i - 1), l1 = leg(i), ax = (xs[idx(i)] - xs[idx(i - 1)]) / or_one(l0), az = (zs[idx(i)] - zs[idx(i - 1)]) / or_one(l0), bx = (xs[idx(i + 1)] - xs[idx(i)]) / or_one(l1), bz = (zs[idx(i + 1)] - zs[idx(i)]) / or_one(l1);
    const double cross = ax * bz - az * bx, dot = js::max(-1, js::min(1, ax * bx + az * bz)), th = dacos(dot);
    if (th < 1e-3 || l0 < 1e-6 || l1 < 1e-6) {
      px.push_back(xs[idx(i)]);
      pz.push_back(zs[idx(i)]);
      continue;
    }
    const double tan = dtan(th / 2), T = js::min(rs[idx(i)] * tan, js::min(i == 1 ? l0 : l0 / 2, i == n - 2 ? l1 : l1 / 2)), r = T / tan;
    rmin = js::min(rmin, r);
    const double x0 = xs[idx(i)] - ax * T, z0 = zs[idx(i)] - az * T, s = cross > 0 ? 1 : -1;
    const double cx = x0 - az * r * s, cz = z0 + ax * r * s, a0 = datan2(x0 - cx, z0 - cz);
    const int steps = static_cast<int>(js::max(2, std::ceil((th * r) / 2)));
    for (int q = 0; q <= steps; ++q) {
      const double a = a0 - (s * (th * q)) / steps;
      px.push_back(cx + dsin(a) * r);
      pz.push_back(cz + dcos(a) * r);
    }
  }
  px.push_back(xs[idx(n - 1)]);
  pz.push_back(zs[idx(n - 1)]);
  Sampled s = resample(px, pz, false);
  Fillet out;
  out.length = static_cast<int>(s.u.size());
  out.x = std::move(s.u);
  out.z = std::move(s.v);
  out.rmin = rmin;
  return out;
}

RallyProfile rally_profile(const Draws& D, std::span<const double> x, std::span<const double> z, std::span<const double> y, const std::function<bool(int)>& wet) {
  const int n = static_cast<int>(x.size());
  RallyProfile out;
  out.crest.resize(idx(n));
  const double ph = D.u("rallyWash") * kTau;
  for (int i = 0; i < n; ++i) out.crest[idx(i)] = 0.08 + 0.05 * dsin(i * 1.3 + ph) * dsin(i * 0.17);
  const auto head = [&](int i) {
    const int a = std::min(n - 1, i + 1), b = std::max(0, i - 1);
    return datan2(x[idx(a)] - x[idx(b)], z[idx(a)] - z[idx(b)]);
  };
  for (int i = 20; i < n - 20; i += 2) {
    double d = head(i + 20) - head(i - 20);
    while (d > kPi) d -= kTau;
    while (d < -kPi) d += kTau;
    if (std::fabs(d) > 1.75 && (out.hairpins.empty() || i - out.hairpins.back() > 40)) out.hairpins.push_back(i);
  }
  for (int i = 0; i < n; ++i) {
    if (!wet(i)) continue;
    if (!out.splashes.empty() && i - out.splashes.back().i1 <= 3) out.splashes.back().i1 = i;
    else out.splashes.push_back({i, i});
  }
  const auto clear_of = [&](int i) {
    if (!(i > 120 && i < n - 120)) return false;
    for (const int h : out.hairpins) {
      if (std::abs(h - i) <= 60) return false;
    }
    for (const Splash& s : out.splashes) {
      if (!(i < s.i0 - 60 || i > s.i1 + 60)) return false;
    }
    return true;
  };
  struct Cand {
    int i;
    double p;
  };
  std::vector<Cand> cands;
  for (int i = 25; i < n - 25; ++i) {
    const double p = y[idx(i)] - js::max(y[idx(i - 25)], y[idx(i + 25)]);
    if (p > 1 && y[idx(i)] >= y[idx(i - 1)] && y[idx(i)] >= y[idx(i + 1)] && clear_of(i)) cands.push_back({i, p});
  }
  std::stable_sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& b) { return b.p != a.p ? a.p > b.p : a.i < b.i; });
  const auto taken = [&](int i) {
    for (const CourseJump& j : out.jumps) {
      if (std::abs(j.i - i) < 150) return true;
    }
    return false;
  };
  const auto kick = [&](int i, double h) {
    for (int k = -10; k <= 12; ++k) {
      const int j = i + k;
      if (j >= 0 && j < n) out.crest[idx(j)] = out.crest[idx(j)] + h * (k <= 0 ? 1 + k / 10.0 : 1 - k / 12.0);
    }
    out.jumps.push_back({i, h});
  };
  for (const Cand& c : cands) {
    if (out.jumps.size() >= 6) break;
    if (taken(c.i)) continue;
    kick(c.i, 0.8 + 0.9 * D.u("rallyJumpH", c.i));
  }
  for (int k = 0; out.jumps.size() < 3 && k < 30; ++k) {
    const int i = 150 + static_cast<int>(std::floor(D.u("rallyKick", k) * std::max(1, n - 300)));
    if (!clear_of(i) || taken(i)) continue;
    kick(i, 0.9 + 0.6 * D.u("rallyKickH", k));
  }
  std::stable_sort(out.jumps.begin(), out.jumps.end(), [](const CourseJump& a, const CourseJump& b) { return a.i < b.i; });
  return out;
}

bool nears_self(std::span<const double> x, std::span<const double> z, double clear, int gap, int step) {
  const int n = static_cast<int>(x.size());
  const double c2 = clear * clear;
  for (int a = 0; a < n; a += step) {
    for (int b = a + gap; b < n; b += step) {
      const double dx = x[idx(a)] - x[idx(b)], dz = z[idx(a)] - z[idx(b)];
      if (dx * dx + dz * dz < c2) return true;
    }
  }
  return false;
}

}  // namespace keel
