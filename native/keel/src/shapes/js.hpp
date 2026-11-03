// JavaScript's Math as packages/shapes calls it. min and max order -0 below +0 and pass NaN on, as Math.min and Math.max
// do (std::min and std::max do neither); `a || 1` is 1 for 0 and NaN. Trig, pow and round are V8's (keel::jsmath),
// hypot is V8's (keel::dhypot), sqrt and ceil are IEEE already.
#pragma once

#include <cmath>
#include <initializer_list>
#include <limits>
#include <numbers>

#include "keel/dmath.hpp"
#include "keel/jsmath.hpp"

namespace keel::shapes::js {

inline constexpr double PI = std::numbers::pi;
inline constexpr double INF = std::numeric_limits<double>::infinity();

inline double min(double a, double b) {
  if (std::isnan(a) || std::isnan(b)) return std::numeric_limits<double>::quiet_NaN();
  if (a == b) return std::signbit(a) ? a : b;
  return a < b ? a : b;
}
inline double max(double a, double b) {
  if (std::isnan(a) || std::isnan(b)) return std::numeric_limits<double>::quiet_NaN();
  if (a == b) return std::signbit(a) ? b : a;
  return a > b ? a : b;
}
inline double min(std::initializer_list<double> v) {
  double out = INF;
  for (double x : v) out = min(out, x);
  return out;
}
inline double max(std::initializer_list<double> v) {
  double out = -INF;
  for (double x : v) out = max(out, x);
  return out;
}
inline double abs(double x) { return std::fabs(x); }
inline double sqrt(double x) { return std::sqrt(x); }
inline double ceil(double x) { return std::ceil(x); }
inline double sin(double x) { return keel::jsmath::sin(x); }
inline double cos(double x) { return keel::jsmath::cos(x); }
inline double asin(double x) { return keel::jsmath::asin(x); }
inline double atan2(double y, double x) { return keel::jsmath::atan2(y, x); }
inline double pow(double x, double y) { return keel::jsmath::pow(x, y); }
inline double round(double x) { return keel::jsmath::round(x); }
inline double hypot(double a, double b) { return keel::dhypot(a, b); }
inline double hypot(double a, double b, double c) { return keel::dhypot(a, b, c); }
inline double sign(double x) { return x > 0 ? 1 : x < 0 ? -1 : x; }
/** `x || 1`. */
inline double or1(double x) { return x == 0 || std::isnan(x) ? 1 : x; }

}  // namespace keel::shapes::js
