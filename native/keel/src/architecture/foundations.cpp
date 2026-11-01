// foundations.ts: how a building meets its ground on a city's terraces. The floor set by the door, plinths, a stoop's steps, and
// whatever stands free on the lot set down on the terrace where it stands.
#include <algorithm>
#include <map>
#include <string>

#include "build.hpp"
#include "keel/colour.hpp"
#include "keel/dmath.hpp"

namespace keel::arch {
namespace {

constexpr double kPlinthTop = 0.02, kPlinthOut = 0.12, kPlinthDeep = 0.3;
constexpr double kCapTop = 0.045, kCapH = 0.05, kCapOut = 0.08;
constexpr double kFlat = 0.04;
constexpr double kTile = 12, kPlanar = 0.04;

struct Plan {
  double x0 = 0, x1 = 0, z0 = 0, z1 = 0, y0 = 0, y1 = 0;
};
struct Box2 {
  double x0 = 0, x1 = 0, z0 = 0, z1 = 0;
};

Plan plan_of(const Build& b, const BuildingSolid& s) {
  const double y = b.frame.y;
  if (const SolidBox* B = s.box()) {
    const auto f = to_frame(b, B->c[0], B->c[2]);
    const double r = B->yaw - b.frame.yaw, c = std::fabs(dcos(r)), sn = std::fabs(dsin(r));
    const double ex = c * B->h[0] + sn * B->h[2], ez = sn * B->h[0] + c * B->h[2];
    return {f[0] - ex, f[0] + ex, f[1] - ez, f[1] + ez, B->c[1] - B->h[1] - y, B->c[1] + B->h[1] - y};
  }
  const SolidCapsule* C = s.capsule();
  const auto a = to_frame(b, C->a[0], C->a[2]), e = to_frame(b, C->b[0], C->b[2]);
  return {js::min(a[0], e[0]) - C->r, js::max(a[0], e[0]) + C->r, js::min(a[1], e[1]) - C->r, js::max(a[1], e[1]) + C->r, js::min(C->a[1], C->b[1]) - C->r - y, js::max(C->a[1], C->b[1]) + C->r - y};
}

bool overlaps(const Box2& p, const Box2& q, double pad = 0) { return p.x0 < q.x1 + pad && q.x0 < p.x1 + pad && p.z0 < q.z1 + pad && q.z0 < p.z1 + pad; }
Box2 box_of(const Plan& p) { return {p.x0, p.x1, p.z0, p.z1}; }

BuildingSolid lifted(BuildingSolid s, double dy) {
  if (auto* B = std::get_if<SolidBox>(&s.shape)) B->c[1] = B->c[1] + dy;
  else {
    auto* C = std::get_if<SolidCapsule>(&s.shape);
    C->a[1] = C->a[1] + dy;
    C->b[1] = C->b[1] + dy;
  }
  return s;
}

BuildingSolid stand(BuildingSolid s, double foot) {
  if (auto* B = std::get_if<SolidBox>(&s.shape)) {
    const double top = B->c[1] + B->h[1];
    if (top - foot < 0.2) return s;
    B->c[1] = (top + foot) / 2;
    B->h[1] = (top - foot) / 2;
    return s;
  }
  auto* C = std::get_if<SolidCapsule>(&s.shape);
  const bool low_a = C->a[1] <= C->b[1];
  const double y = foot + C->r;
  if (js::max(C->a[1], C->b[1]) - y < 0.2) return s;
  (low_a ? C->a : C->b)[1] = y;
  return s;
}

struct PlaneFit {
  double m = 0, ax = 0, az = 0, low = 0, off = 0;
};
PlaneFit plane_fit(const SolidBox& B, const CityHeight& height) {
  const double yaw = B.yaw, c = dcos(yaw), sn = dsin(yaw), w = B.h[0], d = B.h[2], cx = B.c[0], cz = B.c[2];
  double m = 0, ax = 0, az = 0, low = kInf, gs[9];
  int k = 0;
  for (double u : {-1.0, 0.0, 1.0}) {
    for (double v : {-1.0, 0.0, 1.0}) {
      const double g = height.height_at(cx + u * w * c + v * d * sn, cz - u * w * sn + v * d * c);
      gs[k++] = g;
      m += g / 9;
      ax += (u * g) / 6;
      az += (v * g) / 6;
      low = js::min(low, g);
    }
  }
  double off = 0;
  k = 0;
  for (double u : {-1.0, 0.0, 1.0}) {
    for (double v : {-1.0, 0.0, 1.0}) off = js::max(off, std::fabs(gs[k++] - (m + ax * u + az * v)));
  }
  return {m, ax, az, low, off};
}

BuildingSolid slab_on(const Build& b, BuildingSolid s, const SolidBox& B, const CityHeight& height) {
  const double y = b.frame.y, yaw = B.yaw, w = B.h[0], d = B.h[2], cx = B.c[0], cz = B.c[2];
  const PlaneFit p = plane_fit(B, height);
  const double y0 = B.c[1] - B.h[1] - y, t = 2 * B.h[1];
  SolidBox out = B;
  if (2 * js::max(std::fabs(p.ax), std::fabs(p.az)) <= kFlat) {
    out.c = {cx, B.c[1] + p.m - y, cz};
    s.shape = out;
    return s;
  }
  const bool z_most = std::fabs(p.az) >= std::fabs(p.ax);
  const double rise = z_most ? p.az : p.ax, other = z_most ? p.ax : p.az;
  const double turn = z_most ? (rise < 0 ? 0 : kPi) : (rise < 0 ? kPi / 2 : -kPi / 2);
  const double bottom = js::min(p.low, p.m - std::fabs(rise) - std::fabs(other)) + y0 - 0.1, top = p.m + std::fabs(rise) + y0 + t, H = top - bottom;
  const double lo = (p.m - std::fabs(rise) + y0 + t - bottom) / H, hw = z_most ? w : d, hd = z_most ? d : w;
  out.wedge = true;
  out.lo = lo;
  out.yaw = yaw + turn;
  out.c = {cx, bottom + H / 2, cz};
  out.h = {hw, H / 2, hd};
  s.shape = out;
  return s;
}

std::vector<BuildingSolid> slabs_on(const Build& b, const BuildingSolid& s, const SolidBox& B, const CityHeight& height) {
  const double w = B.h[0], d = B.h[2], nx = js::max(1, std::ceil((2 * w) / kTile)), nz = js::max(1, std::ceil((2 * d) / kTile));
  if ((nx == 1 && nz == 1) || plane_fit(B, height).off <= kPlanar) return {slab_on(b, s, B, height)};
  const double yaw = B.yaw, c = dcos(yaw), sn = dsin(yaw);
  std::vector<BuildingSolid> out;
  for (double i = 0; i < nx; i += 1) {
    for (double j = 0; j < nz; j += 1) {
      const double u = -w + (w / nx) * (2 * i + 1), v = -d + (d / nz) * (2 * j + 1);
      SolidBox piece = B;
      piece.c = {B.c[0] + u * c + v * sn, B.c[1], B.c[2] - u * sn + v * c};
      piece.h = {w / nx, B.h[1], d / nz};
      BuildingSolid t = s;
      t.shape = piece;
      out.push_back(slab_on(b, t, piece, height));
    }
  }
  return out;
}

}  // namespace

Mass thing(Mass m) {
  m.thing = true;
  return m;
}
void keep_level(Build& b, std::size_t from) {
  for (std::size_t k = from; k < b.solids.size(); ++k) b.solids[k].kept = true;
}
std::vector<Mass> ground_masses(const Build& b) {
  std::vector<Mass> out;
  for (const Mass& m : b.out.masses) {
    if (m.y0 < 0.01 && !m.thing && m.y1 - m.y0 > 0.3) out.push_back(m);
  }
  return out;
}

Floor floor_of(const CityHeight& height, const Frame& f, const Site& s, const Draws& D, const std::optional<Range>& stoop, std::optional<int> edge) {
  const double c = dcos(f.yaw), sn = dsin(f.yaw);
  const double u = s.x, v = s.z + s.hd, x = f.x + u * c + v * sn, z = f.z - u * sn + v * c;
  const double ground = height.height_at(x + 0.3 * sn, z + 0.3 * c);
  const Door door{x, z, ground, height.pavement_at(x, z, edge)};
  if (!stoop) return {ground + kDoorLift, 0, door};
  const double room = js::max(0, f.hd - v + 1.2 - kLanding);
  const double want = (*stoop)[0] + ((*stoop)[1] - (*stoop)[0]) * D.u("stoop"), most = (std::floor(room / kTread) + 1) * kRiser;
  const double rise = js::min(want, most);
  if (rise < 2 * kRiser) return {ground + kDoorLift, 0, door};
  return {ground + rise, rise, door};
}

double plinths(Build& b, const CityHeight& height) {
  const Frame f = b.frame;
  const double y = f.y;
  double foot = kInf;
  for (const Mass& m : ground_masses(b)) {
    const Site& s = b.site;
    const double x0 = js::max(m.x - m.hw, s.x - s.hw), x1 = js::min(m.x + m.hw, s.x + s.hw), z0 = js::max(m.z - m.hd, s.z - s.hd), z1 = js::min(m.z + m.hd, s.z + s.hd);
    if (x1 - x0 < 0.5 || z1 - z0 < 0.5) continue;
    const double mx = (x0 + x1) / 2, mz = (z0 + z1) / 2, hw = (x1 - x0) / 2, hd = (z1 - z0) / 2;
    const auto w = to_world(b, mx, 0, mz);
    const double lo = height.under(w[0], w[2], hw + kPlinthOut, hd + kPlinthOut, f.yaw)[0], drop = y - lo;
    foot = js::min(foot, lo);
    const double bottom = -js::max(0, drop) - kPlinthDeep;
    add_box(b, 2, mx, (kPlinthTop + bottom) / 2, mz, hw + kPlinthOut, (kPlinthTop - bottom) / 2, hd + kPlinthOut, S::concreteDark);
    if (drop > kCapShows) add_box(b, 1, mx, kCapTop - kCapH, mz, hw + kPlinthOut + kCapOut, kCapH, hd + kPlinthOut + kCapOut, S::concreteLight);
  }
  return foot == kInf ? y : foot;
}

void stoop_steps(Build& b, const CityHeight& height, double rise) {
  if (rise <= 0) return;
  const Site s = b.site;
  const double y = b.frame.y, z0 = s.z + s.hd, hw = 1.4, n = js::max(1, js_round(rise / kRiser)), riser = rise / n;
  const auto ground_under = [&](double za, double zb, double w) {
    const auto p = to_world(b, s.x, 0, (za + zb) / 2);
    return height.under(p[0], p[2], w, (zb - za) / 2, b.frame.yaw)[0] - y;
  };
  double end = z0;
  for (double k = 0; k < n; k += 1) {
    const double top = -k * riser, za = k != 0 ? z0 + kLanding + (k - 1) * kTread : z0, zb = za + (k != 0 ? kTread : kLanding), ground = ground_under(za, zb, hw);
    if (top - 0.05 <= ground) break;
    const double bottom = ground - 0.15;
    add_box(b, k != 0 ? 0 : 1, s.x, (top + bottom) / 2, (za + zb) / 2, hw, (top - bottom) / 2, (zb - za) / 2, S::concreteLight);
    end = zb;
  }
  if (end <= z0) return;
  const double bottom = ground_under(z0, end, hw + 0.24) - 0.15, hi = 0.35, low_top = -rise + 0.35 + riser;
  const double H = hi - bottom, lo = js::max(0.05, js::min(1, (low_top - bottom) / H));
  for (double side : {-1.0, 1.0}) add_box(b, 0, s.x + side * (hw + 0.12), bottom + H / 2, (z0 + end) / 2, 0.12, H / 2, (end - z0) / 2, S::concreteDark, {.wedge = true, .lo = lo});
}

void settle(Build& b, const CityHeight& height) {
  const double y = b.frame.y;
  std::vector<Box2> built;
  for (const Mass& m : ground_masses(b)) built.push_back({m.x - m.hw, m.x + m.hw, m.z - m.hd, m.z + m.hd});
  const auto on_building = [&](const Box2& p, double pad) {
    for (const Box2& q : built) {
      if (overlaps(p, q, pad)) return true;
    }
    return false;
  };
  const auto ground = [&](double fx, double fz) {
    const auto w = to_world(b, fx, 0, fz);
    return height.height_at(w[0], w[2]) - y;
  };
  struct Free {
    std::size_t k = 0;
    Plan p;
  };
  std::vector<Free> free;
  std::vector<BuildingSolid> pieces;
  for (std::size_t k = 0; k < b.solids.size(); ++k) {
    const BuildingSolid& s = b.solids[k];
    if (s.kept) continue;
    const Plan p = plan_of(b, s);
    const SolidBox* B = s.box();
    if (B && !B->wedge && p.y0 > -0.08 && p.y1 < 0.2 && B->h[0] >= 0.9 && B->h[2] >= 0.9) {
      const double cx = (p.x0 + p.x1) / 2, cz = (p.z0 + p.z1) / 2;
      bool under = false;
      for (const Box2& q : built) under = under || (cx > q.x0 && cx < q.x1 && cz > q.z0 && cz < q.z1);
      if (!under) {
        std::vector<BuildingSolid> slabs = slabs_on(b, s, *B, height);
        b.solids[k] = slabs[0];
        pieces.insert(pieces.end(), slabs.begin() + 1, slabs.end());
        continue;
      }
    }
    if (on_building(box_of(p), 0.6)) continue;
    free.push_back({k, p});
  }
  // Clusters: what touches in plan, bucketed by 4 m cells.
  std::vector<int> parent(free.size());
  for (std::size_t i = 0; i < free.size(); ++i) parent[i] = static_cast<int>(i);
  const auto find = [&](int i) {
    while (parent[static_cast<std::size_t>(i)] != i) {
      parent[static_cast<std::size_t>(i)] = parent[static_cast<std::size_t>(parent[static_cast<std::size_t>(i)])];
      i = parent[static_cast<std::size_t>(i)];
    }
    return i;
  };
  std::map<std::pair<double, double>, std::vector<int>> cells;
  constexpr double kCell = 4;
  for (std::size_t n = 0; n < free.size(); ++n) {
    const int i = static_cast<int>(n);
    const Plan& p = free[n].p;
    for (double gx = std::floor(p.x0 / kCell); gx <= std::floor(p.x1 / kCell); gx += 1) {
      for (double gz = std::floor(p.z0 / kCell); gz <= std::floor(p.z1 / kCell); gz += 1) {
        auto& l = cells[{gx, gz}];
        for (int j : l) {
          if (find(j) != find(i) && overlaps(box_of(p), box_of(free[static_cast<std::size_t>(j)].p), 0.02)) parent[static_cast<std::size_t>(find(j))] = find(i);
        }
        l.push_back(i);
      }
    }
  }
  struct Group {
    int root = 0;
    double x0 = 0, x1 = 0, z0 = 0, z1 = 0, dy = 0;
  };
  // (Groups in the order first met: the first that holds a point moves it.)
  std::vector<Group> groups;
  std::map<int, std::size_t> group_at;
  for (std::size_t n = 0; n < free.size(); ++n) {
    const Plan& p = free[n].p;
    const int r = find(static_cast<int>(n));
    const auto g = group_at.find(r);
    if (g == group_at.end()) {
      group_at[r] = groups.size();
      groups.push_back({r, p.x0, p.x1, p.z0, p.z1, 0});
    } else {
      Group& q = groups[g->second];
      q.x0 = js::min(q.x0, p.x0);
      q.x1 = js::max(q.x1, p.x1);
      q.z0 = js::min(q.z0, p.z0);
      q.z1 = js::max(q.z1, p.z1);
    }
  }
  for (Group& g : groups) g.dy = ground((g.x0 + g.x1) / 2, (g.z0 + g.z1) / 2);
  for (std::size_t n = 0; n < free.size(); ++n) {
    const Plan& p = free[n].p;
    const Group& g = groups[group_at.at(find(static_cast<int>(n)))];
    BuildingSolid s = lifted(b.solids[free[n].k], g.dy);
    const double cx = (p.x0 + p.x1) / 2, cz = (p.z0 + p.z1) / 2;
    const bool post = js::max(p.x1 - p.x0, p.z1 - p.z0) <= 0.9 && p.y1 - p.y0 >= 1 && p.y0 < 0.1;
    if (post) s = stand(std::move(s), ground(cx, cz) + y + p.y0 - 0.02);
    b.solids[free[n].k] = std::move(s);
  }
  b.solids.insert(b.solids.end(), pieces.begin(), pieces.end());
  const auto shift_at = [&](double fx, double fz) {
    for (const Group& g : groups) {
      if (fx >= g.x0 && fx <= g.x1 && fz >= g.z0 && fz <= g.z1) return g.dy;
    }
    return on_building({fx, fx, fz, fz}, 0.6) ? 0.0 : ground(fx, fz);
  };
  for (PlantSpot& q : b.plants) {
    const auto f = to_frame(b, q.x, q.z);
    q.y = q.y + shift_at(f[0], f[1]);
  }
  for (AdSlotSpec& q : b.ads) {
    const auto f = to_frame(b, q.pos[0], q.pos[2]);
    q.pos[1] = q.pos[1] + shift_at(f[0], f[1]);
  }
  for (AnchorSpot& q : b.out.anchors) {
    const auto f = to_frame(b, q.x, q.z);
    q.y = q.y + shift_at(f[0], f[1]);
  }
  for (BuildingActivityArea& q : b.out.activity_areas) {
    const auto f = to_frame(b, q.center[0], q.center[1]);
    q.y = q.y + shift_at(f[0], f[1]);
  }
}

}  // namespace keel::arch

namespace keel {

std::array<double, 2> lake_level(const CommonsBlock& c, const CityHeight& height) {
  const auto o = lake_of(c, 0);
  if (!o) return {0, 0};
  const auto u = height.under(o->obb.x, o->obb.z, o->obb.hw, o->obb.hd, o->obb.yaw);
  return {u[0], u[1] + 0.1};
}

std::optional<WaterSpec> lake_of(const CommonsBlock& c, double level) {
  if (!c.water) return std::nullopt;
  const Rect& W = *c.water;
  const double u = (W.x0 + W.x1) / 2, v = (W.z0 + W.z1) / 2, co = dcos(c.yaw), si = dsin(c.yaw);
  return WaterSpec{Obb{c.cx + u * co + v * si, c.cz - u * si + v * co, (W.x1 - W.x0) / 2, (W.z1 - W.z0) / 2, c.yaw}, level};
}

}  // namespace keel
