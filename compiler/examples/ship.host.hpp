// What ship.mol's stubs do when it runs with no engine behind it: the plainest thing that works. `molten step examples/ship.mol`
// finds this file by name. test/evidence/world_compare.cpp runs the same stubs, which holds a run to the hand-written loop.
#pragma once
#include <string>
#include <vector>

using namespace space;

namespace stubs {
flight::Home home = [] {
  flight::Home h;
  h.gm = 1e9;
  h.radius = 1;
  return h;
}();
long dock_asks = 0, thinks = 0;
std::optional<Place> Home_dock(const flight::Home&, const flight::Flight&) { dock_asks += 1; return Place{"Ring", "Home"}; }
bool spheres_hit(mol::Vec3 at, mol::Vec3, const mol::Row<ship::ShipsFace>& s) {
  const mol::Vec3 d = s.face->flight[s.i].at - at;
  return flight::dot(d, d) < 40.0 * 40.0;
}
namespace stick { flight::Stick idle; }
namespace pilot {
template <class T> flight::Stick stick(const flight::Flight&, const std::optional<mol::Row<ship::ShipsFace>>&, const T& near) {
  thinks += 1;
  flight::Stick s;
  s.throttle = near.empty() ? 0.25 : 0.5;
  s.assist = true;
  return s;
}
}
namespace weapons {
Weapon of(ships::WeaponKind kind) { return {kind, 0.5, 0.01, 1200, 2, 40, 1, 1}; }
std::optional<mol::Vec3> aim(const flight::Flight& f, mol::Vec3, const std::optional<mol::Row<ship::ShipsFace>>& prey, const Weapon&) {
  if (!prey.has_value()) return std::nullopt;
  const mol::Vec3 d = prey->face->flight[prey->i].at - f.at;
  return d / mol::length(d);
}
}
namespace trade {
Ledger new_ledger() { return {}; }
std::string arrive(Ledger& ledger, const Place& place, double day) { ledger.day = day; ledger.credits += 1; return "at " + place.name; }
}
namespace draw {
long calls = 0;
template <class T0> Art mesh(const T0&, mol::Vec3, const flight::Quat&, const damage::Damage&) { calls += 1; return {}; }
Art plume(const std::vector<ships::Thruster>&, double) { calls += 1; return {}; }
Art bubble(double, double) { calls += 1; return {}; }
Art glow(mol::Vec3, ships::WeaponKind) { calls += 1; return {}; }
}
namespace show {
Art readout(double) { draw::calls += 1; return {}; }
Art bar(double) { draw::calls += 1; return {}; }
Art flag(Flag) { draw::calls += 1; return {}; }
Art marker(mol::Vec3) { draw::calls += 1; return {}; }
}
}

