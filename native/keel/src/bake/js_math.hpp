// JavaScript's Math.max / Math.min, exactly: NaN if either is NaN, and +0 above -0 (std::max/min and a plain `a > b ? a : b`
// return whichever operand comes first when -0 and +0 meet, which flips a sign bit a float32 digest would see).
#pragma once

#include <cmath>
#include <limits>

namespace keel::js {

inline double max(double a, double b) {
  if (std::isnan(a) || std::isnan(b)) return std::numeric_limits<double>::quiet_NaN();
  if (a > b) return a;
  if (b > a) return b;
  return std::signbit(a) ? b : a;
}

inline double min(double a, double b) {
  if (std::isnan(a) || std::isnan(b)) return std::numeric_limits<double>::quiet_NaN();
  if (a < b) return a;
  if (b < a) return b;
  return std::signbit(a) ? a : b;
}

inline double max(double a, double b, double c) { return max(max(a, b), c); }
inline double min(double a, double b, double c) { return min(min(a, b), c); }

}  // namespace keel::js
