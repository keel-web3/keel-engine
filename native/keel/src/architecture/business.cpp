// business.ts: the roadside, and the car culture a street racer's city runs on.
#include <array>
#include <string>

#include "build.hpp"
#include "keel/colour.hpp"
#include "keel/dmath.hpp"

namespace keel::arch {
namespace {

const Weights<AnySlot> kPaints{{S::trim, 3}, {S::metal, 3}, {S::darkGlass, 3}, {S::redBrick, 2}, {S::glassBlue, 2}, {S::concreteDark, 2}, {S::buffBrick, 1}, {S::glassBronze, 1}, {S::glassGreen, 1}, {S::concreteLight, 2}};

void solid(Build& b, double x, double z, double hw, double hd, double y1, AnySlot slot = S::metal) { b.out.masses.push_back(thing({x, z, hw, hd, 0, y1, slot})); }

std::vector<RoutePoint> route_of(const Build& b, std::initializer_list<std::array<double, 2>> points) {
  std::vector<RoutePoint> out;
  for (const auto& q : points) {
    const auto p = to_world(b, q[0], 0, q[1]);
    out.push_back({p[0], p[2]});
  }
  return out;
}

void showroom(Build& b) {
  const Site s = b.site;
  const double hd = clamp(s.hd * 0.36, 4, 10), hw = js::max(4, js::min(s.hw - 1, 18)), h = clamp(b.height, 6, 8.5);
  const double z0 = s.z - s.hd + hd, front = z0 + hd;
  add_mass(b, {s.x, z0, hw, hd, 0, h, b.derelict ? S::boarded : b.wall});
  if (!b.derelict) add_box(b, 1, s.x, (h - 1.4) / 2 + 0.1, front + 0.07, hw - 0.5, (h - 1.4) / 2, 0.07, S::shopCool);
  add_box(b, 1, s.x, h - 0.65, front + 0.2, hw + 0.15, 0.65, 0.2, S::metal);
  if (!b.derelict) add_box(b, 1, s.x + (b.D.u("brandAt") - 0.5) * hw, h - 0.65, front + 0.45, js::min(hw * 0.4, 5), 0.42, 0.06, b.D.u("brand") < 0.5 ? b.neon : S::backlit);
  const double px = s.x + (b.D.u("portal") < 0.5 ? -1 : 1) * hw * 0.5;
  for (double sx : {-1.0, 1.0}) add_box(b, 1, px + sx * 2.2, (h + 0.6) / 2, front + 1, 0.25, (h + 0.6) / 2, 0.9, S::trim);
  add_box(b, 1, px, h + 0.3, front + 1, 2.45, 0.3, 0.95, S::trim);
  const double za = front + 2, zb = s.z + s.hd - 1;
  const double rows = parking_rows(b, {s.x - s.hw + 0.5, s.x + s.hw - 0.5, za, zb, b.derelict ? 0.12 : 0.8, false});
  if (!b.derelict) {
    const double n = clamp(js_round(s.hw / 6), 2, 5), zf = s.z + s.hd - 0.6, ph = 6.5;
    for (double k = 0; k <= n; k += 1) {
      const bool odd = std::fmod(k, 2) != 0;
      const double x = s.x - s.hw + 0.6 + ((2 * s.hw - 1.2) * k) / n;
      if (std::fabs(x - s.x) > 3.3) add_box(b, 0, x, ph / 2, zf, 0.06, ph / 2, 0.06, S::metal);
      add_box(b, 0, x + 0.5, ph - 0.4, zf, 0.45, 0.3, 0.02, odd ? b.neon : S::trim);
      if (k < n) add_box(b, 0, x + (s.hw - 0.6) / n, ph - 1.2, zf, (s.hw - 0.6) / n, 0.05, 0.04, odd ? S::trim : b.neon);
    }
    if (rows > 1) {
      for (double sx : {-1.0, 1.0}) mast(b, {s.x + sx * (s.hw - 0.4), za + 2.8, 9, S::led});
    }
  }
}

void bigbox(Build& b, const MassOp& op) {
  const Site s = b.site;
  const bool mall = op.mall;
  const double hd = clamp(s.hd * (mall ? 0.45 : 0.4), 6, mall ? 26 : 20), hw = js::max(4, s.hw - 1);
  const double h = mall ? clamp(b.height, 9, 13) : clamp(b.height, 6.5, 9), z0 = s.z - s.hd + hd, front = z0 + hd;
  add_mass(b, {s.x, z0, hw, hd, 0, h, b.derelict ? S::derelict : b.wall});
  const bool lit = !b.derelict;
  if (mall) {
    const double aw = js::min(hw * 0.22, 14);
    for (double sx : {-1.0, 1.0}) {
      const double ax = s.x + sx * (hw - aw);
      add_mass(b, {ax, z0 + 1, aw, hd + 1, 0, h + 3, pick_slot(b.D, "anchor", {{S::limestone, 1}, {S::concreteLight, 1}, {S::buffBrick, 1}, {S::stucco, 1}}, S::concreteLight, sx + 1)});
      if (lit) add_box(b, 1, ax, h + 1.2, front + 2.1, aw * 0.6, 0.9, 0.12, b.D.u("anchorSign", sx + 1) < 0.5 ? b.neon : S::backlit);
    }
    add_box(b, 1, s.x, h + 1.6, z0, js::min(8, hw * 0.2), 1.6, js::min(hd * 0.6, 10), S::glassBlue);
  }
  const double ew = js::min(6, hw * 0.3), ex = mall ? s.x : s.x + (b.D.u("door") - 0.5) * (hw - ew) * 0.8;
  add_mass(b, {ex, front + 0.6, ew, 1.2, 0, h + 2.5, mall ? S::glassBlue : S::trim}, 2);
  if (lit) add_box(b, 1, ex, 1.6, front + 1.85, ew * 0.6, 1.5, 0.06, S::shopCool);
  if (lit) add_box(b, 1, ex, h + 1.1, front + 1.9, ew * 0.85, 1, 0.1, b.D.u("storeSign") < 0.6 ? S::backlit : b.neon);
  add_box(b, 1, s.x, h - 0.4, front + 0.1, hw + 0.1, 0.4, 0.1, S::trim);
  add_box(b, 0, s.x - hw - 0.3, 1.8, z0 - hd * 0.4, 0.3, 1.6, 2, S::corrugated);
  const double rows = parking_rows(b, {s.x - s.hw + 0.5, s.x + s.hw - 0.5, front + 5, s.z + s.hd - 2, b.derelict ? 0.05 : within(b.D, "busy", {0.3, 0.6})});
  for (int k = 0; k < (rows != 0 ? 2 : 0); k += 1) {
    const double x = ex + (k ? 1 : -1) * (ew + 4), z = front + 3.4;
    if (std::fabs(x - s.x) > hw - 2.5) continue;
    add_box(b, 0, x, 0.95, z, 2.2, 0.04, 0.8, S::metal);
    for (double sz : {-1.0, 1.0}) add_box(b, 0, x, 0.5, z + sz * 0.8, 2.2, 0.5, 0.04, S::metal);
  }
}

void drivethru(Build& b) {
  const Site s = b.site;
  const double side = b.D.u("lane") < 0.5 ? -1 : 1, lane = 3.6;
  const bool wide = s.hw >= lane + 4, deep = s.hd >= 9;
  const double hw = wide ? clamp(s.hw - lane - 1, 2.5, 7) : js::max(2, s.hw - 0.5), hd = clamp(s.hd * 0.3, js::min(3.5, s.hd - 0.5), 6.5), h = 4.2;
  const double bx = wide ? s.x + side * (s.hw - lane - 0.6 - hw) : s.x;
  const double bz = js::min(s.z + s.hd - hd - 0.5, js::max(s.z + s.hd * 0.1, s.z - s.hd + (deep ? lane + 0.8 : 0.5) + hd)), front = bz + hd;
  add_box(b, 1, s.x, 0.03, s.z, s.hw, 0.03, s.hd, S::roof);
  add_mass(b, {bx, bz, hw, hd, 0, h, b.derelict ? S::boarded : b.wall});
  for (double sz : {-1.0, 1.0}) add_box(b, 1, bx, h + 0.45, bz + sz * (hd - 0.3), hw + 0.3, 0.45, 0.6, S::roof, {.wedge = true, .lo = 0.3, .turn = sz > 0 ? 0 : kPi});
  if (!b.derelict) {
    add_box(b, 1, bx, h - 0.1, front + 0.08, hw + 0.05, 0.14, 0.08, b.neon);
    add_box(b, 1, bx, 1.5, front + 0.06, hw - 0.6, 1.1, 0.06, S::shopWarm);
    if (wide) add_box(b, 1, bx + side * (hw + 0.06), 1.6, bz, 0.06, 0.7, 1, S::shopWarm);
  }
  if (!wide) return;
  const double lx = s.x + side * (s.hw - lane / 2 - 0.3), back = js::max(s.z - s.hd + lane / 2 + 0.3, bz - hd - lane / 2 - 0.3), zf = js::min(s.z + s.hd - 0.5, front + 3);
  add_box(b, 1, lx, 0.04, (back - lane / 2 + zf) / 2, lane / 2, 0.04, (zf - back + lane / 2) / 2, S::concreteDark);
  if (deep) add_box(b, 1, bx - side * lane / 4, 0.04, back, hw + lane / 4 + 0.6, 0.04, lane / 2, S::concreteDark);
  const double mx = s.x + side * (s.hw - 0.4), mz = bz - hd * 0.4;
  add_box(b, 0, mx, 1.1, mz, 0.08, 1.1, 0.08, S::metal);
  if (!b.derelict) add_box(b, 1, mx, 1.9, mz, 0.08, 0.8, 1.1, S::backlit);
  const double queue = b.derelict ? 0 : count(b.D, "queue", {0, 3});
  for (double k = 0; k < queue; k += 1) vehicle(b, {VehicleKind::car, lx, bz + hd - 1 - k * 5.4, kPi, 200 + k});
  const double room = s.z + s.hd - front - 1;
  if (room > 5.5) {
    const double n = std::floor((2 * hw + 2) / 2.8);
    for (double k = 0; k < n; k += 1) {
      if (b.D.u("eatIn", k) < (b.derelict ? 0.1 : 0.45)) vehicle(b, {VehicleKind::car, bx - hw + 1.4 + k * 2.8, front + 3, kPi, 300 + k});
    }
  }
}

void house_garage(Build& b, const MassOp& op) {
  const Site s = b.site;
  const double total = js::min(9, s.hw), gx = s.x + total - 2.6, hx = s.x - 2.6, hw = total - 2.6;
  const double hd = js::min(6, s.hd - 1), z = js::max(s.z, s.z + s.hd - hd - 3), front = z + hd, h = op.urban ? js::max(2, b.storeys) * 3 : b.storeys > 1 ? 6 : 3;
  add_mass(b, {hx, z, hw, hd, 0, h, b.wall});
  if (op.urban) add_box(b, 2, hx, h + .12, z, hw + .15, .12, hd + .15, S::roof);
  else {
    for (double side : {-1.0, 1.0}) add_box(b, 2, hx, h + .85, z + side * hd / 2, hw + .2, .85, hd / 2 + .15, S::roof, {.wedge = true, .turn = side > 0 ? 0 : kPi});
  }
  for (double y = 1.7; y < h; y += 3) {
    for (double x : {hx - hw * .55, hx + hw * .55}) add_box(b, 1, x, y, front + .04, .75, .65, .06, b.derelict ? S::boarded : S::shopWarm);
  }
  add_box(b, 1, hx, .99, front + .08, .5, .99, .08, S::trim);
  add_box(b, 1, hx, .04, (front + b.frame.hd) / 2, .8, .04, (b.frame.hd - front) / 2, S::concreteLight);
  const double gf = front + .4, back = gf - 7.5, gh = 3.2, dw = 1.7;
  add_mass(b, {gx + 2.45, (back + gf) / 2, .15, 3.75, 0, gh, b.wall});
  add_mass(b, {gx, back + .15, 2.6, .15, 0, gh, b.wall});
  for (double side : {-1.0, 1.0}) add_mass(b, {gx + side * (dw + (2.6 - dw) / 2), gf, (2.6 - dw) / 2, .15, 0, gh, b.wall});
  add_box(b, 2, gx, gh, gf - 3.75, 2.65, .15, 3.9, S::roof);
  add_box(b, 1, gx, 2.9, gf, dw, .3, .15, b.wall);
  add_box(b, 1, gx, 2.5, gf - .1, dw, .1, .12, S::corrugated);
  add_box(b, 1, gx, .025, (back + b.frame.hd) / 2, 2.4, .025, (b.frame.hd - back) / 2, S::concreteLight);
  const auto p = to_world(b, gx, .06, gf - 3.2), door = to_world(b, gx, 0, gf);
  b.out.doors.push_back({door[0], door[2], dw, 2.6});
  ParkingBay bay;
  static_cast<ParkedVehicle&>(bay) = {b.key + ":home-garage", p[0], p[1], p[2], b.frame.yaw + kPi, dw - .15, 2.8};
  bay.route = route_of(b, {{gx, b.frame.hd + 1}, {gx, gf + 4}, {gx, gf - 3.2}});
  b.out.parking.push_back(std::move(bay));
}

void bays(Build& b, const MassOp& op) {
  const Site s = b.site;
  const BayKind kind = op.bay;
  const bool bus = kind == BayKind::bus, fire = kind == BayKind::fire, tuning = kind == BayKind::tuning;
  const double dw = bus ? 2.2 : fire ? 1.95 : 1.6, dh = bus ? 4.8 : fire ? 4.4 : 3.6, h = js::max(dh + 1.4, js::min(b.height, 8));
  const double apron = bus ? clamp(s.hd * 0.9, 8, 26) : clamp(s.hd * 0.5, 5, 11);
  const double hd = js::max(4, s.hd - apron / 2), z0 = s.z - s.hd + hd, front = z0 + hd, hw = js::max(4, s.hw - 0.5);
  if (s.z + s.hd - front > 0.5) add_box(b, 1, s.x, 0.03, (front + s.z + s.hd) / 2, s.hw, 0.03, (s.z + s.hd - front) / 2, S::roof);
  const AnySlot wall = b.derelict ? S::derelict : b.wall;
  for (double side : {-1.0, 1.0}) add_mass(b, {s.x + side * (hw - 0.15), z0, 0.15, hd, 0, h, wall});
  add_mass(b, {s.x, z0 - hd + 0.15, hw, 0.15, 0, h, wall});
  add_box(b, 2, s.x, h - 0.15, z0, hw, 0.15, hd, wall);
  add_box(b, 1, s.x, (dh + h) / 2, front, hw, (h - dh) / 2, 0.15, wall);
  const double most = js::max(1, std::floor((2 * hw - 5) / (2 * dw + 1.2))), n = js::min(most, count(b.D, "doors", op.doors));
  const double off = (b.D.u("doorsAt") - 0.5) * js::max(0, 2 * hw - 5 - n * (2 * dw + 1.2));
  std::vector<double> doors;
  for (double k = 0; k < n; k += 1) doors.push_back(s.x + off + (k - (n - 1) / 2) * (2 * dw + 1.2));
  double wall_from = s.x - hw;
  std::vector<double> ends = doors;
  ends.push_back(s.x + hw + dw);
  for (double x : ends) {
    const double wall_to = x - dw;
    if (wall_to > wall_from) add_mass(b, {(wall_from + wall_to) / 2, front, (wall_to - wall_from) / 2, 0.15, 0, dh, wall});
    wall_from = x + dw;
  }
  for (std::size_t i = 0; i < doors.size(); ++i) {
    const double k = static_cast<double>(i), x = doors[i];
    const bool open_door = !b.derelict && (i == 0 || b.D.u("open", k) < (tuning ? 0.7 : fire ? 0.25 : 0.45));
    const AnySlot slot = b.derelict ? S::boarded : open_door ? (tuning ? S::shopCool : S::concreteDark) : fire ? S::redBrick : S::corrugated;
    const auto door = to_world(b, x, 0, front + 0.12);
    b.out.doors.push_back({door[0], door[2], dw, dh});
    if (open_door) {
      add_box(b, 1, x, dh - 0.25, front + 0.06, dw, 0.25, 0.06, S::corrugated);
      if (!bus && !fire && hd >= 4) {
        const auto p = to_world(b, x, 0.06, front - 3.2);
        ParkingBay bay;
        static_cast<ParkedVehicle&>(bay) = {b.key + ":garage:" + num(k), p[0], p[1], p[2], b.frame.yaw + kPi, dw - 0.15, 2.8};
        bay.occupied = i > 0 && b.D.u("insideBay", k) < 0.4;
        bay.route = route_of(b, {{x, b.frame.hd + 1}, {x, front + 4}, {x, front - 3.2}});
        b.out.parking.push_back(std::move(bay));
      }
    } else {
      add_box(b, 1, x, dh / 2, front + 0.06, dw, dh / 2, 0.06, slot);
      solid(b, x, front, dw, 0.15, dh, slot);
    }
    if (!b.derelict) add_box(b, 0, x, dh + 0.35, front + 0.25, 0.35, 0.12, 0.25, tuning ? b.neon : S::sodium);
    if (b.derelict) continue;
    const double ahead = b.D.u("waiting", k);
    if (bus) {
      if (ahead < 0.7) vehicle(b, {VehicleKind::bus, x, front + 6.6, kPi, 500 + k});
    } else if (fire) {
      if (open_door || ahead < 0.2) vehicle(b, {VehicleKind::truck, x, front + 7.8, 0, 500 + k, 0, S::redBrick});
    } else if (!open_door && ahead < 0.6) vehicle(b, {VehicleKind::car, x, front + 3, kPi + b.D.flat("wait", k) * 0.15, 500 + k});
  }
  if (fire && !b.derelict) {
    add_box(b, 1, s.x, h - 0.35, front + 0.15, hw + 0.1, 0.35, 0.15, S::redBrick);
    const double tx = s.x + (b.D.u("hoseSide") < 0.5 ? -1 : 1) * (hw - 2.2);
    add_mass(b, {tx, z0 - hd + 2.2, 2, 2, 0, h + 7, b.wall});
  }
  if (tuning && !b.derelict) add_box(b, 1, s.x, h - 0.6, front + 0.12, hw, 0.08, 0.1, b.neon);
  if ((kind == BayKind::garage || tuning) && !b.derelict) {
    const double tx = s.x + (b.D.u("tyreSide") < 0.5 ? -1 : 1) * (hw - 1), m = 1 + count(b.D, "tyreStacks", {1, 3});
    for (double k = 0; k < m; k += 1) {
      const double x = tx - sign(tx - s.x) * k * 0.85, top = 0.35 + 0.24 * count(b.D, "tyres", {2, 6}, k);
      add_capsule(b, 0, {x, 0.36, front + 0.9}, {x, top, front + 0.9}, 0.36, S::roof);
    }
  }
  if (bus) {
    for (int k = 0; k < 2; k += 1) mast(b, {s.x + (k ? 1 : -1) * (s.hw - 0.5), front + apron * 0.5, 10});
  }
}

void carwash(Build& b) {
  const Site s = b.site;
  const double side = b.D.u("tunnelSide") < 0.5 ? -1 : 1, hw = clamp(s.hw * 0.3, 2.8, 3.6);
  const double hd = js::max(4, js::min(s.hd - 4, 15)), tx = s.x + side * (s.hw - hw - 0.4), tz = s.z - s.hd + hd + 0.3, mouth = tz + hd, h = 5;
  add_mass(b, {tx, tz, hw, hd, 0, h, b.derelict ? S::derelict : b.wall});
  const bool lit = !b.derelict;
  add_box(b, 1, tx, 1.8, mouth + 0.05, hw - 0.6, 1.8, 0.05, S::darkGlass);
  add_box(b, 1, tx, 3.85, mouth + 0.2, hw + 0.2, 0.25, 0.2, lit ? b.neon : S::metal);
  for (double sx : {-1.0, 1.0}) {
    add_box(b, 1, tx + sx * (hw - 0.3), 1.8, mouth + 0.2, 0.3, 1.8, 0.2, lit ? b.neon : S::metal);
    if (lit) add_capsule(b, 0, {tx + sx * (hw - 1.3), 0.5, mouth + 0.35}, {tx + sx * (hw - 1.3), 3, mouth + 0.35}, 0.5, sx > 0 ? S::glassBlue : b.neon);
  }
  for (int k = 0; k < 3; k += 1) {
    const double z = tz + hd * (0.6 - 0.6 * k);
    for (double sx : {-1.0, 1.0}) add_box(b, 1, tx + sx * (hw + 0.15), (h + 1.2) / 2, z, 0.15, (h + 1.2) / 2, 0.2, S::metal);
    add_box(b, 1, tx, h + 1.2, z, hw + 0.3, 0.2, 0.2, lit && k == 0 ? b.neon : S::metal);
  }
  const double q = lit ? count(b.D, "washQueue", {0, 2}) : 0;
  for (double k = 0; k < q; k += 1) {
    const double z = mouth + 3 + k * 5.2;
    if (z < s.z + s.hd - 2.3) vehicle(b, {VehicleKind::car, tx, z, kPi, 700 + k});
  }
  const double vx = s.x - side * (s.hw - 1.6), room = 2 * s.hw - 2 * hw - 1;
  if (room > 5) {
    const double n = js::max(2, std::floor((2 * hd) / 4));
    for (double k = 0; k <= n; k += 1) add_box(b, 0, vx, 1.4, tz - hd + (2 * hd * k) / n, 0.2, 1.4, 0.2, S::metal);
    add_box(b, 1, vx + side * 1, 3, tz, 1.4, 0.12, hd, S::metal);
    if (lit) add_box(b, 1, vx + side * 1, 2.86, tz, 1.3, 0.03, hd - 0.2, S::led);
    for (double k = 0; k < n; k += 1) {
      if (lit && b.D.u("vacuum", k) < 0.35) vehicle(b, {VehicleKind::car, vx + side * 2.6, tz - hd + (2 * hd * (k + 0.5)) / n, side > 0 ? kPi / 2 : -kPi / 2, 750 + k});
    }
  }
}

void parking(Build& b) {
  const Site s = b.site;
  const double bx = s.x + (b.D.u("booth") < 0.5 ? -1 : 1) * (s.hw - 1.6);
  add_mass(b, {bx, s.z + s.hd - 1.8, 1.2, 1.2, 0, 2.6, b.wall});
  if (!b.derelict) add_box(b, 0, bx, 1.6, s.z + s.hd - 0.55, 0.9, 0.5, 0.05, S::shopWarm);
  add_box(b, 1, bx, 2.75, s.z + s.hd - 1.8, 1.5, 0.15, 1.5, S::roof);
  parking_rows(b, {s.x - s.hw + 0.3, s.x + s.hw - 0.3, s.z - s.hd + 0.3, s.z + s.hd - 3.6, b.derelict ? 0.08 : within(b.D, "full", {0.45, 0.85})});
}

void forecourt(Build& b, const MassOp& op) {
  const Site s = b.site;
  if (b.out.masses.empty()) return;
  const Mass m = b.out.masses[0];
  const double z0 = m.z + m.hd + 1, z1 = b.frame.hd - 1.5, fill = within(b.D, "courtFill", op.fill);
  const bool big = op.vehicle == VehicleKind::bus || op.vehicle == VehicleKind::truck;
  const double len = big ? 13 : op.vehicle == VehicleKind::ambulance ? 6.2 : 4.8, pitch = big ? 3.4 : op.vehicle == VehicleKind::ambulance ? 3 : 2.8;
  if (z1 - z0 < len) return;
  const double n = std::floor((2 * s.hw - 2) / pitch), z = z0 + len / 2 + (big ? 0 : 0.2);
  for (double k = 0; k < n; k += 1) {
    if (!b.derelict && b.D.u("court", k) < fill) vehicle(b, {op.vehicle, s.x - s.hw + 1 + pitch * (k + 0.5), z, kPi, 900 + k});
  }
}

void trailers(Build& b) {
  const Site s = b.site;
  const double ox = s.x + (b.D.u("office") < 0.5 ? -1 : 1) * (s.hw - 3);
  add_mass(b, {ox, s.z + s.hd - 3, 2.8, 2.4, 0, 3, b.wall});
  add_box(b, 1, ox, 3.2, s.z + s.hd - 3, 3, 0.2, 2.6, S::roof);
  const double cols = js::max(1, std::floor((2 * s.hw - 1) / 7.5)), rows = js::max(1, std::floor((2 * s.hd - 7) / 12.5));
  const double cw = (2 * s.hw) / cols, rh = (2 * s.hd - 7) / rows;
  for (double r = 0; r < rows; r += 1) {
    for (double c = 0; c < cols; c += 1) {
      const double i = r * 32 + c, x = s.x - s.hw + cw * (c + 0.5), z = s.z - s.hd + rh * (r + 0.5);
      if (b.D.u("lotEmpty", i) < 0.12) continue;
      const AnySlot slot = pick_slot(b.D, "trailer", {{S::siding, 3}, {S::metal, 2}, {S::stucco, 2}, {S::trim, 2}, {S::corrugated, 1}}, S::siding, i);
      const double tx = x - 1.3, hd = js::min(5, rh / 2 - 1);
      const Mass t{tx, z, 1.3, hd, 0, 3.1, b.derelict ? S::derelict : slot};
      b.out.masses.push_back(t);
      add_box(b, 1, tx, 1.75, z, 1.3, 1.35, hd, t.slot, {.grid = true});
      add_box(b, 0, tx, 0.2, z, 1.1, 0.2, hd - 0.4, S::concreteDark);
      add_box(b, 0, tx + 1.7, 0.35, z + hd * 0.3, 0.45, 0.35, 1.2, S::timber);
      if (b.D.u("trailerCar", i) < 0.5) vehicle(b, {VehicleKind::car, x + 2.4, z - hd * 0.3, 0, 1000 + i});
      else if (b.D.u("trailerTree", i) < 0.6) add_plant(b, b.D.u("trailerTreeKind", i) < 0.7 ? PlantKind::tree : PlantKind::bush, x + 2.4, 0, z - hd * 0.3, 0.7, std::floor(b.D.u("trailerSeed", i) * 1e6));
    }
  }
}

}  // namespace

void vehicle(Build& b, const VehiclePlacement& v) {
  const VehicleKind kind = v.kind;
  const double x = v.x, z = v.z, turn = v.turn, i = v.i, y = v.y;
  const double c = std::fabs(dcos(turn)), s = std::fabs(dsin(turn));
  const BoxOptions o{.turn = turn};
  const double lw = kind == VehicleKind::truck ? 1.25 : kind == VehicleKind::bus ? 1.3 : kind == VehicleKind::ambulance ? 1.05 : kind == VehicleKind::car ? 1.35 : 0.9;
  const double ld = kind == VehicleKind::truck ? 7.5 : kind == VehicleKind::bus ? 6 : kind == VehicleKind::ambulance ? 2.9 : kind == VehicleKind::car ? 2.8 : 2.2;
  const double ew = lw * c + ld * s, ed = lw * s + ld * c;
  const Site site = b.site;
  if (std::fabs(x - site.x) + ew > site.hw + 0.01 || std::fabs(z - site.z) + ed > site.hd + 0.01) return;
  if (kind == VehicleKind::car) {
    const auto w = to_world(b, x, y, z);
    b.out.vehicles.push_back({b.key + ":car:" + num(i) + ":" + num(x) + ":" + num(z), w[0], w[1], w[2], b.frame.yaw + turn, 1.35, 2.8});
    return;
  }
  const AnySlot slot = v.paint ? *v.paint : pick_slot(b.D, "paint", kPaints, S::metal, i);
  double hw = 0.9, hd = 2.2, h = 1.45;
  if (kind == VehicleKind::truck) {
    hw = 1.25;
    hd = 7.5;
    h = 3.9;
    const double ax = dsin(turn), az = dcos(turn);
    add_box(b, 1, x + ax * 5.6, y + 1.5, z + az * 5.6, 1.2, 1.3, 1.3, slot, o);
    add_box(b, 0, x + ax * 6.95, y + 2.1, z + az * 6.95, 1.1, 0.5, 0.06, S::darkGlass, o);
    add_box(b, 1, x - ax * 1.4, y + 2.25, z - az * 1.4, 1.25, 1.65, 5.9, pick_slot(b.D, "trailer", {{S::trim, 3}, {S::corrugated, 3}, {S::metal, 2}, {S::redBrick, 1}, {S::glassBlue, 1}}, S::trim, i), o);
  } else if (kind == VehicleKind::bus) {
    hw = 1.3;
    hd = 6;
    h = 3.2;
    add_box(b, 1, x, y + 1.7, z, 1.3, 1.4, 6, v.paint ? *v.paint : pick_slot(b.D, "busPaint", {{S::buffBrick, 3}, {S::trim, 2}, {S::glassBlue, 1}, {S::glassGreen, 1}}, S::trim, i), o);
    add_box(b, 0, x, y + 2.25, z, 1.34, 0.5, 5.4, S::darkGlass, o);
  } else {
    const AnySlot body = kind == VehicleKind::patrol || kind == VehicleKind::ambulance ? S::trim : slot;
    const bool big = kind == VehicleKind::ambulance;
    if (big) {
      hw = 1.05;
      hd = 2.9;
      h = 2.6;
    }
    add_box(b, 1, x, y + (big ? 1.35 : 0.58), z, hw, big ? 1.1 : 0.36, hd, body, o);
    if (!big) add_box(b, 0, x, y + 1.18, z, 0.8, 0.26, 1.15, S::darkGlass, o);
    if (kind == VehicleKind::patrol || big) {
      const double top = big ? 2.55 : 1.48, ax = dcos(turn) * 0.32, az = -dsin(turn) * 0.32;
      add_box(b, 0, x - ax, y + top, z - az, 0.3, 0.07, 0.14, S::beacon, o);
      add_box(b, 0, x + ax, y + top, z + az, 0.3, 0.07, 0.14, S::led, o);
    }
    if (kind == VehicleKind::patrol) add_box(b, 0, x, y + 0.62, z, 0.92, 0.12, 1.4, S::darkGlass, o);
  }
  if (y < 0.01) solid(b, x, z, hw * c + hd * s, hw * s + hd * c, h, slot);
}

void mast(Build& b, const LotMast& m) {
  add_box(b, 1, m.x, m.h / 2, m.z, 0.14, m.h / 2, 0.14, S::metal);
  add_box(b, 1, m.x, m.h + 0.1, m.z, 0.9, 0.12, 0.35, m.head);
  const auto w = to_world(b, m.x, 0, m.z);
  b.out.lights.push_back({w[0], w[2], 18});
}

double parking_rows(Build& b, const ParkingRows& p) {
  const double x0 = p.x0, x1 = p.x1, z0 = p.z0, z1 = p.z1;
  if (x1 - x0 < 19.2 || z1 - z0 < 11.6) return 0;
  add_box(b, 1, (x0 + x1) / 2, 0.03, (z0 + z1) / 2, (x1 - x0) / 2, 0.03, (z1 - z0) / 2, S::roof);
  const double mid = (x0 + x1) / 2, rows = std::floor((z1 - z0) / 11.6);
  const double cols = std::floor(((x1 - x0) / 2 - 6.4) / 3.2);
  for (double r = 0; r < rows; r += 1) {
    const double z = z0 + r * 11.6 + 2.8, aisle_z = z + 5.8;
    for (double side : {-1.0, 1.0}) {
      for (double k = 0; k < cols; k += 1) {
        const double x = mid + side * (4.8 + k * 3.2), i = r * 128 + (side > 0 ? 64 : 0) + k;
        const auto w = to_world(b, x, 0.06, z);
        ParkingBay bay;
        static_cast<ParkedVehicle&>(bay) = {b.key + ":bay:" + num(b.frame.y) + ":" + num(i), w[0], w[1], w[2], b.frame.yaw + kPi, 1.45, 2.8};
        bay.occupied = b.D.u("bayTaken", i) < p.fill;
        bay.route = route_of(b, {{mid, b.frame.hd + 1}, {mid, aisle_z}, {x, aisle_z}, {x, z}});
        b.out.parking.push_back(std::move(bay));
        for (double edge : {-1.0, 1.0}) add_box(b, 0, x + edge * 1.6, 0.075, z, 0.05, 0.015, 2.8, S::trim);
        add_box(b, 0, x, 0.075, z - 2.8, 1.6, 0.015, 0.05, S::trim);
      }
    }
  }
  if (p.lamps) {
    for (double x : {x0 + 0.2, x1 - 0.2}) mast(b, {x, z0 + 0.2, 9});
  }
  return rows;
}

bool business_op(Build& b, const MassOp& op) {
  switch (op.op) {
    case MassKind::houseGarage: house_garage(b, op); return true;
    case MassKind::showroom: showroom(b); return true;
    case MassKind::bigbox: bigbox(b, op); return true;
    case MassKind::drivethru: drivethru(b); return true;
    case MassKind::bays: bays(b, op); return true;
    case MassKind::carwash: carwash(b); return true;
    case MassKind::parking: parking(b); return true;
    case MassKind::forecourt: forecourt(b, op); return true;
    case MassKind::trailers: trailers(b); return true;
    default: return false;
  }
}

}  // namespace keel::arch
