// One piece of ground from its seed, and nothing else: links keel_elevation and what it needs. Prints the grid's digest by hand, so
// the report can't be of a program the linker emptied, and pulls no codec in to do it.
#include <cstdio>

#include "keel/elevation.hpp"

int main() {
  keel::HeightGrid g = keel::create_grid(-64, -64, 2, 64, 64);
  keel::HillOptions hills;
  hills.amplitude = 12;
  keel::add_hills(g, keel::seed_int("0x51f2"), hills);
  unsigned h = 0x811c9dc5;
  for (const float v : g.data) h = (h ^ static_cast<unsigned>(static_cast<int>(v * 1024))) * 0x01000193u;
  std::printf("%08x\n", h);
}
