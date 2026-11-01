// keel/biome: the land's height function, called per cell. A stage needs live scene objects, so createBiome stays in JavaScript.
#include "keel/biome.hpp"
#include "kp.hpp"

namespace {
const keel::biome::Relief reliefs[] = {{"plain", 0, 1}, {"hills", 0, 1}, {"ridges", 0, 1}, {"dunes", 0, 1}, {"hummocks", 0, 1}, {"terraces", 0, 1}, {"crags", 0, 1}};
keel::biome::Relief held;
double held_seed = 0, held_from = 0, held_cell = 1;
int held_side = 0;
double fbm_x = 0, fbm_z = 0, fbm_seed = 0;
int fbm_octaves = 4;
}  // namespace

KP_EXPORT double kp_noise2(double x, double z, double seed) { return keel::biome::noise2(x, z, seed); }
KP_EXPORT double kp_fbm(double x, double z, double seed, int octaves) { return keel::biome::fbm(x, z, seed, octaves); }
KP_EXPORT double kp_relief(int kind, double amp, double scale, double x, double z, double seed) {
  keel::biome::Relief r = reliefs[kind];
  r.amp = amp; r.scale = scale;
  return keel::biome::relief_height(r, x, z, seed);
}

/** A square of heights n times with nothing crossing, the same cells the JavaScript side walks. */
KP_EXPORT void kp_relief_prepare(int kind, double amp, double scale, double seed, double from, double cell, int side) {
  held = reliefs[kind];
  held.amp = amp; held.scale = scale;
  held_seed = seed; held_from = from; held_cell = cell; held_side = side;
}
KP_EXPORT double kp_relief_repeat(int n) {
  double sum = 0;
  for (int r = 0; r < n; r += 1)
    for (int j = 0; j < held_side; j += 1)
      for (int i = 0; i < held_side; i += 1) sum += keel::biome::relief_height(held, held_from + i * held_cell + r * 1e-9, held_from + j * held_cell, held_seed);
  return sum;
}
KP_EXPORT void kp_fbm_prepare(double x, double z, double seed, int octaves) { fbm_x = x; fbm_z = z; fbm_seed = seed; fbm_octaves = octaves; }
KP_EXPORT double kp_fbm_repeat(int n) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) sum += keel::biome::fbm(fbm_x + i * 1e-9, fbm_z, fbm_seed, fbm_octaves);
  return sum;
}
