// molten.hpp, the small runtime every generated header includes. `build` writes it beside the output.
#include "lower_cpp.hpp"

namespace molten {

const char* const kRuntimeHeader = R"RUNTIME(// molten.hpp: what generated Molten C++ calls. Written by `molten build`. Do not edit.
// Build with -ffp-contract=off, so a * b + c is never fused and every backend gets the same bits.
// The pragma is a second guard for clang. Compilers that ignore it still need the flag.
#pragma once
#pragma STDC FP_CONTRACT OFF
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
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

template <class T> inline bool in_range(T x, T low, T high) { return x >= low && x <= high; }

// Which rows of a face a query holds. near is every row closer than `radius`, in row order.
using Rows = std::vector<uint32_t>;

template <class Place> inline Rows near(size_t count, Place place, Vec3 at, double radius) {
  Rows out;
  for (size_t i = 0; i < count; i += 1) {
    Vec3 d = place(i) - at;
    if (d.x * d.x + d.y * d.y + d.z * d.z < radius * radius) out.push_back(uint32_t(i));
  }
  return out;
}

template <class Test> inline Rows where(const Rows& rows, Test test) {
  Rows out;
  for (uint32_t i : rows) {
    if (test(i)) out.push_back(i);
  }
  return out;
}

// Exact bits, for golden vectors.
constexpr double bits(uint64_t b) { return std::bit_cast<double>(b); }
constexpr uint64_t bits_of(double x) { return std::bit_cast<uint64_t>(x); }
inline bool same(double a, double b) { return bits_of(a) == bits_of(b); }
inline bool same(float a, float b) { return std::bit_cast<uint32_t>(a) == std::bit_cast<uint32_t>(b); }
template <class T> inline bool same(T a, T b) requires std::is_integral_v<T> { return a == b; }
inline bool same(Vec3 a, Vec3 b) { return same(a.x, b.x) && same(a.y, b.y) && same(a.z, b.z); }

// What the vectors and always lines found. Plain text, so it works in a WASM with no libc output.
struct Report {
  int checks = 0;
  int failures = 0;
  size_t used = 0;
  char text[2048] = {};
  void put(const char* s) {
    while (*s != 0 && used + 1 < sizeof(text)) text[used++] = *s++;
  }
  void put(uint64_t v) {
    const char* digits = "0123456789abcdef";
    for (int shift = 60; shift >= 0; shift -= 4) {
      char one[2] = {digits[(v >> shift) & 15], 0};
      put(one);
    }
  }
  void check(bool ok, const char* what, uint64_t which) {
    checks += 1;
    if (ok) return;
    failures += 1;
    put(what);
    put(" failed at ");
    put(which);
    put("\n");
  }
};

// Seeded stand-ins for `any` and `unit` in an always line. `any` real numbers span sizes from
// 2^-8 up to 2^32, either sign. They're always finite: an always line says nothing about NaN.
struct Sample {
  uint64_t state;
  uint64_t next() {
    state += 0x9e3779b97f4a7c15ull;
    uint64_t z = state;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return z ^ (z >> 31);
  }
  double real() {
    double whole = double(next() >> 11) / 9007199254740992.0;
    int size = int(next() % 40) - 8;
    double sized = size >= 0 ? whole * double(uint64_t(1) << size) : whole / double(uint64_t(1) << -size);
    return next() & 1 ? -sized : sized;
  }
  template <class T> T any() {
    if constexpr (std::is_floating_point_v<T>) return T(real());
    else return T(next());
  }
  Vec3 direction() {
    double x = double(next() >> 11) / 4503599627370496.0 - 1;
    double y = double(next() >> 11) / 4503599627370496.0 - 1;
    double z = double(next() >> 11) / 4503599627370496.0 - 1;
    return unit(Vec3{x, y, z});
  }
};

}  // namespace mol
)RUNTIME";

}  // namespace molten
