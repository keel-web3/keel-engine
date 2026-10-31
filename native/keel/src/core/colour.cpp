// keel/colour.hpp: palette.ts's oklch (with oklabToLinear, inGamut, encode) and look.ts's rampColours, in the TypeScript's
// operation order. Math.cos / Math.sin / `**` become dcos / dsin / dpow (see the header).
#include "keel/colour.hpp"

#include <algorithm>
#include <cmath>

#include "keel/dmath.hpp"

namespace keel {
namespace {

using Lin = std::array<double, 3>;

double clamp(double v, double a, double b) { return v < a ? a : v > b ? b : v; }

Lin oklab_to_linear(double L, double a, double b) {
  const double l_ = L + 0.3963377774 * a + 0.2158037573 * b;
  const double m_ = L - 0.1055613458 * a - 0.0638541728 * b;
  const double s_ = L - 0.0894841775 * a - 1.291485548 * b;
  const double l = dpow(l_, 3);
  const double m = dpow(m_, 3);
  const double s = dpow(s_, 3);
  return {
      4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s,
      -1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s,
      -0.0041960863 * l - 0.7034186147 * m + 1.707614701 * s,
  };
}

bool in_gamut(const Lin& rgb) {
  for (double c : rgb)
    if (!(c >= -0.0005 && c <= 1.0005)) return false;
  return true;
}

int encode(double c) {
  const double v = clamp(c, 0, 1);
  return static_cast<int>(js_round(255 * (v <= 0.0031308 ? 12.92 * v : 1.055 * dpow(v, 1 / 2.4) - 0.055)));
}

}  // namespace

double js_round(double x) {
  if (!std::isfinite(x)) return x;
  const double f = std::floor(x);
  const double r = (x - f >= 0.5) ? f + 1 : f;  // x - floor(x) is exact
  return (r == 0 && (x < 0 || std::signbit(x))) ? -0.0 : r;
}

RGB oklch(double L, double C, double hue_deg) {
  const double h = (hue_deg * kPi) / 180;
  const double ch = dcos(h), sh = dsin(h);
  Lin rgb = oklab_to_linear(L, C * ch, C * sh);
  if (!in_gamut(rgb)) {
    double lo = 0, hi = C;
    for (int step = 0; step < 18; ++step) {
      const double mid = (lo + hi) / 2;
      if (in_gamut(oklab_to_linear(L, mid * ch, mid * sh))) lo = mid;
      else hi = mid;
    }
    rgb = oklab_to_linear(L, lo * ch, lo * sh);
  }
  return {encode(rgb[0]), encode(rgb[1]), encode(rgb[2])};
}

std::vector<RGB> ramp_colours(const RoleRamp& r, double len) {
  const int n = static_cast<int>(std::max(1.0, js_round(len)));
  const double H = r.hue, C = r.chroma, L = r.light, span = r.span;
  const LookFinish finish = r.finish;
  double L0 = L - span * 0.55, L1 = L + span * 0.45;
  if (finish == LookFinish::metal) {
    L0 = L - span * 0.7;
    L1 = std::max(L1, 0.93);
  }
  if (finish == LookFinish::glow) {
    L0 = L - span * 0.35;
    L1 = 0.97;
  }
  L0 = clamp(L0, 0.06, 0.9);
  L1 = clamp(L1, L0 + 0.08, 0.98);
  // (Hue shift: toward violet in the shadows, toward gold in the lights -- the way that doesn't cross the far side.)
  const double turn = finish == LookFinish::metal ? 18 : finish == LookFinish::leather ? 12 : 9;
  auto toward = [turn](double h, double anchor) {
    const double d = std::fmod(std::fmod(anchor - h, 360) + 540, 360) - 180;
    const double sign = d > 0 ? 1 : d < 0 ? -1 : d;  // Math.sign
    return sign * std::min(std::fabs(d), turn);
  };
  std::vector<RGB> out;
  out.reserve(static_cast<std::size_t>(n));
  for (int i = 0; i < n; ++i) {
    const double t = n == 1 ? 0.55 : static_cast<double>(i) / (n - 1);
    const double Lt = L0 + (L1 - L0) * t;
    double Ct = C * dsin(kPi * (0.12 + 0.76 * t));
    if (finish == LookFinish::metal) Ct = C * (1 - t * t * 0.8) + 0.004;
    if (finish == LookFinish::glow) Ct = C * (t < 0.85 ? 1 : 1 - (t - 0.85) * 4);
    if (finish == LookFinish::cloth) Ct *= 0.92;
    const double Ht = H + (t < 0.5 ? toward(H, 285) * (0.5 - t) * 2 : toward(H, 85) * (t - 0.5) * 2);
    out.push_back(oklch(Lt, std::max(0.0, Ct), Ht));
  }
  return out;
}

}  // namespace keel
