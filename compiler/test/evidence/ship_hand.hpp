// What the compiler would write for Ship: one table, and each rule as one loop. Hand-lowered for M0.
// The M0 hand-lowered file, moved into a `hand` namespace so it can sit beside the compiled one.
#pragma once
#include <cstdint>
#include <vector>

namespace space::ship::hand {

constexpr double TICK = 120;

struct Ships {
  std::vector<double> shield, shield_cap, shield_regen, heat;
  std::vector<int32_t> shield_wait;
  size_t count = 0;
};

// rule recharge. From ship.mol, Ship.recharge.
inline void recharge(Ships& t) {
  for (size_t r = 0; r < t.count; r += 1) {
    if (t.shield_wait[r] > 0) { t.shield_wait[r] -= 1; continue; }
    double next = t.shield[r] + t.shield_regen[r] / TICK;
    t.shield[r] = next < t.shield_cap[r] ? next : t.shield_cap[r];
  }
}

// rule cool. From ship.mol, Ship.cool.
inline void cool(Ships& t) {
  for (size_t r = 0; r < t.count; r += 1) {
    double next = t.heat[r] - 0.2 / TICK;
    t.heat[r] = next > 0 ? next : 0;
  }
}

}
