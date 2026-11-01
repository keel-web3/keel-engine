// Deterministic math: the transcendental functions simulation and generation use, the same to the last bit on every CPU and
// every compiler -- KEEL's packages/core/src/dmath.ts, natively.
//
// WHY. std::sin and friends come from the platform's libm, which differs between macOS, glibc, MSVC and Android's bionic, and
// even the same source differs once a compiler fuses a*b+c into one FMA (it rounds once instead of twice). The TypeScript engine
// pins these functions to Sun's fdlibm 5.3 (the uClibc copy SDL3 vendors) compiled without contraction, and anything stored,
// hashed, replayed or that decides WHICH shape is built goes through them. KEEL native must give the same bits.
//
// WHAT.
//   dsin dcos dtan datan datan2 dexp dlog dlog10 dpow dscalbn   the vendored fdlibm C sources themselves (src/core/fdlibm_*.c,
//                                                               symbols renamed keel_fdlibm_*), built with -ffp-contract=off;
//                                                               dpow adds ECMAScript's NaN for 1 ** NaN and (+-1) ** (+-Infinity)
//   dcbrt                                                       FreeBSD's s_cbrt.c (V8's own), as dmath.ts ports it
//   dasin dacos dlog2                                           built from the above exactly as dmath.ts builds them
//   dhypot dlen                                                 V8's Math.hypot algorithm (normalise by the largest, Kahan-sum
//                                                               the squares in argument order, sqrt, rescale)
// std::sqrt, fabs, floor and the four arithmetic operators are exact by IEEE 754, so they are used as they are.
//
// Held to the bit by test/core/test_dmath.cpp against native/vectors/dmath-table.txt (the reference fdlibm's own outputs, the
// table the TypeScript is tested against) and dmath-built.txt (what dmath.ts itself returns for the built functions).
//
// RULE (as in the TypeScript's docs/CONVENTIONS.md): anything stored, compared, replayed or hashed, anything that decides which
// unit or shape -- these. Presentation (a shader, a particle's sparkle) may use std::.
#pragma once

#include <array>
#include <span>

namespace keel {

double dsin(double x);
double dcos(double x);
double dtan(double x);
double datan(double x);
double datan2(double y, double x);
double dexp(double x);
double dlog(double x);
double dlog10(double x);
/** log2: the exponent exactly plus dlog of the mantissa over ln 2, so a power of two is its exact integer. */
double dlog2(double x);
/** Math.pow / `**`, ECMAScript's special cases included. */
double dpow(double x, double y);
double dcbrt(double x);
/** x * 2^n, exactly. */
double dscalbn(double x, int n);
/** atan2(x, sqrt((1-x)(1+x))). */
double dasin(double x);
/** 2 atan2(sqrt(1-x), sqrt(1+x)). */
double dacos(double x);
/** Math.hypot(a, b) to the bit. */
double dhypot(double a, double b);
/** Math.hypot(a, b, c) to the bit (not dhypot(dhypot(a, b), c): the three squares are summed together). */
double dhypot(double a, double b, double c);
/** |v| of a vec3: dhypot of its three components. */
/** Math.hypot of any number of arguments, to the bit. */
double dhypot(std::span<const double> v);
inline double dlen(const std::array<double, 3>& v) { return dhypot(v[0], v[1], v[2]); }

/** JavaScript's Math.PI. */
inline constexpr double kPi = 3.141592653589793;

}  // namespace keel
