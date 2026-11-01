// packages/worldgen/src/noise.ts.
#include <array>
#include <cmath>

#include "keel/dmath.hpp"
#include "keel/js_math.hpp"
#include "keel/json.hpp"
#include "keel/rng.hpp"
#include "worldgen_private.hpp"

namespace keel::worldgen {
namespace detail {

std::int32_t to_int32(double x) {
  if (!std::isfinite(x)) return 0;
  double m = std::fmod(std::trunc(x), 4294967296.0);
  if (m < 0) m += 4294967296.0;
  return static_cast<std::int32_t>(static_cast<std::uint32_t>(m));
}

}  // namespace detail

namespace {

std::uint32_t imul(std::uint32_t a, std::uint32_t b) { return a * b; }

struct Gradients {
  std::array<double, 12> x{}, y{};
  Gradients() {
    for (int i = 0; i < 12; ++i) {
      x[static_cast<std::size_t>(i)] = dcos((i * kPi) / 6);
      y[static_cast<std::size_t>(i)] = dsin((i * kPi) / 6);
    }
  }
};
const Gradients& gradients() {
  static const Gradients g;
  return g;
}
double grad(double i, double j, int s, double x, double y) {
  const auto g = static_cast<std::size_t>(std::floor(hash2(i, j, s) * 12));
  return gradients().x[g] * x + gradients().y[g] * y;
}

}  // namespace

int seed_of(std::string_view seed, std::string_view label) {
  std::string text(seed);
  text += '|';
  text += label;
  std::uint32_t h = 0x811c9dc5u;
  for (const char16_t c : utf16_units(text)) h = imul(h ^ c, 0x01000193u);
  h ^= h >> 16;
  h = imul(h, 0x7feb352du);
  h ^= h >> 15;
  h = imul(h, 0x846ca68bu);
  h ^= h >> 16;
  return static_cast<int>(h);
}
int seed_of(double seed, std::string_view label) { return seed_of(std::string_view(json::number_text(seed)), label); }

std::uint32_t hash_u32(double x, double y, int s) { return static_cast<std::uint32_t>(std::floor(hash2(x, y, s) * 4294967296.0)); }

double simplex2(double x, double y, int s) {
  static const double F2 = 0.5 * (std::sqrt(3.0) - 1), G2 = (3 - std::sqrt(3.0)) / 6;
  const double sk = (x + y) * F2;
  const double i = std::floor(x + sk), j = std::floor(y + sk);
  const double t = (i + j) * G2;
  const double x0 = x - (i - t), y0 = y - (j - t);
  const double i1 = x0 > y0 ? 1 : 0, j1 = 1 - i1;
  const double x1 = x0 - i1 + G2, y1 = y0 - j1 + G2, x2 = x0 - 1 + 2 * G2, y2 = y0 - 1 + 2 * G2;
  double n = 0;
  double a = 0.5 - x0 * x0 - y0 * y0;
  if (a > 0) {
    a *= a;
    n += a * a * grad(i, j, s, x0, y0);
  }
  a = 0.5 - x1 * x1 - y1 * y1;
  if (a > 0) {
    a *= a;
    n += a * a * grad(i + i1, j + j1, s, x1, y1);
  }
  a = 0.5 - x2 * x2 - y2 * y2;
  if (a > 0) {
    a *= a;
    n += a * a * grad(i + 1, j + 1, s, x2, y2);
  }
  return js::max(-1, js::min(1, n * 70));
}

double fbm(const NoiseSpec& spec, double x, double z, int s) {
  double f = spec.freq, amp = 1, sum = 0, norm = 0;
  for (int o = 0; o < spec.octaves; ++o) {
    const int so = wrap(s, static_cast<int>(imul(static_cast<std::uint32_t>(o + 1), 0x632be5abu)));
    double n = !spec.value ? simplex2(x * f + o * 17.13, z * f - o * 9.71, so) : vnoise2(x * f + o * 17.13, z * f - o * 9.71, so) * 2 - 1;
    if (spec.ridged) {
      n = 1 - std::fabs(n);
      n *= n;
    } else {
      n = n * 0.5 + 0.5;
    }
    sum += n * amp;
    norm += amp;
    f *= spec.lacunarity;
    amp *= spec.gain;
  }
  return sum / norm;
}

NoiseField::NoiseField(int s, NoiseSpec spec) : s_(s), spec_(std::move(spec)) {
  if (spec_.warp) {
    ws_.freq = spec_.warp->freq;
    ws_.octaves = spec_.warp->octaves.value_or(2);
  }
  sx_ = static_cast<int>(static_cast<std::uint32_t>(s) ^ 0x5bd1e995u);
  sz_ = static_cast<int>(static_cast<std::uint32_t>(s) ^ 0x1b873593u);
}

double NoiseField::operator()(double x, double z) const {
  if (!spec_.warp) return fbm(spec_, x, z, s_);
  const double amp = spec_.warp->amp;
  const double dx = (fbm(ws_, x, z, sx_) - 0.5) * 2 * amp, dz = (fbm(ws_, x + 31.7, z - 11.3, sz_) - 0.5) * 2 * amp;
  return fbm(spec_, x + dx, z + dz, s_);
}

Rng::Rng(int seed) : a_(static_cast<std::uint32_t>(seed) ? static_cast<std::uint32_t>(seed) : 0x9e3779b9u) {}

double Rng::f() {
  a_ += 0x6d2b79f5u;
  std::uint32_t t = a_;
  t = imul(t ^ (t >> 15), t | 1);
  t ^= t + imul(t ^ (t >> 7), t | 61);
  return (t ^ (t >> 14)) / 4294967296.0;
}
double Rng::int_(double a, double b) { return a + std::floor(f() * (b - a + 1)); }
double Rng::between(double a, double b) { return a + (b - a) * f(); }
bool Rng::chance(double p) { return f() < p; }
std::size_t Rng::pick_index(std::size_t n) { return static_cast<std::size_t>(std::floor(f() * static_cast<double>(n))); }

}  // namespace keel::worldgen
