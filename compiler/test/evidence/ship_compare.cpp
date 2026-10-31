// Runs the compiled ship rules beside the hand-lowered M0 ones over seeded rows, and compares every bit.
#include <cstdio>
#include <cstring>
#include "gen/ship.hpp"
#include "ship_hand.hpp"

int main() {
  const size_t rows = 2000;
  uint32_t seed = 12345;
  auto next = [&] { seed = seed * 1664525u + 1013904223u; return (seed >> 8) / 16777216.0; };
  space::ship::Ships compiled;
  ::space::ship::hand::Ships hand;
  auto fill = [&](auto& t) { t.count = rows; };
  fill(compiled);
  fill(hand);
  for (size_t r = 0; r < rows; r += 1) {
    double cap = 50 + next() * 500, regen = next() * 40, shield = next() * cap, heat = next();
    int wait = int(next() * 300);
    compiled.shield.push_back(shield);
    compiled.shield_wait.push_back(wait);
    compiled.heat.push_back(heat);
    compiled.design_shield_capacity.push_back(cap);
    compiled.design_shield_regen.push_back(regen);
    hand.shield.push_back(shield);
    hand.shield_wait.push_back(wait);
    hand.heat.push_back(heat);
    hand.shield_cap.push_back(cap);
    hand.shield_regen.push_back(regen);
  }
  uint64_t digest = 0xcbf29ce484222325ull;
  auto mix_bits = [&](double v) { uint64_t b; std::memcpy(&b, &v, 8); digest = (digest ^ b) * 0x100000001b3ull; };
  size_t differences = 0;
  for (int tick = 0; tick < 1000; tick += 1) {
    space::ship::recharge(compiled);
    space::ship::cool(compiled);
    ::space::ship::hand::recharge(hand);
    ::space::ship::hand::cool(hand);
    for (size_t r = 0; r < rows; r += 1) {
      if (std::memcmp(&compiled.shield[r], &hand.shield[r], 8) != 0) differences += 1;
      if (std::memcmp(&compiled.heat[r], &hand.heat[r], 8) != 0) differences += 1;
      if (compiled.shield_wait[r] != hand.shield_wait[r]) differences += 1;
      mix_bits(compiled.shield[r]);
      mix_bits(compiled.heat[r]);
    }
  }
  std::printf("%zu differences, digest %016llx\n", differences, (unsigned long long)digest);
  return differences == 0 ? 0 : 1;
}
