// One planet's ground from its seed. Built from one_planet.mol it holds only that; built from game.mol it sits in the
// game. Both must print what planet-expected.mjs prints from the real height.ts.
#include <cstdio>
#include <vector>
#ifdef GAME
#include "game.hpp"
#define ROWS space::game::show_1()
#else
#include "one_planet.hpp"
#define ROWS space::one_planet::show_0()
#endif
int main() {
  auto rows = ROWS;
  std::vector<float> whole;
  for (const auto& p : rows) whole.insert(whole.end(), p.art.begin(), p.art.end());
  printf("%zu %zu %016llx\n", rows.size(), whole.size(), (unsigned long long)mol::fnv(whole.data(), whole.size() * 4));
}
