// keel/jsmath.hpp: V8 12.4's src/base/ieee754.cc (sin, cos, tan, asin, acos, exp, log, atan, atan2, pow and what they call), with every
// multiply-add clang fuses on arm64 written as std::fma ("FMA" marks each; the operand order is clang's fmuladd's).
//
// ====================================================
// Copyright (C) 1993 by Sun Microsystems, Inc. All rights reserved.
//
// Developed at SunSoft, a Sun Microsystems, Inc. business.
// Permission to use, copy, modify, and distribute this
// software is freely granted, provided that this notice
// is preserved.
// ====================================================
//
// The original source code covered by the above license above has been modified significantly by Google Inc.
// Copyright 2016 the V8 project authors. All rights reserved. (BSD-style license: Use of this source code is governed by a
// BSD-style license that can be found in V8's LICENSE file.)
//
// The fused sites are clang's: for `a * b + c`, `c + a * b`, `a * b - c` and `c - a * b` within one expression it emits one
// llvm.fmuladd (the left operand's product first when both are products), which arm64 lowers to one fmadd. A product of two
// constants is folded before that and so never fused. This file is built, like the rest of KEEL, with contraction off: nothing
// here fuses except where std::fma says so.
#include "keel/jsmath.hpp"

#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>

#include "keel/dmath.hpp"

namespace keel::jsmath {
namespace {

using std::fma;

inline std::int32_t high_word(double d) { return static_cast<std::int32_t>(static_cast<std::uint32_t>(std::bit_cast<std::uint64_t>(d) >> 32)); }
inline std::uint32_t low_word(double d) { return static_cast<std::uint32_t>(std::bit_cast<std::uint64_t>(d)); }
inline double from_words(std::uint32_t hi, std::uint32_t lo) { return std::bit_cast<double>((static_cast<std::uint64_t>(hi) << 32) | lo); }
inline void set_high_word(double& d, std::int32_t v) { d = from_words(static_cast<std::uint32_t>(v), low_word(d)); }
inline void set_low_word(double& d, std::uint32_t v) { d = from_words(static_cast<std::uint32_t>(high_word(d)), v); }

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

int kernel_rem_pio2(const double* x, double* y, int e0, int nx, int prec, const std::int32_t* ipio2) {
  static constexpr int init_jk[] = {2, 3, 4, 6};
  static constexpr double PIo2[] = {
      1.57079625129699707031e+00, 7.54978941586159635335e-08, 5.39030252995776476554e-15, 3.28200341580791294123e-22,
      1.27065575308067607349e-29, 1.22933308981111328932e-36, 2.73370053816464559624e-44, 2.16741683877804819444e-51,
  };
  constexpr double zero = 0.0, one = 1.0, two24 = 1.67772160000000000000e+07, twon24 = 5.96046447753906250000e-08;

  std::int32_t jz, jx, jv, jp, jk, carry, n, iq[20], i, j, k, m, q0, ih;
  double z, fw, f[20], fq[20], q[20];

  jk = init_jk[prec];
  jp = jk;
  jx = nx - 1;
  jv = (e0 - 3) / 24;
  if (jv < 0) jv = 0;
  q0 = e0 - 24 * (jv + 1);

  j = jv - jx;
  m = jx + jk;
  for (i = 0; i <= m; i++, j++) f[i] = (j < 0) ? zero : static_cast<double>(ipio2[j]);

  for (i = 0; i <= jk; i++) {
    for (j = 0, fw = 0.0; j <= jx; j++) fw = fma(x[j], f[jx + i - j], fw);  // FMA
    q[i] = fw;
  }

  jz = jk;
recompute:
  for (i = 0, j = jz, z = q[jz]; j > 0; i++, j--) {
    fw = static_cast<double>(static_cast<std::int32_t>(twon24 * z));
    iq[i] = static_cast<std::int32_t>(fma(-two24, fw, z));  // FMA
    z = q[j - 1] + fw;
  }

  z = std::scalbn(z, q0);
  z = fma(-8.0, std::floor(z * 0.125), z);  // FMA (z -= 8.0 * floor(z * 0.125))
  n = static_cast<std::int32_t>(z);
  z -= static_cast<double>(n);
  ih = 0;
  if (q0 > 0) {
    i = (iq[jz - 1] >> (24 - q0));
    n += i;
    iq[jz - 1] -= i << (24 - q0);
    ih = iq[jz - 1] >> (23 - q0);
  } else if (q0 == 0) {
    ih = iq[jz - 1] >> 23;
  } else if (z >= 0.5) {
    ih = 2;
  }

  if (ih > 0) {
    n += 1;
    carry = 0;
    for (i = 0; i < jz; i++) {
      j = iq[i];
      if (carry == 0) {
        if (j != 0) {
          carry = 1;
          iq[i] = 0x1000000 - j;
        }
      } else {
        iq[i] = 0xFFFFFF - j;
      }
    }
    if (q0 > 0) {
      switch (q0) {
        case 1:
          iq[jz - 1] &= 0x7FFFFF;
          break;
        case 2:
          iq[jz - 1] &= 0x3FFFFF;
          break;
      }
    }
    if (ih == 2) {
      z = one - z;
      if (carry != 0) z -= std::scalbn(one, q0);
    }
  }

  if (z == zero) {
    j = 0;
    for (i = jz - 1; i >= jk; i--) j |= iq[i];
    if (j == 0) {
      for (k = 1; jk >= k && iq[jk - k] == 0; k++) {
      }
      for (i = jz + 1; i <= jz + k; i++) {
        f[jx + i] = ipio2[jv + i];
        for (j = 0, fw = 0.0; j <= jx; j++) fw = fma(x[j], f[jx + i - j], fw);  // FMA
        q[i] = fw;
      }
      jz += k;
      goto recompute;
    }
  }

  if (z == 0.0) {
    jz -= 1;
    q0 -= 24;
    while (iq[jz] == 0) {
      jz--;
      q0 -= 24;
    }
  } else {
    z = std::scalbn(z, -q0);
    if (z >= two24) {
      fw = static_cast<double>(static_cast<std::int32_t>(twon24 * z));
      iq[jz] = static_cast<std::int32_t>(fma(-two24, fw, z));  // FMA
      jz += 1;
      q0 += 24;
      iq[jz] = static_cast<std::int32_t>(fw);
    } else {
      iq[jz] = static_cast<std::int32_t>(z);
    }
  }

  fw = std::scalbn(one, q0);
  for (i = jz; i >= 0; i--) {
    q[i] = fw * iq[i];
    fw *= twon24;
  }

  for (i = jz; i >= 0; i--) {
    for (fw = 0.0, k = 0; k <= jp && k <= jz - i; k++) fw = fma(PIo2[k], q[i + k], fw);  // FMA
    fq[jz - i] = fw;
  }

  switch (prec) {
    case 0:
      fw = 0.0;
      for (i = jz; i >= 0; i--) fw += fq[i];
      y[0] = (ih == 0) ? fw : -fw;
      break;
    case 1:
    case 2:
      fw = 0.0;
      for (i = jz; i >= 0; i--) fw += fq[i];
      y[0] = (ih == 0) ? fw : -fw;
      fw = fq[0] - fw;
      for (i = 1; i <= jz; i++) fw += fq[i];
      y[1] = (ih == 0) ? fw : -fw;
      break;
    case 3:
      for (i = jz; i > 0; i--) {
        fw = fq[i - 1] + fq[i];
        fq[i] += fq[i - 1] - fw;
        fq[i - 1] = fw;
      }
      for (i = jz; i > 1; i--) {
        fw = fq[i - 1] + fq[i];
        fq[i] += fq[i - 1] - fw;
        fq[i - 1] = fw;
      }
      for (fw = 0.0, i = jz; i >= 2; i--) fw += fq[i];
      if (ih == 0) {
        y[0] = fq[0];
        y[1] = fq[1];
        y[2] = fw;
      } else {
        y[0] = -fq[0];
        y[1] = -fq[1];
        y[2] = -fw;
      }
  }
  return n & 7;
}

std::int32_t rem_pio2(double x, double* y) {
  static constexpr std::int32_t two_over_pi[] = {
      0xA2F983, 0x6E4E44, 0x1529FC, 0x2757D1, 0xF534DD, 0xC0DB62, 0x95993C, 0x439041, 0xFE5163, 0xABDEBB, 0xC561B7, 0x246E3A,
      0x424DD2, 0xE00649, 0x2EEA09, 0xD1921C, 0xFE1DEB, 0x1CB129, 0xA73EE8, 0x8235F5, 0x2EBB44, 0x84E99C, 0x7026B4, 0x5F7E41,
      0x3991D6, 0x398353, 0x39F49C, 0x845F8B, 0xBDF928, 0x3B1FF8, 0x97FFDE, 0x05980F, 0xEF2F11, 0x8B5A0A, 0x6D1F6D, 0x367ECF,
      0x27CB09, 0xB74F46, 0x3F669E, 0x5FEA2D, 0x7527BA, 0xC7EBE5, 0xF17B3D, 0x0739F7, 0x8A5292, 0xEA6BFB, 0x5FB11F, 0x8D5D08,
      0x560330, 0x46FC7B, 0x6BABF0, 0xCFBC20, 0x9AF436, 0x1DA9E3, 0x91615E, 0xE61B08, 0x659985, 0x5F14A0, 0x68408D, 0xFFD880,
      0x4D7327, 0x310606, 0x1556CA, 0x73A8C9, 0x60E27B, 0xC08C6B,
  };
  static constexpr std::int32_t npio2_hw[] = {
      0x3FF921FB, 0x400921FB, 0x4012D97C, 0x401921FB, 0x401F6A7A, 0x4022D97C, 0x4025FDBB, 0x402921FB,
      0x402C463A, 0x402F6A7A, 0x4031475C, 0x4032D97C, 0x40346B9C, 0x4035FDBB, 0x40378FDB, 0x403921FB,
      0x403AB41B, 0x403C463A, 0x403DD85A, 0x403F6A7A, 0x40407E4C, 0x4041475C, 0x4042106C, 0x4042D97C,
      0x4043A28C, 0x40446B9C, 0x404534AC, 0x4045FDBB, 0x4046C6CB, 0x40478FDB, 0x404858EB, 0x404921FB,
  };
  constexpr double zero = 0.00000000000000000000e+00, half = 5.00000000000000000000e-01, two24 = 1.67772160000000000000e+07,
                   invpio2 = 6.36619772367581382433e-01, pio2_1 = 1.57079632673412561417e+00, pio2_1t = 6.07710050650619224932e-11,
                   pio2_2 = 6.07710050630396597660e-11, pio2_2t = 2.02226624879595063154e-21, pio2_3 = 2.02226624871116645580e-21,
                   pio2_3t = 8.47842766036889956997e-32;

  double z, w, t, r, fn;
  double tx[3];
  std::int32_t e0, i, j, nx, n, ix, hx;

  z = 0;
  hx = high_word(x);
  ix = hx & 0x7FFFFFFF;
  if (ix <= 0x3FE921FB) {
    y[0] = x;
    y[1] = 0;
    return 0;
  }
  if (ix < 0x4002D97C) {
    if (hx > 0) {
      z = x - pio2_1;
      if (ix != 0x3FF921FB) {
        y[0] = z - pio2_1t;
        y[1] = (z - y[0]) - pio2_1t;
      } else {
        z -= pio2_2;
        y[0] = z - pio2_2t;
        y[1] = (z - y[0]) - pio2_2t;
      }
      return 1;
    } else {
      z = x + pio2_1;
      if (ix != 0x3FF921FB) {
        y[0] = z + pio2_1t;
        y[1] = (z - y[0]) + pio2_1t;
      } else {
        z += pio2_2;
        y[0] = z + pio2_2t;
        y[1] = (z - y[0]) + pio2_2t;
      }
      return -1;
    }
  }
  if (ix <= 0x413921FB) {
    t = std::fabs(x);
    n = static_cast<std::int32_t>(fma(t, invpio2, half));  // FMA
    fn = static_cast<double>(n);
    r = fma(-fn, pio2_1, t);  // FMA
    w = fn * pio2_1t;
    if (n < 32 && ix != npio2_hw[n - 1]) {
      y[0] = r - w;
    } else {
      std::uint32_t high;
      j = ix >> 20;
      y[0] = r - w;
      high = static_cast<std::uint32_t>(high_word(y[0]));
      i = j - static_cast<std::int32_t>((high >> 20) & 0x7FF);
      if (i > 16) {
        t = r;
        w = fn * pio2_2;
        r = t - w;
        w = fma(fn, pio2_2t, -((t - r) - w));  // FMA
        y[0] = r - w;
        high = static_cast<std::uint32_t>(high_word(y[0]));
        i = j - static_cast<std::int32_t>((high >> 20) & 0x7FF);
        if (i > 49) {
          t = r;
          w = fn * pio2_3;
          r = t - w;
          w = fma(fn, pio2_3t, -((t - r) - w));  // FMA
          y[0] = r - w;
        }
      }
    }
    y[1] = (r - y[0]) - w;
    if (hx < 0) {
      y[0] = -y[0];
      y[1] = -y[1];
      return -n;
    }
    return n;
  }
  if (ix >= 0x7FF00000) {
    y[0] = y[1] = x - x;
    return 0;
  }
  set_low_word(z, low_word(x));
  e0 = (ix >> 20) - 1046;
  set_high_word(z, ix - static_cast<std::int32_t>(static_cast<std::uint32_t>(e0) << 20));
  for (i = 0; i < 2; i++) {
    tx[i] = static_cast<double>(static_cast<std::int32_t>(z));
    z = (z - tx[i]) * two24;
  }
  tx[2] = z;
  nx = 3;
  while (tx[nx - 1] == zero) nx--;
  n = kernel_rem_pio2(tx, y, e0, nx, 2, two_over_pi);
  if (hx < 0) {
    y[0] = -y[0];
    y[1] = -y[1];
    return -n;
  }
  return n;
}

inline double kernel_cos(double x, double y) {
  constexpr double one = 1.00000000000000000000e+00, C1 = 4.16666666666666019037e-02, C2 = -1.38888888888741095749e-03,
                   C3 = 2.48015872894767294178e-05, C4 = -2.75573143513906633035e-07, C5 = 2.08757232129817482790e-09,
                   C6 = -1.13596475577881948265e-11;
  double a, iz, z, r, qx;
  std::int32_t ix = high_word(x) & 0x7FFFFFFF;
  if (ix < 0x3E400000) {
    if (static_cast<int>(x) == 0) return one;
  }
  z = x * x;
  r = z * fma(z, fma(z, fma(z, fma(z, fma(z, C6, C5), C4), C3), C2), C1);  // FMA x5
  if (ix < 0x3FD33333) return one - fma(0.5, z, -fma(z, r, -(x * y)));  // FMA x2
  if (ix > 0x3FE90000) {
    qx = 0.28125;
  } else {
    qx = from_words(static_cast<std::uint32_t>(ix - 0x00200000), 0);
  }
  iz = fma(0.5, z, -qx);  // FMA
  a = one - qx;
  return a - (iz - fma(z, r, -(x * y)));  // FMA
}

inline double kernel_sin(double x, double y, int iy) {
  constexpr double half = 5.00000000000000000000e-01, S1 = -1.66666666666666324348e-01, S2 = 8.33333333332248946124e-03,
                   S3 = -1.98412698298579493134e-04, S4 = 2.75573137070700676789e-06, S5 = -2.50507602534068634195e-08,
                   S6 = 1.58969099521155010221e-10;
  double z, r, v;
  std::int32_t ix = high_word(x) & 0x7FFFFFFF;
  if (ix < 0x3E400000) {
    if (static_cast<int>(x) == 0) return x;
  }
  z = x * x;
  v = z * x;
  r = fma(z, fma(z, fma(z, fma(z, S6, S5), S4), S3), S2);  // FMA x4
  if (iy == 0) return fma(v, fma(z, r, S1), x);  // FMA x2
  return x - fma(-v, S1, fma(z, fma(half, y, -(v * r)), -y));  // FMA x3
}

inline double kernel_tan(double x, double y, int iy) {
  static constexpr double T[] = {3.33333333333334091986e-01, 1.33333333333201242699e-01, 5.39682539762260521377e-02, 2.18694882948595424599e-02, 8.86323982359930005737e-03,
                                 3.59207910759131235356e-03, 1.45620945432529025516e-03, 5.88041240820264096874e-04, 2.46463134818469906812e-04, 7.81794442939557092300e-05,
                                 7.14072491382608190305e-05, -1.85586374855275456654e-05, 2.59073051863633712884e-05};
  constexpr double one = 1.0, pio4 = 7.85398163397448278999e-01, pio4lo = 3.06161699786838301793e-17;
  double z, r, v, w, s;
  const std::int32_t hx = high_word(x), ix = hx & 0x7FFFFFFF;
  if (ix < 0x3E300000) {
    if (static_cast<int>(x) == 0) {
      const auto bits = std::bit_cast<std::uint64_t>(x);
      const auto low = static_cast<std::uint32_t>(bits);
      if (((static_cast<std::uint32_t>(ix) | low) | static_cast<std::uint32_t>(iy + 1)) == 0) return one / std::fabs(x);
      if (iy == 1) return x;
      w = x + y;
      z = std::bit_cast<double>(std::bit_cast<std::uint64_t>(w) & 0xFFFFFFFF00000000ull);
      v = y - (z - x);
      const double a = -1.0 / w;
      const double t = std::bit_cast<double>(std::bit_cast<std::uint64_t>(a) & 0xFFFFFFFF00000000ull);
      s = fma(t, z, 1.0);  // FMA
      return fma(a, fma(t, v, s), t);  // FMA x2
    }
  }
  if (ix >= 0x3FE59428) {
    if (hx < 0) {
      x = -x;
      y = -y;
    }
    z = pio4 - x;
    w = pio4lo - y;
    x = z + w;
    y = 0.0;
  }
  z = x * x;
  w = z * z;
  r = fma(w, fma(w, fma(w, fma(w, fma(w, T[11], T[9]), T[7]), T[5]), T[3]), T[1]);  // FMA x5
  v = z * fma(w, fma(w, fma(w, fma(w, fma(w, T[12], T[10]), T[8]), T[6]), T[4]), T[2]);  // FMA x5
  s = z * x;
  r = fma(z, fma(s, r + v, y), y);  // FMA x2
  r = fma(T[0], s, r);  // FMA
  w = x + r;
  if (ix >= 0x3FE59428) {
    v = iy;
    return static_cast<double>(1 - ((hx >> 30) & 2)) * (v - 2.0 * (x - (w * w / (w + v) - r)));
  }
  if (iy == 1) return w;
  z = std::bit_cast<double>(std::bit_cast<std::uint64_t>(w) & 0xFFFFFFFF00000000ull);
  v = r - (z - x);
  const double a = -1.0 / w;
  const double t = std::bit_cast<double>(std::bit_cast<std::uint64_t>(a) & 0xFFFFFFFF00000000ull);
  s = fma(t, z, 1.0);  // FMA
  return fma(a, fma(t, v, s), t);  // FMA x2
}

constexpr double kPio2Hi = 1.57079632679489655800e+00, kPio2Lo = 6.12323399573676603587e-17, kPio4Hi = 7.85398163397448278999e-01, kPS0 = 1.66666666666666657415e-01,
                 kPS1 = -3.25565818622400915405e-01, kPS2 = 2.01212532134862925881e-01, kPS3 = -4.00555345006794114027e-02, kPS4 = 7.91534994289814532176e-04,
                 kPS5 = 3.47933107596021167570e-05, kQS1 = -2.40339491173441421878e+00, kQS2 = 2.02094576023350569471e+00, kQS3 = -6.88283971605453293030e-01,
                 kQS4 = 7.70381505559019352791e-02;
// asin's and acos's two polynomials: p(z) in full, and q(z).
inline double arc_p(double z) { return z * fma(z, fma(z, fma(z, fma(z, fma(z, kPS5, kPS4), kPS3), kPS2), kPS1), kPS0); }  // FMA x5
inline double arc_q(double z) { return fma(z, fma(z, fma(z, fma(z, kQS4, kQS3), kQS2), kQS1), 1.0); }  // FMA x4

}  // namespace

double round(double x) {
  if (!std::isfinite(x)) return x;
  const double f = std::floor(x);
  const double r = (x - f >= 0.5) ? f + 1 : f;  // x - floor(x) is exact
  return (r == 0 && (x < 0 || std::signbit(x))) ? -0.0 : r;
}

double tan(double x) {
  double y[2], z = 0.0;
  std::int32_t n, ix = high_word(x) & 0x7FFFFFFF;
  if (ix <= 0x3FE921FB) return kernel_tan(x, z, 1);
  if (ix >= 0x7FF00000) return x - x;
  n = rem_pio2(x, y);
  return kernel_tan(y[0], y[1], 1 - ((n & 1) << 1));
}

double asin(double x) {
  double t = 0, w, p, q, c, r, s;
  const std::int32_t hx = high_word(x), ix = hx & 0x7FFFFFFF;
  if (ix >= 0x3FF00000) {
    if (((static_cast<std::uint32_t>(ix - 0x3FF00000)) | low_word(x)) == 0) return fma(x, kPio2Hi, x * kPio2Lo);  // FMA
    return kNaN;
  }
  if (ix < 0x3FE00000) {
    if (ix < 0x3E400000) return x;
    t = x * x;
    p = arc_p(t);
    q = arc_q(t);
    w = p / q;
    return fma(x, w, x);  // FMA
  }
  w = 1.0 - std::fabs(x);
  t = w * 0.5;
  p = arc_p(t);
  q = arc_q(t);
  s = std::sqrt(t);
  if (ix >= 0x3FEF3333) {
    w = p / q;
    t = kPio2Hi - fma(2.0, fma(s, w, s), -kPio2Lo);  // FMA x2
  } else {
    w = s;
    set_low_word(w, 0);
    c = fma(-w, w, t) / (s + w);  // FMA
    r = p / q;
    p = fma(2.0 * s, r, -fma(-2.0, c, kPio2Lo));  // FMA x2
    q = fma(-2.0, w, kPio4Hi);  // FMA
    t = kPio4Hi - (p - q);
  }
  return hx > 0 ? t : -t;
}

double acos(double x) {
  constexpr double pi = 3.14159265358979311600e+00;
  double z, p, q, r, w, s, c, df;
  const std::int32_t hx = high_word(x), ix = hx & 0x7FFFFFFF;
  if (ix >= 0x3FF00000) {
    if (((static_cast<std::uint32_t>(ix - 0x3FF00000)) | low_word(x)) == 0) return hx > 0 ? 0.0 : fma(2.0, kPio2Lo, pi);
    return kNaN;
  }
  if (ix < 0x3FE00000) {
    if (ix <= 0x3C600000) return kPio2Hi + kPio2Lo;
    z = x * x;
    p = arc_p(z);
    q = arc_q(z);
    r = p / q;
    return kPio2Hi - (x - fma(-x, r, kPio2Lo));  // FMA
  }
  if (hx < 0) {
    z = (1.0 + x) * 0.5;
    p = arc_p(z);
    q = arc_q(z);
    s = std::sqrt(z);
    r = p / q;
    w = fma(r, s, -kPio2Lo);  // FMA
    return fma(-2.0, s + w, pi);  // FMA
  }
  z = (1.0 - x) * 0.5;
  s = std::sqrt(z);
  df = s;
  set_low_word(df, 0);
  c = fma(-df, df, z) / (s + df);  // FMA
  p = arc_p(z);
  q = arc_q(z);
  r = p / q;
  w = fma(r, s, c);  // FMA
  return 2.0 * (df + w);
}

double log2(double x) {
  static const double two54 = 1.80143985094819840000e+16, ivln2hi = 1.44269504072144627571e+00, ivln2lo = 1.67517131648865118103e-10;
  static const double Lg1 = 6.666666666666735130e-01, Lg2 = 3.999999999940941908e-01, Lg3 = 2.857142874366239149e-01, Lg4 = 2.222219843214978396e-01, Lg5 = 1.818357216161805012e-01, Lg6 = 1.531383769920937332e-01, Lg7 = 1.479819860511658591e-01;
  std::uint64_t bits;
  std::memcpy(&bits, &x, 8);
  std::int32_t hx = static_cast<std::int32_t>(bits >> 32), k = 0;
  const std::uint32_t lx = static_cast<std::uint32_t>(bits);
  if (hx < 0x00100000) {
    if (((hx & 0x7fffffff) | lx) == 0) return -std::numeric_limits<double>::infinity();
    if (hx < 0) return std::numeric_limits<double>::quiet_NaN();
    k -= 54;
    x *= two54;
    std::memcpy(&bits, &x, 8);
    hx = static_cast<std::int32_t>(bits >> 32);
  }
  if (hx >= 0x7ff00000) return x + x;
  if (hx == 0x3ff00000 && static_cast<std::uint32_t>(bits) == 0) return 0.0;
  k += (hx >> 20) - 1023;
  hx &= 0x000fffff;
  const std::int32_t i = (hx + 0x95f64) & 0x100000;
  bits = (bits & 0xffffffffULL) | (static_cast<std::uint64_t>(static_cast<std::uint32_t>(hx | (i ^ 0x3ff00000))) << 32);
  std::memcpy(&x, &bits, 8);
  k += (i >> 20);
  const double y = static_cast<double>(k), f = x - 1.0, hfsq = 0.5 * f * f;
  const double s = f / (2.0 + f), z = s * s, w2 = z * z;
  const double t1 = w2 * fma(w2, fma(w2, Lg6, Lg4), Lg2);  // FMA x2
  const double t2 = z * fma(w2, fma(w2, fma(w2, Lg7, Lg5), Lg3), Lg1);  // FMA x3
  const double R = t2 + t1, r = s * (hfsq + R);
  double hi = f - hfsq;
  std::uint64_t hb;
  std::memcpy(&hb, &hi, 8);
  hb &= 0xffffffff00000000ULL;
  std::memcpy(&hi, &hb, 8);
  const double lo = (f - hi) - hfsq + r;
  double val_hi = hi * ivln2hi;
  double val_lo = fma(lo + hi, ivln2lo, lo * ivln2hi);  // FMA
  const double w = y + val_hi;
  val_lo += (y - w) + val_hi;
  val_hi = w;
  return val_lo + val_hi;
}

double cbrt(double x) { return dcbrt(x); }

double log(double x) {
  static constexpr double ln2_hi = 6.93147180369123816490e-01, ln2_lo = 1.90821492927058770002e-10, two54 = 1.80143985094819840000e+16,
                          Lg1 = 6.666666666666735130e-01, Lg2 = 3.999999999940941908e-01, Lg3 = 2.857142874366239149e-01, Lg4 = 2.222219843214978396e-01,
                          Lg5 = 1.818357216161805012e-01, Lg6 = 1.531383769920937332e-01, Lg7 = 1.479819860511658591e-01;
  double hfsq, f, s, z, R, w, t1, t2, dk;
  std::int32_t k = 0, hx = high_word(x), i, j;
  const std::uint32_t lx = low_word(x);
  if (hx < 0x00100000) {
    if (((static_cast<std::uint32_t>(hx) & 0x7FFFFFFF) | lx) == 0) return -std::numeric_limits<double>::infinity();
    if (hx < 0) return kNaN;
    k -= 54;
    x *= two54;
    hx = high_word(x);
  }
  if (hx >= 0x7FF00000) return x + x;
  k += (hx >> 20) - 1023;
  hx &= 0x000FFFFF;
  i = (hx + 0x95F64) & 0x100000;
  set_high_word(x, hx | (i ^ 0x3FF00000));
  k += (i >> 20);
  f = x - 1.0;
  if ((0x000FFFFF & (2 + hx)) < 3) {
    if (f == 0.0) {
      if (k == 0) return 0.0;
      dk = static_cast<double>(k);
      return fma(dk, ln2_hi, dk * ln2_lo);  // FMA
    }
    R = (f * f) * fma(-0.33333333333333333, f, 0.5);  // FMA
    if (k == 0) return f - R;
    dk = static_cast<double>(k);
    return fma(dk, ln2_hi, -(fma(-dk, ln2_lo, R) - f));  // FMA x2
  }
  s = f / (2.0 + f);
  dk = static_cast<double>(k);
  z = s * s;
  i = hx - 0x6147A;
  w = z * z;
  j = 0x6B851 - hx;
  t1 = w * fma(w, fma(w, Lg6, Lg4), Lg2);  // FMA x2
  t2 = z * fma(w, fma(w, fma(w, Lg7, Lg5), Lg3), Lg1);  // FMA x3
  i |= j;
  R = t2 + t1;
  if (i > 0) {
    hfsq = (0.5 * f) * f;
    if (k == 0) return f - fma(-s, hfsq + R, hfsq);  // FMA
    return fma(dk, ln2_hi, -((hfsq - fma(s, hfsq + R, dk * ln2_lo)) - f));  // FMA x2
  }
  if (k == 0) return fma(-s, f - R, f);  // FMA
  return fma(dk, ln2_hi, -(fma(s, f - R, -(dk * ln2_lo)) - f));  // FMA x2
}

double sin(double x) {
  double y[2], z = 0.0;
  std::int32_t n, ix = high_word(x) & 0x7FFFFFFF;
  if (ix <= 0x3FE921FB) return kernel_sin(x, z, 0);
  if (ix >= 0x7FF00000) return x - x;
  n = rem_pio2(x, y);
  switch (n & 3) {
    case 0:
      return kernel_sin(y[0], y[1], 1);
    case 1:
      return kernel_cos(y[0], y[1]);
    case 2:
      return -kernel_sin(y[0], y[1], 1);
    default:
      return -kernel_cos(y[0], y[1]);
  }
}

double cos(double x) {
  double y[2], z = 0.0;
  std::int32_t n, ix = high_word(x) & 0x7FFFFFFF;
  if (ix <= 0x3FE921FB) return kernel_cos(x, z);
  if (ix >= 0x7FF00000) return x - x;
  n = rem_pio2(x, y);
  switch (n & 3) {
    case 0:
      return kernel_cos(y[0], y[1]);
    case 1:
      return -kernel_sin(y[0], y[1], 1);
    case 2:
      return -kernel_cos(y[0], y[1]);
    default:
      return kernel_sin(y[0], y[1], 1);
  }
}

double exp(double x) {
  static constexpr double one = 1.0, halF[2] = {0.5, -0.5}, o_threshold = 7.09782712893383973096e+02,
                          u_threshold = -7.45133219101941108420e+02, ln2HI[2] = {6.93147180369123816490e-01, -6.93147180369123816490e-01},
                          ln2LO[2] = {1.90821492927058770002e-10, -1.90821492927058770002e-10}, invln2 = 1.44269504088896338700e+00,
                          P1 = 1.66666666666666019037e-01, P2 = -2.77777777770155933842e-03, P3 = 6.61375632143793436117e-05,
                          P4 = -1.65339022054652515390e-06, P5 = 4.13813679705723846039e-08, E = 2.718281828459045;
  static volatile double huge = 1.0e+300, twom1000 = 9.33263618503218878990e-302, two1023 = 8.988465674311579539e307;

  double y, hi = 0.0, lo = 0.0, c, t, twopk;
  std::int32_t k = 0, xsb;
  std::uint32_t hx = static_cast<std::uint32_t>(high_word(x));
  xsb = static_cast<std::int32_t>((hx >> 31) & 1);
  hx &= 0x7FFFFFFF;

  if (hx >= 0x40862E42) {
    if (hx >= 0x7FF00000) {
      if (((hx & 0xFFFFF) | low_word(x)) != 0) return x + x;
      return (xsb == 0) ? x : 0.0;
    }
    if (x > o_threshold) return huge * huge;
    if (x < u_threshold) return twom1000 * twom1000;
  }

  if (hx > 0x3FD62E42) {
    if (hx < 0x3FF0A2B2) {
      if (x == 1.0) return E;
      hi = x - ln2HI[xsb];
      lo = ln2LO[xsb];
      k = 1 - xsb - xsb;
    } else {
      k = static_cast<int>(fma(invln2, x, halF[xsb]));  // FMA
      t = k;
      hi = fma(-t, ln2HI[0], x);  // FMA
      lo = t * ln2LO[0];
    }
    x = hi - lo;
  } else if (hx < 0x3E300000) {
    if (huge + x > one) return one + x;
  } else {
    k = 0;
  }

  t = x * x;
  if (k >= -1021) {
    twopk = from_words(static_cast<std::uint32_t>(0x3FF00000 + static_cast<std::int32_t>(static_cast<std::uint32_t>(k) << 20)), 0);
  } else {
    twopk = from_words(0x3FF00000 + (static_cast<std::uint32_t>(k + 1000) << 20), 0);
  }
  c = fma(-t, fma(t, fma(t, fma(t, fma(t, P5, P4), P3), P2), P1), x);  // FMA x5
  if (k == 0) return one - ((x * c) / (c - 2.0) - x);
  y = one - ((lo - (x * c) / (2.0 - c)) - hi);
  if (k >= -1021) {
    if (k == 1024) return y * 2.0 * two1023;
    return y * twopk;
  }
  return y * twopk * twom1000;
}

double atan(double x) {
  static constexpr double atanhi[] = {4.63647609000806093515e-01, 7.85398163397448278999e-01, 9.82793723247329054082e-01,
                                      1.57079632679489655800e+00};
  static constexpr double atanlo[] = {2.26987774529616870924e-17, 3.06161699786838301793e-17, 1.39033110312309984516e-17,
                                      6.12323399573676603587e-17};
  static constexpr double aT[] = {
      3.33333333333329318027e-01, -1.99999999998764832476e-01, 1.42857142725034663711e-01, -1.11111104054623557880e-01,
      9.09088713343650656196e-02, -7.69187620504482999495e-02, 6.66107313738753120669e-02, -5.83357013379057348645e-02,
      4.97687799461593236017e-02, -3.65315727442169155270e-02, 1.62858201153657823623e-02,
  };
  constexpr double one = 1.0, huge = 1.0e300;

  double w, s1, s2, z;
  std::int32_t ix, hx, id;
  hx = high_word(x);
  ix = hx & 0x7FFFFFFF;
  if (ix >= 0x44100000) {
    if (ix > 0x7FF00000 || (ix == 0x7FF00000 && (low_word(x) != 0))) return x + x;
    const volatile double lo3 = atanlo[3];
    if (hx > 0) return atanhi[3] + lo3;
    return -atanhi[3] - lo3;
  }
  if (ix < 0x3FDC0000) {
    if (ix < 0x3E400000) {
      if (huge + x > one) return x;
    }
    id = -1;
  } else {
    x = std::fabs(x);
    if (ix < 0x3FF30000) {
      if (ix < 0x3FE60000) {
        id = 0;
        x = fma(2.0, x, -one) / (2.0 + x);  // FMA
      } else {
        id = 1;
        x = (x - one) / (x + one);
      }
    } else {
      if (ix < 0x40038000) {
        id = 2;
        x = (x - 1.5) / fma(1.5, x, one);  // FMA
      } else {
        id = 3;
        x = -1.0 / x;
      }
    }
  }
  z = x * x;
  w = z * z;
  s1 = z * fma(w, fma(w, fma(w, fma(w, fma(w, aT[10], aT[8]), aT[6]), aT[4]), aT[2]), aT[0]);  // FMA x5
  s2 = w * fma(w, fma(w, fma(w, fma(w, aT[9], aT[7]), aT[5]), aT[3]), aT[1]);                  // FMA x4
  if (id < 0) return fma(-x, s1 + s2, x);                                                      // FMA
  z = atanhi[id] - (fma(x, s1 + s2, -atanlo[id]) - x);                                          // FMA
  return (hx < 0) ? -z : z;
}

double atan2(double y, double x) {
  static volatile double tiny = 1.0e-300;
  constexpr double zero = 0.0, pi_o_4 = 7.8539816339744827900E-01, pi_o_2 = 1.5707963267948965580E+00, pi = 3.1415926535897931160E+00;
  static volatile double pi_lo = 1.2246467991473531772E-16;

  double z;
  std::int32_t k, m, hx, hy, ix, iy;
  std::uint32_t lx, ly;

  hx = high_word(x);
  lx = low_word(x);
  ix = hx & 0x7FFFFFFF;
  hy = high_word(y);
  ly = low_word(y);
  iy = hy & 0x7FFFFFFF;
  // (lx | -lx) >> 31: 1 when lx != 0 (unsigned arithmetic, as V8's NegateWithWraparound)
  if ((static_cast<std::uint32_t>(ix) | ((lx | (0u - lx)) >> 31)) > 0x7FF00000u ||
      (static_cast<std::uint32_t>(iy) | ((ly | (0u - ly)) >> 31)) > 0x7FF00000u) {
    return x + y;
  }
  if (((static_cast<std::uint32_t>(hx) - 0x3FF00000u) | lx) == 0) return atan(y);
  m = ((hy >> 31) & 1) | ((hx >> 30) & 2);

  if ((static_cast<std::uint32_t>(iy) | ly) == 0) {
    switch (m) {
      case 0:
      case 1:
        return y;
      case 2:
        return pi + tiny;
      case 3:
        return -pi - tiny;
    }
  }
  if ((static_cast<std::uint32_t>(ix) | lx) == 0) return (hy < 0) ? -pi_o_2 - tiny : pi_o_2 + tiny;

  if (ix == 0x7FF00000) {
    if (iy == 0x7FF00000) {
      switch (m) {
        case 0:
          return pi_o_4 + tiny;
        case 1:
          return -pi_o_4 - tiny;
        case 2:
          return 3.0 * pi_o_4 + tiny;
        case 3:
          return -3.0 * pi_o_4 - tiny;
      }
    } else {
      switch (m) {
        case 0:
          return zero;
        case 1:
          return -zero;
        case 2:
          return pi + tiny;
        case 3:
          return -pi - tiny;
      }
    }
  }
  if (iy == 0x7FF00000) return (hy < 0) ? -pi_o_2 - tiny : pi_o_2 + tiny;

  k = (iy - ix) >> 20;
  if (k > 60) {
    z = fma(0.5, pi_lo, pi_o_2);  // FMA
    m &= 1;
  } else if (hx < 0 && k < -60) {
    z = 0.0;
  } else {
    z = atan(std::fabs(y / x));
  }
  switch (m) {
    case 0:
      return z;
    case 1:
      return -z;
    case 2:
      return pi - (z - pi_lo);
    default:
      return (z - pi_lo) - pi;
  }
}

double pow(double x, double y) {
  static constexpr double bp[] = {1.0, 1.5}, dp_h[] = {0.0, 5.84962487220764160156e-01}, dp_l[] = {0.0, 1.35003920212974897128e-08};
  constexpr double zero = 0.0, one = 1.0, two = 2.0, two53 = 9007199254740992.0, huge = 1.0e300, tiny = 1.0e-300,
                   L1 = 5.99999999999994648725e-01, L2 = 4.28571428578550184252e-01, L3 = 3.33333329818377432918e-01,
                   L4 = 2.72728123808534006489e-01, L5 = 2.30660745775561754067e-01, L6 = 2.06975017800338417784e-01,
                   P1 = 1.66666666666666019037e-01, P2 = -2.77777777770155933842e-03, P3 = 6.61375632143793436117e-05,
                   P4 = -1.65339022054652515390e-06, P5 = 4.13813679705723846039e-08, lg2 = 6.93147180559945286227e-01,
                   lg2_h = 6.93147182464599609375e-01, lg2_l = -1.90465429995776804525e-09, ovt = 8.0085662595372944372e-0017,
                   cp = 9.61796693925975554329e-01, cp_h = 9.61796700954437255859e-01, cp_l = -7.02846165095275826516e-09,
                   ivln2 = 1.44269504088896338700e+00, ivln2_h = 1.44269502162933349609e+00, ivln2_l = 1.92596299112661746887e-08;

  double z, ax, z_h, z_l, p_h, p_l;
  double y1, t1, t2, r, s, t, u, v, w;
  int i, j, k, yisint, n;
  int hx, hy, ix, iy;
  unsigned lx, ly;

  hx = high_word(x);
  lx = low_word(x);
  hy = high_word(y);
  ly = low_word(y);
  ix = hx & 0x7fffffff;
  iy = hy & 0x7fffffff;

  if ((static_cast<unsigned>(iy) | ly) == 0) return one;

  if (ix > 0x7ff00000 || ((ix == 0x7ff00000) && (lx != 0)) || iy > 0x7ff00000 || ((iy == 0x7ff00000) && (ly != 0))) return x + y;

  yisint = 0;
  if (hx < 0) {
    if (iy >= 0x43400000) {
      yisint = 2;
    } else if (iy >= 0x3ff00000) {
      k = (iy >> 20) - 0x3ff;
      if (k > 20) {
        j = static_cast<int>(ly >> (52 - k));
        if ((static_cast<unsigned>(j) << (52 - k)) == ly) yisint = 2 - (j & 1);
      } else if (ly == 0) {
        j = iy >> (20 - k);
        if ((j << (20 - k)) == iy) yisint = 2 - (j & 1);
      }
    }
  }

  if (ly == 0) {
    if (iy == 0x7ff00000) {
      if (((ix - 0x3ff00000) | static_cast<int>(lx)) == 0) return y - y;
      if (ix >= 0x3ff00000) return (hy >= 0) ? y : zero;
      return (hy < 0) ? -y : zero;
    }
    if (iy == 0x3ff00000) return (hy < 0) ? one / x : x;
    if (hy == 0x40000000) return x * x;
    if (hy == 0x3fe00000) {
      if (hx >= 0) return std::sqrt(x);
    }
  }

  ax = std::fabs(x);
  if (lx == 0) {
    if (ix == 0x7ff00000 || ix == 0 || ix == 0x3ff00000) {
      z = ax;
      if (hy < 0) z = one / z;
      if (hx < 0) {
        if (((ix - 0x3ff00000) | yisint) == 0) {
          z = kNaN;
        } else if (yisint == 1) {
          z = -z;
        }
      }
      return z;
    }
  }

  n = (hx >> 31) + 1;  // (an arithmetic shift: 0 for x < 0)
  if ((n | yisint) == 0) return kNaN;

  s = one;
  if ((n | (yisint - 1)) == 0) s = -one;

  if (iy > 0x41e00000) {
    if (iy > 0x43f00000) {
      if (ix <= 0x3fefffff) return (hy < 0) ? huge * huge : tiny * tiny;
      if (ix >= 0x3ff00000) return (hy > 0) ? huge * huge : tiny * tiny;
    }
    if (ix < 0x3fefffff) return (hy < 0) ? s * huge * huge : s * tiny * tiny;
    if (ix > 0x3ff00000) return (hy > 0) ? s * huge * huge : s * tiny * tiny;
    t = ax - one;
    w = (t * t) * fma(-t, fma(-t, 0.25, 0.3333333333333333333333), 0.5);  // FMA x2
    u = ivln2_h * t;
    v = fma(t, ivln2_l, -(w * ivln2));  // FMA
    t1 = u + v;
    set_low_word(t1, 0);
    t2 = v - (t1 - u);
  } else {
    double ss, s2, s_h, s_l, t_h, t_l;
    n = 0;
    if (ix < 0x00100000) {
      ax *= two53;
      n -= 53;
      ix = high_word(ax);
    }
    n += ((ix) >> 20) - 0x3ff;
    j = ix & 0x000fffff;
    ix = j | 0x3ff00000;
    if (j <= 0x3988E) {
      k = 0;
    } else if (j < 0xBB67A) {
      k = 1;
    } else {
      k = 0;
      n += 1;
      ix -= 0x00100000;
    }
    set_high_word(ax, ix);

    u = ax - bp[k];
    v = one / (ax + bp[k]);
    ss = u * v;
    s_h = ss;
    set_low_word(s_h, 0);
    t_h = zero;
    set_high_word(t_h, ((ix >> 1) | 0x20000000) + 0x00080000 + (k << 18));
    t_l = ax - (t_h - bp[k]);
    s_l = v * fma(-s_h, t_l, fma(-s_h, t_h, u));  // FMA x2
    s2 = ss * ss;
    r = s2 * s2 * fma(s2, fma(s2, fma(s2, fma(s2, fma(s2, L6, L5), L4), L3), L2), L1);  // FMA x5
    r = fma(s_l, s_h + ss, r);                                                        // FMA (r += s_l * (s_h + ss))
    s2 = s_h * s_h;
    t_h = 3.0 + s2 + r;
    set_low_word(t_h, 0);
    t_l = r - ((t_h - 3.0) - s2);
    u = s_h * t_h;
    v = fma(s_l, t_h, t_l * ss);  // FMA
    p_h = u + v;
    set_low_word(p_h, 0);
    p_l = v - (p_h - u);
    z_h = cp_h * p_h;
    z_l = fma(cp_l, p_h, p_l * cp) + dp_l[k];  // FMA
    t = static_cast<double>(n);
    t1 = (((z_h + z_l) + dp_h[k]) + t);
    set_low_word(t1, 0);
    t2 = z_l - (((t1 - t) - dp_h[k]) - z_h);
  }

  y1 = y;
  set_low_word(y1, 0);
  p_l = fma(y - y1, t1, y * t2);  // FMA
  p_h = y1 * t1;
  z = p_l + p_h;
  j = high_word(z);
  i = static_cast<int>(low_word(z));
  if (j >= 0x40900000) {
    if (((j - 0x40900000) | i) != 0) return s * huge * huge;
    if (p_l + ovt > z - p_h) return s * huge * huge;
  } else if ((j & 0x7fffffff) >= 0x4090cc00) {
    if (((static_cast<unsigned>(j) - 0xc090cc00u) | static_cast<unsigned>(i)) != 0) return s * tiny * tiny;
    if (p_l <= z - p_h) return s * tiny * tiny;
  }
  i = j & 0x7fffffff;
  k = (i >> 20) - 0x3ff;
  n = 0;
  if (i > 0x3fe00000) {
    n = j + (0x00100000 >> (k + 1));
    k = ((n & 0x7fffffff) >> 20) - 0x3ff;
    t = zero;
    set_high_word(t, n & ~(0x000fffff >> k));
    n = ((n & 0x000fffff) | 0x00100000) >> (20 - k);
    if (j < 0) n = -n;
    p_h -= t;
  }
  t = p_l + p_h;
  set_low_word(t, 0);
  u = t * lg2_h;
  v = fma(p_l - (t - p_h), lg2, t * lg2_l);  // FMA
  z = u + v;
  w = v - (z - u);
  t = z * z;
  t1 = fma(-t, fma(t, fma(t, fma(t, fma(t, P5, P4), P3), P2), P1), z);  // FMA x5
  r = (z * t1) / ((t1 - two) - fma(z, w, w));                          // FMA
  z = one - (r - z);
  j = high_word(z);
  j += static_cast<int>(static_cast<unsigned>(n) << 20);
  if ((j >> 20) <= 0) {
    z = std::scalbn(z, n);
  } else {
    set_high_word(z, high_word(z) + static_cast<int>(static_cast<unsigned>(n) << 20));
  }
  return s * z;
}

}  // namespace keel::jsmath
