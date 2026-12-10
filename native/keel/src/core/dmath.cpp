// keel/dmath.hpp: the fdlibm functions are the vendored C (fdlibm_*.c); this file is their C++ face plus the functions dmath.ts
// builds itself (cbrt, asin, acos, log2, hypot), line for line in the TypeScript's operation order. Every line here is plain
// IEEE arithmetic on doubles, and the build turns FMA contraction off, so each function is one fixed sequence of correctly
// rounded operations.
#include "keel/dmath.hpp"

#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>

#include "fdlibm_math_libm.h"

namespace keel {
namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

// The words of a double, as the TypeScript's hiWord (signed, C's int32_t) / loWord (unsigned) / fromWords / withHi.
inline std::int32_t hi_word(double x) { return static_cast<std::int32_t>(static_cast<std::uint32_t>(std::bit_cast<std::uint64_t>(x) >> 32)); }
inline std::uint32_t lo_word(double x) { return static_cast<std::uint32_t>(std::bit_cast<std::uint64_t>(x)); }
inline double from_words(std::uint32_t hi, std::uint32_t lo) { return std::bit_cast<double>((std::uint64_t{hi} << 32) | lo); }
inline double with_hi(double x, std::uint32_t hi) { return from_words(hi, lo_word(x)); }

constexpr double kTwo54 = 1.80143985094819840000e+16;
constexpr double kInvLn2 = 1.44269504088896338700e+00;

}  // namespace

double dsin(double x) { return keel_fdlibm_sin(x); }
double dcos(double x) { return keel_fdlibm_cos(x); }
double dtan(double x) { return keel_fdlibm_tan(x); }
double datan(double x) { return keel_fdlibm_atan(x); }
double datan2(double y, double x) { return keel_fdlibm_atan2(y, x); }
double dexp(double x) { return keel_fdlibm_exp(x); }
double dlog(double x) { return keel_fdlibm_log(x); }
double dlog10(double x) { return keel_fdlibm_log10(x); }
double dscalbn(double x, int n) { return keel_fdlibm_scalbn(x, n); }

double dpow(double x, double y) {
  // ECMAScript, not C: x ** 0 is 1 even for NaN x (C agrees), but 1 ** NaN and (+-1) ** (+-Infinity) are NaN (C says 1).
  if (y == 0) return 1;
  if (std::isnan(y)) return kNaN;
  if (std::isinf(y) && std::fabs(x) == 1) return kNaN;
  return keel_fdlibm_pow(x, y);
}

double dlog2(double x) {
  if (!(x > 0) || x == kInf) return dlog(x);
  std::int32_t hx = hi_word(x);
  int k = 0;
  if (hx < 0x00100000) {
    x *= kTwo54;
    k -= 54;
    hx = hi_word(x);
  }
  k += (hx >> 20) - 1023;
  const double m = with_hi(x, static_cast<std::uint32_t>((hx & 0x000fffff) | 0x3ff00000));  // [1, 2)
  return static_cast<double>(k) + dlog(m) * kInvLn2;
}

// FreeBSD's s_cbrt.c (fdlibm's successor and V8's Math.cbrt), as dmath.ts has it.
double dcbrt(double x) {
  constexpr std::uint32_t B1 = 715094163;  // (1023 - 1023/3 - 0.03306235651) * 2^20
  constexpr std::uint32_t B2 = 696219795;  // (1023 - 1023/3 - 54/3 - 0.03306235651) * 2^20
  constexpr double P0 = 1.87595182427177009643, P1 = -1.88497979543377169875, P2 = 1.621429720105354466140,
                   P3 = -0.758397934778766047437, P4 = 0.145996192886612446982;
  std::uint32_t hx = static_cast<std::uint32_t>(hi_word(x));
  const std::uint32_t low = lo_word(x);
  const std::uint32_t sign = hx & 0x80000000u;
  hx ^= sign;
  if (hx >= 0x7ff00000) return x + x;  // NaN, inf
  double t;
  if (hx < 0x00100000) {  // zero or subnormal
    if ((hx | low) == 0) return x;
    t = from_words(0x43500000, 0) * x;  // 2^54 x
    t = from_words(sign | ((static_cast<std::uint32_t>(hi_word(t)) & 0x7fffffff) / 3 + B2), 0);
  } else {
    t = from_words(sign | (hx / 3 + B1), 0);
  }
  // To 23 bits: cbrt(x) = t cbrt(x/t^3) ~= t P(t^3/x).
  double r = (t * t) * (t / x);
  t = t * ((P0 + r * (P1 + r * P2)) + ((r * r) * r) * (P3 + r * P4));
  // Round t away from zero to 23 bits.
  t = std::bit_cast<double>((std::bit_cast<std::uint64_t>(t) + 0x80000000ull) & 0xffffffffc0000000ull);
  // One Newton step to 53 bits.
  const double s = t * t;
  r = x / s;
  const double w = t + t;
  r = (r - t) / (w + r);
  return t + t * r;
}

double dasin(double x) {
  if (std::isnan(x) || x > 1 || x < -1) return kNaN;
  return datan2(x, std::sqrt((1 - x) * (1 + x)));
}

double dacos(double x) {
  if (std::isnan(x) || x > 1 || x < -1) return kNaN;
  return 2 * datan2(std::sqrt(1 - x), std::sqrt(1 + x));
}

double dhypot(double a, double b) {
  const double x = std::fabs(a), y = std::fabs(b);
  if (x == kInf || y == kInf) return kInf;
  if (std::isnan(x) || std::isnan(y)) return kNaN;
  const double max = x > y ? x : y;
  if (max == 0) return 0;
  double n = x / max;
  double sum = n * n;  // (0 + (n*n - 0): exact)
  double comp = 0;
  n = y / max;
  const double summand = n * n - comp;
  const double pre = sum + summand;
  comp = (pre - sum) - summand;
  sum = pre;
  (void)comp;
  return std::sqrt(sum) * max;
}

double dhypot(double a, double b, double c) {
  const double x = std::fabs(a), y = std::fabs(b), z = std::fabs(c);
  if (x == kInf || y == kInf || z == kInf) return kInf;
  if (std::isnan(x) || std::isnan(y) || std::isnan(z)) return kNaN;
  double max = x > y ? x : y;
  if (z > max) max = z;
  if (max == 0) return 0;
  double n = x / max;
  double sum = n * n;
  double comp = 0;
  n = y / max;
  double summand = n * n - comp;
  double pre = sum + summand;
  comp = (pre - sum) - summand;
  sum = pre;
  n = z / max;
  summand = n * n - comp;
  pre = sum + summand;
  sum = pre;
  return std::sqrt(sum) * max;
}

double dhypot(std::span<const double> v) {
  double max = 0;
  bool nan = false;
  for (const double a : v) {
    const double x = std::fabs(a);
    if (x == kInf) return kInf;
    if (std::isnan(x)) nan = true;
    else if (x > max) max = x;
  }
  if (nan) return kNaN;
  if (max == 0) return 0;
  double sum = 0, comp = 0;
  for (const double a : v) {
    const double n = std::fabs(a) / max, summand = n * n - comp, pre = sum + summand;
    comp = (pre - sum) - summand;
    sum = pre;
  }
  return std::sqrt(sum) * max;
}

}  // namespace keel
