// Prints a digest of height_at over seeded directions. It must match compare.mjs.
#include <cstdio>
#include <cstring>
#include <cmath>
#include "terrain.hpp"

int main() {
  uint64_t digest = 0xcbf29ce484222325ull;
  uint32_t r = 12345;
  auto next = [&] { r = r * 1664525u + 1013904223u; return (r >> 8) / 16777216.0 * 2 - 1; };
  for (int i = 0; i < 20000; i += 1) {
    double x = next(), y = next(), z = next(), l = std::sqrt(x * x + y * y + z * z);
    double h = space::terrain::height_at(x / l, y / l, z / l, 6371000.0, r);
    uint64_t bits; std::memcpy(&bits, &h, 8);
    digest = (digest ^ bits) * 0x100000001b3ull;
  }
  std::printf("%016llx\n", (unsigned long long)digest);
}
