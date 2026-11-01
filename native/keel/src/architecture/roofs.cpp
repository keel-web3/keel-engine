// roofs.ts: what a building wears on top.
#include <array>
#include <string>

#include "build.hpp"
#include "keel/colour.hpp"

namespace keel::arch {
namespace {

void flat(Build& b, const Mass& m) {
  add_box(b, 2, m.x, m.y1 + 0.15, m.z, m.hw - 0.3, 0.15, m.hd - 0.3, S::roof);
  add_box(b, 1, m.x, m.y1 + 0.45, m.z + m.hd - 0.15, m.hw, 0.45, 0.15, S::trim);
  add_box(b, 1, m.x, m.y1 + 0.45, m.z - m.hd + 0.15, m.hw, 0.45, 0.15, S::trim);
}

std::array<double, 2> spot(const Build& b, const Mass& m, const std::string& tag, double i, double margin) {
  return {m.x + b.D.flat(tag + "X", i) * js::max(0, m.hw - margin), m.z + b.D.flat(tag + "Z", i) * js::max(0, m.hd - margin)};
}

}  // namespace

void roof(Build& b, const MassOp& op) {
  const Mass* top = top_mass(b);
  if (!top) return;
  const Mass m = *top;
  const std::string kind = pick(b.D, "roof", op.kinds).value_or("flat");
  if (kind == "gable") {
    gable(b, m.x, m.z, m.hw + 0.3, m.hd + 0.3, m.y1, js::min(m.hd, m.hw) * within(b.D, "pitch", {0.5, 0.8}), S::roof);
    Mass ridge = m;
    ridge.y0 = m.y1;
    ridge.y1 = m.y1 + 0.01;
    ridge.thing = false;
    b.out.masses.push_back(ridge);
    return;
  }
  if (kind == "sawtooth") {
    const double n = js::max(2, js_round(m.hd / 4)), d = m.hd / n;
    for (double k = 0; k < n; k += 1) add_box(b, 1, m.x, m.y1 + 1.2, m.z - m.hd + d * (2 * k + 1), m.hw, 1.2, d, S::corrugated, {.wedge = true, .turn = kPi});
    return;
  }
  flat(b, m);
}

void crown(Build& b, const MassOp& op) {
  const Mass* top = top_mass(b);
  if (!top) return;
  const Mass m = *top;
  const std::string kind = pick(b.D, "crown", op.kinds).value_or("flat");
  const double y = m.y1;
  const bool lit = !b.derelict;
  if (kind == "parapet") add_box(b, 2, m.x, y + 0.6, m.z, m.hw + 0.25, 0.6, m.hd + 0.25, S::trim);
  else if (kind == "stepped") {
    double hw = m.hw, hd = m.hd, at = y;
    const double steps = 2 + count(b.D, "steps", {0, 1});
    for (double t = 0; t < steps; t += 1) {
      hw *= 0.72;
      hd *= 0.72;
      const double h = b.storey * (1 + (t == 0 ? 1 : 0));
      add_box(b, 1, m.x, at + h / 2, m.z, hw, h / 2, hd, b.wall, {.grid = true});
      if (lit) add_box(b, 1, m.x, at + h - 0.1, m.z, hw + 0.05, 0.1, hd + 0.05, S::led);
      at += h;
    }
    add_capsule(b, 1, {m.x, at, m.z}, {m.x, at + within(b.D, "needle", {6, 16}), m.z}, 0.35, S::metal);
  } else if (kind == "spire") add_capsule(b, 1, {m.x, y, m.z}, {m.x, y + within(b.D, "spire", {14, 34}), m.z}, js::min(1.4, m.hw * 0.15), S::metal);
  else if (kind == "mast") {
    const double h = within(b.D, "mast", {12, 30});
    add_box(b, 1, m.x, y + 1.5, m.z, 2, 1.5, 2, S::concreteDark);
    add_box(b, 1, m.x, y + 3 + h / 2, m.z, 0.3, h / 2, 0.3, S::metal);
    add_box(b, 1, m.x, y + 3 + h + 0.4, m.z, 0.5, 0.4, 0.5, S::beacon);
  } else if (kind == "fins") {
    const double n = 3 + count(b.D, "fins", {0, 3}), h = within(b.D, "finH", {5, 12});
    for (double k = 0; k < n; k += 1) add_box(b, 1, m.x - m.hw + (2 * m.hw * (k + 0.5)) / n, y + h / 2, m.z + m.hd - 0.3, 0.25, h / 2, 0.25, lit ? S::led : S::metal);
    add_box(b, 1, m.x, y + 0.5, m.z, m.hw - 0.4, 0.5, m.hd - 0.4, S::roof);
  } else if (kind == "pyramid") {
    const double rise = js::min(m.hw, m.hd) * within(b.D, "pyramid", {0.6, 1.1});
    gable(b, m.x, m.z, m.hw, m.hd, y, rise, S::metal);
  } else if (kind == "helipad") {
    add_box(b, 1, m.x, y + 0.8, m.z, js::min(m.hw, 9), 0.2, js::min(m.hd, 9), S::concreteDark);
    if (lit) {
      for (double s : {-1.0, 1.0}) add_box(b, 1, m.x + s * (js::min(m.hw, 9) - 0.2), y + 1.05, m.z, 0.15, 0.08, js::min(m.hd, 9), S::led);
    }
    add_box(b, 0, m.x + m.hw - 0.6, y + 1.6, m.z + m.hd - 0.6, 0.3, 0.3, 0.3, S::beacon);
  } else if (kind == "slant") {
    const double rise = within(b.D, "slant", {6, 14});
    add_box(b, 1, m.x, y + rise / 2, m.z, m.hw, rise / 2, m.hd, b.wall, {.wedge = true});
  } else flat(b, m);
  if (kind != "flat" && kind != "slant" && kind != "pyramid") add_box(b, 2, m.x, y + 0.1, m.z, m.hw - 0.2, 0.1, m.hd - 0.2, S::roof);
}

void cornice(Build& b) {
  if (b.out.masses.empty()) return;
  const Mass m = b.out.masses[0];
  if (b.derelict && b.D.u("brokenCornice") < 0.5) return;
  add_box(b, 1, m.x, m.y1 - 0.3, m.z, m.hw + 0.45, 0.3, m.hd + 0.45, S::trim);
}

void bands(Build& b, const MassOp& op) {
  if (b.out.masses.empty()) return;
  const Mass m = b.out.masses[0];
  const double every = count(b.D, "bandEvery", op.every) * b.storey;
  int n = 0;
  for (double y = m.y0 + every; y < m.y1 - 1 && n < 4; y += every, n += 1) add_box(b, 1, m.x, y, m.z, m.hw + 0.15, 0.18, m.hd + 0.15, S::trim);
}

void rooftop(Build& b, const std::vector<RoofRule>& rules) {
  const Mass* t = top_mass(b);
  if (!t || t->hw < 3 || t->hd < 3) return;
  const Mass m = *t;
  const double y = m.y1 + 0.3, top = b.top;
  for (std::size_t r = 0; r < rules.size(); ++r) {
    const RoofRule& rule = rules[r];
    const double ri = static_cast<double>(r);
    if (b.D.u("roofKit", ri) >= rule.chance) continue;
    const double n = rule.count ? count(b.D, "roofN", *rule.count, ri) : 1;
    for (double k = 0; k < n; k += 1) {
      const double i = ri * 16 + k;
      switch (rule.kind) {
        case RoofItem::waterTower: {
          const auto p = spot(b, m, "tank", i, 3.2);
          const double x = p[0], z = p[1], ly = m.y1 + 1.6;
          for (const auto& q : std::array<std::array<double, 2>, 4>{{{-1, -1}, {1, -1}, {-1, 1}, {1, 1}}}) add_box(b, 0, x + q[0] * 1.3, m.y1 + 0.8 + 0.8, z + q[1] * 1.3, 0.12, 1.6, 0.12, S::metal);
          add_capsule(b, 1, {x, ly + 2, z}, {x, ly + 3.8, z}, 1.8, S::timber);
          add_box(b, 1, x, ly + 5.9, z, 1.9, 0.5, 1.9, S::roof, {.wedge = true, .lo = 0.2});
          break;
        }
        case RoofItem::hvac: {
          const auto p = spot(b, m, "hvac", i, 2);
          add_box(b, 0, p[0], y + 0.7, p[1], within(b.D, "hvacW", {0.8, 1.8}, i), 0.7, within(b.D, "hvacD", {0.8, 1.5}, i), S::metal);
          break;
        }
        case RoofItem::bulkhead: {
          const auto p = spot(b, m, "bulk", i, 3);
          add_box(b, 0, p[0], y + 1.5, p[1], 1.6, 1.5, 2.2, S::trim);
          break;
        }
        case RoofItem::antenna: {
          const auto p = spot(b, m, "ant", i, 1.5);
          const double h = within(b.D, "antH", {4, 12}, i) + (top > 80 ? 10 : 0);
          add_box(b, 0, p[0], y + h / 2, p[1], 0.1, h / 2, 0.1, S::metal);
          if (top > 60) add_box(b, 0, p[0], y + h + 0.2, p[1], 0.25, 0.25, 0.25, S::beacon);
          break;
        }
        case RoofItem::chimney: {
          const auto p = spot(b, m, "chim", i, 1);
          add_box(b, 0, p[0], (m.y1 + top + 1.2) / 2, p[1], 0.45, (top + 1.2 - m.y1) / 2, 0.45, b.wall == S::siding || b.wall == S::stucco ? S::redBrick : b.wall);
          break;
        }
      }
    }
  }
}

}  // namespace keel::arch
