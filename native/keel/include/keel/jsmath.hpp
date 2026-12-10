// JavaScript's presentation math to the bit: Math.sin, Math.cos, Math.exp, Math.pow (and `**`) and Math.atan2 exactly as the
// Node that writes KEEL's golden vectors computes them -- Node 26 on Apple silicon (arm64), run with --no-use-std-math-pow so
// Math.pow is V8's own (V8 14 otherwise hands it to the platform's std::pow; its legacy pow is 12.4's, line for line).
//
// WHY. KEEL's TypeScript keeps two kinds of math. What is stored, hashed or replayed goes through dmath (fdlibm 5.3, no fused
// multiply-adds: the same bits everywhere; keel/dmath.hpp). Presentation -- a sprite's light, a flame's noise, a particle's
// path -- calls plain Math.*, and its pixels are still what the CRUCIBLE cartridge ships. Plain Math.* is neither fdlibm 5.3
// nor the platform's libm: V8 carries its own fdlibm port (src/base/ieee754.cc), and clang builds it with -ffp-contract=on,
// so on arm64 every `a * b + c` in it is one fused multiply-add (rounded once). Measured over 2 million arguments, fdlibm 5.3
// (keel::dsin and friends) rounds Math.sin differently in 1 call of 170, Math.atan2 1 of 600, Math.exp 1 of 2000 (and V8's pow
// is its own variant: 1 of 22); Apple's libm (std::) in 1 of 23 down to 1 of 6.
//
// WHAT. V8 12.4's ieee754.cc sin, cos, tan, asin, acos, exp, log, atan2 (with atan, the kernels and the pi/2 reductions) and pow, ported line for
// line, with std::fma written exactly where clang contracts on arm64 (found from its IR: each fused site is commented). The
// rest of KEEL builds with contraction off, so these give the arm64 V8's bits on every CPU and compiler: an x64 Steam build
// draws what the Apple silicon Mac drew. (Node on x64 itself rounds a few calls the other way: it has no FMA in its baseline.)
// Held to the bit by test/specimen/test_jsmath.cpp against native/vectors/js-math.json (200 000 arguments per function).
//
// Math.hypot needs no twin: keel::dhypot is V8's algorithm already.
#pragma once

namespace keel::jsmath {

/** Math.sin. */
double sin(double x);
/** Math.cos. */
double cos(double x);
/** Math.exp. */
double exp(double x);
/** Math.pow and `**` (ECMAScript's NaN for 1 ** NaN and (+-1) ** (+-Infinity) included; x ** 2 is x * x). */
double pow(double x, double y);
/** Math.atan2. */
double atan2(double y, double x);
/** Math.atan. */
double atan(double x);
/** Math.tan. */
double tan(double x);
/** Math.asin. */
double asin(double x);
/** Math.acos. */
double acos(double x);
/** Math.log. */
double log(double x);
/** Math.log2: V8's own, not dlog2 (133 of the integers to 7000 round differently). */
double log2(double x);
/** Math.cbrt: fdlibm's, which V8's is; 4 million draws on [0, 1) gave no bit apart from dcbrt. Only here so a hostMath module can have it. */
double cbrt(double x);
/** Math.round: the integer above on a tie, and -0 from a negative that rounds to zero. */
double round(double x);

}  // namespace keel::jsmath
