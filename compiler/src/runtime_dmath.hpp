// Written by compiler/tools/dmath_gen.mjs from packages/core/src/dmath.ts. Change that, and run it, not this.
#pragma once

#define MOLTEN_DMATH_CPP \
  "namespace dm {\n" \
  "constexpr double kInf = std::numeric_limits<double>::infinity();\n" \
  "constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();\n" \
  "inline int32_t hiWord(double x) { return int32_t(uint32_t(std::bit_cast<uint64_t>(x) >> 32)); }\n" \
  "inline uint32_t loWord(double x) { return uint32_t(std::bit_cast<uint64_t>(x)); }\n" \
  "inline double fromWords(uint32_t hi, uint32_t lo) { return std::bit_cast<double>((uint64_t(hi) << 32) | lo); }\n" \
  "inline double withHi(double x, uint32_t hi) { return fromWords(hi, loWord(x)); }\n" \
  "inline double withLo(double x, uint32_t lo) { return fromWords(uint32_t(hiWord(x)), lo); }\n" \
  "inline double copysign(double x, double y) { return withHi(x, (uint32_t(hiWord(x)) & 0x7fffffffu) | (uint32_t(hiWord(y)) & 0x80000000u)); }\n" \
  "template <class T> inline int32_t to_i32(T x) { return int32_t(int64_t(x)); }\n" \
  "constexpr double TWO54 = 1.80143985094819840000e+16;\n" \
  "constexpr double TWOM54 = 5.55111512312578270212e-17;\n" \
  "constexpr double kHuge = 1.0e+300;\n" \
  "constexpr double TINY = 1.0e-300;\n" \
  "inline double dscalbn(double x, int n) {\n" \
  "  int32_t hx = hiWord(x);\n" \
  "  uint32_t lx = loWord(x);\n" \
  "  int32_t k = (hx & 0x7ff00000) >> 20;\n" \
  "  if (k == 0) {\n" \
  "    if ((lx | (hx & 0x7fffffff)) == 0) return x;\n" \
  "    x *= TWO54;\n" \
  "    hx = hiWord(x);\n" \
  "    k = ((hx & 0x7ff00000) >> 20) - 54;\n" \
  "  }\n" \
  "  if (k == 0x7ff) return x + x;\n" \
  "  k = k + n;\n" \
  "  if (k > 0x7fe) return kHuge * copysign(kHuge, x);\n" \
  "  if (n < -50000) return TINY * copysign(TINY, x);\n" \
  "  if (k > 0) return withHi(x, (hx & 0x800fffff) | (k << 20));\n" \
  "  if (k <= -54) {\n" \
  "    if (n > 50000) return kHuge * copysign(kHuge, x);\n" \
  "    return TINY * copysign(TINY, x);\n" \
  "  }\n" \
  "  k += 54;\n" \
  "  return withHi(x, (hx & 0x800fffff) | (k << 20)) * TWOM54;\n" \
  "}\n" \
  "constexpr double PIO4 = 7.85398163397448278999e-01;\n" \
  "constexpr double PIO4LO = 3.06161699786838301793e-17;\n" \
  "const double T[] = {\n" \
  "  3.33333333333334091986e-01, 1.33333333333201242699e-01, 5.39682539762260521377e-02, 2.18694882948595424599e-02,\n" \
  "  8.86323982359930005737e-03, 3.59207910759131235356e-03, 1.45620945432529025516e-03, 5.88041240820264096874e-04,\n" \
  "  2.46463134818469906812e-04, 7.81794442939557092300e-05, 7.14072491382608190305e-05, -1.85586374855275456654e-05,\n" \
  "  2.59073051863633712884e-05,\n" \
  "};\n" \
  "inline double kTan(double x, double y, int iy) {\n" \
  "  int32_t hx = hiWord(x);\n" \
  "  int32_t ix = hx & 0x7fffffff;\n" \
  "  if (ix < 0x3e300000) {\n" \
  "    if (((ix | loWord(x)) | (iy + 1)) == 0) return 1 / std::fabs(x);\n" \
  "    return iy == 1 ? x : -1 / x;\n" \
  "  }\n" \
  "  if (ix >= 0x3fe59428) {\n" \
  "    if (hx < 0) { x = -x; y = -y; }\n" \
  "    double z0 = PIO4 - x;\n" \
  "    double w0 = PIO4LO - y;\n" \
  "    x = z0 + w0;\n" \
  "    y = 0;\n" \
  "  }\n" \
  "  double z = x * x;\n" \
  "  double w = z * z;\n" \
  "  double r = T[1] + w * (T[3] + w * (T[5] + w * (T[7] + w * (T[9] + w * T[11]))));\n" \
  "  double v = z * (T[2] + w * (T[4] + w * (T[6] + w * (T[8] + w * (T[10] + w * T[12])))));\n" \
  "  double s = z * x;\n" \
  "  r = y + z * (s * (r + v) + y);\n" \
  "  r += T[0] * s;\n" \
  "  w = x + r;\n" \
  "  if (ix >= 0x3fe59428) {\n" \
  "    v = iy;\n" \
  "    return (1 - ((hx >> 30) & 2)) * (v - 2.0 * (x - (w * w / (w + v) - r)));\n" \
  "  }\n" \
  "  if (iy == 1) return w;\n" \
  "  z = withLo(w, 0);\n" \
  "  v = r - (z - x);\n" \
  "  double a = -1.0 / w;\n" \
  "  double t = withLo(a, 0);\n" \
  "  s = 1.0 + t * z;\n" \
  "  return t + a * (s + t * v);\n" \
  "}\n" \
  "const double TWO_OVER_PI[] = {\n" \
  "  0xa2f983, 0x6e4e44, 0x1529fc, 0x2757d1, 0xf534dd, 0xc0db62, 0x95993c, 0x439041, 0xfe5163, 0xabdebb, 0xc561b7, 0x246e3a,\n" \
  "  0x424dd2, 0xe00649, 0x2eea09, 0xd1921c, 0xfe1deb, 0x1cb129, 0xa73ee8, 0x8235f5, 0x2ebb44, 0x84e99c, 0x7026b4, 0x5f7e41,\n" \
  "  0x3991d6, 0x398353, 0x39f49c, 0x845f8b, 0xbdf928, 0x3b1ff8, 0x97ffde, 0x05980f, 0xef2f11, 0x8b5a0a, 0x6d1f6d, 0x367ecf,\n" \
  "  0x27cb09, 0xb74f46, 0x3f669e, 0x5fea2d, 0x7527ba, 0xc7ebe5, 0xf17b3d, 0x0739f7, 0x8a5292, 0xea6bfb, 0x5fb11f, 0x8d5d08,\n" \
  "  0x560330, 0x46fc7b, 0x6babf0, 0xcfbc20, 0x9af436, 0x1da9e3, 0x91615e, 0xe61b08, 0x659985, 0x5f14a0, 0x68408d, 0xffd880,\n" \
  "  0x4d7327, 0x310606, 0x1556ca, 0x73a8c9, 0x60e27b, 0xc08c6b,\n" \
  "};\n" \
  "const double NPIO2_HW[] = {\n" \
  "  0x3ff921fb, 0x400921fb, 0x4012d97c, 0x401921fb, 0x401f6a7a, 0x4022d97c, 0x4025fdbb, 0x402921fb, 0x402c463a, 0x402f6a7a, 0x4031475c, 0x4032d97c,\n" \
  "  0x40346b9c, 0x4035fdbb, 0x40378fdb, 0x403921fb, 0x403ab41b, 0x403c463a, 0x403dd85a, 0x403f6a7a, 0x40407e4c, 0x4041475c, 0x4042106c, 0x4042d97c,\n" \
  "  0x4043a28c, 0x40446b9c, 0x404534ac, 0x4045fdbb, 0x4046c6cb, 0x40478fdb, 0x404858eb, 0x404921fb,\n" \
  "};\n" \
  "constexpr double TWO24 = 1.67772160000000000000e+07;\n" \
  "constexpr double TWON24 = 5.96046447753906250000e-08;\n" \
  "constexpr double INVPIO2 = 6.36619772367581382433e-01;\n" \
  "constexpr double PIO2_1 = 1.57079632673412561417e+00;\n" \
  "constexpr double PIO2_1T = 6.07710050650619224932e-11;\n" \
  "constexpr double PIO2_2 = 6.07710050630396597660e-11;\n" \
  "constexpr double PIO2_2T = 2.02226624879595063154e-21;\n" \
  "constexpr double PIO2_3 = 2.02226624871116645580e-21;\n" \
  "constexpr double PIO2_3T = 8.47842766036889956997e-32;\n" \
  "const double PIO2[] = {\n" \
  "  1.57079625129699707031e+00, 7.54978941586159635335e-08, 5.39030252995776476554e-15, 3.28200341580791294123e-22,\n" \
  "  1.27065575308067607349e-29, 1.22933308981111328932e-36, 2.73370053816464559624e-44, 2.16741683877804819444e-51,\n" \
  "};\n" \
  "inline thread_local double Y[2] = {0, 0};\n" \
  "inline int kRemPio2(const double* x, int32_t e0, int32_t nx) {\n" \
  "  if (nx < 1) return 0;\n" \
  "  int32_t jk = 4;\n" \
  "  int32_t jp = jk;\n" \
  "  double f[20] = {};\n" \
  "  double fq[20] = {};\n" \
  "  double q[20] = {};\n" \
  "  int32_t iq[20] = {};\n" \
  "  int32_t jx = nx - 1;\n" \
  "  int32_t jv = std::trunc((e0 - 3) / 24);\n" \
  "  if (jv < 0) jv = 0;\n" \
  "  int32_t q0 = e0 - 24 * (jv + 1);\n" \
  "  int32_t j = jv - jx;\n" \
  "  int32_t m = jx + jk;\n" \
  "  for (int32_t i = 0; i <= m; i += 1, j += 1) f[i] = j < 0 ? 0 : TWO_OVER_PI[j];\n" \
  "  for (int32_t i = 0; i <= jk; i += 1) {\n" \
  "    double fw = 0.0;\n" \
  "    for (j = 0; j <= jx; j += 1) fw += x[j] * f[jx + i - j];\n" \
  "    q[i] = fw;\n" \
  "  }\n" \
  "  int32_t jz = jk;\n" \
  "  double z = 0;\n" \
  "  int32_t n = 0;\n" \
  "  int32_t ih = 0;\n" \
  "  for (;;) {\n" \
  "    int32_t i = 0;\n" \
  "    z = q[jz];\n" \
  "    for (j = jz; j > 0; i += 1, j -= 1) {\n" \
  "      double fw = to_i32(TWON24 * z);\n" \
  "      iq[i] = to_i32(z - TWO24 * fw);\n" \
  "      z = q[j - 1] + fw;\n" \
  "    }\n" \
  "    for (int32_t k = jz; k < 20; k += 1) iq[k] = 0;\n" \
  "    z = dscalbn(z, q0);\n" \
  "    z -= 8.0 * std::floor(z * 0.125);\n" \
  "    n = to_i32(z);\n" \
  "    z -= n;\n" \
  "    ih = 0;\n" \
  "    if (q0 > 0) {\n" \
  "      i = iq[jz - 1] >> (24 - q0);\n" \
  "      n += i;\n" \
  "      iq[jz - 1] = iq[jz - 1] - (i << (24 - q0));\n" \
  "      ih = iq[jz - 1] >> (23 - q0);\n" \
  "    } else if (q0 == 0) ih = iq[jz - 1] >> 23;\n" \
  "    else if (z >= 0.5) ih = 2;\n" \
  "    if (ih > 0) {\n" \
  "      n += 1;\n" \
  "      int32_t carry = 0;\n" \
  "      for (i = 0; i < jz; i += 1) {\n" \
  "        int32_t v = iq[i];\n" \
  "        if (carry == 0) {\n" \
  "          if (v != 0) { carry = 1; iq[i] = 0x1000000 - v; }\n" \
  "        } else iq[i] = 0xffffff - v;\n" \
  "      }\n" \
  "      if (q0 > 0) {\n" \
  "        if (q0 == 1) iq[jz - 1] = iq[jz - 1] & 0x7fffff;\n" \
  "        else if (q0 == 2) iq[jz - 1] = iq[jz - 1] & 0x3fffff;\n" \
  "      }\n" \
  "      if (ih == 2) {\n" \
  "        z = 1 - z;\n" \
  "        if (carry != 0) z -= dscalbn(1, q0);\n" \
  "      }\n" \
  "    }\n" \
  "    if (z == 0) {\n" \
  "      j = 0;\n" \
  "      for (i = jz - 1; i >= jk; i -= 1) j |= iq[i];\n" \
  "      if (j == 0) {\n" \
  "        int32_t k = 1;\n" \
  "        while (iq[jk - k] == 0) k += 1;\n" \
  "        for (i = jz + 1; i <= jz + k; i += 1) {\n" \
  "          f[jx + i] = TWO_OVER_PI[jv + i];\n" \
  "          double fw = 0.0;\n" \
  "          for (j = 0; j <= jx; j += 1) fw += x[j] * f[jx + i - j];\n" \
  "          q[i] = fw;\n" \
  "        }\n" \
  "        jz += k;\n" \
  "        continue;\n" \
  "      }\n" \
  "    }\n" \
  "    break;\n" \
  "  }\n" \
  "  if (z == 0.0) {\n" \
  "    jz -= 1;\n" \
  "    q0 -= 24;\n" \
  "    while (iq[jz] == 0) { jz -= 1; q0 -= 24; }\n" \
  "  } else {\n" \
  "    z = dscalbn(z, -q0);\n" \
  "    if (z >= TWO24) {\n" \
  "      double fw = to_i32(TWON24 * z);\n" \
  "      iq[jz] = to_i32(z - TWO24 * fw);\n" \
  "      jz += 1;\n" \
  "      q0 += 24;\n" \
  "      iq[jz] = fw;\n" \
  "    } else iq[jz] = to_i32(z);\n" \
  "  }\n" \
  "  double fw = dscalbn(1, q0);\n" \
  "  for (int32_t i = jz; i >= 0; i -= 1) { q[i] = fw * iq[i]; fw *= TWON24; }\n" \
  "  for (int32_t i = jz; i >= 0; i -= 1) {\n" \
  "    fw = 0.0;\n" \
  "    for (int32_t k = 0; k <= jp && k <= jz - i; k += 1) fw += PIO2[k] * q[i + k];\n" \
  "    fq[jz - i] = fw;\n" \
  "  }\n" \
  "  fw = 0.0;\n" \
  "  for (int32_t i = jz; i >= 0; i -= 1) fw += fq[i];\n" \
  "  Y[0] = ih == 0 ? fw : -fw;\n" \
  "  fw = fq[0] - fw;\n" \
  "  for (int32_t i = 1; i <= jz; i += 1) fw += fq[i];\n" \
  "  Y[1] = ih == 0 ? fw : -fw;\n" \
  "  return n & 7;\n" \
  "}\n" \
  "inline int remPio2(double x) {\n" \
  "  int32_t hx = hiWord(x);\n" \
  "  int32_t ix = hx & 0x7fffffff;\n" \
  "  if (ix <= 0x3fe921fb) { Y[0] = x; Y[1] = 0; return 0; }\n" \
  "  if (ix < 0x4002d97c) {\n" \
  "    if (hx > 0) {\n" \
  "      double z = x - PIO2_1;\n" \
  "      if (ix != 0x3ff921fb) {\n" \
  "        Y[0] = z - PIO2_1T;\n" \
  "        Y[1] = (z - Y[0]) - PIO2_1T;\n" \
  "      } else {\n" \
  "        z -= PIO2_2;\n" \
  "        Y[0] = z - PIO2_2T;\n" \
  "        Y[1] = (z - Y[0]) - PIO2_2T;\n" \
  "      }\n" \
  "      return 1;\n" \
  "    }\n" \
  "    double z = x + PIO2_1;\n" \
  "    if (ix != 0x3ff921fb) {\n" \
  "      Y[0] = z + PIO2_1T;\n" \
  "      Y[1] = (z - Y[0]) + PIO2_1T;\n" \
  "    } else {\n" \
  "      z += PIO2_2;\n" \
  "      Y[0] = z + PIO2_2T;\n" \
  "      Y[1] = (z - Y[0]) + PIO2_2T;\n" \
  "    }\n" \
  "    return -1;\n" \
  "  }\n" \
  "  if (ix <= 0x413921fb) {\n" \
  "    double t = std::fabs(x);\n" \
  "    int32_t n = to_i32(t * INVPIO2 + 0.5);\n" \
  "    double fn = n;\n" \
  "    double r = t - fn * PIO2_1;\n" \
  "    double w = fn * PIO2_1T;\n" \
  "    if (n < 32 && ix != NPIO2_HW[n - 1]) {\n" \
  "      Y[0] = r - w;\n" \
  "    } else {\n" \
  "      int32_t j = ix >> 20;\n" \
  "      Y[0] = r - w;\n" \
  "      int32_t i = j - ((hiWord(Y[0]) >> 20) & 0x7ff);\n" \
  "      if (i > 16) {\n" \
  "        t = r;\n" \
  "        w = fn * PIO2_2;\n" \
  "        r = t - w;\n" \
  "        w = fn * PIO2_2T - ((t - r) - w);\n" \
  "        Y[0] = r - w;\n" \
  "        i = j - ((hiWord(Y[0]) >> 20) & 0x7ff);\n" \
  "        if (i > 49) {\n" \
  "          t = r;\n" \
  "          w = fn * PIO2_3;\n" \
  "          r = t - w;\n" \
  "          w = fn * PIO2_3T - ((t - r) - w);\n" \
  "          Y[0] = r - w;\n" \
  "        }\n" \
  "      }\n" \
  "    }\n" \
  "    Y[1] = (r - Y[0]) - w;\n" \
  "    if (hx < 0) { Y[0] = -Y[0]; Y[1] = -Y[1]; return -n; }\n" \
  "    return n;\n" \
  "  }\n" \
  "  if (ix >= 0x7ff00000) { Y[0] = Y[1] = x - x; return 0; }\n" \
  "  int32_t e0 = (ix >> 20) - 1046;\n" \
  "  double z = fromWords(ix - (e0 << 20), loWord(x));\n" \
  "  double tx[3] = {0, 0, 0};\n" \
  "  for (int32_t i = 0; i < 2; i += 1) {\n" \
  "    tx[i] = to_i32(z);\n" \
  "    z = (z - tx[i]) * TWO24;\n" \
  "  }\n" \
  "  tx[2] = z;\n" \
  "  int32_t nx = 3;\n" \
  "  while (nx > 0 && tx[nx - 1] == 0) nx -= 1;\n" \
  "  int32_t n = kRemPio2(tx, e0, nx);\n" \
  "  if (hx < 0) { Y[0] = -Y[0]; Y[1] = -Y[1]; return -n; }\n" \
  "  return n;\n" \
  "}\n" \
  "inline double dtan(double x) {\n" \
  "  int32_t ix = hiWord(x) & 0x7fffffff;\n" \
  "  if (ix <= 0x3fe921fb) return kTan(x, 0, 1);\n" \
  "  if (ix >= 0x7ff00000) return x - x;\n" \
  "  int32_t n = remPio2(x);\n" \
  "  return kTan(Y[0], Y[1], 1 - ((n & 1) << 1));\n" \
  "}\n" \
  "const double ATANHI[] = {4.63647609000806093515e-01, 7.85398163397448278999e-01, 9.82793723247329054082e-01, 1.57079632679489655800e+00};\n" \
  "const double ATANLO[] = {2.26987774529616870924e-17, 3.06161699786838301793e-17, 1.39033110312309984516e-17, 6.12323399573676603587e-17};\n" \
  "const double AT[] = {\n" \
  "  3.33333333333329318027e-01, -1.99999999998764832476e-01, 1.42857142725034663711e-01, -1.11111104054623557880e-01,\n" \
  "  9.09088713343650656196e-02, -7.69187620504482999495e-02, 6.66107313738753120669e-02, -5.83357013379057348645e-02,\n" \
  "  4.97687799461593236017e-02, -3.65315727442169155270e-02, 1.62858201153657823623e-02,\n" \
  "};\n" \
  "inline double datan(double x) {\n" \
  "  int32_t hx = hiWord(x);\n" \
  "  int32_t ix = hx & 0x7fffffff;\n" \
  "  int32_t id = 0;\n" \
  "  if (ix >= 0x44100000) {\n" \
  "    if (x != x) return x + x;\n" \
  "    return hx > 0 ? ATANHI[3] + ATANLO[3] : -ATANHI[3] - ATANLO[3];\n" \
  "  }\n" \
  "  if (ix < 0x3fdc0000) {\n" \
  "    if (ix < 0x3e200000) return x;\n" \
  "    id = -1;\n" \
  "  } else {\n" \
  "    x = std::fabs(x);\n" \
  "    if (ix < 0x3ff30000) {\n" \
  "      if (ix < 0x3fe60000) { id = 0; x = (2.0 * x - 1) / (2.0 + x); }\n" \
  "      else { id = 1; x = (x - 1) / (x + 1); }\n" \
  "    } else if (ix < 0x40038000) { id = 2; x = (x - 1.5) / (1 + 1.5 * x); }\n" \
  "    else { id = 3; x = -1.0 / x; }\n" \
  "  }\n" \
  "  double z = x * x;\n" \
  "  double w = z * z;\n" \
  "  double s1 = z * (AT[0] + w * (AT[2] + w * (AT[4] + w * (AT[6] + w * (AT[8] + w * AT[10])))));\n" \
  "  double s2 = w * (AT[1] + w * (AT[3] + w * (AT[5] + w * (AT[7] + w * AT[9]))));\n" \
  "  if (id < 0) return x - x * (s1 + s2);\n" \
  "  z = ATANHI[id] - ((x * (s1 + s2) - ATANLO[id]) - x);\n" \
  "  return hx < 0 ? -z : z;\n" \
  "}\n" \
  "constexpr double PI_O_4 = 7.8539816339744827900E-01;\n" \
  "constexpr double PI_O_2 = 1.5707963267948965580E+00;\n" \
  "constexpr double PI = 3.1415926535897931160E+00;\n" \
  "constexpr double PI_LO = 1.2246467991473531772E-16;\n" \
  "inline double datan2(double y, double x) {\n" \
  "  if (x != x || y != y) return x + y;\n" \
  "  int32_t hx = hiWord(x);\n" \
  "  int32_t ix = hx & 0x7fffffff;\n" \
  "  uint32_t lx = loWord(x);\n" \
  "  int32_t hy = hiWord(y);\n" \
  "  int32_t iy = hy & 0x7fffffff;\n" \
  "  uint32_t ly = loWord(y);\n" \
  "  if ((uint32_t(hx - uint32_t(0x3ff00000)) | lx) == 0) return datan(y);\n" \
  "  int32_t m = ((hy >> 31) & 1) | ((hx >> 30) & 2);\n" \
  "  if ((iy | ly) == 0) {\n" \
  "    switch (m) {\n" \
  "      case 0: case 1: return y;\n" \
  "      case 2: return PI + TINY;\n" \
  "      default: return -PI - TINY;\n" \
  "    }\n" \
  "  }\n" \
  "  if ((ix | lx) == 0) return hy < 0 ? -PI_O_2 - TINY : PI_O_2 + TINY;\n" \
  "  if (ix == 0x7ff00000) {\n" \
  "    if (iy == 0x7ff00000) {\n" \
  "      switch (m) {\n" \
  "        case 0: return PI_O_4 + TINY;\n" \
  "        case 1: return -PI_O_4 - TINY;\n" \
  "        case 2: return 3.0 * PI_O_4 + TINY;\n" \
  "        default: return -3.0 * PI_O_4 - TINY;\n" \
  "      }\n" \
  "    }\n" \
  "    switch (m) {\n" \
  "      case 0: return 0;\n" \
  "      case 1: return -0;\n" \
  "      case 2: return PI + TINY;\n" \
  "      default: return -PI - TINY;\n" \
  "    }\n" \
  "  }\n" \
  "  if (iy == 0x7ff00000) return hy < 0 ? -PI_O_2 - TINY : PI_O_2 + TINY;\n" \
  "  int32_t k = (iy - ix) >> 20;\n" \
  "  double z = 0;\n" \
  "  if (k > 60) z = PI_O_2 + 0.5 * PI_LO;\n" \
  "  else if (hx < 0 && k < -60) z = 0.0;\n" \
  "  else z = datan(std::fabs(y / x));\n" \
  "  switch (m) {\n" \
  "    case 0: return z;\n" \
  "    case 1: return -z;\n" \
  "    case 2: return PI - (z - PI_LO);\n" \
  "    default: return (z - PI_LO) - PI;\n" \
  "  }\n" \
  "}\n" \
  "const double HALF[] = {0.5, -0.5};\n" \
  "constexpr double TWOM1000 = 9.33263618503218878990e-302;\n" \
  "constexpr double O_THRESHOLD = 7.09782712893383973096e+02;\n" \
  "constexpr double U_THRESHOLD = -7.45133219101941108420e+02;\n" \
  "const double LN2HI[] = {6.93147180369123816490e-01, -6.93147180369123816490e-01};\n" \
  "const double LN2LO[] = {1.90821492927058770002e-10, -1.90821492927058770002e-10};\n" \
  "constexpr double INVLN2 = 1.44269504088896338700e+00;\n" \
  "constexpr double P1 = 1.66666666666666019037e-01;\n" \
  "constexpr double P2 = -2.77777777770155933842e-03;\n" \
  "constexpr double P3 = 6.61375632143793436117e-05;\n" \
  "constexpr double P4 = -1.65339022054652515390e-06;\n" \
  "constexpr double P5 = 4.13813679705723846039e-08;\n" \
  "inline double dexp(double x) {\n" \
  "  int32_t hx = hiWord(x);\n" \
  "  int32_t xsb = (hx >> 31) & 1;\n" \
  "  hx &= 0x7fffffff;\n" \
  "  double hi = 0.0;\n" \
  "  double lo = 0.0;\n" \
  "  int32_t k = 0;\n" \
  "  if (hx >= 0x40862e42) {\n" \
  "    if (hx >= 0x7ff00000) {\n" \
  "      if (((hx & 0xfffff) | loWord(x)) != 0) return x + x;\n" \
  "      return xsb == 0 ? x : 0.0;\n" \
  "    }\n" \
  "    if (x > O_THRESHOLD) return kInf;\n" \
  "    if (x < U_THRESHOLD) return TWOM1000 * TWOM1000;\n" \
  "  }\n" \
  "  if (hx > 0x3fd62e42) {\n" \
  "    if (hx < 0x3ff0a2b2) {\n" \
  "      hi = x - LN2HI[xsb];\n" \
  "      lo = LN2LO[xsb];\n" \
  "      k = 1 - xsb - xsb;\n" \
  "    } else {\n" \
  "      k = to_i32(INVLN2 * x + HALF[xsb]);\n" \
  "      double t = k;\n" \
  "      hi = x - t * LN2HI[0];\n" \
  "      lo = t * LN2LO[0];\n" \
  "    }\n" \
  "    x = hi - lo;\n" \
  "  } else if (hx < 0x3e300000) {\n" \
  "    return 1 + x;\n" \
  "  } else k = 0;\n" \
  "  double t = x * x;\n" \
  "  double c = x - t * (P1 + t * (P2 + t * (P3 + t * (P4 + t * P5))));\n" \
  "  if (k == 0) return 1 - ((x * c) / (c - 2.0) - x);\n" \
  "  double y = 1 - ((lo - (x * c) / (2.0 - c)) - hi);\n" \
  "  if (k >= -1021) return withHi(y, hiWord(y) + (k << 20));\n" \
  "  return withHi(y, hiWord(y) + ((k + 1000) << 20)) * TWOM1000;\n" \
  "}\n" \
  "constexpr double LN2_HI = 6.93147180369123816490e-01;\n" \
  "constexpr double LN2_LO = 1.90821492927058770002e-10;\n" \
  "constexpr double LG1 = 6.666666666666735130e-01;\n" \
  "constexpr double LG2 = 3.999999999940941908e-01;\n" \
  "constexpr double LG3 = 2.857142874366239149e-01;\n" \
  "constexpr double LG4 = 2.222219843214978396e-01;\n" \
  "constexpr double LG5 = 1.818357216161805012e-01;\n" \
  "constexpr double LG6 = 1.531383769920937332e-01;\n" \
  "constexpr double LG7 = 1.479819860511658591e-01;\n" \
  "inline double dlog(double x) {\n" \
  "  int32_t hx = hiWord(x);\n" \
  "  uint32_t lx = loWord(x);\n" \
  "  int32_t k = 0;\n" \
  "  if (hx < 0x00100000) {\n" \
  "    if (((hx & 0x7fffffff) | lx) == 0) return -kInf;\n" \
  "    if (hx < 0) return kNaN;\n" \
  "    k -= 54;\n" \
  "    x *= TWO54;\n" \
  "    hx = hiWord(x);\n" \
  "  }\n" \
  "  if (hx >= 0x7ff00000) return x + x;\n" \
  "  k += (hx >> 20) - 1023;\n" \
  "  hx &= 0x000fffff;\n" \
  "  int32_t i = (hx + 0x95f64) & 0x100000;\n" \
  "  x = withHi(x, hx | (i ^ 0x3ff00000));\n" \
  "  k += i >> 20;\n" \
  "  double f = x - 1.0;\n" \
  "  if ((0x000fffff & (2 + hx)) < 3) {\n" \
  "    if (f == 0) {\n" \
  "      if (k == 0) return 0;\n" \
  "      double dk = k;\n" \
  "      return dk * LN2_HI + dk * LN2_LO;\n" \
  "    }\n" \
  "    double R = f * f * (0.5 - 0.33333333333333333 * f);\n" \
  "    if (k == 0) return f - R;\n" \
  "    double dk = k;\n" \
  "    return dk * LN2_HI - ((R - dk * LN2_LO) - f);\n" \
  "  }\n" \
  "  double s = f / (2.0 + f);\n" \
  "  double dk = k;\n" \
  "  double z = s * s;\n" \
  "  i = hx - 0x6147a;\n" \
  "  double w = z * z;\n" \
  "  int32_t j = 0x6b851 - hx;\n" \
  "  double t1 = w * (LG2 + w * (LG4 + w * LG6));\n" \
  "  double t2 = z * (LG1 + w * (LG3 + w * (LG5 + w * LG7)));\n" \
  "  i |= j;\n" \
  "  double R = t2 + t1;\n" \
  "  if (i > 0) {\n" \
  "    double hfsq = 0.5 * f * f;\n" \
  "    if (k == 0) return f - (hfsq - s * (hfsq + R));\n" \
  "    return dk * LN2_HI - ((hfsq - (s * (hfsq + R) + dk * LN2_LO)) - f);\n" \
  "  }\n" \
  "  if (k == 0) return f - s * (f - R);\n" \
  "  return dk * LN2_HI - ((s * (f - R) - dk * LN2_LO) - f);\n" \
  "}\n" \
  "constexpr double IVLN10 = 4.34294481903251816668e-01;\n" \
  "constexpr double LOG10_2HI = 3.01029995663611771306e-01;\n" \
  "constexpr double LOG10_2LO = 3.69423907715893078616e-13;\n" \
  "inline double dlog10(double x) {\n" \
  "  int32_t hx = hiWord(x);\n" \
  "  uint32_t lx = loWord(x);\n" \
  "  int32_t k = 0;\n" \
  "  if (hx < 0x00100000) {\n" \
  "    if (((hx & 0x7fffffff) | lx) == 0) return -kInf;\n" \
  "    if (hx < 0) return kNaN;\n" \
  "    k -= 54;\n" \
  "    x *= TWO54;\n" \
  "    hx = hiWord(x);\n" \
  "  }\n" \
  "  if (hx >= 0x7ff00000) return x + x;\n" \
  "  k += (hx >> 20) - 1023;\n" \
  "  int32_t i = (uint32_t(k & 0x80000000) >> 31);\n" \
  "  hx = (hx & 0x000fffff) | ((0x3ff - i) << 20);\n" \
  "  double y = k + i;\n" \
  "  x = withHi(x, hx);\n" \
  "  double z = y * LOG10_2LO + IVLN10 * dlog(x);\n" \
  "  return z + y * LOG10_2HI;\n" \
  "}\n" \
  "inline double dlog2(double x) {\n" \
  "  if (!(x > 0) || x == kInf) return dlog(x);\n" \
  "  int32_t hx = hiWord(x);\n" \
  "  int32_t k = 0;\n" \
  "  if (hx < 0x00100000) { x *= TWO54; k -= 54; hx = hiWord(x); }\n" \
  "  k += (hx >> 20) - 1023;\n" \
  "  double m = withHi(x, (hx & 0x000fffff) | 0x3ff00000);\n" \
  "  return k + dlog(m) * INVLN2;\n" \
  "}\n" \
  "const double BP[] = {1.0, 1.5};\n" \
  "const double DP_H[] = {0.0, 5.84962487220764160156e-01};\n" \
  "const double DP_L[] = {0.0, 1.35003920212974897128e-08};\n" \
  "constexpr double TWO53 = 9007199254740992.0;\n" \
  "constexpr double L1 = 5.99999999999994648725e-01;\n" \
  "constexpr double L2 = 4.28571428578550184252e-01;\n" \
  "constexpr double L3 = 3.33333329818377432918e-01;\n" \
  "constexpr double L4 = 2.72728123808534006489e-01;\n" \
  "constexpr double L5 = 2.30660745775561754067e-01;\n" \
  "constexpr double L6 = 2.06975017800338417784e-01;\n" \
  "constexpr double LG2F = 6.93147180559945286227e-01;\n" \
  "constexpr double LG2_H = 6.93147182464599609375e-01;\n" \
  "constexpr double LG2_L = -1.90465429995776804525e-09;\n" \
  "constexpr double OVT = 8.0085662595372944372e-0017;\n" \
  "constexpr double CP = 9.61796693925975554329e-01;\n" \
  "constexpr double CP_H = 9.61796700954437255859e-01;\n" \
  "constexpr double CP_L = -7.02846165095275826516e-09;\n" \
  "constexpr double IVLN2 = 1.44269504088896338700e+00;\n" \
  "constexpr double IVLN2_H = 1.44269502162933349609e+00;\n" \
  "constexpr double IVLN2_L = 1.92596299112661746887e-08;\n" \
  "inline double dpow(double x, double y) {\n" \
  "  int32_t hx = hiWord(x);\n" \
  "  uint32_t lx = loWord(x);\n" \
  "  int32_t hy = hiWord(y);\n" \
  "  uint32_t ly = loWord(y);\n" \
  "  int32_t ix = hx & 0x7fffffff;\n" \
  "  int32_t iy = hy & 0x7fffffff;\n" \
  "  if ((iy | ly) == 0) return 1;\n" \
  "  if (y != y) return kNaN;\n" \
  "  if (hx == 0x3ff00000 && lx == 0) return iy == 0x7ff00000 && ly == 0 ? kNaN : x;\n" \
  "  if (x != x) return x + y;\n" \
  "  int32_t yisint = 0;\n" \
  "  if (hx < 0) {\n" \
  "    if (iy >= 0x43400000) yisint = 2;\n" \
  "    else if (iy >= 0x3ff00000) {\n" \
  "      int32_t k = (iy >> 20) - 0x3ff;\n" \
  "      if (k > 20) {\n" \
  "        uint32_t j = ly >> (52 - k);\n" \
  "        if (uint32_t(j << (52 - k)) == ly) yisint = 2 - (j & 1);\n" \
  "      } else if (ly == 0) {\n" \
  "        int32_t j = iy >> (20 - k);\n" \
  "        if ((j << (20 - k)) == iy) yisint = 2 - (j & 1);\n" \
  "      }\n" \
  "    }\n" \
  "  }\n" \
  "  if (ly == 0) {\n" \
  "    if (iy == 0x7ff00000) {\n" \
  "      if (((ix - 0x3ff00000) | lx) == 0) return kNaN;\n" \
  "      if (ix >= 0x3ff00000) return hy >= 0 ? y : 0;\n" \
  "      return hy < 0 ? -y : 0;\n" \
  "    }\n" \
  "    if (iy == 0x3ff00000) return hy < 0 ? 1 / x : x;\n" \
  "    if (hy == 0x40000000) return x * x;\n" \
  "    if (hy == 0x3fe00000 && hx >= 0) return std::sqrt(x);\n" \
  "  }\n" \
  "  double ax = std::fabs(x);\n" \
  "  if (lx == 0 && (ix == 0x7ff00000 || ix == 0 || ix == 0x3ff00000)) {\n" \
  "    double z = ax;\n" \
  "    if (hy < 0) z = 1 / z;\n" \
  "    if (hx < 0) {\n" \
  "      if (((ix - 0x3ff00000) | yisint) == 0) z = kNaN;\n" \
  "      else if (yisint == 1) z = -z;\n" \
  "    }\n" \
  "    return z;\n" \
  "  }\n" \
  "  if (((((uint32_t(hx) >> 31)) - 1) | yisint) == 0) return kNaN;\n" \
  "  double t1 = 0;\n" \
  "  double t2 = 0;\n" \
  "  if (iy > 0x41e00000) {\n" \
  "    if (iy > 0x43f00000) {\n" \
  "      if (ix <= 0x3fefffff) return hy < 0 ? kHuge * kHuge : TINY * TINY;\n" \
  "      if (ix >= 0x3ff00000) return hy > 0 ? kHuge * kHuge : TINY * TINY;\n" \
  "    }\n" \
  "    if (ix < 0x3fefffff) return hy < 0 ? kHuge * kHuge : TINY * TINY;\n" \
  "    if (ix > 0x3ff00000) return hy > 0 ? kHuge * kHuge : TINY * TINY;\n" \
  "    double t = x - 1;\n" \
  "    double w = (t * t) * (0.5 - t * (0.3333333333333333333333 - t * 0.25));\n" \
  "    double u = IVLN2_H * t;\n" \
  "    double v = t * IVLN2_L - w * IVLN2;\n" \
  "    t1 = withLo(u + v, 0);\n" \
  "    t2 = v - (t1 - u);\n" \
  "  } else {\n" \
  "    int32_t n = 0;\n" \
  "    if (ix < 0x00100000) { ax *= TWO53; n -= 53; ix = hiWord(ax); }\n" \
  "    n += (ix >> 20) - 0x3ff;\n" \
  "    int32_t j = ix & 0x000fffff;\n" \
  "    ix = j | 0x3ff00000;\n" \
  "    int32_t k = 0;\n" \
  "    if (j <= 0x3988e) k = 0;\n" \
  "    else if (j < 0xbb67a) k = 1;\n" \
  "    else { k = 0; n += 1; ix -= 0x00100000; }\n" \
  "    ax = withHi(ax, ix);\n" \
  "    double u = ax - BP[k];\n" \
  "    double v = 1 / (ax + BP[k]);\n" \
  "    double s = u * v;\n" \
  "    double s_h = withLo(s, 0);\n" \
  "    double t_h = fromWords(((ix >> 1) | 0x20000000) + 0x00080000 + (k << 18), 0);\n" \
  "    double t_l = ax - (t_h - BP[k]);\n" \
  "    double s_l = v * ((u - s_h * t_h) - s_h * t_l);\n" \
  "    double s2 = s * s;\n" \
  "    double r = s2 * s2 * (L1 + s2 * (L2 + s2 * (L3 + s2 * (L4 + s2 * (L5 + s2 * L6)))));\n" \
  "    r += s_l * (s_h + s);\n" \
  "    s2 = s_h * s_h;\n" \
  "    t_h = withLo(3.0 + s2 + r, 0);\n" \
  "    t_l = r - ((t_h - 3.0) - s2);\n" \
  "    u = s_h * t_h;\n" \
  "    v = s_l * t_h + t_l * s;\n" \
  "    double p_h = withLo(u + v, 0);\n" \
  "    double p_l = v - (p_h - u);\n" \
  "    double z_h = CP_H * p_h;\n" \
  "    double z_l = CP_L * p_h + p_l * CP + DP_L[k];\n" \
  "    double t = n;\n" \
  "    t1 = withLo(((z_h + z_l) + DP_H[k]) + t, 0);\n" \
  "    t2 = z_l - (((t1 - t) - DP_H[k]) - z_h);\n" \
  "  }\n" \
  "  double s = 1;\n" \
  "  if (((((uint32_t(hx) >> 31)) - 1) | (yisint - 1)) == 0) s = -1;\n" \
  "  double y1 = withLo(y, 0);\n" \
  "  double p_l = (y - y1) * t1 + y * t2;\n" \
  "  double p_h = y1 * t1;\n" \
  "  double z = p_l + p_h;\n" \
  "  int32_t j = hiWord(z);\n" \
  "  uint32_t i = loWord(z);\n" \
  "  if (j >= 0x40900000) {\n" \
  "    if (((j - 0x40900000) | i) != 0) return s * kHuge * kHuge;\n" \
  "    if (p_l + OVT > z - p_h) return s * kHuge * kHuge;\n" \
  "  } else if ((j & 0x7fffffff) >= 0x4090cc00) {\n" \
  "    if (((j - 0xc090cc00) | i) != 0) return s * TINY * TINY;\n" \
  "    if (p_l <= z - p_h) return s * TINY * TINY;\n" \
  "  }\n" \
  "  i = j & 0x7fffffff;\n" \
  "  int32_t k = (i >> 20) - 0x3ff;\n" \
  "  int32_t n = 0;\n" \
  "  if (i > 0x3fe00000) {\n" \
  "    n = j + (0x00100000 >> (k + 1));\n" \
  "    k = ((n & 0x7fffffff) >> 20) - 0x3ff;\n" \
  "    double t = fromWords(n & ~(0x000fffff >> k), 0);\n" \
  "    n = ((n & 0x000fffff) | 0x00100000) >> (20 - k);\n" \
  "    if (j < 0) n = -n;\n" \
  "    p_h -= t;\n" \
  "  }\n" \
  "  double t = withLo(p_l + p_h, 0);\n" \
  "  double u = t * LG2_H;\n" \
  "  double v = (p_l - (t - p_h)) * LG2F + t * LG2_L;\n" \
  "  z = u + v;\n" \
  "  double w = v - (z - u);\n" \
  "  double tt = z * z;\n" \
  "  t1 = z - tt * (P1 + tt * (P2 + tt * (P3 + tt * (P4 + tt * P5))));\n" \
  "  double r = (z * t1) / (t1 - 2) - (w + z * w);\n" \
  "  z = 1 - (r - z);\n" \
  "  j = to_i32(hiWord(z) + (n << 20));\n" \
  "  if ((j >> 20) <= 0) z = dscalbn(z, n);\n" \
  "  else z = withHi(z, j);\n" \
  "  return s * z;\n" \
  "}\n" \
  "constexpr double B1 = 715094163;\n" \
  "constexpr double B2 = 696219795;\n" \
  "constexpr double CB0 = 1.87595182427177009643;\n" \
  "constexpr double CB1 = -1.88497979543377169875;\n" \
  "constexpr double CB2 = 1.621429720105354466140;\n" \
  "constexpr double CB3 = -0.758397934778766047437;\n" \
  "constexpr double CB4 = 0.145996192886612446982;\n" \
  "inline double dcbrt(double x) {\n" \
  "  int32_t hx = hiWord(x);\n" \
  "  uint32_t low = loWord(x);\n" \
  "  int32_t sign = hx & 0x80000000;\n" \
  "  hx ^= sign;\n" \
  "  if (hx >= 0x7ff00000) return x + x;\n" \
  "  double t = 0;\n" \
  "  if (hx < 0x00100000) {\n" \
  "    if ((hx | low) == 0) return x;\n" \
  "    t = fromWords(0x43500000, 0) * x;\n" \
  "    t = fromWords(uint32_t(sign) | uint32_t(std::floor((hiWord(t) & 0x7fffffff) / 3.0) + B2), 0);\n" \
  "  } else t = fromWords(uint32_t(sign) | uint32_t(std::floor(hx / 3.0) + B1), 0);\n" \
  "  double r = (t * t) * (t / x);\n" \
  "  t = t * ((CB0 + r * (CB1 + r * CB2)) + ((r * r) * r) * (CB3 + r * CB4));\n" \
  "  uint64_t lo = uint64_t(loWord(t)) + 0x80000000u;\n" \
  "  int32_t hi = hiWord(t);\n" \
  "  if (lo >= 0x100000000) { lo -= 0x100000000; hi = to_i32(hi + 1); }\n" \
  "  t = fromWords(uint32_t(hi), uint32_t(lo & 0xc0000000u));\n" \
  "  double s = t * t;\n" \
  "  r = x / s;\n" \
  "  double w = t + t;\n" \
  "  r = (r - t) / (w + r);\n" \
  "  return t + t * r;\n" \
  "}\n" \
  "inline double dasin(double x) { return (x != x || x > 1 || x < -1 ? kNaN : datan2(x, std::sqrt((1 - x) * (1 + x)))); }\n" \
  "inline double dacos(double x) { return (x != x || x > 1 || x < -1 ? kNaN : 2 * datan2(std::sqrt(1 - x), std::sqrt(1 + x))); }\n" \
  "inline double dhypot(double a, double b, double c, bool three) {\n" \
  "  double x = std::fabs(a);\n" \
  "  double y = std::fabs(b);\n" \
  "  \n" \
  "  double z = three ? std::fabs(c) : 0;\n" \
  "  if (x == kInf || y == kInf || z == kInf) return kInf;\n" \
  "  if (x != x || y != y || z != z) return kNaN;\n" \
  "  double max = x > y ? x : y;\n" \
  "  if (z > max) max = z;\n" \
  "  if (max == 0) return 0;\n" \
  "  double n = x / max;\n" \
  "  double sum = n * n;\n" \
  "  double comp = 0;\n" \
  "  n = y / max;\n" \
  "  double summand = n * n - comp;\n" \
  "  double pre = sum + summand;\n" \
  "  comp = (pre - sum) - summand;\n" \
  "  sum = pre;\n" \
  "  if (three) {\n" \
  "    n = z / max;\n" \
  "    summand = n * n - comp;\n" \
  "    pre = sum + summand;\n" \
  "    sum = pre;\n" \
  "  }\n" \
  "  return std::sqrt(sum) * max;\n" \
  "}\n" \
  "\n" \
  "inline double dhypot(double a, double b) { return dhypot(a, b, 0, false); }\n" \
  "inline double dhypot(double a, double b, double c) { return dhypot(a, b, c, true); }\n" \
  "\n" \
  "}  // namespace dm\n"

#define MOLTEN_DMATH_JS \
  "const dmath = (() => {\n" \
  "const F64 = new Float64Array(1);\n" \
  "const U32 = new Uint32Array(F64.buffer);\n" \
  "F64[0] = 1;\n" \
  "const HI = U32[1] === 0x3ff00000 ? 1 : 0;\n" \
  "const LO = 1 - HI;\n" \
  "const hiWord = (x        )         => { F64[0] = x; return U32[HI]  | 0; };\n" \
  "const loWord = (x        )         => { F64[0] = x; return U32[LO] ; };\n" \
  "const fromWords = (hi        , lo        )         => { U32[HI] = hi; U32[LO] = lo; return F64[0] ; };\n" \
  "const withHi = (x        , hi        )         => { F64[0] = x; U32[HI] = hi; return F64[0] ; };\n" \
  "const withLo = (x        , lo        )         => { F64[0] = x; U32[LO] = lo; return F64[0] ; };\n" \
  "const copysign = (x        , y        )         => withHi(x, (hiWord(x) & 0x7fffffff) | (hiWord(y) & 0x80000000));\n" \
  "const TWO54 = 1.80143985094819840000e+16;\n" \
  "const TWOM54 = 5.55111512312578270212e-17;\n" \
  "const HUGE = 1.0e+300;\n" \
  "const TINY = 1.0e-300;\n" \
  "function dscalbn(x        , n        )         {\n" \
  "  let hx = hiWord(x);\n" \
  "  const lx = loWord(x);\n" \
  "  let k = (hx & 0x7ff00000) >> 20;\n" \
  "  if (k === 0) {\n" \
  "    if ((lx | (hx & 0x7fffffff)) === 0) return x;\n" \
  "    x *= TWO54;\n" \
  "    hx = hiWord(x);\n" \
  "    k = ((hx & 0x7ff00000) >> 20) - 54;\n" \
  "  }\n" \
  "  if (k === 0x7ff) return x + x;\n" \
  "  k = k + n;\n" \
  "  if (k > 0x7fe) return HUGE * copysign(HUGE, x);\n" \
  "  if (n < -50000) return TINY * copysign(TINY, x);\n" \
  "  if (k > 0) return withHi(x, (hx & 0x800fffff) | (k << 20));\n" \
  "  if (k <= -54) {\n" \
  "    if (n > 50000) return HUGE * copysign(HUGE, x);\n" \
  "    return TINY * copysign(TINY, x);\n" \
  "  }\n" \
  "  k += 54;\n" \
  "  return withHi(x, (hx & 0x800fffff) | (k << 20)) * TWOM54;\n" \
  "}\n" \
  "const S1 = -1.66666666666666324348e-01;\n" \
  "const S2 = 8.33333333332248946124e-03;\n" \
  "const S3 = -1.98412698298579493134e-04;\n" \
  "const S4 = 2.75573137070700676789e-06;\n" \
  "const S5 = -2.50507602534068634195e-08;\n" \
  "const S6 = 1.58969099521155010221e-10;\n" \
  "function kSin(x        , y        , iy        )         {\n" \
  "  const ix = hiWord(x) & 0x7fffffff;\n" \
  "  if (ix < 0x3e400000) return x;\n" \
  "  const z = x * x;\n" \
  "  const v = z * x;\n" \
  "  const r = S2 + z * (S3 + z * (S4 + z * (S5 + z * S6)));\n" \
  "  if (iy === 0) return x + v * (S1 + z * r);\n" \
  "  return x - ((z * (0.5 * y - v * r) - y) - v * S1);\n" \
  "}\n" \
  "const C1 = 4.16666666666666019037e-02;\n" \
  "const C2 = -1.38888888888741095749e-03;\n" \
  "const C3 = 2.48015872894767294178e-05;\n" \
  "const C4 = -2.75573143513906633035e-07;\n" \
  "const C5 = 2.08757232129817482790e-09;\n" \
  "const C6 = -1.13596475577881948265e-11;\n" \
  "function kCos(x        , y        )         {\n" \
  "  const ix = hiWord(x) & 0x7fffffff;\n" \
  "  if (ix < 0x3e400000) return 1;\n" \
  "  const z = x * x;\n" \
  "  const r = z * (C1 + z * (C2 + z * (C3 + z * (C4 + z * (C5 + z * C6)))));\n" \
  "  if (ix < 0x3fd33333) return 1 - (0.5 * z - (z * r - x * y));\n" \
  "  const qx = ix > 0x3fe90000 ? 0.28125 : fromWords(ix - 0x00200000, 0);\n" \
  "  const hz = 0.5 * z - qx;\n" \
  "  const a = 1 - qx;\n" \
  "  return a - (hz - (z * r - x * y));\n" \
  "}\n" \
  "const PIO4 = 7.85398163397448278999e-01;\n" \
  "const PIO4LO = 3.06161699786838301793e-17;\n" \
  "const T = [\n" \
  "  3.33333333333334091986e-01, 1.33333333333201242699e-01, 5.39682539762260521377e-02, 2.18694882948595424599e-02,\n" \
  "  8.86323982359930005737e-03, 3.59207910759131235356e-03, 1.45620945432529025516e-03, 5.88041240820264096874e-04,\n" \
  "  2.46463134818469906812e-04, 7.81794442939557092300e-05, 7.14072491382608190305e-05, -1.85586374855275456654e-05,\n" \
  "  2.59073051863633712884e-05,\n" \
  "]         ;\n" \
  "function kTan(x        , y        , iy        )         {\n" \
  "  const hx = hiWord(x);\n" \
  "  const ix = hx & 0x7fffffff;\n" \
  "  if (ix < 0x3e300000) {\n" \
  "    if (((ix | loWord(x)) | (iy + 1)) === 0) return 1 / Math.abs(x);\n" \
  "    return iy === 1 ? x : -1 / x;\n" \
  "  }\n" \
  "  if (ix >= 0x3fe59428) {\n" \
  "    if (hx < 0) { x = -x; y = -y; }\n" \
  "    const z0 = PIO4 - x;\n" \
  "    const w0 = PIO4LO - y;\n" \
  "    x = z0 + w0;\n" \
  "    y = 0;\n" \
  "  }\n" \
  "  let z = x * x;\n" \
  "  let w = z * z;\n" \
  "  let r = T[1] + w * (T[3] + w * (T[5] + w * (T[7] + w * (T[9] + w * T[11]))));\n" \
  "  let v = z * (T[2] + w * (T[4] + w * (T[6] + w * (T[8] + w * (T[10] + w * T[12])))));\n" \
  "  let s = z * x;\n" \
  "  r = y + z * (s * (r + v) + y);\n" \
  "  r += T[0] * s;\n" \
  "  w = x + r;\n" \
  "  if (ix >= 0x3fe59428) {\n" \
  "    v = iy;\n" \
  "    return (1 - ((hx >> 30) & 2)) * (v - 2.0 * (x - (w * w / (w + v) - r)));\n" \
  "  }\n" \
  "  if (iy === 1) return w;\n" \
  "  z = withLo(w, 0);\n" \
  "  v = r - (z - x);\n" \
  "  const a = -1.0 / w;\n" \
  "  const t = withLo(a, 0);\n" \
  "  s = 1.0 + t * z;\n" \
  "  return t + a * (s + t * v);\n" \
  "}\n" \
  "const TWO_OVER_PI = [\n" \
  "  0xa2f983, 0x6e4e44, 0x1529fc, 0x2757d1, 0xf534dd, 0xc0db62, 0x95993c, 0x439041, 0xfe5163, 0xabdebb, 0xc561b7, 0x246e3a,\n" \
  "  0x424dd2, 0xe00649, 0x2eea09, 0xd1921c, 0xfe1deb, 0x1cb129, 0xa73ee8, 0x8235f5, 0x2ebb44, 0x84e99c, 0x7026b4, 0x5f7e41,\n" \
  "  0x3991d6, 0x398353, 0x39f49c, 0x845f8b, 0xbdf928, 0x3b1ff8, 0x97ffde, 0x05980f, 0xef2f11, 0x8b5a0a, 0x6d1f6d, 0x367ecf,\n" \
  "  0x27cb09, 0xb74f46, 0x3f669e, 0x5fea2d, 0x7527ba, 0xc7ebe5, 0xf17b3d, 0x0739f7, 0x8a5292, 0xea6bfb, 0x5fb11f, 0x8d5d08,\n" \
  "  0x560330, 0x46fc7b, 0x6babf0, 0xcfbc20, 0x9af436, 0x1da9e3, 0x91615e, 0xe61b08, 0x659985, 0x5f14a0, 0x68408d, 0xffd880,\n" \
  "  0x4d7327, 0x310606, 0x1556ca, 0x73a8c9, 0x60e27b, 0xc08c6b,\n" \
  "]         ;\n" \
  "const NPIO2_HW = [\n" \
  "  0x3ff921fb, 0x400921fb, 0x4012d97c, 0x401921fb, 0x401f6a7a, 0x4022d97c, 0x4025fdbb, 0x402921fb, 0x402c463a, 0x402f6a7a, 0x4031475c, 0x4032d97c,\n" \
  "  0x40346b9c, 0x4035fdbb, 0x40378fdb, 0x403921fb, 0x403ab41b, 0x403c463a, 0x403dd85a, 0x403f6a7a, 0x40407e4c, 0x4041475c, 0x4042106c, 0x4042d97c,\n" \
  "  0x4043a28c, 0x40446b9c, 0x404534ac, 0x4045fdbb, 0x4046c6cb, 0x40478fdb, 0x404858eb, 0x404921fb,\n" \
  "]         ;\n" \
  "const TWO24 = 1.67772160000000000000e+07;\n" \
  "const TWON24 = 5.96046447753906250000e-08;\n" \
  "const INVPIO2 = 6.36619772367581382433e-01;\n" \
  "const PIO2_1 = 1.57079632673412561417e+00;\n" \
  "const PIO2_1T = 6.07710050650619224932e-11;\n" \
  "const PIO2_2 = 6.07710050630396597660e-11;\n" \
  "const PIO2_2T = 2.02226624879595063154e-21;\n" \
  "const PIO2_3 = 2.02226624871116645580e-21;\n" \
  "const PIO2_3T = 8.47842766036889956997e-32;\n" \
  "const PIO2 = [\n" \
  "  1.57079625129699707031e+00, 7.54978941586159635335e-08, 5.39030252995776476554e-15, 3.28200341580791294123e-22,\n" \
  "  1.27065575308067607349e-29, 1.22933308981111328932e-36, 2.73370053816464559624e-44, 2.16741683877804819444e-51,\n" \
  "]         ;\n" \
  "const Y = [0, 0];\n" \
  "function kRemPio2(x                   , e0        , nx        )         {\n" \
  "  if (nx < 1) return 0;\n" \
  "  const jk = 4;\n" \
  "  const jp = jk;\n" \
  "  const f = new Array        (20).fill(0);\n" \
  "  const fq = new Array        (20).fill(0);\n" \
  "  const q = new Array        (20).fill(0);\n" \
  "  const iq = new Array        (20).fill(0);\n" \
  "  const jx = nx - 1;\n" \
  "  let jv = Math.trunc((e0 - 3) / 24);\n" \
  "  if (jv < 0) jv = 0;\n" \
  "  let q0 = e0 - 24 * (jv + 1);\n" \
  "  let j = jv - jx;\n" \
  "  const m = jx + jk;\n" \
  "  for (let i = 0; i <= m; i += 1, j += 1) f[i] = j < 0 ? 0 : TWO_OVER_PI[j] ;\n" \
  "  for (let i = 0; i <= jk; i += 1) {\n" \
  "    let fw = 0.0;\n" \
  "    for (j = 0; j <= jx; j += 1) fw += x[j]  * f[jx + i - j] ;\n" \
  "    q[i] = fw;\n" \
  "  }\n" \
  "  let jz = jk;\n" \
  "  let z        ;\n" \
  "  let n        ;\n" \
  "  let ih        ;\n" \
  "  for (;;) {\n" \
  "    let i = 0;\n" \
  "    z = q[jz] ;\n" \
  "    for (j = jz; j > 0; i += 1, j -= 1) {\n" \
  "      const fw = (TWON24 * z) | 0;\n" \
  "      iq[i] = (z - TWO24 * fw) | 0;\n" \
  "      z = q[j - 1]  + fw;\n" \
  "    }\n" \
  "    for (let k = jz; k < 20; k += 1) iq[k] = 0;\n" \
  "    z = dscalbn(z, q0);\n" \
  "    z -= 8.0 * Math.floor(z * 0.125);\n" \
  "    n = z | 0;\n" \
  "    z -= n;\n" \
  "    ih = 0;\n" \
  "    if (q0 > 0) {\n" \
  "      i = iq[jz - 1]  >> (24 - q0);\n" \
  "      n += i;\n" \
  "      iq[jz - 1] = iq[jz - 1]  - (i << (24 - q0));\n" \
  "      ih = iq[jz - 1]  >> (23 - q0);\n" \
  "    } else if (q0 === 0) ih = iq[jz - 1]  >> 23;\n" \
  "    else if (z >= 0.5) ih = 2;\n" \
  "    if (ih > 0) {\n" \
  "      n += 1;\n" \
  "      let carry = 0;\n" \
  "      for (i = 0; i < jz; i += 1) {\n" \
  "        const v = iq[i] ;\n" \
  "        if (carry === 0) {\n" \
  "          if (v !== 0) { carry = 1; iq[i] = 0x1000000 - v; }\n" \
  "        } else iq[i] = 0xffffff - v;\n" \
  "      }\n" \
  "      if (q0 > 0) {\n" \
  "        if (q0 === 1) iq[jz - 1] = iq[jz - 1]  & 0x7fffff;\n" \
  "        else if (q0 === 2) iq[jz - 1] = iq[jz - 1]  & 0x3fffff;\n" \
  "      }\n" \
  "      if (ih === 2) {\n" \
  "        z = 1 - z;\n" \
  "        if (carry !== 0) z -= dscalbn(1, q0);\n" \
  "      }\n" \
  "    }\n" \
  "    if (z === 0) {\n" \
  "      j = 0;\n" \
  "      for (i = jz - 1; i >= jk; i -= 1) j |= iq[i] ;\n" \
  "      if (j === 0) {\n" \
  "        let k = 1;\n" \
  "        while (iq[jk - k] === 0) k += 1;\n" \
  "        for (i = jz + 1; i <= jz + k; i += 1) {\n" \
  "          f[jx + i] = TWO_OVER_PI[jv + i] ;\n" \
  "          let fw = 0.0;\n" \
  "          for (j = 0; j <= jx; j += 1) fw += x[j]  * f[jx + i - j] ;\n" \
  "          q[i] = fw;\n" \
  "        }\n" \
  "        jz += k;\n" \
  "        continue;\n" \
  "      }\n" \
  "    }\n" \
  "    break;\n" \
  "  }\n" \
  "  if (z === 0.0) {\n" \
  "    jz -= 1;\n" \
  "    q0 -= 24;\n" \
  "    while (iq[jz] === 0) { jz -= 1; q0 -= 24; }\n" \
  "  } else {\n" \
  "    z = dscalbn(z, -q0);\n" \
  "    if (z >= TWO24) {\n" \
  "      const fw = (TWON24 * z) | 0;\n" \
  "      iq[jz] = (z - TWO24 * fw) | 0;\n" \
  "      jz += 1;\n" \
  "      q0 += 24;\n" \
  "      iq[jz] = fw;\n" \
  "    } else iq[jz] = z | 0;\n" \
  "  }\n" \
  "  let fw = dscalbn(1, q0);\n" \
  "  for (let i = jz; i >= 0; i -= 1) { q[i] = fw * iq[i] ; fw *= TWON24; }\n" \
  "  for (let i = jz; i >= 0; i -= 1) {\n" \
  "    fw = 0.0;\n" \
  "    for (let k = 0; k <= jp && k <= jz - i; k += 1) fw += PIO2[k]  * q[i + k] ;\n" \
  "    fq[jz - i] = fw;\n" \
  "  }\n" \
  "  fw = 0.0;\n" \
  "  for (let i = jz; i >= 0; i -= 1) fw += fq[i] ;\n" \
  "  Y[0] = ih === 0 ? fw : -fw;\n" \
  "  fw = fq[0]  - fw;\n" \
  "  for (let i = 1; i <= jz; i += 1) fw += fq[i] ;\n" \
  "  Y[1] = ih === 0 ? fw : -fw;\n" \
  "  return n & 7;\n" \
  "}\n" \
  "function remPio2(x        )         {\n" \
  "  const hx = hiWord(x);\n" \
  "  const ix = hx & 0x7fffffff;\n" \
  "  if (ix <= 0x3fe921fb) { Y[0] = x; Y[1] = 0; return 0; }\n" \
  "  if (ix < 0x4002d97c) {\n" \
  "    if (hx > 0) {\n" \
  "      let z = x - PIO2_1;\n" \
  "      if (ix !== 0x3ff921fb) {\n" \
  "        Y[0] = z - PIO2_1T;\n" \
  "        Y[1] = (z - Y[0] ) - PIO2_1T;\n" \
  "      } else {\n" \
  "        z -= PIO2_2;\n" \
  "        Y[0] = z - PIO2_2T;\n" \
  "        Y[1] = (z - Y[0] ) - PIO2_2T;\n" \
  "      }\n" \
  "      return 1;\n" \
  "    }\n" \
  "    let z = x + PIO2_1;\n" \
  "    if (ix !== 0x3ff921fb) {\n" \
  "      Y[0] = z + PIO2_1T;\n" \
  "      Y[1] = (z - Y[0] ) + PIO2_1T;\n" \
  "    } else {\n" \
  "      z += PIO2_2;\n" \
  "      Y[0] = z + PIO2_2T;\n" \
  "      Y[1] = (z - Y[0] ) + PIO2_2T;\n" \
  "    }\n" \
  "    return -1;\n" \
  "  }\n" \
  "  if (ix <= 0x413921fb) {\n" \
  "    let t = Math.abs(x);\n" \
  "    const n = (t * INVPIO2 + 0.5) | 0;\n" \
  "    const fn = n;\n" \
  "    let r = t - fn * PIO2_1;\n" \
  "    let w = fn * PIO2_1T;\n" \
  "    if (n < 32 && ix !== NPIO2_HW[n - 1]) {\n" \
  "      Y[0] = r - w;\n" \
  "    } else {\n" \
  "      const j = ix >> 20;\n" \
  "      Y[0] = r - w;\n" \
  "      let i = j - ((hiWord(Y[0] ) >> 20) & 0x7ff);\n" \
  "      if (i > 16) {\n" \
  "        t = r;\n" \
  "        w = fn * PIO2_2;\n" \
  "        r = t - w;\n" \
  "        w = fn * PIO2_2T - ((t - r) - w);\n" \
  "        Y[0] = r - w;\n" \
  "        i = j - ((hiWord(Y[0] ) >> 20) & 0x7ff);\n" \
  "        if (i > 49) {\n" \
  "          t = r;\n" \
  "          w = fn * PIO2_3;\n" \
  "          r = t - w;\n" \
  "          w = fn * PIO2_3T - ((t - r) - w);\n" \
  "          Y[0] = r - w;\n" \
  "        }\n" \
  "      }\n" \
  "    }\n" \
  "    Y[1] = (r - Y[0] ) - w;\n" \
  "    if (hx < 0) { Y[0] = -Y[0] ; Y[1] = -Y[1] ; return -n; }\n" \
  "    return n;\n" \
  "  }\n" \
  "  if (ix >= 0x7ff00000) { Y[0] = Y[1] = x - x; return 0; }\n" \
  "  const e0 = (ix >> 20) - 1046;\n" \
  "  let z = fromWords(ix - (e0 << 20), loWord(x));\n" \
  "  const tx = [0, 0, 0];\n" \
  "  for (let i = 0; i < 2; i += 1) {\n" \
  "    tx[i] = z | 0;\n" \
  "    z = (z - tx[i] ) * TWO24;\n" \
  "  }\n" \
  "  tx[2] = z;\n" \
  "  let nx = 3;\n" \
  "  while (nx > 0 && tx[nx - 1] === 0) nx -= 1;\n" \
  "  const n = kRemPio2(tx, e0, nx);\n" \
  "  if (hx < 0) { Y[0] = -Y[0] ; Y[1] = -Y[1] ; return -n; }\n" \
  "  return n;\n" \
  "}\n" \
  "function dsin(x        )         {\n" \
  "  const ix = hiWord(x) & 0x7fffffff;\n" \
  "  if (ix <= 0x3fe921fb) return kSin(x, 0, 0);\n" \
  "  if (ix >= 0x7ff00000) return x - x;\n" \
  "  const n = remPio2(x);\n" \
  "  switch (n & 3) {\n" \
  "    case 0: return kSin(Y[0] , Y[1] , 1);\n" \
  "    case 1: return kCos(Y[0] , Y[1] );\n" \
  "    case 2: return -kSin(Y[0] , Y[1] , 1);\n" \
  "    default: return -kCos(Y[0] , Y[1] );\n" \
  "  }\n" \
  "}\n" \
  "function dcos(x        )         {\n" \
  "  const ix = hiWord(x) & 0x7fffffff;\n" \
  "  if (ix <= 0x3fe921fb) return kCos(x, 0);\n" \
  "  if (ix >= 0x7ff00000) return x - x;\n" \
  "  const n = remPio2(x);\n" \
  "  switch (n & 3) {\n" \
  "    case 0: return kCos(Y[0] , Y[1] );\n" \
  "    case 1: return -kSin(Y[0] , Y[1] , 1);\n" \
  "    case 2: return -kCos(Y[0] , Y[1] );\n" \
  "    default: return kSin(Y[0] , Y[1] , 1);\n" \
  "  }\n" \
  "}\n" \
  "function dtan(x        )         {\n" \
  "  const ix = hiWord(x) & 0x7fffffff;\n" \
  "  if (ix <= 0x3fe921fb) return kTan(x, 0, 1);\n" \
  "  if (ix >= 0x7ff00000) return x - x;\n" \
  "  const n = remPio2(x);\n" \
  "  return kTan(Y[0] , Y[1] , 1 - ((n & 1) << 1));\n" \
  "}\n" \
  "const ATANHI = [4.63647609000806093515e-01, 7.85398163397448278999e-01, 9.82793723247329054082e-01, 1.57079632679489655800e+00]         ;\n" \
  "const ATANLO = [2.26987774529616870924e-17, 3.06161699786838301793e-17, 1.39033110312309984516e-17, 6.12323399573676603587e-17]         ;\n" \
  "const AT = [\n" \
  "  3.33333333333329318027e-01, -1.99999999998764832476e-01, 1.42857142725034663711e-01, -1.11111104054623557880e-01,\n" \
  "  9.09088713343650656196e-02, -7.69187620504482999495e-02, 6.66107313738753120669e-02, -5.83357013379057348645e-02,\n" \
  "  4.97687799461593236017e-02, -3.65315727442169155270e-02, 1.62858201153657823623e-02,\n" \
  "]         ;\n" \
  "function datan(x        )         {\n" \
  "  const hx = hiWord(x);\n" \
  "  const ix = hx & 0x7fffffff;\n" \
  "  let id        ;\n" \
  "  if (ix >= 0x44100000) {\n" \
  "    if (x !== x) return x + x;\n" \
  "    return hx > 0 ? ATANHI[3] + ATANLO[3] : -ATANHI[3] - ATANLO[3];\n" \
  "  }\n" \
  "  if (ix < 0x3fdc0000) {\n" \
  "    if (ix < 0x3e200000) return x;\n" \
  "    id = -1;\n" \
  "  } else {\n" \
  "    x = Math.abs(x);\n" \
  "    if (ix < 0x3ff30000) {\n" \
  "      if (ix < 0x3fe60000) { id = 0; x = (2.0 * x - 1) / (2.0 + x); }\n" \
  "      else { id = 1; x = (x - 1) / (x + 1); }\n" \
  "    } else if (ix < 0x40038000) { id = 2; x = (x - 1.5) / (1 + 1.5 * x); }\n" \
  "    else { id = 3; x = -1.0 / x; }\n" \
  "  }\n" \
  "  let z = x * x;\n" \
  "  const w = z * z;\n" \
  "  const s1 = z * (AT[0] + w * (AT[2] + w * (AT[4] + w * (AT[6] + w * (AT[8] + w * AT[10])))));\n" \
  "  const s2 = w * (AT[1] + w * (AT[3] + w * (AT[5] + w * (AT[7] + w * AT[9]))));\n" \
  "  if (id < 0) return x - x * (s1 + s2);\n" \
  "  z = ATANHI[id]  - ((x * (s1 + s2) - ATANLO[id] ) - x);\n" \
  "  return hx < 0 ? -z : z;\n" \
  "}\n" \
  "const PI_O_4 = 7.8539816339744827900E-01;\n" \
  "const PI_O_2 = 1.5707963267948965580E+00;\n" \
  "const PI = 3.1415926535897931160E+00;\n" \
  "const PI_LO = 1.2246467991473531772E-16;\n" \
  "function datan2(y        , x        )         {\n" \
  "  if (x !== x || y !== y) return x + y;\n" \
  "  const hx = hiWord(x);\n" \
  "  const ix = hx & 0x7fffffff;\n" \
  "  const lx = loWord(x);\n" \
  "  const hy = hiWord(y);\n" \
  "  const iy = hy & 0x7fffffff;\n" \
  "  const ly = loWord(y);\n" \
  "  if (((hx - 0x3ff00000) | lx) === 0) return datan(y);\n" \
  "  const m = ((hy >> 31) & 1) | ((hx >> 30) & 2);\n" \
  "  if ((iy | ly) === 0) {\n" \
  "    switch (m) {\n" \
  "      case 0: case 1: return y;\n" \
  "      case 2: return PI + TINY;\n" \
  "      default: return -PI - TINY;\n" \
  "    }\n" \
  "  }\n" \
  "  if ((ix | lx) === 0) return hy < 0 ? -PI_O_2 - TINY : PI_O_2 + TINY;\n" \
  "  if (ix === 0x7ff00000) {\n" \
  "    if (iy === 0x7ff00000) {\n" \
  "      switch (m) {\n" \
  "        case 0: return PI_O_4 + TINY;\n" \
  "        case 1: return -PI_O_4 - TINY;\n" \
  "        case 2: return 3.0 * PI_O_4 + TINY;\n" \
  "        default: return -3.0 * PI_O_4 - TINY;\n" \
  "      }\n" \
  "    }\n" \
  "    switch (m) {\n" \
  "      case 0: return 0;\n" \
  "      case 1: return -0;\n" \
  "      case 2: return PI + TINY;\n" \
  "      default: return -PI - TINY;\n" \
  "    }\n" \
  "  }\n" \
  "  if (iy === 0x7ff00000) return hy < 0 ? -PI_O_2 - TINY : PI_O_2 + TINY;\n" \
  "  const k = (iy - ix) >> 20;\n" \
  "  let z        ;\n" \
  "  if (k > 60) z = PI_O_2 + 0.5 * PI_LO;\n" \
  "  else if (hx < 0 && k < -60) z = 0.0;\n" \
  "  else z = datan(Math.abs(y / x));\n" \
  "  switch (m) {\n" \
  "    case 0: return z;\n" \
  "    case 1: return -z;\n" \
  "    case 2: return PI - (z - PI_LO);\n" \
  "    default: return (z - PI_LO) - PI;\n" \
  "  }\n" \
  "}\n" \
  "const HALF = [0.5, -0.5]         ;\n" \
  "const TWOM1000 = 9.33263618503218878990e-302;\n" \
  "const O_THRESHOLD = 7.09782712893383973096e+02;\n" \
  "const U_THRESHOLD = -7.45133219101941108420e+02;\n" \
  "const LN2HI = [6.93147180369123816490e-01, -6.93147180369123816490e-01]         ;\n" \
  "const LN2LO = [1.90821492927058770002e-10, -1.90821492927058770002e-10]         ;\n" \
  "const INVLN2 = 1.44269504088896338700e+00;\n" \
  "const P1 = 1.66666666666666019037e-01;\n" \
  "const P2 = -2.77777777770155933842e-03;\n" \
  "const P3 = 6.61375632143793436117e-05;\n" \
  "const P4 = -1.65339022054652515390e-06;\n" \
  "const P5 = 4.13813679705723846039e-08;\n" \
  "function dexp(x        )         {\n" \
  "  let hx = hiWord(x);\n" \
  "  const xsb = (hx >> 31) & 1;\n" \
  "  hx &= 0x7fffffff;\n" \
  "  let hi = 0.0;\n" \
  "  let lo = 0.0;\n" \
  "  let k = 0;\n" \
  "  if (hx >= 0x40862e42) {\n" \
  "    if (hx >= 0x7ff00000) {\n" \
  "      if (((hx & 0xfffff) | loWord(x)) !== 0) return x + x;\n" \
  "      return xsb === 0 ? x : 0.0;\n" \
  "    }\n" \
  "    if (x > O_THRESHOLD) return Infinity;\n" \
  "    if (x < U_THRESHOLD) return TWOM1000 * TWOM1000;\n" \
  "  }\n" \
  "  if (hx > 0x3fd62e42) {\n" \
  "    if (hx < 0x3ff0a2b2) {\n" \
  "      hi = x - LN2HI[xsb] ;\n" \
  "      lo = LN2LO[xsb] ;\n" \
  "      k = 1 - xsb - xsb;\n" \
  "    } else {\n" \
  "      k = (INVLN2 * x + HALF[xsb] ) | 0;\n" \
  "      const t = k;\n" \
  "      hi = x - t * LN2HI[0];\n" \
  "      lo = t * LN2LO[0];\n" \
  "    }\n" \
  "    x = hi - lo;\n" \
  "  } else if (hx < 0x3e300000) {\n" \
  "    return 1 + x;\n" \
  "  } else k = 0;\n" \
  "  const t = x * x;\n" \
  "  const c = x - t * (P1 + t * (P2 + t * (P3 + t * (P4 + t * P5))));\n" \
  "  if (k === 0) return 1 - ((x * c) / (c - 2.0) - x);\n" \
  "  const y = 1 - ((lo - (x * c) / (2.0 - c)) - hi);\n" \
  "  if (k >= -1021) return withHi(y, hiWord(y) + (k << 20));\n" \
  "  return withHi(y, hiWord(y) + ((k + 1000) << 20)) * TWOM1000;\n" \
  "}\n" \
  "const LN2_HI = 6.93147180369123816490e-01;\n" \
  "const LN2_LO = 1.90821492927058770002e-10;\n" \
  "const LG1 = 6.666666666666735130e-01;\n" \
  "const LG2 = 3.999999999940941908e-01;\n" \
  "const LG3 = 2.857142874366239149e-01;\n" \
  "const LG4 = 2.222219843214978396e-01;\n" \
  "const LG5 = 1.818357216161805012e-01;\n" \
  "const LG6 = 1.531383769920937332e-01;\n" \
  "const LG7 = 1.479819860511658591e-01;\n" \
  "function dlog(x        )         {\n" \
  "  let hx = hiWord(x);\n" \
  "  const lx = loWord(x);\n" \
  "  let k = 0;\n" \
  "  if (hx < 0x00100000) {\n" \
  "    if (((hx & 0x7fffffff) | lx) === 0) return -Infinity;\n" \
  "    if (hx < 0) return NaN;\n" \
  "    k -= 54;\n" \
  "    x *= TWO54;\n" \
  "    hx = hiWord(x);\n" \
  "  }\n" \
  "  if (hx >= 0x7ff00000) return x + x;\n" \
  "  k += (hx >> 20) - 1023;\n" \
  "  hx &= 0x000fffff;\n" \
  "  let i = (hx + 0x95f64) & 0x100000;\n" \
  "  x = withHi(x, hx | (i ^ 0x3ff00000));\n" \
  "  k += i >> 20;\n" \
  "  const f = x - 1.0;\n" \
  "  if ((0x000fffff & (2 + hx)) < 3) {\n" \
  "    if (f === 0) {\n" \
  "      if (k === 0) return 0;\n" \
  "      const dk = k;\n" \
  "      return dk * LN2_HI + dk * LN2_LO;\n" \
  "    }\n" \
  "    const R = f * f * (0.5 - 0.33333333333333333 * f);\n" \
  "    if (k === 0) return f - R;\n" \
  "    const dk = k;\n" \
  "    return dk * LN2_HI - ((R - dk * LN2_LO) - f);\n" \
  "  }\n" \
  "  const s = f / (2.0 + f);\n" \
  "  const dk = k;\n" \
  "  const z = s * s;\n" \
  "  i = hx - 0x6147a;\n" \
  "  const w = z * z;\n" \
  "  const j = 0x6b851 - hx;\n" \
  "  const t1 = w * (LG2 + w * (LG4 + w * LG6));\n" \
  "  const t2 = z * (LG1 + w * (LG3 + w * (LG5 + w * LG7)));\n" \
  "  i |= j;\n" \
  "  const R = t2 + t1;\n" \
  "  if (i > 0) {\n" \
  "    const hfsq = 0.5 * f * f;\n" \
  "    if (k === 0) return f - (hfsq - s * (hfsq + R));\n" \
  "    return dk * LN2_HI - ((hfsq - (s * (hfsq + R) + dk * LN2_LO)) - f);\n" \
  "  }\n" \
  "  if (k === 0) return f - s * (f - R);\n" \
  "  return dk * LN2_HI - ((s * (f - R) - dk * LN2_LO) - f);\n" \
  "}\n" \
  "const IVLN10 = 4.34294481903251816668e-01;\n" \
  "const LOG10_2HI = 3.01029995663611771306e-01;\n" \
  "const LOG10_2LO = 3.69423907715893078616e-13;\n" \
  "function dlog10(x        )         {\n" \
  "  let hx = hiWord(x);\n" \
  "  const lx = loWord(x);\n" \
  "  let k = 0;\n" \
  "  if (hx < 0x00100000) {\n" \
  "    if (((hx & 0x7fffffff) | lx) === 0) return -Infinity;\n" \
  "    if (hx < 0) return NaN;\n" \
  "    k -= 54;\n" \
  "    x *= TWO54;\n" \
  "    hx = hiWord(x);\n" \
  "  }\n" \
  "  if (hx >= 0x7ff00000) return x + x;\n" \
  "  k += (hx >> 20) - 1023;\n" \
  "  const i = (k & 0x80000000) >>> 31;\n" \
  "  hx = (hx & 0x000fffff) | ((0x3ff - i) << 20);\n" \
  "  const y = k + i;\n" \
  "  x = withHi(x, hx);\n" \
  "  const z = y * LOG10_2LO + IVLN10 * dlog(x);\n" \
  "  return z + y * LOG10_2HI;\n" \
  "}\n" \
  "function dlog2(x        )         {\n" \
  "  if (!(x > 0) || x === Infinity) return dlog(x);\n" \
  "  let hx = hiWord(x);\n" \
  "  let k = 0;\n" \
  "  if (hx < 0x00100000) { x *= TWO54; k -= 54; hx = hiWord(x); }\n" \
  "  k += (hx >> 20) - 1023;\n" \
  "  const m = withHi(x, (hx & 0x000fffff) | 0x3ff00000);\n" \
  "  return k + dlog(m) * INVLN2;\n" \
  "}\n" \
  "const BP = [1.0, 1.5]         ;\n" \
  "const DP_H = [0.0, 5.84962487220764160156e-01]         ;\n" \
  "const DP_L = [0.0, 1.35003920212974897128e-08]         ;\n" \
  "const TWO53 = 9007199254740992.0;\n" \
  "const L1 = 5.99999999999994648725e-01;\n" \
  "const L2 = 4.28571428578550184252e-01;\n" \
  "const L3 = 3.33333329818377432918e-01;\n" \
  "const L4 = 2.72728123808534006489e-01;\n" \
  "const L5 = 2.30660745775561754067e-01;\n" \
  "const L6 = 2.06975017800338417784e-01;\n" \
  "const LG2F = 6.93147180559945286227e-01;\n" \
  "const LG2_H = 6.93147182464599609375e-01;\n" \
  "const LG2_L = -1.90465429995776804525e-09;\n" \
  "const OVT = 8.0085662595372944372e-0017;\n" \
  "const CP = 9.61796693925975554329e-01;\n" \
  "const CP_H = 9.61796700954437255859e-01;\n" \
  "const CP_L = -7.02846165095275826516e-09;\n" \
  "const IVLN2 = 1.44269504088896338700e+00;\n" \
  "const IVLN2_H = 1.44269502162933349609e+00;\n" \
  "const IVLN2_L = 1.92596299112661746887e-08;\n" \
  "function dpow(x        , y        )         {\n" \
  "  const hx = hiWord(x);\n" \
  "  const lx = loWord(x);\n" \
  "  const hy = hiWord(y);\n" \
  "  const ly = loWord(y);\n" \
  "  let ix = hx & 0x7fffffff;\n" \
  "  const iy = hy & 0x7fffffff;\n" \
  "  if ((iy | ly) === 0) return 1;\n" \
  "  if (y !== y) return NaN;\n" \
  "  if (hx === 0x3ff00000 && lx === 0) return iy === 0x7ff00000 && ly === 0 ? NaN : x;\n" \
  "  if (x !== x) return x + y;\n" \
  "  let yisint = 0;\n" \
  "  if (hx < 0) {\n" \
  "    if (iy >= 0x43400000) yisint = 2;\n" \
  "    else if (iy >= 0x3ff00000) {\n" \
  "      const k = (iy >> 20) - 0x3ff;\n" \
  "      if (k > 20) {\n" \
  "        const j = ly >>> (52 - k);\n" \
  "        if (((j << (52 - k)) >>> 0) === ly) yisint = 2 - (j & 1);\n" \
  "      } else if (ly === 0) {\n" \
  "        const j = iy >> (20 - k);\n" \
  "        if ((j << (20 - k)) === iy) yisint = 2 - (j & 1);\n" \
  "      }\n" \
  "    }\n" \
  "  }\n" \
  "  if (ly === 0) {\n" \
  "    if (iy === 0x7ff00000) {\n" \
  "      if (((ix - 0x3ff00000) | lx) === 0) return NaN;\n" \
  "      if (ix >= 0x3ff00000) return hy >= 0 ? y : 0;\n" \
  "      return hy < 0 ? -y : 0;\n" \
  "    }\n" \
  "    if (iy === 0x3ff00000) return hy < 0 ? 1 / x : x;\n" \
  "    if (hy === 0x40000000) return x * x;\n" \
  "    if (hy === 0x3fe00000 && hx >= 0) return Math.sqrt(x);\n" \
  "  }\n" \
  "  let ax = Math.abs(x);\n" \
  "  if (lx === 0 && (ix === 0x7ff00000 || ix === 0 || ix === 0x3ff00000)) {\n" \
  "    let z = ax;\n" \
  "    if (hy < 0) z = 1 / z;\n" \
  "    if (hx < 0) {\n" \
  "      if (((ix - 0x3ff00000) | yisint) === 0) z = NaN;\n" \
  "      else if (yisint === 1) z = -z;\n" \
  "    }\n" \
  "    return z;\n" \
  "  }\n" \
  "  if ((((hx >>> 31) - 1) | yisint) === 0) return NaN;\n" \
  "  let t1        ;\n" \
  "  let t2        ;\n" \
  "  if (iy > 0x41e00000) {\n" \
  "    if (iy > 0x43f00000) {\n" \
  "      if (ix <= 0x3fefffff) return hy < 0 ? HUGE * HUGE : TINY * TINY;\n" \
  "      if (ix >= 0x3ff00000) return hy > 0 ? HUGE * HUGE : TINY * TINY;\n" \
  "    }\n" \
  "    if (ix < 0x3fefffff) return hy < 0 ? HUGE * HUGE : TINY * TINY;\n" \
  "    if (ix > 0x3ff00000) return hy > 0 ? HUGE * HUGE : TINY * TINY;\n" \
  "    const t = x - 1;\n" \
  "    const w = (t * t) * (0.5 - t * (0.3333333333333333333333 - t * 0.25));\n" \
  "    const u = IVLN2_H * t;\n" \
  "    const v = t * IVLN2_L - w * IVLN2;\n" \
  "    t1 = withLo(u + v, 0);\n" \
  "    t2 = v - (t1 - u);\n" \
  "  } else {\n" \
  "    let n = 0;\n" \
  "    if (ix < 0x00100000) { ax *= TWO53; n -= 53; ix = hiWord(ax); }\n" \
  "    n += (ix >> 20) - 0x3ff;\n" \
  "    const j = ix & 0x000fffff;\n" \
  "    ix = j | 0x3ff00000;\n" \
  "    let k        ;\n" \
  "    if (j <= 0x3988e) k = 0;\n" \
  "    else if (j < 0xbb67a) k = 1;\n" \
  "    else { k = 0; n += 1; ix -= 0x00100000; }\n" \
  "    ax = withHi(ax, ix);\n" \
  "    let u = ax - BP[k] ;\n" \
  "    let v = 1 / (ax + BP[k] );\n" \
  "    const s = u * v;\n" \
  "    const s_h = withLo(s, 0);\n" \
  "    let t_h = fromWords(((ix >> 1) | 0x20000000) + 0x00080000 + (k << 18), 0);\n" \
  "    let t_l = ax - (t_h - BP[k] );\n" \
  "    const s_l = v * ((u - s_h * t_h) - s_h * t_l);\n" \
  "    let s2 = s * s;\n" \
  "    let r = s2 * s2 * (L1 + s2 * (L2 + s2 * (L3 + s2 * (L4 + s2 * (L5 + s2 * L6)))));\n" \
  "    r += s_l * (s_h + s);\n" \
  "    s2 = s_h * s_h;\n" \
  "    t_h = withLo(3.0 + s2 + r, 0);\n" \
  "    t_l = r - ((t_h - 3.0) - s2);\n" \
  "    u = s_h * t_h;\n" \
  "    v = s_l * t_h + t_l * s;\n" \
  "    const p_h = withLo(u + v, 0);\n" \
  "    const p_l = v - (p_h - u);\n" \
  "    const z_h = CP_H * p_h;\n" \
  "    const z_l = CP_L * p_h + p_l * CP + DP_L[k] ;\n" \
  "    const t = n;\n" \
  "    t1 = withLo(((z_h + z_l) + DP_H[k] ) + t, 0);\n" \
  "    t2 = z_l - (((t1 - t) - DP_H[k] ) - z_h);\n" \
  "  }\n" \
  "  let s = 1;\n" \
  "  if ((((hx >>> 31) - 1) | (yisint - 1)) === 0) s = -1;\n" \
  "  const y1 = withLo(y, 0);\n" \
  "  const p_l = (y - y1) * t1 + y * t2;\n" \
  "  let p_h = y1 * t1;\n" \
  "  let z = p_l + p_h;\n" \
  "  let j = hiWord(z);\n" \
  "  let i = loWord(z);\n" \
  "  if (j >= 0x40900000) {\n" \
  "    if (((j - 0x40900000) | i) !== 0) return s * HUGE * HUGE;\n" \
  "    if (p_l + OVT > z - p_h) return s * HUGE * HUGE;\n" \
  "  } else if ((j & 0x7fffffff) >= 0x4090cc00) {\n" \
  "    if (((j - 0xc090cc00) | i) !== 0) return s * TINY * TINY;\n" \
  "    if (p_l <= z - p_h) return s * TINY * TINY;\n" \
  "  }\n" \
  "  i = j & 0x7fffffff;\n" \
  "  let k = (i >> 20) - 0x3ff;\n" \
  "  let n = 0;\n" \
  "  if (i > 0x3fe00000) {\n" \
  "    n = j + (0x00100000 >> (k + 1));\n" \
  "    k = ((n & 0x7fffffff) >> 20) - 0x3ff;\n" \
  "    const t = fromWords(n & ~(0x000fffff >> k), 0);\n" \
  "    n = ((n & 0x000fffff) | 0x00100000) >> (20 - k);\n" \
  "    if (j < 0) n = -n;\n" \
  "    p_h -= t;\n" \
  "  }\n" \
  "  const t = withLo(p_l + p_h, 0);\n" \
  "  const u = t * LG2_H;\n" \
  "  const v = (p_l - (t - p_h)) * LG2F + t * LG2_L;\n" \
  "  z = u + v;\n" \
  "  const w = v - (z - u);\n" \
  "  const tt = z * z;\n" \
  "  t1 = z - tt * (P1 + tt * (P2 + tt * (P3 + tt * (P4 + tt * P5))));\n" \
  "  const r = (z * t1) / (t1 - 2) - (w + z * w);\n" \
  "  z = 1 - (r - z);\n" \
  "  j = (hiWord(z) + (n << 20)) | 0;\n" \
  "  if ((j >> 20) <= 0) z = dscalbn(z, n);\n" \
  "  else z = withHi(z, j);\n" \
  "  return s * z;\n" \
  "}\n" \
  "const B1 = 715094163;\n" \
  "const B2 = 696219795;\n" \
  "const CB0 = 1.87595182427177009643;\n" \
  "const CB1 = -1.88497979543377169875;\n" \
  "const CB2 = 1.621429720105354466140;\n" \
  "const CB3 = -0.758397934778766047437;\n" \
  "const CB4 = 0.145996192886612446982;\n" \
  "function dcbrt(x        )         {\n" \
  "  let hx = hiWord(x);\n" \
  "  const low = loWord(x);\n" \
  "  const sign = hx & 0x80000000;\n" \
  "  hx ^= sign;\n" \
  "  if (hx >= 0x7ff00000) return x + x;\n" \
  "  let t        ;\n" \
  "  if (hx < 0x00100000) {\n" \
  "    if ((hx | low) === 0) return x;\n" \
  "    t = fromWords(0x43500000, 0) * x;\n" \
  "    t = fromWords(sign | (Math.floor((hiWord(t) & 0x7fffffff) / 3) + B2), 0);\n" \
  "  } else t = fromWords(sign | (Math.floor(hx / 3) + B1), 0);\n" \
  "  let r = (t * t) * (t / x);\n" \
  "  t = t * ((CB0 + r * (CB1 + r * CB2)) + ((r * r) * r) * (CB3 + r * CB4));\n" \
  "  let lo = loWord(t) + 0x80000000;\n" \
  "  let hi = hiWord(t);\n" \
  "  if (lo >= 0x100000000) { lo -= 0x100000000; hi = (hi + 1) | 0; }\n" \
  "  t = fromWords(hi, lo & 0xc0000000);\n" \
  "  const s = t * t;\n" \
  "  r = x / s;\n" \
  "  const w = t + t;\n" \
  "  r = (r - t) / (w + r);\n" \
  "  return t + t * r;\n" \
  "}\n" \
  "const dasin = (x        )         => (x !== x || x > 1 || x < -1 ? NaN : datan2(x, Math.sqrt((1 - x) * (1 + x))));\n" \
  "const dacos = (x        )         => (x !== x || x > 1 || x < -1 ? NaN : 2 * datan2(Math.sqrt(1 - x), Math.sqrt(1 + x)));\n" \
  "function dhypot(a        , b        , c         )         {\n" \
  "  const x = Math.abs(a);\n" \
  "  const y = Math.abs(b);\n" \
  "  const three = c !== undefined;\n" \
  "  const z = three ? Math.abs(c) : 0;\n" \
  "  if (x === Infinity || y === Infinity || z === Infinity) return Infinity;\n" \
  "  if (x !== x || y !== y || z !== z) return NaN;\n" \
  "  let max = x > y ? x : y;\n" \
  "  if (z > max) max = z;\n" \
  "  if (max === 0) return 0;\n" \
  "  let n = x / max;\n" \
  "  let sum = n * n;\n" \
  "  let comp = 0;\n" \
  "  n = y / max;\n" \
  "  let summand = n * n - comp;\n" \
  "  let pre = sum + summand;\n" \
  "  comp = (pre - sum) - summand;\n" \
  "  sum = pre;\n" \
  "  if (three) {\n" \
  "    n = z / max;\n" \
  "    summand = n * n - comp;\n" \
  "    pre = sum + summand;\n" \
  "    sum = pre;\n" \
  "  }\n" \
  "  return Math.sqrt(sum) * max;\n" \
  "}\n" \
  "const dlen = (v                                                       )         => dhypot(v[0] , v[1] , v[2] );\n" \
  "return { dtan, datan, datan2, dexp, dlog, dlog10, dlog2, dpow, dcbrt, dasin, dacos, dhypot }\n" \
  "})()\n" \
  "const { dtan, datan, datan2, dexp, dlog, dlog10, dlog2, dpow, dcbrt, dasin, dacos, dhypot } = dmath\n"

#define MOLTEN_DMATH_NAMES "dtan, datan, datan2, dexp, dlog, dlog10, dlog2, dpow, dcbrt, dasin, dacos, dhypot, "
