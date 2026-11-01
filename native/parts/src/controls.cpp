// keel/controls: stickValue, a thumb's offset through the round dead zone. Math.min, Math.max and Math.sign are written out for NaN and -0.
#include "kp.hpp"

#include <cmath>

namespace {
double result[4];
double held[4];

double js_min(double a, double b) {
  if (a != a || b != b) return NAN;
  if (a == 0 && b == 0) return std::signbit(a) ? a : b;
  return a < b ? a : b;
}
double js_max(double a, double b) {
  if (a != a || b != b) return NAN;
  if (a == 0 && b == 0) return std::signbit(a) ? b : a;
  return a > b ? a : b;
}
double js_sign(double v) { return v > 0 ? 1 : v < 0 ? -1 : v; }

// shapeAnalog with curve 0, as stickValue calls it.
double shape(double v, double deadzone) {
  const double a = std::fabs(v);
  if (a <= deadzone) return 0;
  const double t = js_min(1, (a - deadzone) / (1 - deadzone));
  return js_sign(v) * (t + (t * t - t) * 0.0);
}

void stick(double dx, double dy, double radius, double deadzone, double* to) {
  const double l = std::sqrt(dx * dx + dy * dy), r = js_max(1, radius);
  if (l == 0) { to[0] = to[1] = to[2] = to[3] = 0; return; }
  const double reach = shape(js_min(1, l / r), deadzone), k = js_min(1, r / l);
  to[0] = (dx / l) * reach; to[1] = (dy / l) * reach;
  to[2] = dx * k; to[3] = dy * k;
}
}  // namespace

/** x, y, knob x, knob y, as four doubles at the pointer returned. */
KP_EXPORT const double* kp_stick_value(double dx, double dy, double radius, double deadzone) {
  stick(dx, dy, radius, deadzone, result);
  return result;
}
KP_EXPORT void kp_stick_prepare(double dx, double dy, double radius, double deadzone) { held[0] = dx; held[1] = dy; held[2] = radius; held[3] = deadzone; }
KP_EXPORT double kp_stick_repeat(int n) {
  double sum = 0, to[4];
  for (int i = 0; i < n; i += 1) {
    // A new thumb each turn, or the compiler lifts the call out of the loop.
    stick(held[0] + i * 1e-9, held[1], held[2], held[3], to);
    sum += to[0] + to[1] + to[2] + to[3];
  }
  return sum;
}
