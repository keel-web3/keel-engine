// street/art.ts, furniture.ts, parks.ts, ground-cover.ts, park-activity.ts, activity-access.ts: public art, street furniture, the
// open-space lots, turf and the checked ground a park's activities stand on.
#include <algorithm>
#include <array>
#include <cstdio>
#include <set>
#include <string>

#include "build.hpp"
#include "keel/colour.hpp"
#include "keel/dmath.hpp"

namespace keel::arch {
namespace {

void hoop(Placer& p, double x, double y, double z, double r, double thick, AnySlot slot, int n = 10) {
  std::vector<Point2> pts;
  double cx = 1, cy = 0;
  const double c = n == 10 ? 0.8090169943749475 : 0.7071067811865476, s = n == 10 ? 0.5877852522924731 : 0.7071067811865476;
  for (int k = 0; k < n; k += 1) {
    pts.push_back({cx, cy});
    const double nx = cx * c - cy * s, ny = cx * s + cy * c;
    cx = nx;
    cy = ny;
  }
  for (int k = 0; k < n; k += 1) {
    const Point2& a = pts[static_cast<std::size_t>(k)];
    const Point2& b = pts[static_cast<std::size_t>((k + 1) % n)];
    add_capsule(p, 1, {x + a[0] * r, y + a[1] * r, z}, {x + b[0] * r, y + b[1] * r, z}, thick, slot);
  }
}

void figure(Placer& p, double x, double z, double k, double base) {
  add_box(p, 1, x, base / 2, z, 0.9 * k, base / 2, 0.9 * k, S::plinth);
  const double y = base;
  add_capsule(p, 1, {x - 0.2 * k, y + 0.2 * k, z}, {x - 0.15 * k, y + 1.2 * k, z}, 0.2 * k, S::bronze);
  add_capsule(p, 1, {x + 0.2 * k, y + 0.2 * k, z}, {x + 0.15 * k, y + 1.2 * k, z}, 0.2 * k, S::bronze);
  add_capsule(p, 1, {x, y + 1.35 * k, z}, {x, y + 2.2 * k, z}, 0.36 * k, S::bronze);
  add_capsule(p, 1, {x, y + 2.55 * k, z}, {x, y + 2.6 * k, z}, 0.26 * k, S::bronze);
  add_capsule(p, 1, {x + 0.35 * k, y + 2.1 * k, z}, {x + 0.8 * k, y + 2.9 * k, z + 0.3 * k}, 0.12 * k, S::bronze);
}

const LampStyle kLedPole{LampKind::arm, 6, 0.6, 1, S::lampCool, 12};

void prop(Build& b, PropKind kind, double x, double z, double r, bool breaks) {
  if (r <= 0) return;
  const auto w = to_world(b, x, 0, z);
  b.out.props.push_back({std::nullopt, kind, w[0], w[2], r, breaks});
}
void lamp_at(Build& b, double x, double z, const LampStyle& style, double turn = 0) {
  Placer sub = sub_placer(b, x, z, turn);
  const Lamp l = lamp(sub, style);
  b.out.lights.insert(b.out.lights.end(), l.lights.begin(), l.lights.end());
  prop(b, PropKind::lamp, x, z, l.r, true);
}
double piece(Build& b, const Weights<std::string>& weights) {
  const ArtKind kind = art_named(pick(b.D, "art", weights).value_or("none"));
  Placer sub = sub_placer(b, b.site.x, b.site.z);
  const double r = art(sub, kind);
  prop(b, PropKind::art, b.site.x, b.site.z, r, false);
  return kind == ArtKind::none ? 0 : js::max(r, 3);
}

using Pt = Point2;
struct Box {
  double x0 = 0, x1 = 0, z0 = 0, z1 = 0;
};
constexpr double kGap = .05;

bool blocked(const Pt& a, const Pt& b, const Box& o) {
  double lo = 0, hi = 1;
  const std::array<std::array<double, 4>, 2> axes{{{a[0], b[0] - a[0], o.x0, o.x1}, {a[1], b[1] - a[1], o.z0, o.z1}}};
  for (const auto& q : axes) {
    const double p = q[0], d = q[1], mn = q[2], mx = q[3];
    if (d == 0) {
      if (p < mn || p > mx) return false;
    } else {
      const double u = (mn - p) / d, v = (mx - p) / d;
      lo = js::max(lo, js::min(u, v));
      hi = js::min(hi, js::max(u, v));
      if (lo > hi) return false;
    }
  }
  return true;
}
std::vector<Box> activity_obstacles(const Build& b) {
  std::vector<Box> out;
  const auto circle = [&](double x, double z, double r) { out.push_back({x - r, x + r, z - r, z + r}); };
  const auto big = [](PlantKind k) { return k == PlantKind::tree || k == PlantKind::conifer || k == PlantKind::bush || k == PlantKind::hedge; };
  for (const PropSpot& p : b.out.props) circle(p.x, p.z, p.r);
  for (const PlantSpot& p : b.plants) {
    if (big(p.kind)) circle(p.x, p.z, 3.5 * p.scale);
  }
  for (const BuildingActivityArea& a : b.out.activity_areas) circle(a.center[0], a.center[1], a.radius);
  const auto obb = [&](double ox, double oz, double hw, double hd, double yaw) {
    const double c = std::fabs(dcos(yaw)), s = std::fabs(dsin(yaw)), x = c * hw + s * hd, z = s * hw + c * hd;
    out.push_back({ox - x, ox + x, oz - z, oz + z});
  };
  for (const Barrier& o : b.out.barriers) obb(o.x, o.z, o.hw, o.hd, o.yaw);
  for (const WaterSpec& w : b.out.water) obb(w.obb.x, w.obb.z, w.obb.hw, w.obb.hd, w.obb.yaw);
  return out;
}

}  // namespace

ArtKind art_named(std::string_view name) {
  static constexpr std::array<std::string_view, 8> names{"none", "fountain", "pond", "statue", "sculpture", "obelisk", "neonRing", "giantStatue"};
  for (std::size_t i = 0; i < 8; ++i) {
    if (names[i] == name) return static_cast<ArtKind>(i);
  }
  return ArtKind::none;
}

double art(Placer& p, ArtKind kind, double x, double z) {
  switch (kind) {
    case ArtKind::fountain: {
      for (double s : {-1.0, 1.0}) {
        add_box(p, 1, x + s * 3, 0.35, z, 0.25, 0.35, 3.25, S::plinth);
        add_box(p, 1, x, 0.35, z + s * 3, 3.25, 0.35, 0.25, S::plinth);
      }
      add_box(p, 1, x, 0.3, z, 2.75, 0.2, 2.75, S::water);
      add_box(p, 1, x, 0.9, z, 0.6, 0.6, 0.6, S::plinth);
      add_capsule(p, 1, {x, 1.5, z}, {x, 3.6, z}, 0.22, S::jet);
      return 3.3;
    }
    case ArtKind::pond: {
      const double w = 4 + 3 * p.D.u("pond"), d = 3 + 2 * p.D.u("pondD");
      add_box(p, 1, x, 0.12, z, w + 0.4, 0.12, d + 0.4, S::plinth);
      add_box(p, 1, x, 0.16, z, w, 0.1, d, S::water);
      return 0;
    }
    case ArtKind::statue: figure(p, x, z, 1, 1.6); return 1;
    case ArtKind::sculpture: {
      add_box(p, 1, x, 0.4, z, 1.4, 0.4, 1.4, S::plinth);
      hoop(p, x, 3.2, z, 2.4, 0.3, p.D.u("hoop") < 0.5 ? S::sculpture : S::artNeon);
      return 1.5;
    }
    case ArtKind::obelisk: {
      add_box(p, 1, x, 0.6, z, 3, 0.6, 3, S::plinth);
      double w = 1.6, y = 1.2;
      for (int t = 0; t < 3; t += 1) {
        const double h = 7 - t;
        add_box(p, 1, x, y + h / 2, z, w, h / 2, w, S::plinth);
        y += h;
        w *= 0.8;
      }
      add_box(p, 1, x, y + 1, z, w, 1, w, S::artNeon);
      for (double s : {-1.0, 1.0}) add_box(p, 1, x + s * 3.05, 0.6, z, 0.04, 0.3, 2.6, S::artNeon);
      return 3;
    }
    case ArtKind::neonRing: {
      add_box(p, 1, x, 0.5, z, 3.5, 0.5, 1.5, S::plinth);
      hoop(p, x, 7.5, z, 6.5, 0.45, S::artNeon, 8);
      hoop(p, x, 7.5, z, 5.2, 0.25, S::sculpture, 8);
      return 3.5;
    }
    case ArtKind::giantStatue: figure(p, x, z, 3.2, 3.5); return 3;
    default: return 0;
  }
}

Lamp lamp(Placer& p, const LampStyle& s) {
  const double h = s.height;
  if (s.kind == LampKind::lantern) {
    add_box(p, 1, 0, h / 2, 0, 0.1, h / 2, 0.1, S::pole);
    add_box(p, 0, 0, 0.4, 0, 0.2, 0.4, 0.2, S::pole);
    add_box(p, 1, 0, h + 0.3, 0, 0.22, 0.3, 0.22, s.head);
    add_box(p, 0, 0, h + 0.68, 0, 0.3, 0.08, 0.3, S::pole);
    const auto w = to_world(p, 0, 0, 0);
    return {0.3, {{w[0], w[2], s.reach}}};
  }
  if (s.kind == LampKind::mast) {
    add_box(p, 2, 0, h / 2, 0, 0.22, h / 2, 0.22, S::pole);
    add_box(p, 1, 0, h, 0, s.arm, 0.1, 0.1, S::pole);
    std::vector<LightSpot> lights;
    for (int k = 0; k < s.heads; k += 1) {
      const double x = s.heads == 1 ? 0 : -s.arm + (2 * s.arm * k) / (s.heads - 1);
      add_box(p, 1, x, h - 0.25, 0.15, 0.4, 0.15, 0.3, s.head);
      const auto w = to_world(p, x, 0, 4);
      lights.push_back({w[0], w[2], s.reach});
    }
    return {0.4, std::move(lights)};
  }
  if (s.kind == LampKind::globe) {
    add_box(p, 1, 0, h / 2, 0, 0.08, h / 2, 0.08, S::pole);
    add_box(p, 0, 0, 0.35, 0, 0.17, 0.35, 0.17, S::pole);
    add_box(p, 1, 0, h + 0.3, 0, 0.27, 0.27, 0.27, s.head);
    add_box(p, 0, 0, h + 0.62, 0, 0.1, 0.05, 0.1, S::pole);
    const auto w = to_world(p, 0, 0, 0);
    return {0.25, {{w[0], w[2], s.reach}}};
  }
  add_box(p, 1, 0, h / 2, 0, 0.09, h / 2, 0.09, S::pole);
  add_box(p, 1, 0, h - 0.05, s.arm / 2, 0.05, 0.05, s.arm / 2, S::pole);
  add_box(p, 1, 0, h - 0.18, s.arm, 0.22, 0.07, 0.45, s.head);
  const auto w = to_world(p, 0, 0, s.arm);
  return {0.25, {{w[0], w[2], s.reach}}};
}

double bench(Placer& p, double x, double z) {
  add_box(p, 0, x, 0.45, z, 0.9, 0.05, 0.25, S::wood);
  add_box(p, 0, x, 0.8, z - 0.22, 0.9, 0.2, 0.04, S::wood);
  for (double s : {-1.0, 1.0}) add_box(p, 0, x + s * 0.75, 0.22, z, 0.04, 0.22, 0.22, S::frame);
  return 1;
}

double tree(Placer& p, double x, double z, double scale, PlantKind kind) {
  add_plant(p, kind, x, 0, z, scale, std::floor(p.D.u("tree", js_round(x * 7 + z * 13)) * 1e6));
  return 0.35 * scale;
}

double furniture(Placer& p, PropKind kind, std::optional<PlantKind> plant) {
  switch (kind) {
    case PropKind::bench: return bench(p);
    case PropKind::bin:
      add_box(p, 0, 0, 0.5, 0, 0.28, 0.5, 0.28, S::binGreen);
      add_box(p, 0, 0, 1.03, 0, 0.3, 0.04, 0.3, S::frame);
      return 0.3;
    case PropKind::hydrant:
      add_box(p, 0, 0, 0.36, 0, 0.14, 0.36, 0.14, S::hydrant);
      add_box(p, 0, 0, 0.45, 0, 0.24, 0.07, 0.07, S::hydrant);
      add_box(p, 0, 0, 0.76, 0, 0.17, 0.05, 0.17, S::hydrant);
      return 0.2;
    case PropKind::busStop: {
      add_box(p, 1, 0, 1.2, -0.7, 1.8, 1.1, 0.04, S::shelterGlass);
      add_box(p, 1, 0, 2.38, -0.05, 2, 0.06, 0.8, S::frame);
      for (double s : {-1.0, 1.0}) add_box(p, 1, s * 1.85, 1.18, -0.7, 0.06, 1.18, 0.06, S::frame);
      add_box(p, 1, 1.95, 1.2, -0.2, 0.06, 1, 0.55, S::adPanel);
      {
        Placer sub = sub_placer(p, 2.02, -0.2, kPi / 2);
        add_ad(sub, fixed1(p.frame.x) + "," + fixed1(p.frame.z) + ":shelter", AdKind::shelter, 0, 1.2, 0, 1.1, 2);
      }
      bench(p, -0.3, -0.35);
      add_box(p, 0, -2.6, 1.4, 0.3, 0.05, 1.4, 0.05, S::pole);
      add_box(p, 0, -2.6, 2.7, 0.3, 0.3, 0.3, 0.03, S::signBlue);
      return 2;
    }
    case PropKind::newsBoxes: {
      const double n = 2 + std::floor(p.D.u("news") * 2);
      for (double k = 0; k < n; k += 1) add_box(p, 0, (k - (n - 1) / 2) * 0.62, 0.55, 0, 0.26, 0.55, 0.24, std::fmod(k, 2) != 0 ? S::newsBox : S::binGreen);
      return 0.4 * n;
    }
    case PropKind::planter:
      add_box(p, 0, 0, 0.35, 0, 0.7, 0.35, 0.7, S::planter);
      add_box(p, 0, 0, 0.68, 0, 0.62, 0.03, 0.62, S::gravel);
      add_plant(p, PlantKind::bush, 0, 0.7, 0, 0.8, std::floor(p.D.u("planter") * 1e6));
      return 0.8;
    case PropKind::bollards:
      for (int k = -2; k <= 2; k += 1) add_box(p, 0, k * 1.4, 0.45, 0, 0.1, 0.45, 0.1, S::bollard);
      return 0.15;
    case PropKind::tree: return tree(p, 0, 0, 1, plant.value_or(PlantKind::street));
    default: return 0;
  }
}

double signal(Placer& p, double arm, AnySlot lit) {
  add_box(p, 1, 0, 2.8, 0, 0.1, 2.8, 0.1, S::pole);
  add_box(p, 1, arm / 2, 5.5, 0, arm / 2, 0.06, 0.06, S::pole);
  add_box(p, 1, arm, 4.95, 0, 0.2, 0.55, 0.16, S::housing);
  add_box(p, 1, 0, 2.6, 0.12, 0.13, 0.35, 0.08, S::housing);
  const std::array<std::pair<AnySlot, double>, 3> lamps{{{S::signalRed, 5.3}, {S::signalAmber, 4.95}, {S::signalGreen, 4.6}}};
  for (const auto& [slot, y] : lamps) add_box(p, 1, arm, y, 0.18, 0.11, 0.11, 0.03, slot == lit ? slot : S::housing);
  add_box(p, 0, 0, 2.7, 0.2, 0.08, 0.08, 0.02, lit);
  return 0.2;
}

double signpost(Placer& p) {
  add_box(p, 0, 0, 1.5, 0, 0.05, 1.5, 0.05, S::pole);
  add_box(p, 0, 0, 2.95, 0, 0.6, 0.11, 0.02, S::signBlue);
  add_box(p, 0, 0, 2.7, 0, 0.02, 0.11, 0.6, S::signBlue);
  return 0.1;
}

void park(Build& b, const MassOp& op) {
  const Site s = b.site;
  const double pw = 1.2;
  add_box(b, 2, s.x, 0.04, s.z, s.hw, 0.04, s.hd, S::grass);
  add_box(b, 2, s.x, 0.09, s.z, s.hw, 0.02, pw, S::gravel);
  add_box(b, 2, s.x, 0.09, s.z, pw, 0.02, s.hd, S::gravel);
  const double clear = piece(b, op.art) + 1.5;
  for (double side : {-1.0, 1.0}) {
    std::vector<Point2> points{{s.x - s.hw + 1, s.z}, {s.x - clear, s.z}, {s.x - clear, s.z + side * clear}, {s.x + clear, s.z + side * clear}, {s.x + clear, s.z}, {s.x + s.hw - 1, s.z}};
    if (clear < s.hw - 1 && clear < s.hd - 1) {
      for (std::size_t i = 2; i <= 4; i++) {
        const Point2& a = points[i - 1];
        const Point2& c = points[i];
        add_box(b, 2, (a[0] + c[0]) / 2, .09, (a[1] + c[1]) / 2, js::max(pw, std::fabs(c[0] - a[0]) / 2), .02, js::max(pw, std::fabs(c[1] - a[1]) / 2), S::gravel);
      }
      for (Point2& q : points) {
        const auto p = to_world(b, q[0], .11, q[1]);
        q = {p[0], p[2]};
      }
      b.out.walks.push_back({b.key + ":park:" + num(side), pw * 2, 2.4, std::move(points)});
    }
  }

  ground_cover(b, s, [&](double x, double z, double r) { return std::fabs(x - s.x) > pw + r && std::fabs(z - s.z) > pw + r && dhypot(x - s.x, z - s.z) > clear + pw + r; });
  for (int k = 0; k < 12; k++) {
    const double side = k % 2 ? 1 : -1, along = b.D.flat("verge", k), length = .4 + b.D.u("vergeL", k) * 1.2;
    const bool horizontal = k < 6;
    const double x = horizontal ? s.x + along * (s.hw - length) : s.x + side * (pw + .06), z = horizontal ? s.z + side * (pw + .06) : s.z + along * (s.hd - length);
    add_box(b, 1, x, .095, z, horizontal ? length : .12, .003, horizontal ? .12 : length, S::gravel);
  }
  const double n = js::min(8, js::max(3, js_round((s.hw * s.hd) / 60)));
  std::vector<Point2> trees;
  for (double k = 0; k < n * 3 && static_cast<double>(trees.size()) < n; k += 1) {
    const double size = 0.8 + 0.4 * b.D.u("treeS", k), r = b.D.u("treeKind", k);
    const PlantKind kind = r < 0.55 ? PlantKind::tree : r < 0.85 ? PlantKind::conifer : PlantKind::bush;
    const double crown_r = (kind == PlantKind::tree ? 3.5 : kind == PlantKind::conifer ? 2.6 : 1.4) * size;
    if (s.hw < crown_r + 1 || s.hd < crown_r + 1) continue;
    const double x = s.x + b.D.flat("treeX", k) * (s.hw - crown_r - 0.5), z = s.z + b.D.flat("treeZ", k) * (s.hd - crown_r - 0.5);
    if (std::fabs(x - s.x) < pw + 1.6 || std::fabs(z - s.z) < pw + 1.6 || (x - s.x) * (x - s.x) + (z - s.z) * (z - s.z) < (clear + pw + crown_r) * (clear + pw + crown_r)) continue;
    bool near = false;
    for (const Point2& t : trees) near = near || (t[0] - x) * (t[0] - x) + (t[1] - z) * (t[1] - z) < 36;
    if (near) continue;
    trees.push_back({x, z});
    prop(b, PropKind::tree, x, z, tree(b, x, z, size, kind), false);
  }
  const double area = s.hw * s.hd, under_n = js::min(14, js_round(area / 40));
  for (double k = 0; k < under_n; k += 1) {
    const double x = s.x + b.D.flat("grassX", k) * (s.hw - 1.5), z = s.z + b.D.flat("grassZ", k) * (s.hd - 1.5);
    if (std::fabs(x - s.x) < pw + 0.6 || std::fabs(z - s.z) < pw + 0.6) continue;
    const double r = b.D.u("under", k);
    add_plant(b, r < 0.2 ? PlantKind::bush : r < 0.3 ? PlantKind::hedge : r < 0.55 ? PlantKind::flowers : PlantKind::grass, x, 0.08, z, 0.8 + 0.4 * b.D.u("underS", k), std::floor(b.D.u("underSeed", k) * 1e6));
  }
  const auto activities = [&] {
    int activity = 0;
    for (int attempt = 0; attempt < 12 && activity < 2; attempt++) {
      const double x = s.x + b.D.flat("parkActiveX", attempt) * (s.hw - 3), z = s.z + b.D.flat("parkActiveZ", attempt) * (s.hd - 3);
      if (std::fabs(x - s.x) < pw + 2 || std::fabs(z - s.z) < pw + 2 || dhypot(x - s.x, z - s.z) < clear + 3) continue;
      if (park_activity(b, x, z, activity)) activity++;
    }
  };
  if (!b.activity_areas_enabled) activities();
  {
    Placer sub = sub_placer(b, s.x + pw + 1, s.z + s.hd * 0.5, -kPi / 2);
    bench(sub);
  }
  prop(b, PropKind::bench, s.x + pw + 1, s.z + s.hd * 0.5, 1, true);
  lamp_at(b, s.x - pw - 0.6, s.z - s.hd + 1.5, kLantern);
  if (b.activity_areas_enabled) activities();
}

void plaza(Build& b, const MassOp& op) {
  const Site s = b.site;
  add_box(b, 2, s.x, 0.05, s.z, s.hw, 0.05, s.hd, S::paving);
  piece(b, op.art);
  for (const auto& q : std::array<Point2, 4>{{{-1, -1}, {1, -1}, {-1, 1}, {1, 1}}}) {
    const double sx = q[0], sz = q[1], x = s.x + sx * (s.hw - 2.2), z = s.z + sz * (s.hd - 2.2);
    if (sz < 0) {
      Placer sub = sub_placer(b, x, z);
      furniture(sub, PropKind::planter);
      add_plant(b, PlantKind::tree, x, 0.7, z, 0.6, std::floor(b.D.u("plazaTree", sx * 2 + sz) * 1e6));
      prop(b, PropKind::planter, x, z, 0.9, false);
    } else lamp_at(b, s.x + sx * (s.hw - 4.5), s.z + sz * (s.hd - 1), kLedPole, kPi);
  }
  {
    Placer sub = sub_placer(b, s.x, s.z + s.hd - 0.4);
    furniture(sub, PropKind::bollards);
  }
  prop(b, PropKind::bollards, s.x, s.z + s.hd - 0.4, 0.2, false);
  const double sx = -1, z = s.z - 0.2 * s.hd, x = s.x + sx * js::min(s.hw - 1.5, 6.5);
  {
    Placer sub = sub_placer(b, x, z, kPi / 2);
    bench(sub);
  }
  prop(b, PropKind::bench, x, z, 1, true);
}

void mural(Build& b, double side) {
  if (b.out.masses.empty()) return;
  const Mass m = b.out.masses[0];
  if (m.y1 < 8) return;
  const double top = js::min(m.y1 - 1.2, 16), w = m.hd * (0.55 + 0.3 * b.D.u("muralW"));
  add_box(b, 1, m.x + side * (m.hw + 0.06), (1.2 + top) / 2, m.z, 0.04, (top - 1.2) / 2, w, b.D.u("mural") < 0.5 ? S::muralA : S::muralB);
}

void ground_cover(Build& b, const Site& s, const std::function<bool(double, double, double)>& clear) {
  const int n = static_cast<int>(js::min(24, js::max(8, js_round(s.hw * s.hd / 45))));
  for (int k = 0; k < n; k++) {
    const double hw = .5 + b.D.u("turfW", k) * 1.5, hd = .5 + b.D.u("turfD", k) * 2.1, r = dhypot(hw, hd);
    if (r >= s.hw || r >= s.hd) continue;
    const double x = s.x + b.D.flat("turfX", k) * (s.hw - r), z = s.z + b.D.flat("turfZ", k) * (s.hd - r);
    if (!clear(x, z, r)) continue;
    const double turn = b.D.flat("turfTurn", k);
    const bool dry = k % 7 == 0;
    const AnySlot slot = dry ? S::gravel : k % 3 == 0 ? S::grass : S::foliageAlt;
    const double rise = .012 + .07 * b.D.u("turfRise", k);
    add_box(b, 2, x, .083, z, hw, .003, hd, slot, {.turn = turn});
    add_box(b, 1, x, .09 + rise / 2, z, hw * .65, rise / 2, hd * .7, slot, {.wedge = true, .lo = .08, .turn = turn});
    if (dry) continue;
    for (int j = 0; j < 4; j++) {
      const double bx = x + b.D.flat("bladeX", k, j) * hw * .6, bz = z + b.D.flat("bladeZ", k, j) * hd * .6;
      const double height = .1 + .25 * b.D.u("bladeH", k, j), lean = .04 + .13 * b.D.u("bladeLean", k, j), angle = b.D.u("bladeA", k, j) * 6.283185307179586;
      add_capsule(b, 0, {bx, .085, bz}, {bx + dcos(angle) * lean, .085 + height, bz + dsin(angle) * lean}, .018, j % 2 ? S::foliage : S::foliageAlt);
    }
    if (k % 2 == 0) add_plant(b, k % 6 == 0 ? PlantKind::flowers : PlantKind::grass, x, .09, z, .65 + b.D.u("turfS", k) * .7, std::floor(b.D.u("turfSeed", k) * 1e6));
  }
}

bool park_activity(Build& b, double x, double z, int index) {
  const auto p = to_world(b, x, .1, z);
  const std::string key = b.key + ":park-activity:" + std::to_string(index);
  if (!b.activity_areas_enabled) {
    for (const PropSpot& v : b.out.props) {
      if (dhypot(v.x - p[0], v.z - p[2]) < v.r + 1.7) return false;
    }
    for (const PlantSpot& v : b.plants) {
      const bool big = v.kind == PlantKind::tree || v.kind == PlantKind::conifer || v.kind == PlantKind::bush || v.kind == PlantKind::hedge;
      if (big && dhypot(v.x - p[0], v.z - p[2]) < 1.7 + 3.5 * v.scale) return false;
    }
    const double yaw = b.frame.yaw + b.D.flat("parkActivityTurn", index) * kPi;
    b.out.walks.push_back({key, 3.4, 2.4, {{p[0], p[2]}, {p[0] + dsin(yaw) * .01, p[2] + dcos(yaw) * .01}}, b.D.u("parkActivityKind", index) < .5 ? Activity::fitness : Activity::play, p[1]});
    return true;
  }
  auto access = activity_access(b, {p[0], p[2]});
  if (!access) return false;
  const double yaw = b.frame.yaw + b.D.flat("parkActivityTurn", index) * kPi;
  b.out.activity_areas.push_back({1, key, b.D.u("parkActivityKind", index) < .5 ? Activity::fitness : Activity::play, {p[0], p[2]}, p[1], yaw, kActivityRadius, kActivityBodyRadius, std::move(*access)});
  return true;
}

std::optional<ActivityAccess> activity_access(const Build& b, const Point2& center) {
  const double c = dcos(b.frame.yaw), s = dsin(b.frame.yaw);
  const auto inside = [&](const Pt& p, double r) {
    const double x = (p[0] - b.frame.x) * c - (p[1] - b.frame.z) * s, z = (p[0] - b.frame.x) * s + (p[1] - b.frame.z) * c;
    return std::fabs(x - b.site.x) + r <= b.site.hw && std::fabs(z - b.site.z) + r <= b.site.hd;
  };
  if (!inside(center, kActivityRadius)) return std::nullopt;
  for (const BuildingActivityArea& area : b.out.activity_areas) {
    for (std::size_t i = 1; i < area.access.path.size(); i++) {
      const Pt& a = area.access.path[i - 1];
      const Pt& z = area.access.path[i];
      const double dx = z[0] - a[0], dz = z[1] - a[1], l = dx * dx + dz * dz, t = l != 0 ? js::max(0, js::min(1, ((center[0] - a[0]) * dx + (center[1] - a[1]) * dz) / l)) : 0;
      if (dhypot(center[0] - a[0] - dx * t, center[1] - a[1] - dz * t) <= kActivityRadius + area.body_radius + kGap) return std::nullopt;
    }
  }
  const std::vector<Box> raw = activity_obstacles(b);
  for (const Box& o : raw) {
    if (blocked(center, center, {o.x0 - kActivityRadius - kGap, o.x1 + kActivityRadius + kGap, o.z0 - kActivityRadius - kGap, o.z1 + kActivityRadius + kGap})) return std::nullopt;
  }
  const double pad = kActivityBodyRadius + kGap;
  std::vector<Box> obstacles;
  for (const Box& o : raw) obstacles.push_back({o.x0 - pad, o.x1 + pad, o.z0 - pad, o.z1 + pad});
  const auto clear = [&](const Pt& a, const Pt& z) {
    if (!inside(a, pad) || !inside(z, pad)) return false;
    for (const Box& o : obstacles) {
      if (blocked(a, z, o)) return false;
    }
    return true;
  };
  struct Start {
    Pt point;
    std::string walk;
  };
  std::vector<Start> starts;
  for (const BuildingWalk& w : b.out.walks) {
    if (w.activity != Activity::none || !(w.width >= 2 * pad)) continue;
    for (std::size_t i = 1; i < w.path.size(); i++) {
      const Pt& a = w.path[i - 1];
      const Pt& z = w.path[i];
      const double dx = z[0] - a[0], dz = z[1] - a[1], length = dx * dx + dz * dz, t = length != 0 ? js::max(0, js::min(1, ((center[0] - a[0]) * dx + (center[1] - a[1]) * dz) / length)) : 0;
      starts.push_back({{a[0] + dx * t, a[1] + dz * t}, w.key});
    }
  }
  std::stable_sort(starts.begin(), starts.end(), [&](const Start& a, const Start& z) {
    const double d = dhypot(a.point[0] - center[0], a.point[1] - center[1]) - dhypot(z.point[0] - center[0], z.point[1] - center[1]);
    return d != 0 ? d < 0 : a.walk < z.walk;
  });
  for (const Start& a : starts) {
    if (clear(a.point, center)) return ActivityAccess{a.walk, {a.point, center}};
  }
  std::vector<Pt> corners;
  for (const Box& o : obstacles) {
    for (const Pt& p : std::array<Pt, 4>{{{o.x0 - kGap, o.z0 - kGap}, {o.x0 - kGap, o.z1 + kGap}, {o.x1 + kGap, o.z0 - kGap}, {o.x1 + kGap, o.z1 + kGap}}}) {
      if (clear(p, p)) corners.push_back(p);
    }
  }
  std::vector<Pt> points{center};
  for (const Start& a : starts) points.push_back(a.point);
  points.insert(points.end(), corners.begin(), corners.end());
  const int count_n = static_cast<int>(points.size());
  std::vector<double> distance(points.size(), kInf);
  std::vector<int> parent(points.size(), -1);
  std::vector<char> done(points.size(), 0);
  distance[0] = 0;
  for (int count_i = 0; count_i < count_n; count_i++) {
    int u = -1;
    for (int i = 0; i < count_n; i++) {
      if (!done[static_cast<std::size_t>(i)] && (u < 0 || distance[static_cast<std::size_t>(i)] < distance[static_cast<std::size_t>(u)])) u = i;
    }
    if (u < 0 || !std::isfinite(distance[static_cast<std::size_t>(u)])) break;
    done[static_cast<std::size_t>(u)] = 1;
    if (u > 0 && u <= static_cast<int>(starts.size())) {
      std::vector<Pt> path;
      for (int i = u; i >= 0; i = parent[static_cast<std::size_t>(i)]) path.push_back(points[static_cast<std::size_t>(i)]);
      return ActivityAccess{starts[static_cast<std::size_t>(u - 1)].walk, std::move(path)};
    }
    for (int v = 1; v < count_n; v++) {
      if (!done[static_cast<std::size_t>(v)] && clear(points[static_cast<std::size_t>(u)], points[static_cast<std::size_t>(v)])) {
        const Pt& pu = points[static_cast<std::size_t>(u)];
        const Pt& pv = points[static_cast<std::size_t>(v)];
        const double d = distance[static_cast<std::size_t>(u)] + dhypot(pu[0] - pv[0], pu[1] - pv[1]);
        if (d < distance[static_cast<std::size_t>(v)]) {
          distance[static_cast<std::size_t>(v)] = d;
          parent[static_cast<std::size_t>(v)] = u;
        }
      }
    }
  }
  return std::nullopt;
}

}  // namespace keel::arch
