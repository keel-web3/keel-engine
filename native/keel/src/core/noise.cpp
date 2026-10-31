// packages/core/src/math.ts: smooth, hash2, hash3, vnoise2, wrapNoise2, fbm2, loopFbm2.
#include "keel/noise.hpp"

#include <cmath>
#include <cstdint>

namespace keel {
namespace {

/** JavaScript's x | 0 for a whole double, however large. */
std::uint32_t int32_of(double x) {
  if (!std::isfinite(x)) return 0;
  double m = std::fmod(x, 4294967296.0);
  if (m < 0) m += 4294967296.0;
  return static_cast<std::uint32_t>(m);
}

double fade(double t) { return t * t * (3 - 2 * t); }
double mix(double a, double b, double t) { return a + (b - a) * t; }
double sat(double v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

}  // namespace

double hash2(double x, double y, int s) {
  std::uint32_t h = (int32_of(x) * 0x27d4eb2du) ^ (int32_of(y) * 0x165667b1u) ^ (static_cast<std::uint32_t>(s) * 0x9e3779b1u);
  h = (h ^ (h >> 15)) * 0x85ebca6bu;
  h ^= h >> 13;
  h *= 0xc2b2ae35u;
  h ^= h >> 16;
  return h / 4294967296.0;
}

double hash3(double x, double y, double z, int s) {
  return hash2(x, static_cast<double>(static_cast<std::int32_t>((int32_of(y) * 0x1b873593u) ^ int32_of(z))), s);
}

double smooth(double a, double b, double v) {
  const double t = sat((v - a) / (b - a));
  return t * t * (3 - 2 * t);
}

double vnoise2(double x, double y, int s) {
  const double xi = std::floor(x), yi = std::floor(y), u = fade(x - xi), v = fade(y - yi);
  const double a = hash2(xi, yi, s), b = hash2(xi + 1, yi, s), c = hash2(xi, yi + 1, s), d = hash2(xi + 1, yi + 1, s);
  return mix(mix(a, b, u), mix(c, d, u), v);
}

double fbm2(double x, double y, int s, int octaves) {
  double sum = 0, amp = 0.5, norm = 0;
  for (int o = 0; o < octaves; ++o) {
    sum += amp * vnoise2(x, y, s + o * 31);
    norm += amp;
    x = x * 2.03 + 17.1;
    y = y * 2.03 + 9.2;
    amp *= 0.5;
  }
  return sum / norm;
}

double wrap_noise2(double x, double y, double period, int s) {
  const double xi = std::floor(x), yi = std::floor(y), u = fade(x - xi), v = fade(y - yi);
  const double x0 = std::fmod(std::fmod(xi, period) + period, period), x1 = std::fmod(x0 + 1, period);
  const double a = hash2(x0, yi, s), b = hash2(x1, yi, s), c = hash2(x0, yi + 1, s), d = hash2(x1, yi + 1, s);
  return mix(mix(a, b, u), mix(c, d, u), v);
}

double loop_fbm2(double x, double y, double dx, double dy, double t, int s, int octaves) {
  const double a = fbm2(x + dx * t, y + dy * t, s, octaves);
  const double b = fbm2(x + dx * (t - 1), y + dy * (t - 1), s, octaves);
  return mix(a, b, t);
}

}  // namespace keel
