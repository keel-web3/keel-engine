// signs.ts: signage and light, the loudest thing a district says at night.
#include <algorithm>
#include <array>
#include <string>

#include "build.hpp"
#include "keel/colour.hpp"

namespace keel::arch {
namespace {

void sign_one(Build& b, SignKind kind, double i) {
  const Mass first = b.out.masses[0];
  const double z = first.z + first.hd;
  const Mass top = *top_mass(b);
  switch (kind) {
    case SignKind::storefront: {
      const Mass& m = first;
      const double h = js::max(2.4, b.ground_h * 0.62);
      add_box(b, 1, m.x, h / 2 + 0.3, z + 0.12, m.hw - 0.4, h / 2, 0.12, b.derelict ? S::boarded : b.D.u("shopTone") < 0.6 ? S::shopWarm : S::shopCool);
      if (!b.derelict) add_box(b, 0, m.x, h + 0.75, z + 0.2, m.hw - 0.2, 0.3, 0.2, S::trim);
      break;
    }
    case SignKind::fascia: {
      const Mass& m = first;
      const double units = js::max(2, js_round((m.hw * 2) / 9)), w = (m.hw * 2) / units;
      for (double k = 0; k < units; k += 1) {
        if (b.derelict && b.D.u("dark", k) < 0.6) continue;
        add_box(b, 1, m.x - m.hw + w * (k + 0.5), m.y1 - 0.9, z + 0.3, w * 0.36, 0.55, 0.3, b.D.u("fascia", k) < 0.7 ? S::backlit : b.neon);
      }
      break;
    }
    case SignKind::blade: {
      if (b.derelict) return;
      const Mass& m = first;
      const double side = b.D.u("bladeSide", i) < 0.5 ? -1 : 1;
      const double len = js::min(m.y1 - 4.5, within(b.D, "blade", {3, 9}, i));
      if (len < 2) return;
      const double x = m.x + side * (m.hw - 1.2), y = 4.2 + len / 2;
      add_box(b, 1, x, y, z + 1, 0.14, len / 2, 0.75, b.neon);
      add_box(b, 0, x, y + len / 2 + 0.15, z + 0.5, 0.1, 0.1, 0.5, S::metal);
      break;
    }
    case SignKind::awning: add_box(b, 0, first.x, b.ground_h * 0.72 + 0.5, z + 0.9, first.hw - 0.6, 0.5, 0.9, b.derelict ? S::derelict : S::trim, {.wedge = true, .lo = 0.1}); break;
    case SignKind::rooftop: {
      if (b.derelict) return;
      const Mass& m = top;
      const double w = js::min(m.hw * 0.8, within(b.D, "roofSign", {3, 8})), h = within(b.D, "roofSignH", {1, 2.4});
      for (double s : {-1.0, 1.0}) add_box(b, 0, m.x + s * w * 0.8, m.y1 + 1, m.z + m.hd - 1, 0.1, 1, 0.1, S::metal);
      add_box(b, 1, m.x, m.y1 + 2 + h, m.z + m.hd - 1, w, h, 0.2, b.D.u("roofSignKind") < 0.5 ? b.neon : S::backlit);
      add_ad(b, b.key + ":roof", AdKind::backlit, m.x, m.y1 + 2 + h, m.z + m.hd - 0.78, 2 * w, 2 * h);
      break;
    }
    case SignKind::billboard: {
      const Mass& m = top;
      const double w = js::min(m.hw, 7), h = 2.6, y = m.y1 + 2.4 + h;
      add_box(b, 0, m.x, m.y1 + 1.2, m.z, 0.2, 1.2 + h / 2, 0.2, S::metal);
      add_box(b, 1, m.x, y, m.z, w, h, 0.15, b.derelict ? S::derelict : S::billboard);
      if (!b.derelict) add_ad(b, b.key + ":billboard", AdKind::billboard, m.x, y, m.z + 0.16, 2 * w, 2 * h);
      if (!b.derelict) add_box(b, 0, m.x, y - h - 0.2, m.z + 0.6, w * 0.8, 0.08, 0.08, S::led);
      break;
    }
    case SignKind::pole: {
      const double x = (b.D.u("poleSide") < 0.5 ? -1 : 1) * (b.frame.hw - 1), pz = b.frame.hd - 1;
      const double h = within(b.D, "poleH", {7, 15}), w = within(b.D, "poleW", {1.5, 3});
      add_box(b, 1, x, h / 2, pz, 0.2, h / 2, 0.2, S::metal);
      add_box(b, 1, x, h + 1, pz, w, 1.1, 0.35, b.derelict ? S::derelict : b.D.u("poleKind") < 0.5 ? b.neon : S::backlit);
      break;
    }
    case SignKind::marquee: {
      if (b.derelict) return;
      const Mass& m = first;
      const double w = js::min(m.hw * 0.5, 6);
      add_box(b, 1, m.x, b.ground_h + 0.5, z + 1.6, w, 0.6, 1.6, S::backlit);
      add_box(b, 1, m.x, b.ground_h + 1.2, z + 1.6, w + 0.1, 0.08, 1.7, b.neon);
      break;
    }
    case SignKind::ledCrown: {
      if (b.derelict) return;
      const Mass& m = top;
      const double y = m.y1 - 0.2;
      for (double s : {-1.0, 1.0}) {
        add_box(b, 1, m.x, y, m.z + s * (m.hd + 0.05), m.hw + 0.05, 0.12, 0.06, S::led);
        add_box(b, 1, m.x + s * (m.hw + 0.05), y, m.z, 0.06, 0.12, m.hd + 0.05, S::led);
      }
      break;
    }
    case SignKind::ledEdges: {
      if (b.derelict) return;
      const Mass& m = top;
      const double h = (m.y1 - m.y0) / 2, y = (m.y1 + m.y0) / 2;
      for (const auto& q : std::array<std::array<double, 2>, 4>{{{-1, 1}, {1, 1}, {-1, -1}, {1, -1}}}) add_box(b, 1, m.x + q[0] * (m.hw + 0.04), y, m.z + q[1] * (m.hd + 0.04), 0.08, h, 0.08, b.D.u("edgeTone") < 0.5 ? S::led : b.neon);
      break;
    }
    case SignKind::cross: {
      if (b.derelict) return;
      const Mass& m = top;
      const double y = m.y1 - 3.2, cz = m.z + m.hd + 0.25, k = js::min(2.4, m.hw * 0.3);
      add_box(b, 1, m.x, y, cz, k * 0.3, k, 0.2, S::beacon);
      add_box(b, 1, m.x, y, cz, k, k * 0.3, 0.2, S::beacon);
      break;
    }
    case SignKind::flags: {
      const double fz = b.frame.hd - 1.5, h = within(b.D, "flagH", {7, 10});
      for (double k = -1; k <= 1; k += 1) {
        const double x = js::min(b.frame.hw - 1.5, 5) * k * 0.6 + (b.D.u("flagAt") - 0.5) * b.frame.hw;
        add_box(b, 1, x, h / 2, fz, 0.07, h / 2, 0.07, S::metal);
        if (!b.derelict) add_box(b, 0, x + 0.75, h - 0.55, fz, 0.7, 0.45, 0.03, k == 0 ? S::trim : b.neon);
      }
      break;
    }
    case SignKind::floodlight: {
      const Mass& m = first;
      const double n = 1 + count(b.D, "floods", {1, 3});
      for (double k = 0; k < n; k += 1) add_box(b, 0, m.x - m.hw + (2 * m.hw * (k + 0.5)) / n, m.y1 - 0.8, z + 0.35, 0.35, 0.2, 0.35, S::sodium);
      break;
    }
  }
}

}  // namespace

void signs(Build& b, const std::vector<SignRule>& rules) {
  if (b.out.masses.empty()) return;
  for (std::size_t i = 0; i < rules.size(); ++i) {
    if (b.D.u("sign", static_cast<double>(i)) < rules[i].chance) sign_one(b, rules[i].kind, static_cast<double>(i));
  }
}

}  // namespace keel::arch
