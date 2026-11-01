// packages/bake/src/stages.ts, raycast.ts, soft.ts.
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

#include "keel/bake_indexed.hpp"
#include "keel/colour.hpp"
#include "keel/dmath.hpp"
#include "keel/js_math.hpp"
#include "keel/jsmath.hpp"

namespace keel {
namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();
using WorldPtr = std::shared_ptr<const BakeWorld>;

/** A design with one more clip: everything else inherited, a new key, a frame made once. */
IndexedDesign extend(const IndexedDesign& source, std::string key, const ClipSpec& clip, std::function<BakeWorld(int)> pose, double radius) {
  IndexedDesign out = source;
  out.spec.key = std::move(key);
  out.spec.clips.push_back(clip);
  out.spec.radius = radius;
  auto cache = std::make_shared<std::map<int, WorldPtr>>();
  const auto base = source.pose;
  const std::string name = clip.name;
  const int frames = clip.frames;
  out.pose = [cache, base, name, frames, pose = std::move(pose)](std::string_view asked, int frame) -> WorldPtr {
    if (asked != name) return base(asked, frame);
    const int f = std::max(0, std::min(frames - 1, frame));
    WorldPtr& w = (*cache)[f];
    if (!w) w = std::make_shared<const BakeWorld>(pose(f));
    return w;
  };
  return out;
}

std::string first_clip(const IndexedDesign& s, const char* fallback) { return s.spec.clips.empty() ? fallback : s.spec.clips[0].name; }

}  // namespace

double world_floor(const BakeWorld& w) {
  double lo = kInf;
  for (const BakeCapsule& c : w.capsules) lo = js::min(lo, c.a[1] - c.r, c.b[1] - c.r);
  for (const auto* list : {&w.boxes, &w.wedges}) for (const BakeBox& b : *list) lo = js::min(lo, b.c[1] - b.h[1]);
  return std::isfinite(lo) ? lo : 0;
}

Bounds world_bounds(const BakeWorld& w) {
  Bounds b{kInf, kInf, kInf, -kInf, -kInf, -kInf};
  const auto add = [&](const V3d& p, double r) {
    for (std::size_t i = 0; i < 3; i += 1) {
      b[i] = js::min(b[i], p[i] - r);
      b[i + 3] = js::max(b[i + 3], p[i] + r);
    }
  };
  for (const BakeCapsule& c : w.capsules) {
    add(c.a, c.r);
    add(c.b, c.r);
  }
  for (const auto* list : {&w.boxes, &w.wedges}) {
    for (const BakeBox& x : *list) {
      const double cs = std::fabs(dcos(x.yaw)), sn = std::fabs(dsin(x.yaw));
      const double ex = x.h[0] * cs + x.h[2] * sn, ez = x.h[0] * sn + x.h[2] * cs;
      b[0] = js::min(b[0], x.c[0] - ex);
      b[3] = js::max(b[3], x.c[0] + ex);
      b[2] = js::min(b[2], x.c[2] - ez);
      b[5] = js::max(b[5], x.c[2] + ez);
      b[1] = js::min(b[1], x.c[1] - x.h[1]);
      b[4] = js::max(b[4], x.c[1] + x.h[1]);
    }
  }
  if (!std::isfinite(b[0])) return {0, 0, 0, 0, 0, 0};
  return b;
}

BakeWorld cut_world(const BakeWorld& w, double cut) {
  BakeWorld out;
  for (const BakeCapsule& c : w.capsules) {
    const V3d &a = c.a, &b = c.b;
    if (a[1] - c.r > cut && b[1] - c.r > cut) continue;
    const auto clip = [&](const V3d& p, const V3d& q) -> V3d {
      if (p[1] <= cut) return p;
      const double gap = p[1] - q[1];
      const double t = (cut - q[1]) / (gap != 0 && !std::isnan(gap) ? gap : 1);
      return {q[0] + (p[0] - q[0]) * t, cut, q[2] + (p[2] - q[2]) * t};
    };
    BakeCapsule x = c;
    x.a = clip(a, b);
    x.b = clip(b, a);
    x.r = js::min(c.r, js::max(0.02, cut));
    out.capsules.push_back(x);
  }
  const auto boxes = [&](const std::vector<BakeBox>& list, std::vector<BakeBox>& into) {
    for (const BakeBox& x : list) {
      const double bottom = x.c[1] - x.h[1], top = x.c[1] + x.h[1];
      if (bottom >= cut) continue;
      if (top <= cut) {
        into.push_back(x);
        continue;
      }
      const double hy = js::max(0.01, (cut - bottom) / 2);
      BakeBox y = x;
      y.c = {x.c[0], bottom + hy, x.c[2]};
      y.h = {x.h[0], hy, x.h[2]};
      into.push_back(y);
    }
  };
  boxes(w.boxes, out.boxes);
  boxes(w.wedges, out.wedges);
  return out;
}

IndexedDesign with_fall(const IndexedDesign& source, const FallOptions& o) {
  std::string base;
  if (o.from) base = *o.from;
  else {
    const auto& clips = source.spec.clips;
    base = std::any_of(clips.begin(), clips.end(), [](const ClipSpec& c) { return c.name == "idle"; }) ? "idle" : first_clip(source, "idle");
  }
  const int n = static_cast<int>(js::max(1, js_round(o.frames)));
  const bool side = o.side;
  const double lie = o.lie;
  const auto from_pose = source.pose;
  auto pose = [=](int frame) -> BakeWorld {
    const double t = static_cast<double>(frame + 1) / n;
    const double a = lie * (t * t * (3 - 2 * t));
    const WorldPtr w = from_pose(base, 0);
    const double cs = dcos(a), sn = dsin(a);
    const auto rot = [&](const V3d& p) -> V3d {
      const double x = p[0], y = p[1], z = p[2];
      return side ? V3d{x * cs + y * sn, y * cs - x * sn, z} : V3d{x, y * cs - z * sn, y * sn + z * cs};
    };
    const auto box = [&](BakeBox b) {
      const double hx = b.h[0], hy = b.h[1], hz = b.h[2];
      b.h = side ? V3d{std::fabs(hx * cs) + std::fabs(hy * sn), std::fabs(hx * sn) + std::fabs(hy * cs), hz} : V3d{hx, std::fabs(hy * cs) + std::fabs(hz * sn), std::fabs(hy * sn) + std::fabs(hz * cs)};
      b.c = rot(b.c);
      return b;
    };
    BakeWorld tipped;
    for (BakeCapsule c : w->capsules) {
      c.a = rot(c.a);
      c.b = rot(c.b);
      tipped.capsules.push_back(c);
    }
    for (const BakeBox& b : w->boxes) tipped.boxes.push_back(box(b));
    for (const BakeBox& b : w->wedges) tipped.wedges.push_back(box(b));
    const double lift = js::max(0, -world_floor(tipped));
    if (lift <= 0) return tipped;
    for (BakeCapsule& c : tipped.capsules) {
      c.a[1] += lift;
      c.b[1] += lift;
    }
    for (BakeBox& b : tipped.boxes) b.c[1] += lift;
    for (BakeBox& b : tipped.wedges) b.c[1] += lift;
    return tipped;
  };
  return extend(source, source.spec.key + "+" + o.clip + std::to_string(n) + (side ? "s" : ""), {o.clip, n, false}, std::move(pose), js::max(source.spec.radius, source.spec.height * 1.05));
}

IndexedDesign with_stages(const IndexedDesign& source, const StageOptions& o) {
  const BuildMechanic mechanic = o.mechanic;
  const int scaffold = o.scaffold, accent = o.accent.value_or(o.scaffold);
  const std::vector<double> fractions = o.fractions;
  const std::string base = o.from ? *o.from : first_clip(source, "still");
  const WorldPtr whole = source.pose(base, 0);
  const Bounds bounds = world_bounds(*whole);
  const double x0 = bounds[0], z0 = bounds[2], x1 = bounds[3], y1 = bounds[4], z1 = bounds[5];
  const double height = js::max(0.2, y1), cx = (x0 + x1) / 2, cz = (z0 + z1) / 2, hx = js::max(0.2, (x1 - x0) / 2), hz = js::max(0.2, (z1 - z0) / 2);
  auto pose = [=](int frame) -> BakeWorld {
    const double f = fractions[static_cast<std::size_t>(std::max(0, std::min(static_cast<int>(fractions.size()) - 1, frame)))];
    const double cut = height * f;
    const BakeWorld inner = f > 0 ? cut_world(*whole, cut) : BakeWorld{};
    BakeWorld out;
    out.capsules = inner.capsules;
    out.boxes = inner.boxes;
    out.wedges = inner.wedges;
    auto& caps = out.capsules;
    auto& bx = out.boxes;
    const auto cap = [&](const V3d& a, const V3d& b, double r, int mat) { BakeCapsule c; c.a = a; c.b = b; c.r = r; c.mat = mat; caps.push_back(c); };
    const auto pole = [&](double x, double z, double top, double r, int mat) { cap({x, 0.02, z}, {x, top, z}, r, mat); };
    const auto slab = [&](const V3d& c, const V3d& h, double yaw, int mat) { BakeBox b; b.c = c; b.h = h; b.yaw = yaw; b.mat = mat; bx.push_back(b); };
    if (mechanic != BuildMechanic::grow) slab({cx, 0.05, cz}, {hx * 0.98, 0.05, hz * 0.98}, 0, scaffold);
    if (f <= 0) {
      if (mechanic == BuildMechanic::scaffold) {
        static constexpr int corners[4][2] = {{-1, -1}, {1, -1}, {-1, 1}, {1, 1}};
        for (const auto& [sx, sz] : corners) pole(cx + sx * hx, cz + sz * hz, 0.45, js::max(0.04, js::min(hx, hz) * 0.04), scaffold);
      }
      if (mechanic == BuildMechanic::grow) {
        for (int i = 0; i < 5; i += 1) {
          const double a = (i / 5.0) * kPi * 2;
          slab({cx + dcos(a) * hx * 0.35, 0.02, cz + dsin(a) * hz * 0.35}, {hx * 0.55, 0.02, hz * 0.32}, a, scaffold);
        }
        const double R = js::min(hx, hz) * 0.5;
        cap({cx, R * 0.45, cz}, {cx, R * 0.6, cz}, R, accent);
        for (int i = 0; i < 6; i += 1) {
          const double a = (i / 6.0) * kPi * 2;
          cap({cx + dcos(a) * hx * 0.72, 0.1, cz + dsin(a) * hz * 0.72}, {cx + dcos(a) * hx * 0.55, 0.14, cz + dsin(a) * hz * 0.55}, R * 0.3, accent);
        }
      }
    }
    if (mechanic == BuildMechanic::scaffold && f > 0) {
      const double top = js::min(height * 1.02, cut + js::max(0.5, height * 0.18));
      const double pr = js::max(0.035, js::min(hx, hz) * 0.035);
      const double ex = hx + pr * 2, ez = hz + pr * 2;
      const int nx = static_cast<int>(js::max(1, js_round((2 * ex) / 1.6))), nz = static_cast<int>(js::max(1, js_round((2 * ez) / 1.6)));
      for (int i = 0; i <= nx; i += 1) {
        const double x = cx - ex + (2 * ex * i) / nx;
        pole(x, cz - ez, top, pr, scaffold);
        pole(x, cz + ez, top, pr, scaffold);
      }
      for (int j = 1; j < nz; j += 1) {
        const double z = cz - ez + (2 * ez * j) / nz;
        pole(cx - ex, z, top, pr, scaffold);
        pole(cx + ex, z, top, pr, scaffold);
      }
      for (double y = js::min(1.1, top * 0.5); y <= top + 1e-6; y += 1.1) {
        cap({cx - ex, y, cz - ez}, {cx + ex, y, cz - ez}, pr * 0.8, scaffold);
        cap({cx - ex, y, cz + ez}, {cx + ex, y, cz + ez}, pr * 0.8, scaffold);
        cap({cx - ex, y, cz - ez}, {cx - ex, y, cz + ez}, pr * 0.8, scaffold);
        cap({cx + ex, y, cz - ez}, {cx + ex, y, cz + ez}, pr * 0.8, scaffold);
      }
      if (frame > 0) cap({cx - ex, 0.1, cz + ez}, {cx - ex + js::min(2 * ex, top), top, cz + ez}, pr * 0.8, scaffold);
    } else if (mechanic == BuildMechanic::grow && f > 0) {
      const int g = std::max(0, std::min(2, frame - (fractions[0] <= 0 ? 1 : 0)));
      const int lobes = g == 2 ? 5 : 7;
      static constexpr double rs[3] = {0.62, 0.66, 0.46}, rises[3] = {0.3, 0.62, 0.34};
      const double R = js::min(hx, hz) * rs[g], rise = height * rises[g];
      for (int i = 0; i < lobes; i += 1) {
        const double a = (static_cast<double>(i) / lobes) * kPi * 2 + g * 0.4;
        const double reach = g == 2 ? 0.82 : 0.6;
        const double rx = dcos(a) * hx * reach, rz = dsin(a) * hz * reach;
        cap({cx + rx, R * 0.6, cz + rz}, {cx + rx * 0.8, js::max(R * 0.6, rise - R * 0.4), cz + rz * 0.8}, R * 0.55, accent);
      }
      if (g < 2) cap({cx, R * 0.5, cz}, {cx, js::max(R * 0.5, rise), cz}, R * (g == 0 ? 0.85 : 0.7), accent);
    } else if (mechanic == BuildMechanic::warp) {
      const int n = 6;
      const double ring = 1.04, tall = js::max(0.35, js::min(1.4, height * 0.3));
      for (int i = 0; i < n; i += 1) {
        const double a = (static_cast<double>(i) / n) * kPi * 2 + kPi / n;
        const double x = cx + dcos(a) * hx * ring, z = cz + dsin(a) * hz * ring;
        pole(x, z, tall, js::max(0.05, js::min(hx, hz) * 0.06), accent);
        const double b = (static_cast<double>(i + 1) / n) * kPi * 2 + kPi / n;
        cap({x, 0.05, z}, {cx + dcos(b) * hx * ring, 0.05, cz + dsin(b) * hz * ring}, 0.05, accent);
      }
    }
    return out;
  };
  const char m = mechanic == BuildMechanic::scaffold ? 's' : mechanic == BuildMechanic::grow ? 'g' : 'w';
  const int frames = static_cast<int>(fractions.size());
  return extend(source, source.spec.key + "+" + o.clip + std::to_string(frames) + m + std::to_string(scaffold) + "." + std::to_string(accent), {o.clip, frames, false}, std::move(pose), source.spec.radius * 1.08);
}

namespace {

struct Local {
  V3d o, d;
};
Local to_box(const BakeBox& b, const V3d& o, const V3d& d) {
  const double c = dcos(b.yaw), s = dsin(b.yaw);
  const double x = o[0] - b.c[0], y = o[1] - b.c[1], z = o[2] - b.c[2];
  return {{c * x - s * z, y, s * x + c * z}, {c * d[0] - s * d[2], d[1], s * d[0] + c * d[2]}};
}

}  // namespace

double ray_box(const BakeBox& b, const V3d& o, const V3d& d) {
  const Local r = to_box(b, o, d);
  double t0 = -kInf, t1 = kInf;
  for (std::size_t i = 0; i < 3; i += 1) {
    const double h = b.h[i], oi = r.o[i], di = r.d[i];
    if (std::fabs(di) < 1e-12) {
      if (oi < -h || oi > h) return kInf;
      continue;
    }
    double a = (-h - oi) / di, c = (h - oi) / di;
    if (a > c) std::swap(a, c);
    t0 = js::max(t0, a);
    t1 = js::min(t1, c);
    if (t0 > t1) return kInf;
  }
  return t1 < 0 ? kInf : js::max(0, t0);
}

double ray_wedge(const BakeBox& b, const V3d& o, const V3d& d) {
  const Local r = to_box(b, o, d);
  const double hx = b.h[0], hy = b.h[1], hz = b.h[2], lo = js::max(0, js::min(0.98, b.lo));
  double t0 = -kInf, t1 = kInf;
  const double T0 = b.top ? js::max(-1, js::min((*b.top)[0], (*b.top)[1])) : -1, T1 = b.top ? js::min(1, js::max((*b.top)[0], (*b.top)[1])) : 1;
  const std::array<std::array<double, 2>, 2> sides{{{1, T1 * hx}, {-1, -T0 * hx}}};
  for (const auto& [k, back] : sides) {
    const double m = hz > 1e-12 ? (hx - back) / (2 * hz) : 0, c = (hx + back) / 2;
    const double s0 = k * r.o[0] - m * r.o[2] - c, ds = k * r.d[0] - m * r.d[2];
    if (std::fabs(ds) < 1e-12) {
      if (s0 > 0) return kInf;
      continue;
    }
    const double t = -s0 / ds;
    if (ds > 0) t1 = js::min(t1, t);
    else t0 = js::max(t0, t);
  }
  const double foot = -hy + 2 * hy * lo;
  const double skin = b.skin;
  const bool skinned = skin != 0 && !std::isnan(skin);
  const std::array<std::array<double, 2>, 4> v{{{-hz, skinned ? js::max(-hy, hy - skin) : -hy}, {hz, skinned ? js::max(-hy, foot - skin) : -hy}, {hz, foot}, {-hz, hy}}};
  for (std::size_t i = 0; i < 4; i += 1) {
    const auto& a = v[i];
    const auto& bb = v[(i + 1) & 3];
    const double ez = bb[0] - a[0], ey = bb[1] - a[1];
    if (ez * ez + ey * ey < 1e-12) continue;
    const double s0 = (r.o[2] - a[0]) * ey - (r.o[1] - a[1]) * ez, ds = r.d[2] * ey - r.d[1] * ez;
    if (std::fabs(ds) < 1e-12) {
      if (s0 > 0) return kInf;
      continue;
    }
    const double t = -s0 / ds;
    if (ds > 0) t1 = js::min(t1, t);
    else t0 = js::max(t0, t);
  }
  if (t0 > t1 || t1 < 0) return kInf;
  return js::max(0, t0);
}

double ray_capsule(const V3d& A, const V3d& B, double rad, const V3d& o, const V3d& d) {
  const auto dot = [](const V3d& p, const V3d& q) { return p[0] * q[0] + p[1] * q[1] + p[2] * q[2]; };
  const V3d ba{B[0] - A[0], B[1] - A[1], B[2] - A[2]}, oa{o[0] - A[0], o[1] - A[1], o[2] - A[2]};
  const auto sphere = [&](const V3d& oc) {
    const double b = dot(oc, d), c = dot(oc, oc) - rad * rad, h = b * b - c;
    if (h < 0) return kInf;
    const double t = -b - std::sqrt(h);
    return t < 0 ? (-b + std::sqrt(h) < 0 ? kInf : 0.0) : t;
  };
  const double baba = dot(ba, ba);
  const V3d ob{o[0] - B[0], o[1] - B[1], o[2] - B[2]};
  double best = js::min(sphere(oa), sphere(ob));
  if (baba < 1e-12) return best;
  const double bard = dot(ba, d), baoa = dot(ba, oa), rdoa = dot(d, oa), oaoa = dot(oa, oa);
  const double a = baba - bard * bard, b = baba * rdoa - baoa * bard, c = baba * oaoa - baoa * baoa - rad * rad * baba, h = b * b - a * c;
  if (h >= 0 && a > 1e-12) {
    const double t = (-b - std::sqrt(h)) / a, y = baoa + t * bard;
    if (y > 0 && y < baba && t >= 0 && t < best) best = t;
  }
  return best;
}

double raycast_world(const BakeWorld& world, const V3d& o, const V3d& d) {
  double best = kInf;
  for (const BakeBox& b : world.boxes) best = std::min(best, b.wedge ? ray_wedge(b, o, d) : ray_box(b, o, d));
  for (const BakeBox& b : world.wedges) best = std::min(best, ray_wedge(b, o, d));
  for (const BakeCapsule& c : world.capsules) best = std::min(best, ray_capsule(c.a, c.b, c.r, o, d));
  return best;
}

BakeWorld place_world(const BakeWorld& world, const V3d& at, double yaw, double scale) {
  const double c = dcos(yaw), s = dsin(yaw);
  const auto P = [&](const V3d& p) -> V3d {
    const double x = p[0] * scale, y = p[1] * scale, z = p[2] * scale;
    return {at[0] + x * c + z * s, at[1] + y, at[2] - x * s + z * c};
  };
  const auto box = [&](BakeBox b) {
    b.c = P(b.c);
    b.h = {b.h[0] * scale, b.h[1] * scale, b.h[2] * scale};
    b.yaw = b.yaw + yaw;
    if (b.skin != 0 && !std::isnan(b.skin)) b.skin = b.skin * scale;
    return b;
  };
  BakeWorld out;
  for (BakeCapsule cp : world.capsules) {
    cp.a = P(cp.a);
    cp.b = P(cp.b);
    cp.r = cp.r * scale;
    out.capsules.push_back(cp);
  }
  for (const BakeBox& b : world.boxes) out.boxes.push_back(box(b));
  for (const BakeBox& b : world.wedges) out.wedges.push_back(box(b));
  return out;
}

namespace {

using V = V3d;
double vdot(const V& a, const V& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
V vsub(const V& a, const V& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
V vadd(const V& a, const V& b, double s = 1) { return {a[0] + b[0] * s, a[1] + b[1] * s, a[2] + b[2] * s}; }
V vnorm(const V& a) {
  double l = dhypot(a[0], a[1], a[2]);
  if (l == 0 || std::isnan(l)) l = 1;
  return {a[0] / l, a[1] / l, a[2] / l};
}

double soft_capsule(const V& ro, const V& rd, const V& pa, const V& pb, double r) {
  const V ba = vsub(pb, pa), oa = vsub(ro, pa);
  const double baba = vdot(ba, ba), bard = vdot(ba, rd), baoa = vdot(ba, oa), rdoa = vdot(rd, oa), oaoa = vdot(oa, oa);
  const double a = baba - bard * bard;
  double b = baba * rdoa - baoa * bard, c = baba * oaoa - baoa * baoa - r * r * baba, h = b * b - a * c;
  if (h >= 0 && a > 1e-9) {
    const double t = (-b - std::sqrt(h)) / a, y = baoa + t * bard;
    if (y > 0 && y < baba) return t;
    const V oc = y <= 0 ? oa : vsub(ro, pb);
    b = vdot(rd, oc);
    c = vdot(oc, oc) - r * r;
    h = b * b - c;
    if (h > 0) return -b - std::sqrt(h);
  } else {
    for (const V* p : {&pa, &pb}) {
      const V oc = vsub(ro, *p);
      b = vdot(rd, oc);
      c = vdot(oc, oc) - r * r;
      h = b * b - c;
      if (h > 0) return -b - std::sqrt(h);
    }
  }
  return -1;
}

struct BoxHit {
  double t = 0;
  V n{};
};
std::optional<BoxHit> soft_box(const V& ro, const V& rd, const V& c, const V& hh, double yaw) {
  const double cs = jsmath::cos(-yaw), sn = jsmath::sin(-yaw);
  const auto rot = [&](const V& p) -> V { return {p[0] * cs + p[2] * sn, p[1], -p[0] * sn + p[2] * cs}; };
  const V o = rot(vsub(ro, c)), d = rot(rd);
  double t0 = -kInf, t1 = kInf, sign = 1;
  std::size_t axis = 0;
  for (std::size_t i = 0; i < 3; i += 1) {
    if (std::fabs(d[i]) < 1e-9) {
      if (std::fabs(o[i]) > hh[i]) return std::nullopt;
      continue;
    }
    double a = (-hh[i] - o[i]) / d[i], b = (hh[i] - o[i]) / d[i], s = -1;
    if (a > b) {
      std::swap(a, b);
      s = 1;
    }
    if (a > t0) {
      t0 = a;
      axis = i;
      sign = s;
    }
    t1 = js::min(t1, b);
    if (t0 > t1) return std::nullopt;
  }
  if (t1 < 0) return std::nullopt;
  V nl{0, 0, 0};
  nl[axis] = sign;
  const double cy = jsmath::cos(yaw), sy = jsmath::sin(yaw);
  return BoxHit{t0, {nl[0] * cy + nl[2] * sy, nl[1], -nl[0] * sy + nl[2] * cy}};
}

struct Prim {
  std::size_t i;
  double x0, x1, y0, y1;
};

}  // namespace

BakedSprite soft_bake(const IndexedDesign& src, const SoftJob& job) {
  const double k = job.pixels_per_metre, p = job.pitch, a = job.angle;
  const SpriteBox box = sprite_box(src.spec.height, src.spec.radius, k, p);
  const int W = box.w + 8, H = box.h + 8;
  const double sa = jsmath::sin(a), ca = jsmath::cos(a), sp = jsmath::sin(p), cp = jsmath::cos(p);
  const V d{sa * cp, sp, ca * cp}, right{ca, 0, -sa}, up{-sa * sp, cp, -ca * sp};
  const double ax = W / 2.0, ay = H - 4 - src.spec.radius * sp * k;
  const std::shared_ptr<const BakeWorld> posed = src.pose(job.clip, job.frame);
  const BakeWorld& world = *posed;
  const V light = vnorm(vadd(vadd(d, up, 0.8), right, -0.5));
  const std::size_t cells = static_cast<std::size_t>(W) * H;
  std::vector<std::int16_t> slot_at(cells, -1);
  std::vector<std::uint8_t> shade(cells, 0);
  const auto px = [&](const V& q) { return ax + vdot(q, right) * k - 0.5; };
  const auto py = [&](const V& q) { return ay - vdot(q, up) * k - 0.5; };
  std::vector<BakeBox> boxes = world.boxes;
  boxes.insert(boxes.end(), world.wedges.begin(), world.wedges.end());
  std::vector<Prim> cap_list, box_list;
  for (std::size_t i = 0; i < world.capsules.size(); i += 1) {
    const BakeCapsule& c = world.capsules[i];
    const double e = c.r * k + 1, ax0 = px(c.a), bx0 = px(c.b), ay0 = py(c.a), by0 = py(c.b);
    cap_list.push_back({i, js::min(ax0, bx0) - e, js::max(ax0, bx0) + e, js::min(ay0, by0) - e, js::max(ay0, by0) + e});
  }
  for (std::size_t i = 0; i < boxes.size(); i += 1) {
    const double e = dhypot(boxes[i].h[0], boxes[i].h[1], boxes[i].h[2]) * k + 1, x = px(boxes[i].c), y = py(boxes[i].c);
    box_list.push_back({i, x - e, x + e, y - e, y + e});
  }
  std::vector<const Prim*> row_caps, row_boxes;
  for (int y = 0; y < H; y += 1) {
    row_caps.clear();
    row_boxes.clear();
    for (const Prim& q : cap_list) if (y >= q.y0 && y <= q.y1) row_caps.push_back(&q);
    for (const Prim& q : box_list) if (y >= q.y0 && y <= q.y1) row_boxes.push_back(&q);
    if (row_caps.empty() && row_boxes.empty()) continue;
    for (int x = 0; x < W; x += 1) {
      const V P0 = vadd(vadd({0, 0, 0}, right, (x + 0.5 - ax) / k), up, (ay - y - 0.5) / k);
      const V ro = vadd(P0, d, 60), rd{-d[0], -d[1], -d[2]};
      double best = kInf;
      V n{0, 1, 0};
      int mat = -1;
      for (const Prim* q : row_caps) {
        if (x < q->x0 || x > q->x1) continue;
        const BakeCapsule& c = world.capsules[q->i];
        const double t = soft_capsule(ro, rd, c.a, c.b, c.r);
        if (t > 0 && t < best) {
          best = t;
          mat = c.mat;
          const V hit = vadd(ro, rd, t), ba = vsub(c.b, c.a);
          const double h = js::max(0, js::min(1, vdot(vsub(hit, c.a), ba) / js::max(1e-9, vdot(ba, ba))));
          n = vnorm(vsub(hit, vadd(c.a, ba, h)));
        }
      }
      for (const Prim* q : row_boxes) {
        if (x < q->x0 || x > q->x1) continue;
        const BakeBox& b = boxes[q->i];
        const auto r = soft_box(ro, rd, b.c, b.h, b.yaw);
        if (r && r->t > 0 && r->t < best) {
          best = r->t;
          mat = b.mat;
          n = r->n;
        }
      }
      if (mat < 0) continue;
      const std::size_t i = static_cast<std::size_t>(y) * W + x;
      slot_at[i] = static_cast<std::int16_t>(mat);
      shade[i] = static_cast<std::uint8_t>(js_round(js::max(0.05, js::min(1, 0.35 + 0.65 * vdot(n, light))) * 255));
    }
  }
  int x0 = W, y0 = H, x1 = -1, y1 = -1;
  for (int y = 0; y < H; y += 1) {
    for (int x = 0; x < W; x += 1) {
      if (slot_at[static_cast<std::size_t>(y) * W + x] >= 0) {
        x0 = std::min(x0, x);
        x1 = std::max(x1, x);
        y0 = std::min(y0, y);
        y1 = std::max(y1, y);
      }
    }
  }
  BakedSprite out;
  out.key = job.key;
  if (x1 < 0) {
    out.w = 1;
    out.h = 1;
    out.rgba.assign(4, 0);
    return out;
  }
  const int tw = x1 - x0 + 1, th = y1 - y0 + 1;
  out.w = tw;
  out.h = th;
  out.ax = js_round(ax - x0);
  out.ay = js_round(ay - y0);
  out.rgba.assign(static_cast<std::size_t>(tw) * th * 4, 0);
  const auto outside = [&](long long i) { return i < 0 || i >= static_cast<long long>(cells) || slot_at[static_cast<std::size_t>(i)] < 0; };
  for (int y = y0; y <= y1; y += 1) {
    for (int x = x0; x <= x1; x += 1) {
      const long long i = static_cast<long long>(y) * W + x;
      const int s = slot_at[static_cast<std::size_t>(i)];
      if (s < 0) continue;
      const bool edge = outside(i - 1) || outside(i + 1) || outside(i - W) || outside(i + W);
      const std::size_t o = (static_cast<std::size_t>(y - y0) * tw + static_cast<std::size_t>(x - x0)) * 4;
      out.rgba[o] = static_cast<std::uint8_t>((s + 1) | (edge ? 128 : 0));
      out.rgba[o + 1] = shade[static_cast<std::size_t>(i)];
      out.rgba[o + 2] = static_cast<std::uint8_t>((x * 7) & 255);
      out.rgba[o + 3] = static_cast<std::uint8_t>((y * 5) & 255);
    }
  }
  return out;
}

SoftMask soft_mask(const IndexedDesign& src, std::string_view clip, int frame, const SoftMaskOptions& o) {
  const double angle = (static_cast<double>(o.direction) / o.directions) * kPi * 2;
  const BakedSprite sprite = soft_bake(src, {sprite_key(src.spec.key, clip, frame, o.direction, o.directions, o.pixels_per_metre, o.pitch, o.style), std::string(clip), frame, angle, o.pixels_per_metre, o.pitch});
  const std::size_t n = static_cast<std::size_t>(sprite.w) * sprite.h;
  SoftMask m;
  m.w = sprite.w;
  m.h = sprite.h;
  m.ax = sprite.ax;
  m.ay = sprite.ay;
  m.solid.assign(n, 0);
  m.slots.assign(n, 0);
  for (std::size_t i = 0; i < n; i += 1) {
    const int s = sprite.rgba[i * 4] & 63;
    if (s) {
      m.solid[i] = 1;
      m.slots[i] = static_cast<std::uint8_t>(s);
    }
  }
  return m;
}

}  // namespace keel
