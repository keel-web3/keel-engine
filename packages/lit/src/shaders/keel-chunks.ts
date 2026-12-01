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

/**
 * Body hair as a shading layer (forearms, the back of the hand, shins): short tapered strands lying along the
 * skin, laid out in a staggered lattice in a surface chart. `c` is the chart point in metres, x along the growth
 * direction (root to tip) and y across it; build it in the mesh's rest / bind space so the hairs stay put under
 * skinning. `cell` is one strand's cell (m: length along, spacing across), `density` 0..1 the share of cells
 * with a strand, `width` the strand width at the root (m), `seed` any float, `px` the chart's pixel footprint
 * (m, e.g. length(fwidth(c))). Two staggered layers. Returns (coverage 0..1, tone 0..1 per strand): mix the skin
 * toward the hair colour by coverage. Below about a pixel per strand it fades to the strands' mean coverage, so
 * at a distance it reads as a soft darkening rather than noise. Needs KEEL_GLSL_HASH.
 */
export const KEEL_GLSL_BODY_HAIR = /* glsl */ `
vec2 keelBodyHair(vec2 c, vec2 cell, float density, float width, float seed, float px) {
  float cov = 0.0, tone = 0.0;
  float aa = max(px, 1e-7);
  for (int k = 0; k < 2; k++) {
    float fk = float(k);
    vec2 q = c / cell + vec2(fk * 0.43, fk * 0.5);
    float row = floor(q.y);
    q.x += keelHash21(vec2(row, seed + fk * 7.13)) * 3.7;
    vec2 id = vec2(floor(q.x), row);
    vec2 f = fract(q);
    float r1 = keelHash21(id + vec2(seed * 1.31 + fk * 13.1, 0.7));
    float r2 = keelHash21(id.yx + vec2(seed * 0.73 + 3.3, fk * 5.9));
    float r3 = keelHash21(id + vec2(11.7, seed + fk * 2.3));
    if (r3 > density) continue;
    float len = 0.55 + 0.38 * r2;                     // share of the cell's length
    float s0 = 0.04 + (0.92 - len) * r1;
    float u = (f.x - s0) / len;                       // 0 root .. 1 tip
    if (u < 0.0 || u > 1.0) continue;
    // a gentle curve across the cell, the root a little off the centre line
    float yc = 0.28 + 0.44 * r1 + (u * u - u) * (r2 - 0.5) * 0.5;
    float d = abs(f.y - yc) * cell.y;
    float w = width * mix(1.0, 0.3, u);               // tapering to the tip
    float ww = max(w, aa);
    float h = (1.0 - smoothstep(ww * 0.5, ww, d)) * (w / ww) * smoothstep(0.0, 0.06, u);
    cov = max(cov, h);
    tone = max(tone, h * (0.6 + 0.4 * r2));
  }
  // the mean: strands per cell (two layers) x their mean length x mean width over the cell's spacing
  float mean = clamp(density * 2.0 * 0.74 * 0.65 * width / cell.y, 0.0, 1.0);
  float far = smoothstep(cell.y * 0.25, cell.y * 0.9, aa);
  return vec2(mix(cov, mean, far), mix(tone, 0.8 * mean, far));
}
`;

export const KEEL_SHADER_CHUNKS = Object.freeze({
  hash: KEEL_GLSL_HASH,
  dither: KEEL_GLSL_DITHER,
  tone: KEEL_GLSL_TONE,
  border: KEEL_GLSL_BORDER,
  bodyHair: KEEL_GLSL_BODY_HAIR,
});
