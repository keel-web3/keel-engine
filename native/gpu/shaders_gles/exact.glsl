// KEEL's own maths for live GLSL ES 3.00 shaders: Pixels Level 1 (docs MOLTEN.md). A driver's sin, pow and sqrt differ from card to
// card, so a live shader calls these. Each is a fixed sequence of + - * and integer steps on highp float, with one division only
// where the method needs it.
//
// That fixes the sequence, not every last bit. Nothing here assumes a compiler fuses a * b + c, or that it doesn't, and Metal's
// (through ANGLE and Apple's GL) goes further and reassociates: it folds kreduce's steps together, so near a zero of sin the answer
// is good to about 2e-7, not to its last place (SwiftShader, which keeps the steps, gets under 1 ulp there). A picture that must
// match to the bit needs Level 2's integers. khash and the exponent steps work on bits, and no compiler can touch those.
//
// The polynomials and reductions are fdlibm's single-precision ones, the family keel::dsin and friends port in double (dmath.hpp).
// These aren't dmath's bits: dmath is exact in double, and a shader is highp float. Reduction is Cody-Waite, good to about 2^8
// quadrants and still the same sequence past that.
//
// native/tools/meshpass/gles.mjs takes only the sections a shader reaches. A section starts at a line `//@ name`.

//@ KOVER
#define KOVER(f) vec2 f(vec2 v) { return vec2(f(v.x), f(v.y)); } vec3 f(vec3 v) { return vec3(f(v.x), f(v.y), f(v.z)); } vec4 f(vec4 v) { return vec4(f(v.x), f(v.y), f(v.z), f(v.w)); }

//@ kreduce
// x = n * pi / 2 + r, |r| <= pi / 4; q is n mod 4. pi / 2 in three parts of 16 bits, so each product is exact for n up to 2^8.
float kreduce(float x, out int q) {
  float n = floor(x * 6.3661980629e-01 + 0.5);
  q = int(n - 4.0 * floor(n * 0.25));
  return ((x - n * 1.5707702637e+00) - n * 2.6063062251e-05) - n * 6.0771006283e-11;
}

//@ ksinp
float ksinp(float r) { float z = r * r; return r + r * z * (-1.6666667163e-01 + z * (8.3333337680e-03 + z * (-1.9841270114e-04 + z * 2.7557314297e-06))); }

//@ kcosp
float kcosp(float r) { float z = r * r; return 1.0 - 0.5 * z + z * z * (4.1666667908e-02 + z * (-1.3888889225e-03 + z * 2.4801587642e-05)); }

//@ ksin
float ksin(float x) {
  int q; float r = kreduce(x, q);
  return q == 0 ? ksinp(r) : q == 1 ? kcosp(r) : q == 2 ? -ksinp(r) : -kcosp(r);
}
KOVER(ksin)

//@ kcos
float kcos(float x) {
  int q; float r = kreduce(x, q);
  return q == 0 ? kcosp(r) : q == 1 ? -ksinp(r) : q == 2 ? -kcosp(r) : ksinp(r);
}
KOVER(kcos)

//@ ktan
float ktan(float x) {
  int q; float r = kreduce(x, q);
  float s = ksinp(r), c = kcosp(r);
  return q == 0 || q == 2 ? s / c : -c / s;
}
KOVER(ktan)

//@ kisqrt
// 1 / sqrt(x) by Newton from the exponent, multiplications only. 0 for x <= 0.
float kinversesqrt(float x) {
  if (!(x > 0.0)) return 0.0;
  float h = 0.5 * x, y = uintBitsToFloat(0x5f3759dfu - (floatBitsToUint(x) >> 1));
  y = y * (1.5 - h * y * y);
  y = y * (1.5 - h * y * y);
  y = y * (1.5 - h * y * y);
  y = y * (1.5 - h * y * y);
  return y;
}
KOVER(kinversesqrt)

//@ ksqrt
float ksqrt(float x) { return x * kinversesqrt(x); }
KOVER(ksqrt)

//@ klength
float klength(float v) { return abs(v); }
float klength(vec2 v) { return ksqrt(dot(v, v)); }
float klength(vec3 v) { return ksqrt(dot(v, v)); }
float klength(vec4 v) { return ksqrt(dot(v, v)); }

//@ kdistance
float kdistance(vec2 a, vec2 b) { return klength(a - b); }
float kdistance(vec3 a, vec3 b) { return klength(a - b); }

//@ knormalize
// (Zero stays zero, where the built-in's answer is undefined.)
vec2 knormalize(vec2 v) { return v * kinversesqrt(dot(v, v)); }
vec3 knormalize(vec3 v) { return v * kinversesqrt(dot(v, v)); }
vec4 knormalize(vec4 v) { return v * kinversesqrt(dot(v, v)); }

//@ katan
// fdlibm s_atanf.c: five intervals, then the odd polynomial.
float katan(float v) {
  float s = v < 0.0 ? -1.0 : 1.0, x = abs(v), hi = 0.0, lo = 0.0;
  bool reduced = true;
  if (x < 0.4375) reduced = false;
  else if (x < 0.6875) { hi = 4.6364760399e-01; lo = 5.0121582440e-09; x = (2.0 * x - 1.0) / (2.0 + x); }
  else if (x < 1.1875) { hi = 7.8539812565e-01; lo = 3.7748947079e-08; x = (x - 1.0) / (x + 1.0); }
  else if (x < 2.4375) { hi = 9.8279368877e-01; lo = 3.4473217170e-08; x = (x - 1.5) / (1.0 + 1.5 * x); }
  else { hi = 1.5707962513e+00; lo = 7.5497894159e-08; x = -1.0 / x; }
  float z = x * x, w = z * z;
  float a = z * (3.3333334327e-01 + w * (1.4285714924e-01 + w * (9.0908870101e-02 + w * (6.6610731184e-02 + w * (4.9768779427e-02 + w * 1.6285819933e-02)))));
  float b = w * (-2.0000000298e-01 + w * (-1.1111110449e-01 + w * (-7.6918758452e-02 + w * (-5.8335702866e-02 + w * -3.6531571299e-02))));
  float r = reduced ? hi - ((x * (a + b) - lo) - x) : x - x * (a + b);
  return s * r;
}
KOVER(katan)

//@ katan2
// (0, 0) gives 0, where the built-in's answer is undefined.
float katan2(float y, float x) {
  if (x == 0.0) return y == 0.0 ? 0.0 : y > 0.0 ? 1.5707963268 : -1.5707963268;
  float t = katan(abs(y) / abs(x));
  if (x < 0.0) t = 3.1415926536 - t;
  return y < 0.0 ? -t : t;
}

//@ kasin
float kasin(float x) { return katan2(x, ksqrt((1.0 - x) * (1.0 + x))); }
KOVER(kasin)

//@ kacos
float kacos(float x) { return 2.0 * katan2(ksqrt(1.0 - x), ksqrt(1.0 + x)); }
KOVER(kacos)

//@ kexp
// fdlibm e_expf.c, the scale by the exponent's bits. Flushes under e^-87 to 0 and saturates over e^88.
float kexp(float x) {
  if (x < -87.0) return 0.0;
  if (x > 88.0) return uintBitsToFloat(0x7f7fffffu);
  float k = floor(x * 1.4426950216 + 0.5);
  float hi = x - k * 6.9314575195e-01, lo = k * 1.4286067653e-06, r = hi - lo, z = r * r;
  float c = r - z * (1.6666667163e-01 + z * (-2.7777778450e-03 + z * (6.6137559770e-05 + z * (-1.6533901999e-06 + z * 4.1381369442e-08))));
  float y = 1.0 - ((lo - (r * c) / (2.0 - c)) - hi);
  return y * uintBitsToFloat(uint(int(k) + 127) << 23u);
}
KOVER(kexp)

//@ kexp2
float kexp2(float x) { return kexp(x * 6.9314718246e-01); }
KOVER(kexp2)

//@ klogm
// The fraction of x in sqrt(1/2)..sqrt(2) and its exponent, from the bits. x > 0.
float klogm(float x, out float k) {
  uint b = floatBitsToUint(x), m = (b & 0x007fffffu) | 0x3f800000u;
  int e = int(b >> 23u) - 127;
  float f = uintBitsToFloat(m);
  if (f > 1.4142135) { f = f * 0.5; e = e + 1; }
  k = float(e);
  return f;
}

//@ klog1
// fdlibm e_logf.c's kernel: log(1 + f) less k's part, which the caller adds.
float klog1(float f) {
  float s = f / (2.0 + f), z = s * s;
  float r = z * (6.6666668653e-01 + z * (4.0000000596e-01 + z * (2.8571429849e-01 + z * (2.2222198546e-01 + z * (1.8183572590e-01 + z * (1.5313838422e-01 + z * 1.4798198640e-01))))));
  float h = 0.5 * f * f;
  return f - (h - s * (h + r));
}

//@ klog
float klog(float x) {
  if (!(x > 0.0)) return -1.0e30;
  float k, m = klogm(x, k), f = m - 1.0;
  return k * 6.9313812256e-01 + (klog1(f) + k * 9.0580006145e-06);
}
KOVER(klog)

//@ klog2
// A power of two is its whole exponent.
float klog2(float x) {
  if (!(x > 0.0)) return -1.0e30;
  float k, m = klogm(x, k);
  return k + klog1(m - 1.0) * 1.4426950216;
}
KOVER(klog2)

//@ kpow
// x <= 0 gives 0 (1 for y == 0): the built-in's answer is undefined below 0, and 0 ^ y only needs its 0.
float kpow(float x, float y) {
  if (y == 0.0) return 1.0;
  if (!(x > 0.0)) return 0.0;
  return kexp(y * klog(x));
}

//@ khash
// In place of fract(sin(x) * 43758.5453), which turns a last-bit difference between cards into a different pixel: a float's
// bits through the engine's own integer mix (cellHash), to 0..1. Exact on every card once x is.
float khash(float x) {
  uint v = floatBitsToUint(x == 0.0 ? 0.0 : x);
  v = v * 1664525u + 1013904223u;
  v ^= v >> 16u;
  v = v * 1664525u + 1013904223u;
  v ^= v >> 16u;
  return float(v & 65535u) / 65536.0;
}

//@ ktexnearest
// A sampled read as NEAREST and CLAMP_TO_EDGE define it, the card's filtering left out.
vec4 ktexnearest(sampler2D s, vec2 uv) {
  ivec2 n = textureSize(s, 0);
  return texelFetch(s, clamp(ivec2(floor(uv * vec2(n))), ivec2(0), n - 1), 0);
}

//@ ktexlinear
// LINEAR and CLAMP_TO_EDGE by our own arithmetic.
vec4 ktexlinear(sampler2D s, vec2 uv) {
  ivec2 n = textureSize(s, 0), m = n - 1;
  vec2 p = uv * vec2(n) - 0.5, g = floor(p), f = p - g;
  ivec2 a = ivec2(g);
  vec4 c00 = texelFetch(s, clamp(a, ivec2(0), m), 0), c10 = texelFetch(s, clamp(a + ivec2(1, 0), ivec2(0), m), 0);
  vec4 c01 = texelFetch(s, clamp(a + ivec2(0, 1), ivec2(0), m), 0), c11 = texelFetch(s, clamp(a + ivec2(1, 1), ivec2(0), m), 0);
  return mix(mix(c00, c10, f.x), mix(c01, c11, f.x), f.y);
}

//@ ktexarray
// LINEAR over a layer of a 2D array, level 0.
vec4 ktexarray(sampler2DArray s, vec3 t) {
  ivec2 n = textureSize(s, 0).xy, m = n - 1;
  int l = int(floor(t.z + 0.5));
  vec2 p = t.xy * vec2(n) - 0.5, g = floor(p), f = p - g;
  ivec2 a = ivec2(g);
  vec4 c00 = texelFetch(s, ivec3(clamp(a, ivec2(0), m), l), 0), c10 = texelFetch(s, ivec3(clamp(a + ivec2(1, 0), ivec2(0), m), l), 0);
  vec4 c01 = texelFetch(s, ivec3(clamp(a + ivec2(0, 1), ivec2(0), m), l), 0), c11 = texelFetch(s, ivec3(clamp(a + ivec2(1, 1), ivec2(0), m), l), 0);
  return mix(mix(c00, c10, f.x), mix(c01, c11, f.x), f.y);
}
