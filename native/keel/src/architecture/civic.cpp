// civic.ts: what a city runs on besides its shops.
#include <array>
#include <string>

#include "build.hpp"
#include "keel/colour.hpp"

namespace keel::arch {
namespace {

using Corner = std::array<double, 2>;
constexpr std::array<Corner, 4> kCorners{{{-1, -1}, {1, -1}, {-1, 1}, {1, 1}}};

double snap(const Build& b, double h) { return js::max(b.storey, js_round(h / b.storey) * b.storey); }
constexpr double R2 = 0.7071067811865476;
constexpr std::array<Corner, 8> kOct{{{1, 0}, {R2, R2}, {0, 1}, {-R2, R2}, {-1, 0}, {-R2, -R2}, {0, -1}, {R2, -R2}}};

void solid(Build& b, double x, double z, double hw, double hd, double y1, AnySlot slot = S::metal) { b.out.masses.push_back(thing({x, z, hw, hd, 0, y1, slot})); }

void gable_x(Build& b, double x, double z, double hw, double hd, double y, double rise, AnySlot slot) {
  for (double side : {1.0, -1.0}) add_box(b, 1, x, y + rise / 2, z + (side * hd) / 2, hw, rise / 2, hd / 2, slot, {.wedge = true, .turn = side > 0 ? 0 : kPi});
}
void gable_z(Build& b, double x, double z, double hw, double hd, double y, double rise, AnySlot slot) {
  for (double side : {1.0, -1.0}) add_box(b, 1, x + (side * hw) / 2, y + rise / 2, z, hd, rise / 2, hw / 2, slot, {.wedge = true, .turn = (side * kPi) / 2});
}

void field(Build& b, double x0, double x1, double z0, double z1) {
  const double x = (x0 + x1) / 2, z = (z0 + z1) / 2, hw = (x1 - x0) / 2, hd = (z1 - z0) / 2;
  if (hw < 6 || hd < 5) return;
  for (double sz : {-1.0, 1.0}) add_box(b, 1, x, 0.05, z + sz * (hd - 0.8), hw, 0.05, 0.8, S::redBrick);
  for (double sx : {-1.0, 1.0}) add_box(b, 1, x + sx * (hw - 0.8), 0.05, z, 0.8, 0.05, hd - 1.6, S::redBrick);
  add_box(b, 2, x, 0.04, z, hw - 1.6, 0.04, hd - 1.6, S::grass);
  add_box(b, 0, x, 0.09, z, 0.06, 0.01, hd - 2.2, S::trim);
  for (double sx : {-1.0, 1.0}) {
    const double gx = x + sx * (hw - 2.4);
    for (double sz : {-1.0, 1.0}) add_box(b, 0, gx, 1.1, z + sz * 1.8, 0.06, 1.1, 0.06, S::trim);
    add_box(b, 0, gx, 2.2, z, 0.06, 0.06, 1.86, S::trim);
  }
}

void campus(Build& b, const MassOp& op) {
  const Site s = b.site;
  const double h = b.height;
  if (op.kind == "school") {
    const double d = clamp(s.hd * 0.26, 5, 9), back_front = s.z - s.hd + 2 * d;
    add_mass(b, {s.x, s.z - s.hd + d, js::max(4, s.hw - 1), d, 0, h, b.wall});
    const double side = b.D.u("wing") < 0.5 ? -1 : 1, end = s.z - s.hd * 0.05;
    if (end - back_front > 4 && s.hw > 10) add_mass(b, {s.x + side * (s.hw - 1 - d * 0.8), (back_front + end) / 2, d * 0.8, (end - back_front) / 2, 0, h, b.wall});
    add_box(b, 1, s.x - side * s.hw * 0.3, 3.4, back_front + 1.5, 3, 0.2, 1.5, S::trim);
    const double fz0 = js::max(back_front, end) + 2, fz1 = s.z + s.hd - 1.2;
    field(b, s.x - s.hw + 1, s.x + s.hw - 1, fz0, fz1);
    if (fz1 - fz0 > 14) {
      for (double sx : {-1.0, 1.0}) mast(b, {s.x + sx * (s.hw - 0.5), (fz0 + fz1) / 2, 12, S::led});
    }
    if (s.hw > 12 && end - back_front > 14) vehicle(b, {VehicleKind::bus, s.x - side * (s.hw - 2), (back_front + end) / 2, 0, 1, 0, S::buffBrick});
    return;
  }
  const double d = clamp(js::min(s.hw, s.hd) * 0.22, 5, 10), side = snap(b, h * 0.8);
  std::vector<std::array<double, 5>> bars{{s.x, s.z - s.hd + d, s.hw, d, h}, {s.x - s.hw + d, s.z, d, s.hd - 2 * d, side}, {s.x + s.hw - d, s.z, d, s.hd - 2 * d, side}};
  const double gate = js::min(5, s.hw * 0.25), fw = (s.hw - gate) / 2;
  if (fw > 3) {
    for (double sx : {-1.0, 1.0}) bars.push_back({s.x + sx * (gate + fw), s.z + s.hd - d, fw, d, side});
  }
  for (const auto& bar : bars) {
    const double x = bar[0], z = bar[1], hw = bar[2], hd = bar[3], top = bar[4];
    if (hw < 2 || hd < 2) continue;
    add_mass(b, {x, z, hw, hd, 0, top, b.wall});
    const double rise = js::min(hw, hd) * 0.6;
    if (hw >= hd) gable_x(b, x, z, hw + 0.3, hd + 0.3, top, rise, S::roof);
    else gable_z(b, x, z, hw + 0.3, hd + 0.3, top, rise, S::roof);
  }
  const double ix = s.hw - 2 * d, iz = s.hd - 2 * d;
  if (ix > 2 && iz > 2) {
    add_box(b, 2, s.x, 0.04, s.z, ix, 0.04, iz, S::grass);
    add_box(b, 1, s.x, 0.09, s.z, 1, 0.02, iz, S::gravel);
    add_box(b, 1, s.x, 0.09, s.z, ix, 0.02, 1, S::gravel);
    for (const Corner& q : kCorners) {
      if (ix > 5 && iz > 5) add_plant(b, PlantKind::tree, s.x + q[0] * ix * 0.55, 0, s.z + q[1] * iz * 0.55, 0.9, std::floor(b.D.u("quadTree", q[0] * 3 + q[1]) * 1e6));
    }
  }
  const double tz = s.z - s.hd + d, tw = 2.6, th = h + within(b.D, "clockH", {10, 18});
  add_box(b, 2, s.x, th / 2, tz, tw, th / 2, tw, b.wall, {.grid = true});
  add_box(b, 1, s.x, th - 2, tz, tw + 0.1, 1.3, 1.3, S::backlit);
  add_box(b, 1, s.x, th - 2, tz, 1.3, 1.3, tw + 0.1, S::backlit);
  gable_x(b, s.x, tz, tw + 0.3, tw + 0.3, th, 3.5, S::roof);
  gable_z(b, s.x, tz, tw + 0.3, tw + 0.3, th, 3.5, S::roof);
}

void hall(Build& b, const MassOp& op) {
  const Site s = b.site;
  const double hw = clamp(s.hw - 3, 5, 20), hd = clamp(s.hd - 7, 5, 16), z0 = s.z - s.hd + hd + 1, front = z0 + hd, h = b.height;
  add_mass(b, {s.x, z0, hw, hd, 0, h, b.wall});
  add_box(b, 1, s.x, h + 0.4, z0, hw + 0.4, 0.4, hd + 0.4, S::trim);
  const double pw = js::min(hw * 0.65, 11);
  for (int k = 0; k < 3; k += 1) {
    const double d = 1.8 - k * 0.45;
    add_box(b, 1, s.x, 0.15 + k * 0.3, front + d, pw + 1 - k * 0.3, 0.15, d, S::limestone);
  }
  const double col_h = js::min(h - 1, 11), n = clamp(js_round(pw / 2), 4, 10);
  for (double k = 0; k < n; k += 1) {
    const double x = s.x - pw + (2 * pw * (k + 0.5)) / n;
    add_capsule(b, 1, {x, 0.9, front + 2.4}, {x, col_h, front + 2.4}, 0.42, S::limestone);
  }
  add_box(b, 1, s.x, col_h + 0.55, front + 1.5, pw + 0.5, 0.55, 1.5, S::limestone);
  gable_z(b, s.x, front + 1.5, pw + 0.5, 1.5, col_h + 1.1, js::min(4, pw * 0.3), S::limestone);
  if (pick(b.D, "hallTop", op.tops) == std::optional<std::string>("clock")) {
    const double tw = js::min(3, hw * 0.3), th = h + within(b.D, "towerH", {8, 14});
    add_box(b, 1, s.x, (h + th) / 2, z0, tw, (th - h) / 2, tw, b.wall, {.grid = true});
    add_box(b, 1, s.x, th - 2, z0, tw + 0.1, 1.2, 1.2, S::backlit);
    add_box(b, 1, s.x, th - 2, z0, 1.2, 1.2, tw + 0.1, S::backlit);
    add_capsule(b, 1, {s.x, th, z0}, {s.x, th + within(b.D, "clockSpire", {4, 9}), z0}, 0.5, S::roof);
    return;
  }
  const double r = js::min(hw, hd) * 0.42;
  add_box(b, 1, s.x, h + 1.6, z0, r * 0.9, 1.6, r * 0.9, b.wall);
  add_capsule(b, 1, {s.x, h + 3.2, z0}, {s.x, h + 3.3, z0}, r, pick_slot(b.D, "domeSlot", {{S::glassGreen, 2}, {S::metal, 1}, {S::limestone, 1}}, S::metal));
  add_box(b, 1, s.x, h + 3.2 + r + 0.9, z0, 0.6, 0.9, 0.6, b.derelict ? S::limestone : S::backlit);
}

void stadium(Build& b) {
  const Site s = b.site;
  const double sw = clamp(js::min(s.hw, s.hd) * 0.3, 8, 18), H = clamp(b.height, 12, 26);
  const std::array<std::array<double, 5>, 4> ends{{{s.x, s.z - s.hd + sw / 2, s.hw, sw / 2, 0},
                                                   {s.x, s.z + s.hd - sw / 2, s.hw, sw / 2, kPi},
                                                   {s.x + s.hw - sw / 2, s.z, sw / 2, s.hd - sw, -kPi / 2},
                                                   {s.x - s.hw + sw / 2, s.z, sw / 2, s.hd - sw, kPi / 2}}};
  for (std::size_t k = 0; k < 4; ++k) {
    const double x = ends[k][0], z = ends[k][1], hw = ends[k][2], hd = ends[k][3], turn = ends[k][4];
    solid(b, x, z, hw, hd, H, b.wall);
    const bool along = k < 2;
    add_box(b, 2, x, H / 2, z, along ? hw : hd, H / 2, along ? hd : hw, S::concreteLight, {.wedge = true, .lo = 0.12, .turn = turn});
    const double ox = along ? 0 : sign(x - s.x) * (hw - 0.3), oz = along ? sign(z - s.z) * (hd - 0.3) : 0;
    add_box(b, 2, x + ox, H / 2, z + oz, along ? hw : 0.3, H / 2, along ? 0.3 : hd, b.wall, {.grid = true});
    if (!b.derelict) add_box(b, 1, x + ox * 1.02, H - 0.3, z + oz * 1.02, along ? hw : 0.1, 0.15, along ? 0.1 : hd, b.neon);
    if (along) add_box(b, 1, x, H + 1.6, z + sign(z - s.z) * sw * 0.15, hw, 0.15, sw * 0.4, S::metal);
  }
  add_box(b, 2, s.x, 0.05, s.z, s.hw - sw, 0.05, s.hd - sw, S::grass);
  add_box(b, 0, s.x, 0.11, s.z, 0.08, 0.01, s.hd - sw - 1, S::trim);
  add_box(b, 0, s.x, 0.11, s.z, s.hw - sw - 1, 0.01, 0.08, S::trim);
  const double top = H + within(b.D, "lightTowers", {14, 22});
  for (const Corner& q : kCorners) {
    const double sx = q[0], sz = q[1];
    const double x = s.x + sx * (s.hw - 1.2), z = s.z + sz * (s.hd - 1.2), turn = sz > 0 ? (sx > 0 ? -0.75 : 0.75) * kPi : (sx > 0 ? -0.25 : 0.25) * kPi;
    add_box(b, 1, x, top / 2, z, 0.45, top / 2, 0.45, S::metal);
    add_box(b, 1, x, top + 1, z, 2.6, 1.4, 0.3, b.derelict ? S::metal : S::led, {.turn = turn});
    if (!b.derelict) {
      const auto w = to_world(b, s.x + sx * s.hw * 0.4, 0, s.z + sz * s.hd * 0.4);
      b.out.lights.push_back({w[0], w[2], 40});
    }
  }
}

void cemetery(Build& b) {
  const Site s = b.site;
  const double ch_hw = js::min(3.5, s.hw * 0.3), ch_hd = js::min(5, s.hd * 0.2), cz = s.z - s.hd + ch_hd + 1.5, h = 6.5;
  add_mass(b, {s.x, cz, ch_hw, ch_hd, 0, h, b.wall});
  gable_z(b, s.x, cz, ch_hw + 0.3, ch_hd + 0.3, h, ch_hw * 0.9, S::roof);
  add_box(b, 1, s.x, h + 3, cz + ch_hd - 1, 0.8, 3, 0.8, b.wall);
  add_capsule(b, 1, {s.x, h + 6, cz + ch_hd - 1}, {s.x, h + 9, cz + ch_hd - 1}, 0.35, S::roof);
  add_box(b, 2, s.x, 0.04, s.z, s.hw, 0.04, s.hd, S::grass);
  add_box(b, 1, s.x, 0.09, (cz + ch_hd + s.z + s.hd) / 2, 0.9, 0.02, (s.z + s.hd - cz - ch_hd) / 2, S::gravel);
  const double wh = 1.7;
  const AnySlot wall = b.wall == S::stoneArched ? S::limestone : b.wall;
  std::vector<std::array<double, 4>> walls{{s.x, s.z - s.hd + 0.2, s.hw, 0.2}, {s.x - s.hw + 0.2, s.z, 0.2, s.hd}, {s.x + s.hw - 0.2, s.z, 0.2, s.hd}};
  const double gw = (s.hw - 2) / 2;
  for (double sx : {-1.0, 1.0}) walls.push_back({s.x + sx * (2 + gw), s.z + s.hd - 0.2, gw, 0.2});
  for (const auto& w : walls) {
    solid(b, w[0], w[1], w[2], w[3], wh, wall);
    add_box(b, 2, w[0], wh / 2, w[1], w[2], wh / 2, w[3], wall);
  }
  double n = 0;
  for (double r = 0; n < 180; r += 1) {
    const double z = cz + ch_hd + 2 + r * 2.8;
    if (z > s.z + s.hd - 1.5) break;
    for (double c = 0;; c += 1) {
      const double x = s.x - s.hw + 1.4 + c * 2.2;
      if (x > s.x + s.hw - 1.2) break;
      if (std::fabs(x - s.x) < 1.8 || b.D.u("grave", r * 64 + c) < 0.2) continue;
      const double i = r * 64 + c, kind = b.D.u("stone", i);
      const AnySlot slot = pick_slot(b.D, "stoneSlot", {{S::limestone, 3}, {S::concreteLight, 2}, {S::concreteDark, 1}}, S::limestone, i);
      if (kind < 0.12) {
        add_box(b, 0, x, 0.6, z, 0.07, 0.6, 0.07, slot);
        add_box(b, 0, x, 0.85, z, 0.32, 0.07, 0.07, slot);
      } else if (kind < 0.16) add_box(b, 0, x, 0.9, z, 0.2, 0.9, 0.2, slot);
      else add_box(b, 0, x, 0.42, z, 0.32, 0.42, 0.08, slot);
      n += 1;
    }
  }
  for (double k = 0;; k += 1) {
    const double z = cz + ch_hd + 3 + k * 7;
    if (z > s.z + s.hd - 3) break;
    for (double sx : {-1.0, 1.0}) add_plant(b, PlantKind::conifer, s.x + sx * 1.6, 0, z, 0.75, std::floor(b.D.u("cypress", k * 2 + (sx + 1) / 2) * 1e6));
  }
}

void station(Build& b) {
  const Site s = b.site;
  const double bh = clamp(s.hd * 0.28, 4, 8), bw = js::max(4, js::min(s.hw - 2, 18)), h = b.height, bz = s.z + s.hd - bh - 1;
  add_mass(b, {s.x, bz, bw, bh, 0, h, b.wall});
  const double gw = js::min(5, bw * 0.35);
  add_mass(b, {s.x, bz + 0.8, gw, bh - 0.2, 0, h + 3, S::glassBlue});
  if (!b.derelict) {
    add_box(b, 1, s.x, h + 1.8, bz + bh + 0.9, 1.2, 1.2, 0.1, S::backlit);
    add_box(b, 1, s.x, h - 0.6, bz + bh + 0.3, js::min(bw * 0.6, 9), 0.5, 0.1, b.neon);
  }
  const double pz = bz - bh - 3, tz = pz - 2.5 - 2.2;
  if (tz - 2 < s.z - s.hd) return;
  const double pw = s.hw - 0.5;
  solid(b, s.x, pz, pw, 2.5, 1, S::concreteLight);
  add_box(b, 2, s.x, 0.5, pz, pw, 0.5, 2.5, S::concreteLight);
  for (double x = -pw + 1; x <= pw - 1; x += 8) add_box(b, 1, s.x + x, 2.7, pz, 0.15, 1.7, 0.15, S::metal);
  add_box(b, 1, s.x, 4.5, pz - 0.3, pw, 0.15, 2.9, S::metal);
  if (!b.derelict) add_box(b, 1, s.x, 4.33, pz - 0.3, pw - 0.3, 0.03, 2.6, S::led);
  add_box(b, 1, s.x, 0.08, tz, s.hw, 0.08, 1.8, S::gravel);
  for (double sz : {-1.0, 1.0}) add_box(b, 0, s.x, 0.2, tz + sz * 0.72, s.hw, 0.05, 0.05, S::metal);
  if (b.D.u("trainIn") < 0.65) {
    const double n = std::floor((2 * s.hw - 1) / 13.2);
    const AnySlot paint = pick_slot(b.D, "livery", {{S::trim, 2}, {S::glassBlue, 1}, {S::metal, 2}, {S::redBrick, 1}}, S::metal);
    for (double k = 0; k < n; k += 1) {
      const double x = s.x - s.hw + 0.5 + 13.2 * (k + 0.5);
      solid(b, x, tz, 6.4, 1.45, 4, paint);
      add_box(b, 1, x, 2.2, tz, 6.4, 1.8, 1.45, paint);
      add_box(b, 0, x, 2.7, tz, 6.1, 0.55, 1.5, S::darkGlass);
    }
  }
  if (!b.derelict) mast(b, {s.x + s.hw - 0.5, pz, 8, S::led});
}

void containers(Build& b) {
  const Site s = b.site;
  add_box(b, 1, s.x, 0.03, s.z, s.hw, 0.03, s.hd, S::roof);
  const double x0 = s.x - s.hw + 2.6, x1 = s.x + s.hw - 2.6, z0 = s.z - s.hd + 1, z1 = s.z + s.hd - 7;
  const double cols = js::max(0, std::floor((x1 - x0) / 2.6)), rows = js::max(0, std::floor((z1 - z0) / 6.8));
  const Weights<AnySlot> paint{{S::redBrick, 3}, {S::glassBlue, 2}, {S::glassGreen, 2}, {S::buffBrick, 2}, {S::corrugated, 2}, {S::trim, 2}, {S::concreteLight, 1}, {S::glassBronze, 1}};
  int stacks_n = 0;
  for (double r = 0; r < rows; r += 1) {
    for (double c = 0; c < cols; c += 1) {
      if (std::fmod(c, 5) == 4 || stacks_n >= 80) continue;
      const double i = r * 64 + c, u = b.D.u("stack", i);
      if (u < 0.15) continue;
      const double tiers = 1 + std::floor(b.D.u("tiers", i) * (u < 0.5 ? 2 : 4)), x = x0 + 2.6 * (c + 0.5), z = z0 + 6.8 * (r + 0.5);
      for (double t = 0; t < tiers; t += 1) add_box(b, t == 0 ? 2 : 1, x, 1.3 + 2.6 * t, z, 1.22, 1.3, 3.05, pick_slot(b.D, "box", paint, S::corrugated, i * 8 + t));
      solid(b, x, z, 1.22, 3.05, 2.6 * tiers, S::corrugated);
      stacks_n += 1;
    }
  }
  const double n = rows > 1 ? 1 + count(b.D, "cranes", {0, 1}) : 0, H = within(b.D, "craneH", {17, 23}), span = s.hw - 1;
  for (double k = 0; k < n; k += 1) {
    const double z = z0 + (z1 - z0) * (n == 1 ? 0.5 : k != 0 ? 0.72 : 0.28);
    for (double sx : {-1.0, 1.0}) {
      for (double sz : {-1.0, 1.0}) {
        add_box(b, 1, s.x + sx * span, H / 2, z + sz * 3.4, 0.4, H / 2, 0.4, S::buffBrick);
        solid(b, s.x + sx * span, z + sz * 3.4, 0.4, 0.4, H, S::buffBrick);
      }
    }
    for (double sz : {-1.0, 1.0}) add_box(b, 1, s.x, H, z + sz * 3.4, span + 0.4, 0.6, 0.45, S::buffBrick);
    for (double sx : {-1.0, 1.0}) add_box(b, 1, s.x + sx * span, H, z, 0.45, 0.6, 3.4, S::buffBrick);
    const double tx = s.x + b.D.flat("trolley", k) * (span - 3);
    add_box(b, 1, tx, H - 1, z, 1.6, 0.7, 3.2, S::metal);
    add_box(b, 0, tx, H * 0.6, z, 0.05, H * 0.35, 0.05, S::metal);
    if (!b.derelict) add_box(b, 0, tx, H + 0.9, z, 0.3, 0.3, 0.3, S::beacon);
  }
  for (double k = 0; k < count(b.D, "trucks", {0, 2}); k += 1) {
    const double x = s.x - s.hw + 8.5 + k * 16.5;
    if (x + 8 < s.x + s.hw) vehicle(b, {VehicleKind::truck, x, s.z + s.hd - 3.4, kPi / 2, 1200 + k});
  }
  if (!b.derelict) {
    for (double sx : {-1.0, 1.0}) mast(b, {s.x + sx * (s.hw - 0.5), s.z + s.hd - 6, 14});
  }
}

void substation(Build& b) {
  const Site s = b.site;
  const double hx = s.x + (b.D.u("hut") < 0.5 ? -1 : 1) * (s.hw - 3.5), hz = s.z + s.hd - 3.4;
  add_mass(b, {hx, hz, 2.8, 2.2, 0, 3.4, b.wall});
  add_box(b, 1, s.x, 0.04, s.z, s.hw, 0.04, s.hd, S::gravel);
  const double fh = 2.4;
  for (const auto& q : std::array<std::array<double, 4>, 4>{{{s.x, s.z - s.hd + 0.05, s.hw, 0.05}, {s.x, s.z + s.hd - 0.05, s.hw, 0.05}, {s.x - s.hw + 0.05, s.z, 0.05, s.hd}, {s.x + s.hw - 0.05, s.z, 0.05, s.hd}}}) {
    solid(b, q[0], q[1], q[2], q[3], fh);
    add_box(b, 1, q[0], fh / 2, q[1], q[2], fh / 2, q[3], S::metal);
  }
  const double n = clamp(std::floor((2 * s.hw - 4) / 5), 1, 4) - count(b.D, "fewer", {0, 1}), tz = s.z + (s.hd > 12 ? 1 : 0);
  for (double k = 0; k < js::max(1, n); k += 1) {
    const double x = s.x - s.hw + 2.5 + (2 * s.hw - 5) * (k + 0.5) / js::max(1, n);
    solid(b, x, tz, 1.4, 1.8, 2.6, S::concreteDark);
    add_box(b, 2, x, 1.3, tz, 1.4, 1.3, 1.8, S::concreteDark);
    for (double sx : {-1.0, 1.0}) add_box(b, 0, x + sx * 1.55, 1.2, tz, 0.15, 1, 1.4, S::metal);
    for (double j = -1; j <= 1; j += 1) add_capsule(b, 0, {x + j * 0.8, 2.6, tz}, {x + j * 0.8, 3.6, tz}, 0.14, S::trim);
  }
  const double gs = js::min(s.hw - 1.5, 9), H = 11;
  const std::array<Corner, 2> gantries{{{0, s.z - s.hd + 2.5}, {1, s.z - s.hd * 0.25}}};
  for (const Corner& q : gantries) {
    const double g = q[0], gz = q[1];
    if (g == 1 && gz - (s.z - s.hd + 2.5) < 5) continue;
    for (double sx : {-1.0, 1.0}) {
      add_box(b, 1, s.x + sx * gs, H / 2, gz, 0.3, H / 2, 0.3, S::metal);
      solid(b, s.x + sx * gs, gz, 0.3, 0.3, H);
    }
    add_box(b, 1, s.x, H, gz, gs + 0.3, 0.3, 0.3, S::metal);
    for (double j = -1; j <= 1; j += 1) {
      const double x = s.x + (j * gs) / 2;
      add_capsule(b, 0, {x, H - 1.4, gz}, {x, H - 0.3, gz}, 0.16, S::trim);
      if (g == 0) {
        const auto w = to_world(b, x, H - 1.4, gz);
        b.out.anchors.push_back({w[0], w[1], w[2]});
      }
    }
  }
  if (!b.derelict) mast(b, {hx, hz - 3.4, 7});
}

void water_tower(Build& b) {
  const Site s = b.site;
  const double H = within(b.D, "towerH", {22, 32}), R = js::min(within(b.D, "tankR", {4.5, 6.5}), s.hw - 0.5, s.hd - 0.5), leg = js::min(R * 0.7, 4);
  add_box(b, 2, s.x, 0.04, s.z, s.hw, 0.04, s.hd, S::grass);
  const AnySlot slot = pick_slot(b.D, "tank", {{S::concreteLight, 2}, {S::trim, 2}, {S::glassBlue, 1}, {S::siding, 1}}, S::trim);
  for (const Corner& q : kCorners) {
    solid(b, s.x + q[0] * leg, s.z + q[1] * leg, 0.3, 0.3, H, S::metal);
    add_box(b, 2, s.x + q[0] * leg, H / 2, s.z + q[1] * leg, 0.25, H / 2, 0.25, S::metal);
  }
  for (double y : {H * 0.35, H * 0.7}) {
    for (double sz : {-1.0, 1.0}) add_box(b, 0, s.x, y, s.z + sz * leg, leg, 0.08, 0.08, S::metal);
    for (double sx : {-1.0, 1.0}) add_box(b, 0, s.x + sx * leg, y, s.z, 0.08, 0.08, leg, S::metal);
  }
  add_capsule(b, 1, {s.x, 0, s.z}, {s.x, H, s.z}, 0.7, slot);
  add_capsule(b, 2, {s.x, H + R * 0.55, s.z}, {s.x, H + R * 0.75, s.z}, R, slot);
  for (double sz : {-1.0, 1.0}) add_box(b, 0, s.x, H + 0.3, s.z + sz * (R + 0.4), R + 0.4, 0.06, 0.06, S::metal);
  for (double sx : {-1.0, 1.0}) add_box(b, 0, s.x + sx * (R + 0.4), H + 0.3, s.z, 0.06, 0.06, R + 0.4, S::metal);
  if (!b.derelict) {
    add_box(b, 1, s.x, H + R * 0.75 + R + 0.4, s.z, 0.3, 0.3, 0.3, S::beacon);
    add_box(b, 1, s.x, H + R * 0.65, s.z + R + 0.05, R * 0.55, 0.6, 0.05, b.neon);
  }
}

void tanks(Build& b, const MassOp& op) {
  const Site s = b.site;
  if (op.kind == "gasometer") {
    const double R = clamp(js::min(s.hw, s.hd) - 2, 5, 18), H = clamp(R * 1.8, 16, 40);
    const AnySlot slot = pick_slot(b.D, "holder", {{S::metal, 2}, {S::concreteDark, 1}, {S::glassGreen, 1}}, S::metal);
    solid(b, s.x, s.z, R * 0.9, R * 0.9, H, slot);
    add_capsule(b, 2, {s.x, R * 0.35, s.z}, {s.x, H * within(b.D, "full", {0.55, 1}) - R * 0.4, s.z}, R * 0.92, slot);
    const double rr = R + 0.4;
    for (const Corner& q : kOct) add_box(b, 1, s.x + q[0] * rr, (H + 2) / 2, s.z + q[1] * rr, 0.3, (H + 2) / 2, 0.3, S::metal);
    for (double y : {H * 0.35, H * 0.7, H + 1.6}) {
      for (std::size_t k = 0; k < 8; ++k) {
        const Corner& a = kOct[k];
        const Corner& e = kOct[(k + 1) % 8];
        add_capsule(b, 1, {s.x + a[0] * rr, y, s.z + a[1] * rr}, {s.x + e[0] * rr, y, s.z + e[1] * rr}, 0.18, S::metal);
      }
    }
    return;
  }
  const double R = clamp(js::min(s.hw, s.hd) * 0.28, 3, 7), cols = js::max(1, std::floor((2 * s.hw - 2) / (2 * R + 3))), rows = js::max(1, std::floor((2 * s.hd - 2) / (2 * R + 3)));
  const double pw = (2 * s.hw) / cols, ph = (2 * s.hd) / rows;
  for (double r = 0; r < rows; r += 1) {
    for (double c = 0; c < cols; c += 1) {
      const double i = r * 16 + c, x = s.x - s.hw + pw * (c + 0.5), z = s.z - s.hd + ph * (r + 0.5), h = within(b.D, "tankH", {R * 1.2, R * 2.6}, i);
      const AnySlot slot = pick_slot(b.D, "tankSlot", {{S::trim, 3}, {S::concreteLight, 2}, {S::metal, 2}}, S::trim, i);
      solid(b, x, z, R * 0.85, R * 0.85, h, slot);
      add_capsule(b, 2, {x, R * 0.35, z}, {x, h - R * 0.6, z}, R, slot);
      if (c + 1 < cols) add_box(b, 0, x + pw / 2, 1.4, z, pw / 2 - R, 0.15, 0.15, S::metal);
    }
  }
  for (const auto& q : std::array<std::array<double, 4>, 4>{{{s.x, s.z - s.hd + 0.2, s.hw, 0.2}, {s.x, s.z + s.hd - 0.2, s.hw, 0.2}, {s.x - s.hw + 0.2, s.z, 0.2, s.hd}, {s.x + s.hw - 0.2, s.z, 0.2, s.hd}}}) add_box(b, 1, q[0], 0.5, q[1], q[2], 0.5, q[3], S::concreteDark);
}

void stacks(Build& b, const MassOp& op) {
  if (b.out.masses.empty()) return;
  const Mass m = b.out.masses[0];
  const double n = count(b.D, "stacks", op.count);
  for (double k = 0; k < n; k += 1) {
    const double x = m.x + clamp((k - (n - 1) / 2) * 4.5, -(m.hw - 2), m.hw - 2), z = m.z - m.hd + 2.5, r = within(b.D, "stackR", {0.9, 1.6}, k);
    const double top = m.y1 + within(b.D, "stackH", {14, 34}, k);
    const AnySlot slot = pick_slot(b.D, "stackSlot", {{S::redBrick, 3}, {S::concreteLight, 2}, {S::concreteDark, 1}}, S::redBrick, k);
    add_capsule(b, 2, {x, m.y1, z}, {x, top, z}, r, slot);
    for (double y : {top - 2, top - 5}) add_capsule(b, 1, {x, y - 0.4, z}, {x, y + 0.4, z}, r * 1.1, slot == S::redBrick ? S::trim : S::redBrick);
    if (!b.derelict) add_box(b, 1, x, top + r + 0.3, z, 0.3, 0.3, 0.3, S::beacon);
  }
}

}  // namespace

bool civic_op(Build& b, const MassOp& op) {
  switch (op.op) {
    case MassKind::campus: campus(b, op); return true;
    case MassKind::hall: hall(b, op); return true;
    case MassKind::stadium: stadium(b); return true;
    case MassKind::cemetery: cemetery(b); return true;
    case MassKind::station: station(b); return true;
    case MassKind::containers: containers(b); return true;
    case MassKind::substation: substation(b); return true;
    case MassKind::waterTower: water_tower(b); return true;
    case MassKind::tanks: tanks(b, op); return true;
    case MassKind::stacks: stacks(b, op); return true;
    default: return false;
  }
}

}  // namespace keel::arch
