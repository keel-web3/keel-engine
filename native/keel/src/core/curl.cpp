// keel/curl.hpp: curl.ts's lat, noised and curlCore, in the TypeScript's operation order. Math.imul and >>> are uint32_t
// arithmetic; Math.floor's result reaches the hash through ToInt32 (wrapping), as in JavaScript; Math.cos / Math.sin are
// keel::jsmath's (V8's own, to the bit).
#include "keel/curl.hpp"

#include <cmath>
#include <cstdint>

#include "keel/dmath.hpp"
#include "keel/jsmath.hpp"

namespace keel {
namespace {

constexpr double kFlowSpeed = 0.35;  // domain units a second
constexpr double kFlowR = (kFlowPeriod * kFlowSpeed) / (2 * kPi);

// JavaScript's ToUint32 of a whole number (here: floor()s, which fit a double exactly).
std::uint32_t to_u32(double x) {
  if (!std::isfinite(x)) return 0;
  double m = std::fmod(std::trunc(x), 4294967296.0);
  if (m < 0) m += 4294967296.0;
  return static_cast<std::uint32_t>(m);
}

// A lattice point's value in -1..1 (lowbias32-style).
double lat(double x, double y, double z, std::uint32_t s) {
  std::uint32_t h = (to_u32(x) * 0x8da6b343u) ^ (to_u32(y) * 0xd8163841u) ^ (to_u32(z) * 0xcb1ab31fu) ^ s;
  h ^= h >> 16;
  h *= 0x7feb352du;
  h ^= h >> 15;
  h *= 0x846ca68bu;
  h ^= h >> 16;
  return static_cast<double>(h) / 2147483647.5 - 1;
}

// Value noise's gradient at (x, y, z) (noised's W[5..7]; the value itself is not used by the curl).
std::array<double, 3> noised(double x, double y, double z, std::uint32_t s) {
  const double ix = std::floor(x), iy = std::floor(y), iz = std::floor(z);
  const double fx = x - ix, fy = y - iy, fz = z - iz;
  const double ux = fx * fx * fx * (fx * (fx * 6 - 15) + 10), uy = fy * fy * fy * (fy * (fy * 6 - 15) + 10), uz = fz * fz * fz * (fz * (fz * 6 - 15) + 10);
  const double dx = 30 * fx * fx * (fx * (fx - 2) + 1), dy = 30 * fy * fy * (fy * (fy - 2) + 1), dz = 30 * fz * fz * (fz * (fz - 2) + 1);
  const double a = lat(ix, iy, iz, s), b = lat(ix + 1, iy, iz, s), c = lat(ix, iy + 1, iz, s), d = lat(ix + 1, iy + 1, iz, s);
  const double e = lat(ix, iy, iz + 1, s), f = lat(ix + 1, iy, iz + 1, s), g = lat(ix, iy + 1, iz + 1, s), h = lat(ix + 1, iy + 1, iz + 1, s);
  const double k1 = b - a, k2 = c - a, k3 = e - a, k4 = a - b - c + d, k5 = a - c - e + g, k6 = a - b - e + f, k7 = -a + b + c - d + e - f - g + h;
  return {dx * (k1 + k4 * uy + k6 * uz + k7 * uy * uz), dy * (k2 + k5 * uz + k4 * ux + k7 * uz * ux), dz * (k3 + k6 * ux + k5 * uy + k7 * ux * uy)};
}

}  // namespace

std::array<double, 3> curl_noise(double px, double py, double pz, double t) {
  const double th = (t / kFlowPeriod) * 2 * kPi;
  const double x = px + kFlowR * jsmath::cos(th), y = py, z = pz + kFlowR * jsmath::sin(th);
  double ax = 0, ay = 0, az = 0, bx = 0, by = 0, bz = 0;
  double f = 1, w = 1;
  for (std::uint32_t k = 0; k < 2; ++k, f *= 2.03, w *= 0.5) {
    const auto A = noised(x * f, y * f, z * f, 0x2545f491u + k);
    ax += A[0] * f * w;
    ay += A[1] * f * w;
    az += A[2] * f * w;
    const auto B = noised(x * f + 31.4, y * f + 17.7, z * f + 5.9, 0x68e31da4u + k);
    bx += B[0] * f * w;
    by += B[1] * f * w;
    bz += B[2] * f * w;
  }
  // (grad n1 x grad n2 runs to about 4 at its strongest: brought to about 1.)
  return {(ay * bz - az * by) * 0.25, (az * bx - ax * bz) * 0.25, (ax * by - ay * bx) * 0.25};
}

}  // namespace keel
