// molten.hpp, the small runtime every generated header includes. `build` writes it beside the output.
#include "lower_cpp.hpp"

namespace molten {

const char* const kRuntimeHeader = R"RUNTIME(// molten.hpp: what generated Molten C++ calls. Written by `molten build`. Do not edit.
// Build with -ffp-contract=off, so a * b + c is never fused and every backend gets the same bits.
// The pragma is a second guard for clang. Compilers that ignore it still need the flag.
#pragma once
#pragma STDC FP_CONTRACT OFF
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <type_traits>
#include <vector>

namespace mol {

inline constexpr double TICK = 120;
inline constexpr double inf = std::numeric_limits<double>::infinity();

struct Vec3 {
  double x = 0, y = 0, z = 0;
};

inline Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec3 operator-(Vec3 a) { return {-a.x, -a.y, -a.z}; }
inline Vec3 operator*(Vec3 a, double s) { return {a.x * s, a.y * s, a.z * s}; }
inline Vec3 operator*(double s, Vec3 a) { return {s * a.x, s * a.y, s * a.z}; }
inline Vec3 operator/(Vec3 a, double s) { return {a.x / s, a.y / s, a.z / s}; }

// Signed integers wrap. C++ signed overflow is undefined, so these go through unsigned.
template <class T> constexpr T add(T a, T b) { using U = std::make_unsigned_t<T>; return T(U(a) + U(b)); }
template <class T> constexpr T sub(T a, T b) { using U = std::make_unsigned_t<T>; return T(U(a) - U(b)); }
template <class T> constexpr T mul(T a, T b) { using U = std::make_unsigned_t<T>; return T(U(U(a) * U(b))); }
template <class T> constexpr T neg(T a) { using U = std::make_unsigned_t<T>; return T(U(0) - U(a)); }

// A shift count wraps to the type's width, as it does in WASM and JS.
template <class T> constexpr T shl(T a, int n) { using U = std::make_unsigned_t<T>; return T(U(U(a) << (n & (sizeof(T) * 8 - 1)))); }
template <class T> constexpr T shr(T a, int n) { return T(a >> (n & (sizeof(T) * 8 - 1))); }

// x ^ n by repeated multiplication. std::pow isn't exact across engines.
template <class T> constexpr T pow(T base, int32_t n) {
  bool invert = n < 0;
  uint32_t left = invert ? uint32_t(0) - uint32_t(n) : uint32_t(n);
  T out = T(1);
  T square = base;
  while (left != 0) {
    if (left & 1u) {
      if constexpr (std::is_integral_v<T> && std::is_signed_v<T>) out = mul(out, square); else out = T(out * square);
    }
    left >>= 1;
    if (left != 0) {
      if constexpr (std::is_integral_v<T> && std::is_signed_v<T>) square = mul(square, square); else square = T(square * square);
    }
  }
  if constexpr (std::is_floating_point_v<T>) return invert ? T(1) / out : out;
  else return invert ? T(0) : out;
}

// A real number to an integer: drop the fraction, then wrap, as JS `| 0` does. NaN and infinity give 0.
template <class T> inline T to_int(double x) {
  if (!(std::fabs(x) < std::numeric_limits<double>::infinity())) return T(0);
  double whole = std::trunc(x);
  if (std::fabs(whole) < 9223372036854775808.0) return T(uint64_t(int64_t(whole)));
  double low = std::fmod(whole, 18446744073709551616.0);
  if (low < 0) low += 18446744073709551616.0;
  return T(uint64_t(low));
}

inline double floor(double x) { return std::floor(x); }
inline float floor(float x) { return std::floor(x); }
inline double ceil(double x) { return std::ceil(x); }
inline float ceil(float x) { return std::ceil(x); }
inline double sqrt(double x) { return std::sqrt(x); }
inline float sqrt(float x) { return std::sqrt(x); }
inline double abs(double x) { return std::fabs(x); }
inline float abs(float x) { return std::fabs(x); }
template <class T> constexpr T abs(T x) requires std::is_integral_v<T> { return x < 0 ? neg(x) : x; }

// Rounds halves up, as JS Math.round does.
inline double round(double x) {
  double down = std::floor(x);
  return x - down >= 0.5 ? down + 1 : down;
}

// min and max match JS Math.min and Math.max: NaN wins, and -0 is below 0.
template <class T> inline T min(T a, T b) {
  if constexpr (std::is_floating_point_v<T>) {
    if (a != a) return a;
    if (b != b) return b;
    if (a == 0 && b == 0) return std::signbit(a) ? a : b;
  }
  return b < a ? b : a;
}

template <class T> inline T max(T a, T b) {
  if constexpr (std::is_floating_point_v<T>) {
    if (a != a) return a;
    if (b != b) return b;
    if (a == 0 && b == 0) return std::signbit(a) ? b : a;
  }
  return b > a ? b : a;
}

template <class T> inline T mix(T a, T b, T t) { return a + t * (b - a); }

// The integer in 0..count that's equal to value modulo count.
template <class T> constexpr T wrap(T value, T count) {
  T left = value % count;
  return left < 0 ? T(left + count) : left;
}

inline double length(Vec3 a) { return std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z); }
inline Vec3 unit(Vec3 a) {
  double l = length(a);
  return {a.x / l, a.y / l, a.z / l};
}

}  // namespace mol
)RUNTIME";

}  // namespace molten
