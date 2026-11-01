// What packages/city's files share in C++: JavaScript's number habits, kept in one place.
#pragma once

#include <cmath>
#include <cstdint>
#include <limits>
#include <span>

#include "keel/colour.hpp"
#include "keel/dmath.hpp"
#include "keel/js_math.hpp"

namespace keel::city_detail {

inline constexpr double kInf = std::numeric_limits<double>::infinity();
inline constexpr double kTau = kPi * 2;
inline constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

/** x | 0: ToInt32. */
inline int to_int32(double x) {
  if (!std::isfinite(x)) return 0;
  const double t = std::fmod(std::trunc(x), 4294967296.0);
  return static_cast<std::int32_t>(static_cast<std::uint32_t>(static_cast<std::int64_t>(t)));
}
/** x || 1 */
inline double or_one(double x) { return x == 0 || std::isnan(x) ? 1 : x; }
/** Math.sign */
inline double sign(double x) { return x > 0 ? 1 : x < 0 ? -1 : x; }
inline double sat(double v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
inline std::size_t idx(int i) { return static_cast<std::size_t>(i); }
/** Math.max(...a): -Infinity on nothing. */
inline double max_of(std::span<const double> a) {
  double m = -kInf;
  for (const double v : a) m = js::max(m, v);
  return m;
}
inline double min_of(std::span<const double> a) {
  double m = kInf;
  for (const double v : a) m = js::min(m, v);
  return m;
}
/** a % b on a bearing: wraps into 0..TAU. */
inline double wrap_turn(double a) { return std::fmod(std::fmod(a, kTau) + kTau, kTau); }
inline double apart(double a, double b) {
  const double d = wrap_turn(a - b);
  return d > kPi ? kTau - d : d;
}
/** An array read that gives undefined (NaN once it's used as a number) past the end. */
inline double read(std::span<const double> a, int i) { return i < 0 || static_cast<std::size_t>(i) >= a.size() ? kNaN : a[static_cast<std::size_t>(i)]; }

}  // namespace keel::city_detail
