// Shared DRY GLSL utility chunks for KEEL projects: hashing, dithering, Fresnel, ACES tonemap,
// and boundary/letterbox early-out helpers so shaders never duplicate common math across modules.

/** Fast deterministic 2D -> 1D and 1D -> 1D hashes (no sin overflow drift on mobile mediump). */
export const KEEL_GLSL_HASH = /* glsl */ `
float keelHash11(float p) {
  p = fract(p * 0.1031);
  p *= p + 33.33;
  p *= p + p;
  return fract(p);
}
float keelHash21(vec2 p) {
  vec3 p3 = fract(vec3(p.xyx) * 0.1031);
  p3 += dot(p3, p3.yzx + 33.33);
  return fract((p3.x + p3.y) * p3.z);
}
`;

/** Interleaved Gradient Noise (IGN) and 4x4 Bayer ordered dither in [0, 1). */
export const KEEL_GLSL_DITHER = /* glsl */ `
float keelIGN(vec2 p) {
  return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715))));
}
float keelBayer4(vec2 p) {
  vec2 c = mod(floor(p), 4.0);
  int x = int(c.x), y = int(c.y);
  // 4x4 Bayer permutation in branchless arithmetic
  int q = ((x ^ y) & 1) * 8 + (y & 1) * 4 + (((x ^ y) & 2) >> 1) * 2 + ((y & 2) >> 1);
  return (float(q) + 0.5) / 16.0;
}
`;

/** Schlick Fresnel + ACES filmic tonemap (matching KEEL post). */
export const KEEL_GLSL_TONE = /* glsl */ `
float keelFresnel(float ndv, float f0) {
  float m = clamp(1.0 - ndv, 0.0, 1.0);
  float m2 = m * m;
  return f0 + (1.0 - f0) * (m2 * m2 * m);
}
vec3 keelAces(vec3 x) {
  const float a = 2.51, b = 0.03, c = 2.43, d = 0.59, e = 0.14;
  return clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0, 1.0);
}
`;

/** Letterbox / viewport border early-out check (skips fragment work inside black cinema bars). */
export const KEEL_GLSL_BORDER = /* glsl */ `
bool keelOutsideBars(float y, float bars, float margin) {
  float b = bars * 0.5 - margin;
  return b > 0.0 && (y < b || y > 1.0 - b);
}
`;

export const KEEL_SHADER_CHUNKS = Object.freeze({
  hash: KEEL_GLSL_HASH,
  dither: KEEL_GLSL_DITHER,
  tone: KEEL_GLSL_TONE,
  border: KEEL_GLSL_BORDER,
});
