// massing.ts: what a building's silhouette is made of. The roadside's and the city's own ops are business.cpp's and civic.cpp's; a
// block kept whole is commons.cpp's.
#include <array>
#include <string>

#include "build.hpp"
#include "keel/colour.hpp"

namespace keel::arch {
namespace {

double storeys_of(const Build& b, double h) { return js::max(b.storey, js_round(h / b.storey) * b.storey); }

void extrude(Build& b, const MassOp& op) {
  const Site site = b.site;
  const double clear = op.clearance.value_or(5.2);
  if (!b.derelict && site.hw >= 8 && site.hd >= 7 && b.height >= clear + 3 && b.D.u("passage") < op.passage.value_or(0)) {
    const double gap = 2.5, wing = (site.hw - gap) / 2, recess = 2.4;
    for (double side : {-1.0, 1.0}) add_mass(b, {site.x + side * (gap + wing), site.z - recess / 2, wing, site.hd - recess / 2, 0, clear, b.wall});
    add_mass(b, mass_on(site, clear, b.height, b.wall));
    const double front = b.frame.hd + 2.4, back = site.z + site.hd - recess;
    add_box(b, 2, site.x, clear + .16, (front + back) / 2, site.hw, .16, (front - back) / 2, S::concreteLight);
    const auto path = [&](const char* key, std::vector<Point2> points, double width) {
      for (Point2& q : points) {
        const auto p = to_world(b, q[0], 0, q[1]);
        q = {p[0], p[2]};
      }
      b.out.walks.push_back({b.key + ":" + key, width, clear, std::move(points)});
    };
    path("passage", {{site.x, front}, {site.x, site.z - site.hd - .6}}, 3.6);
    path("arcade", {{site.x - site.hw, b.frame.hd + .8}, {site.x + site.hw, b.frame.hd + .8}}, 2.4);
    add_box(b, 1, site.x, .035, site.z, gap - .3, .035, site.hd + .6, S::concreteLight);
    const std::size_t lights_from = b.solids.size();
    for (double z = site.z - site.hd + 2; z < site.z + site.hd; z += 8) add_box(b, 0, site.x, clear - .06, z, .8, .03, .15, S::sodium);
    keep_level(b, lights_from);
    const auto p = to_world(b, site.x, clear, site.z);
    b.out.barriers.push_back({p[0], p[2], site.hw, site.hd, b.frame.yaw, p[1], b.frame.y + b.height});
    return;
  }
  const Site s = b.site;
  if (!b.derelict) {
    add_mass(b, mass_on(s, 0, b.height, b.wall));
    return;
  }
  const double low = js::min(b.height, b.storey * (2 + count(b.D, "boardedFloors", {0, 1})));
  add_mass(b, mass_on(s, 0, low, S::boarded));
  if (b.height > low + 0.5) add_mass(b, mass_on(s, low, b.height, S::derelict));
}

void podium(Build& b, const MassOp& op) {
  const double n = js::min(b.storeys - 1, count(b.D, "podium", op.storeys));
  Weights<AnySlot> weights{{S::concreteDark, 1}, {S::limestone, 1}};
  bool found = false;
  for (auto& kv : weights) {
    if (kv.first == b.wall) {
      kv.second = 3;
      found = true;
    }
  }
  if (!found) weights.push_back({b.wall, 3});
  const AnySlot slot = b.derelict ? S::boarded : pick_slot(b.D, "podiumSlot", weights, b.wall);
  add_mass(b, mass_on(b.site, 0, js::max(b.storey, n * b.storey), slot));
}

void tower(Build& b, const MassOp& op) {
  double base = 0;
  for (const Mass& m : b.out.masses) base = js::max(base, m.y1);
  const Site s = b.site;
  const double inset = within(b.D, "towerInset", op.inset);
  double hw = js::max(5, s.hw - inset), hd = js::max(5, (op.slab ? s.hd * 0.55 : s.hd) - inset);
  const double tiers = op.tiers ? count(b.D, "tiers", *op.tiers) : 1;
  const double span = b.height - base;
  if (span < b.storey) return;
  const double twist = b.D.u("twist") < 0.2 ? b.D.flat("twistBy") * 0.05 : 0;
  double y = base;
  for (double t = 0; t < tiers; t += 1) {
    const double top = t == tiers - 1 ? b.height : storeys_of(b, base + (span * (t + 1)) / tiers);
    if (top <= y) continue;
    const Mass m{s.x, s.z + (op.slab ? -s.hd * 0.2 : 0), hw, hd, y, top, b.wall};
    b.out.masses.push_back(m);
    add_box(b, 2, m.x, (y + top) / 2, m.z, hw, (top - y) / 2, hd, b.wall, {.grid = true, .turn = twist * t});
    y = top;
    hw = js::max(4, hw - within(b.D, "taper", {0.6, 1.8}, t));
    hd = js::max(4, hd - within(b.D, "taperD", {0.6, 1.8}, t));
  }
}

void setbacks(Build& b, const MassOp& op) {
  const Site s = b.site;
  const double n = count(b.D, "tiers", *op.tiers);
  const double wall = js::min(b.height * 0.55, storeys_of(b, within(b.D, "streetWall", {22, 38})));
  add_mass(b, mass_on(s, 0, wall, b.wall));
  double hw = s.hw, hd = s.hd, y = wall;
  for (double t = 0; t < n && y < b.height - b.storey; t += 1) {
    const double step = within(b.D, "step", op.step, t);
    hw = js::max(4, hw - step);
    hd = js::max(4, hd - step);
    const double top = t == n - 1 ? b.height : storeys_of(b, y + (b.height - y) * (0.45 + 0.1 * b.D.u("tierH", t)));
    add_mass(b, {s.x, s.z, hw, hd, y, top, b.wall});
    y = top;
  }
}

void wings(Build& b, const MassOp& op) {
  const Site s = b.site;
  const std::size_t at = static_cast<std::size_t>(std::floor(b.D.u("wings") * static_cast<double>(op.shapes.size())));
  const char shape = at < op.shapes.size() ? op.shapes[at] : 'L';
  const double d = js::min(js::max(5, within(b.D, "wingDepth", op.depth)), s.hd, s.hw * 0.66);
  const AnySlot slot = b.wall;
  const double y1 = b.height;
  add_mass(b, {s.x, s.z - s.hd + d, s.hw, d, 0, y1, slot});
  const double side = b.D.u("wingSide") < 0.5 ? -1 : 1;
  const auto wing = [&](double sx) { add_mass(b, {s.x + sx * (s.hw - d / 2), s.z + d, d / 2, s.hd - d, 0, y1, slot}); };
  if (shape == 'U') {
    wing(-1);
    wing(1);
  } else wing(side);
}

void cantilever(Build& b, const MassOp& op) {
  const Site s = b.site;
  const double split = storeys_of(b, b.height * (0.3 + 0.25 * b.D.u("split")));
  const double out = within(b.D, "out", op.out);
  add_mass(b, {s.x, s.z - out / 2, s.hw - 1.5, s.hd - out / 2, 0, split, b.wall});
  add_mass(b, {s.x, s.z + out / 2, s.hw, s.hd, split, b.height, b.wall});
}

void rows(Build& b, const MassOp& op) {
  const Site s = b.site;
  const double n = count(b.D, "units", op.units), w = s.hw / n;
  const std::array<AnySlot, 4> bricks{S::redBrick, S::brownBrick, S::buffBrick, b.wall};
  for (double k = 0; k < n; k += 1) {
    const double h = js::max(b.storey * 2, b.height + b.storey * (count(b.D, "unitH", {0, 2}, k) - 1));
    const AnySlot slot = b.derelict && std::fmod(k, 2) == 0 ? S::boarded : bricks[static_cast<std::size_t>(std::floor(b.D.u("unitSlot", k) * 4))];
    const double x = s.x - s.hw + w * (2 * k + 1);
    add_mass(b, {x, s.z, w - 0.05, s.hd, 0, h, slot});
    add_box(b, 2, x, h + 0.35, s.z, w + 0.1, 0.35, s.hd + 0.3, S::trim);
    add_box(b, 0, x + w * 0.4, 0.6, s.z + s.hd + 1, 0.9, 0.6, 1, S::concreteLight);
  }
}

void nave(Build& b) {
  const Site s = b.site;
  const double hw = js::min(s.hw * 0.7, 9), hd = s.hd * 0.8, h = js::min(16, js::max(10, b.height));
  add_mass(b, {s.x, s.z - s.hd * 0.1, hw, hd, 0, h, b.wall});
  gable(b, s.x, s.z - s.hd * 0.1, hw + 0.4, hd + 0.2, h, hw * 0.9, S::roof);
  const double tw = js::min(3.5, hw * 0.5), th = h + within(b.D, "towerH", {8, 18}), tz = s.z + s.hd - tw;
  add_mass(b, {s.x, tz, tw, tw, 0, th, b.wall});
  add_box(b, 1, s.x, th + 1.2, tz, tw * 0.75, 1.2, tw * 0.75, b.wall);
  add_capsule(b, 1, {s.x, th + 2.4, tz}, {s.x, th + 2.4 + within(b.D, "spire", {7, 14}), tz}, 0.7, S::roof);
}

void canopy(Build& b) {
  const Site s = b.site;
  const double kw = js::min(6, s.hw * 0.5), kd = 4;
  add_mass(b, {s.x + s.hw - kw, s.z - s.hd + kd, kw, kd, 0, 3.6, b.wall});
  const double cw = js::min(s.hw - 1, 12), cd = js::min(s.hd * 0.45, 7), cz = s.z + s.hd * 0.3, ch = 5.2;
  add_box(b, 2, s.x, ch, cz, cw, 0.45, cd, S::metal);
  add_box(b, 1, s.x, ch - 0.5, cz, cw - 0.2, 0.06, cd - 0.2, S::shopCool);
  add_box(b, 1, s.x, ch, cz + cd + 0.05, cw, 0.25, 0.05, b.neon);
  for (const auto& [px, pz] : std::array<std::array<double, 2>, 4>{{{-1, -1}, {1, -1}, {-1, 1}, {1, 1}}}) add_box(b, 1, s.x + px * (cw - 1), ch / 2, cz + pz * (cd - 1), 0.25, ch / 2, 0.25, S::metal);
  for (double px : {-0.5, 0.5}) add_box(b, 0, s.x + px * cw, 0.8, cz, 0.4, 0.8, 0.9, S::backlit);
}

void decks(Build& b) {
  const Site s = b.site;
  const double rise = 3.6, x0 = s.x - s.hw, x1 = s.x + s.hw, z0 = s.z - s.hd, z1 = s.z + s.hd;
  const double levels = s.hd >= 20 && s.hw >= 13 ? js::max(2, js::min(6, b.storeys)) : 1;
  const double ramp_right = x0 + 8.5, floor_left = levels > 1 ? ramp_right + 0.3 : x0 + 1;
  const auto surface = [&](double x, double z, double hw, double hd, double back, double front) {
    const auto p = to_world(b, x, 0, z);
    const double base = b.frame.y;
    b.out.surfaces.push_back({p[0], p[2], b.frame.yaw, hw, hd, base + back, base + front});
  };
  const auto barrier = [&](double x, double z, double hw, double hd, double y) {
    add_box(b, 1, x, y + .5, z, hw, .5, hd, S::concreteLight);
    const auto p = to_world(b, x, y, z);
    b.out.barriers.push_back({p[0], p[2], hw, hd, b.frame.yaw, p[1], p[1] + 1});
  };
  for (double k = 0; k < levels; k += 1) {
    const double y = k * rise + .06;
    for (const auto& q : std::array<std::array<double, 4>, 3>{{{(floor_left + x1) / 2, s.z, (x1 - floor_left) / 2, s.hd}, {(x0 + floor_left) / 2, z0 + 3, (floor_left - x0) / 2, 3}, {(x0 + floor_left) / 2, z1 - 3, (floor_left - x0) / 2, 3}}}) {
      if (k != 0) add_box(b, 2, q[0], y - .12, q[1], q[2], .12, q[3], S::concreteLight);
      surface(q[0], q[1], q[2], q[3], y, y);
    }
    Build raised = b;
    raised.top = 0;
    raised.frame.y = b.frame.y + k * rise;
    const std::size_t first_bay = b.out.parking.size();
    parking_rows(raised, {floor_left + .4, x1 - 1, z0 + (levels > 1 ? 6 : 1), z1 - (levels > 1 ? 6 : 1), b.derelict ? .1 : .62, false});
    if (k != 0) {
      const double mid = (floor_left + .4 + x1 - 1) / 2;
      std::vector<RoutePoint> route;
      const auto point = [&](double x, double z, double py) {
        const auto p = to_world(b, x, py, z);
        route.push_back({p[0], p[2], p[1], true});
      };
      point(mid, b.frame.hd + 1, .06);
      point(mid, z1 - 3, .06);
      for (double level = 0; level < k; level += 1) {
        const bool odd = std::fmod(level, 2) != 0;
        const double cx = x0 + (odd ? 6.3 : 2.1), start = odd ? z0 + 6 : z1 - 6, end = odd ? z1 - 6 : z0 + 6;
        point(cx, odd ? z0 + 3 : z1 - 3, level * rise + .06);
        point(cx, start, level * rise + .06);
        point(cx, end, (level + 1) * rise + .06);
        point(cx, odd ? z1 - 3 : z0 + 3, (level + 1) * rise + .06);
      }
      point(mid, std::fmod(k, 2) != 0 ? z0 + 3 : z1 - 3, y);
      for (std::size_t i = first_bay; i < b.out.parking.size(); ++i) {
        ParkingBay& bay = b.out.parking[i];
        std::vector<RoutePoint> whole = route;
        for (std::size_t j = 1; j < bay.route.size(); ++j) whole.push_back({bay.route[j].x, bay.route[j].z, b.frame.y + y, true});
        bay.route = std::move(whole);
      }
    }
    b.top = js::max(b.top, raised.top + k * rise);
    if (k != 0) {
      barrier(floor_left, s.z, .08, s.hd - 6, y);
      for (double x : {x0 + .1, x1 - .1}) barrier(x, s.z, .1, s.hd, y);
      for (double z : {z0 + .1, z1 - .1}) barrier(s.x, z, s.hw, .1, y);
    }
    if (k < levels - 1) {
      const bool odd = std::fmod(k, 2) != 0;
      const double cx = x0 + (odd ? 6.3 : 2.1), hd = s.hd - 6, back = odd ? y : y + rise, front = odd ? y + rise : y;
      surface(cx, s.z, 2, hd, back, front);
      const double n = std::ceil(hd * 2);
      for (double j = 0; j < n; j += 1) {
        const double t = (j + .5) / n, z = z0 + 6 + t * hd * 2, h = back + (front - back) * t;
        add_box(b, 2, cx, h - .12, z, 2, .12, hd / n, S::concreteLight);
        for (double side : {-1.0, 1.0}) barrier(cx + side * 1.95, z, .05, hd / n, h);
      }
    }
  }
  const double roof_y = levels == 1 ? rise : (levels - 1) * rise;
  if (levels == 1) add_box(b, 2, s.x, roof_y, s.z, s.hw, .22, s.hd, S::concreteLight);
  for (double side : {-1.0, 1.0}) {
    for (double z = z0 + .5; z <= z1 - .5; z += 8) add_mass(b, {s.x + side * (s.hw - .45), z, .3, .3, 0, roof_y, S::concreteLight}, 1);
  }
  for (double z = z0 + 3; z < z1; z += 10) add_box(b, 0, (floor_left + x1) / 2, rise - .25, z, 1.5, .035, .15, S::sodium);
  const double sign_x = (floor_left + x1) / 2;
  add_box(b, 1, sign_x, rise + .35, z1, 1.1, .7, .15, S::glassBlue);
  for (const auto& q : std::array<std::array<double, 4>, 4>{{{-.35, 0, .1, .5}, {0, .4, .35, .1}, {0, 0, .35, .1}, {.35, .2, .1, .2}}}) add_box(b, 1, sign_x + q[0], rise + .35 + q[1], z1 + .17, q[2], q[3], .035, S::backlit);
}

void diner(Build& b) {
  const Site s = b.site;
  const double hw = js::min(s.hw - 2, 9), hd = js::min(s.hd - 2, 4), h = 3.6;
  add_mass(b, {s.x, s.z, hw, hd, 0, h, S::metal});
  for (double sx : {-1.0, 1.0}) add_capsule(b, 2, {s.x + sx * hw, 0, s.z}, {s.x + sx * hw, h - hd, s.z}, hd, S::metal);
  add_box(b, 1, s.x, 1.9, s.z, hw + 0.05, 0.8, hd + 0.05, S::shopWarm);
}

}  // namespace

void gable(Build& b, double x, double z, double hw, double hd, double y, double rise, AnySlot slot) {
  for (double side : {1.0, -1.0}) add_box(b, 1, x, y + rise / 2, z + (side * hd) / 2, hw, rise / 2, hd / 2, slot, {.wedge = true, .turn = side > 0 ? 0 : kPi});
}

bool mass(Build& b, const MassOp& op) {
  switch (op.op) {
    case MassKind::extrude: extrude(b, op); return true;
    case MassKind::podium: podium(b, op); return true;
    case MassKind::tower: tower(b, op); return true;
    case MassKind::setbacks: setbacks(b, op); return true;
    case MassKind::wings: wings(b, op); return true;
    case MassKind::cantilever: cantilever(b, op); return true;
    case MassKind::rows: rows(b, op); return true;
    case MassKind::nave: nave(b); return true;
    case MassKind::canopy: canopy(b); return true;
    case MassKind::decks: decks(b); return true;
    case MassKind::diner: diner(b); return true;
    case MassKind::park: park(b, op); return true;
    case MassKind::plaza: plaza(b, op); return true;
    case MassKind::commons: commons(b); return true;
    default: return business_op(b, op) || civic_op(b, op);
  }
}

}  // namespace keel::arch
