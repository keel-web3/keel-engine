// keel/audio: the sample makers a song's instruments come from, partials and pluck. Plain Math.* in the TS, so keel::jsmath here.
#include "keel/js_math.hpp"
#include "keel/jsmath.hpp"
#include "kp.hpp"

#include <algorithm>

namespace {
const double TAU = 3.141592653589793 * 2;
inline void keep(const void* p) { __asm__ volatile("" : : "r"(p) : "memory"); }

void partials(float* out, std::size_t n, double rate, const double* list, int count, double vel) {
  for (int q = 0; q < count; q += 1) {
    const double f = list[q * 5], a = list[q * 5 + 1], tau = list[q * 5 + 2], phase = list[q * 5 + 3], attack = list[q * 5 + 4];
    if (f >= rate / 2.2 || a <= 0) continue;
    const double w = (TAU * f) / rate;
    const double cw = keel::jsmath::cos(w), sw = keel::jsmath::sin(w);
    double c = keel::jsmath::cos(phase), s = keel::jsmath::sin(phase);
    const double k = keel::jsmath::exp(-1 / (tau * rate));
    const double at = keel::js::max(1, keel::jsmath::round(attack * rate));
    double env = a * vel;
    for (std::size_t i = 0; i < n; i += 1) {
      const double di = static_cast<double>(i);
      const double rise = di < at ? di / at : 1;
      out[i] = static_cast<float>(static_cast<double>(out[i]) + s * env * rise);
      const double c2 = c * cw - s * sw;
      s = s * cw + c * sw;
      c = c2;
      env *= k;
      if (env < 1e-5) break;
    }
  }
}

void pluck(std::vector<float>& out, std::vector<float>& line, double v, double bright, double decay, double rate, uint32_t seed) {
  const std::size_t n = line.size();
  uint32_t a = seed ? seed : 1;
  for (std::size_t i = 0; i < n; i += 1) {
    a ^= a << 13;
    a ^= a >> 17;
    a ^= a << 5;
    line[i] = static_cast<float>((a / 2147483648.0 - 1) * v);
  }
  const double k = keel::jsmath::exp((-TAU * (1500 + 7000 * bright)) / rate);
  double y = 0;
  for (std::size_t i = 0; i < n; i += 1) {
    y = (1 - k) * static_cast<double>(line[i]) + k * y;
    line[i] = static_cast<float>(y);
  }
  std::size_t p = 0;
  for (std::size_t i = 0; i < out.size(); i += 1) {
    const float x = line[p];
    const float b = line[(p + 1) % n];
    line[p] = static_cast<float>((static_cast<double>(x) + static_cast<double>(b)) * 0.5 * decay);
    out[i] = x;
    p = (p + 1) % n;
  }
}

struct {
  std::vector<float> out;
  std::vector<double> list;
  double rate = 0, vel = 0;
} held;
struct {
  std::vector<float> out, line;
  double v = 0, bright = 0, decay = 0, rate = 0;
  uint32_t seed = 0;
} heldPluck;
}  // namespace

KP_EXPORT void kp_partials(float* out, std::size_t n, double rate, const double* list, int count, double vel) { partials(out, n, rate, list, count, vel); }

KP_EXPORT void kp_partials_prepare(std::size_t n, double rate, const double* list, int count, double vel) {
  held.out.assign(n, 0.f);
  held.list.assign(list, list + count * 5);
  held.rate = rate;
  held.vel = vel;
}
KP_EXPORT double kp_partials_repeat(int n) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) {
    std::fill(held.out.begin(), held.out.end(), 0.f);
    keep(held.out.data());
    partials(held.out.data(), held.out.size(), held.rate, held.list.data(), static_cast<int>(held.list.size() / 5), held.vel);
    keep(held.out.data());
    sum += held.out[i % held.out.size()];
  }
  return sum;
}

/** seed: already seed ^ round(f * 97), to an unsigned 32 bits. The result lands in the out buffer. */
KP_EXPORT int kp_pluck(std::size_t len, std::size_t n, double v, double bright, double decay, double rate, uint32_t seed) {
  KP_GUARD(
      std::vector<float> out(len);
      std::vector<float> line(n);
      pluck(out, line, v, bright, decay, rate, seed);
      kp::out(out);)
}
KP_EXPORT void kp_pluck_prepare(std::size_t len, std::size_t n, double v, double bright, double decay, double rate, uint32_t seed) {
  heldPluck.out.assign(len, 0.f);
  heldPluck.line.assign(n, 0.f);
  heldPluck.v = v; heldPluck.bright = bright; heldPluck.decay = decay; heldPluck.rate = rate; heldPluck.seed = seed;
}
KP_EXPORT double kp_pluck_repeat(int n) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) {
    keep(heldPluck.out.data());
    pluck(heldPluck.out, heldPluck.line, heldPluck.v, heldPluck.bright, heldPluck.decay, heldPluck.rate, heldPluck.seed);
    keep(heldPluck.out.data());
    sum += heldPluck.out[i % heldPluck.out.size()];
  }
  return sum;
}
