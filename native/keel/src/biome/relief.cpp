// Ground shapes, one height function per kind of land: packages/biome/src/relief.ts.
#include <cmath>

#include "keel/biome.hpp"
#include "keel/js_math.hpp"
#include "keel/js_seeded.hpp"
#include "keel/jsmath.hpp"

namespace keel::biome {
namespace {

double lattice(double x, double z, double seed) {
  std::uint32_t h = (js::to_uint32(x) * 374761393u) ^ (js::to_uint32(z) * 668265261u) ^ (js::to_uint32(seed) * 2147483647u);
  h = (h ^ (h >> 13)) * 1274126177u;
  return (h ^ (h >> 16)) / 4294967296.0;
}

}  // namespace

double noise2(double x, double z, double seed) {
  const double i = std::floor(x), j = std::floor(z);
  double u = x - i, v = z - j;
  u = u * u * (3 - 2 * u);
  v = v * v * (3 - 2 * v);
  const double a = lattice(i, j, seed), b = lattice(i + 1, j, seed), c = lattice(i, j + 1, seed), d = lattice(i + 1, j + 1, seed);
  return a + (b - a) * u + (c - a) * v + (a - b - c + d) * u * v;
}

double fbm(double x, double z, double seed, int octaves) {
  double sum = 0, amp = 0.5, total = 0, f = 1;
  for (int i = 0; i < octaves; i += 1) {
    sum += noise2(x * f, z * f, seed + i * 13) * amp;
    total += amp;
    amp *= 0.5;
    f *= 2.03;
  }
  return sum / total;
}

double relief_height(const Relief& relief, double x, double z, double seed) {
  const double u = x / relief.scale, v = z / relief.scale, amp = relief.amp;
  const std::string& kind = relief.kind;
  if (kind == "plain") return (fbm(u, v, seed, 3) - 0.5) * amp;
  if (kind == "hills") return (fbm(u, v, seed, 4) - 0.35) * amp * 1.6;
  if (kind == "ridges") {
    double sum = 0, a = 0.5, f = 1, weight = 1;
    for (int i = 0; i < 5; i += 1) {
      const double ridge = 1 - std::fabs(noise2(u * f, v * f, seed + i * 7) * 2 - 1);
      sum += ridge * ridge * a * weight;
      weight = js::min(1, ridge * 1.7);
      a *= 0.5;
      f *= 2.1;
    }
    return (sum - 0.28) * amp * 1.5;
  }
  if (kind == "dunes") {
    const double warp = fbm(u * 0.6, v * 0.6, seed, 2) * 3.5;
    const double t = std::fmod(u * 1.2 + warp + v * 0.3, 1.0);
    const double wave = t < 0 ? t + 1 : t;
    const double face = wave < 0.8 ? wave / 0.8 : (1 - wave) / 0.2;
    return (face * face * (3 - 2 * face) * 0.75 + fbm(u, v, seed + 3, 2) * 0.5 - 0.5) * amp;
  }
  if (kind == "hummocks") {
    const double big = fbm(u, v, seed, 3) - 0.5, small = noise2(u * 5, v * 5, seed + 9) - 0.5;
    return big * amp * 1.4 + small * amp * 0.3;
  }
  if (kind == "terraces") {
    const double h = fbm(u, v, seed, 4) * 6;
    const double step = std::floor(h), f = h - step, s = js::min(1, js::max(0, (f - 0.72) / 0.28));
    return (step + s * s * (3 - 2 * s) - 2.4) * amp * 0.4;
  }
  const double base = fbm(u, v, seed, 5), spike = 1 - std::fabs(noise2(u * 2.6, v * 2.6, seed + 5) * 2 - 1);
  return (base * 0.9 + jsmath::pow(spike, 4) * 0.75 - 0.6) * amp;
}

}  // namespace keel::biome
