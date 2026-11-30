// The GLSL side: chunks a piece pastes into its own shaders (keel/lit CustomMaterial, GLSL ES 3.0 with
// keel/lit's gl_FragColor / texture2D defines), and the ones crispMaterial() patches into keel/lit's own
// materials. Three readers:
//
//   importance surfaces  CRISP_GLSL (both stages), then end the fragment with crispMasked / crispDepth
//   the stylize pass     CRISP_DECODE_GLSL: crispExempt(alpha) is 1 where the scene's pixel must not be stylized
//   the composite        CRISP_COMPOSITE_GLSL: crispComposite(col, uv) lays the crisp layer over the styled frame
//
// The decisions are route.ts's, made per fragment: sizes in output pixels, the rules from the plan.

import { CRISP_BAND, CRISP_CODE, IMPORTANCE_CLASSES, LAYER_DEPTH, LAYER_MASKED } from "./importance.ts";

const f = (x: number): string => (Number.isInteger(x) ? x.toFixed(1) : String(x));
const CLASSES = IMPORTANCE_CLASSES.length;

/**
 * Uniforms and helpers for an importance surface (paste into the vertex AND fragment shader; keel/crisp's
 * createCrispUniforms() supplies the values, shared by reference by every material that has them).
 *
 *   uCrispPass      1 while the crisp layer draws
 *   uCrispPassPx    output pixels per pixel of the pass drawing now (the plan's scenePx, or crispPx)
 *   uCrispScenePx   output pixels per scene pixel
 *   uCrispRules[n]  per class (rank order): route (0 stylize, 1 protect, 2 crisp), minPx, dissolvePx, layer allowed
 *
 * Fragment helpers:
 *   crispTexture(tex, size, uv, rect)  atlas sampling: the exact nearest texel in the scene pass (the pixel look),
 *                                      a sharp, footprint-aware 4-tap filter on the crisp layer; records crispFw
 *   crispTexelPx(texels)               a feature `texels` tall in the last atlas sampled, in output pixels
 *   crispMetrePx(worldPos, metres)     a feature `metres` tall at this fragment, in output pixels
 *   crispRoute(cls, outPx)             x: the class applies (exempt), y: drawn on the crisp layer
 *   crispMasked(col, cls, outPx)       the fragment's colour for a surface the composite masks by the scene's code
 *                                      (screens, signs, a whole part): drawn in both passes
 *   crispDepth(col, cls, outPx, a)     the same for a surface the composite depth-tests (modelled lettering on a
 *                                      body): drawn by ONE pass, the other discards it (`a`: its plain alpha)
 */
export const CRISP_GLSL = /* glsl */ `
uniform float uCrispPass; uniform float uCrispPassPx; uniform float uCrispScenePx; uniform vec4 uCrispRules[${CLASSES}];
#define CRISP_CODE ${f(CRISP_CODE)}
#define CRISP_LAYER_MASKED ${f(LAYER_MASKED)}
#define CRISP_LAYER_DEPTH ${f(LAYER_DEPTH)}
vec4 crispRule(float cls) { return uCrispRules[int(clamp(cls + 0.5, 0.0, ${f(CLASSES - 1)}))]; }
`;

/** Fragment-only helpers (after CRISP_GLSL). */
export const CRISP_FRAGMENT_GLSL = /* glsl */ `
// the largest atlas footprint (texels per pixel of this pass) this fragment sampled
float crispFw = 0.0;
vec3 crispTap(sampler2D tex, vec2 size, vec2 p, vec2 fw, vec4 lim) {
  vec2 q = floor(p) + 0.5 + clamp((fract(p) - 0.5) / max(fw, vec2(1e-4)), -0.5, 0.5);
  return texture2D(tex, clamp(q, lim.xy, lim.zw) / size).rgb;
}
vec3 crispTexture(sampler2D tex, vec2 size, vec2 uv, vec4 rect) {
  vec2 p = uv * size;
  vec4 lim = vec4(rect.xy * size + 0.5, rect.zw * size - 0.5);
  vec2 fw = fwidth(p);
  crispFw = max(crispFw, max(fw.x, fw.y));
  if (uCrispPass < 0.5) return texture2D(tex, clamp(floor(p) + 0.5, lim.xy, lim.zw) / size).rgb;
  // rotated-grid taps over the pixel's footprint, each sharp-bilinear: anti-aliased glyph edges, no shimmer
  vec2 a = vec2(0.125, 0.375), b = vec2(-0.375, 0.125), dx = dFdx(p), dy = dFdy(p);
  return 0.25 * (crispTap(tex, size, p + dx * a.x + dy * a.y, fw, lim) + crispTap(tex, size, p - dx * a.x - dy * a.y, fw, lim)
               + crispTap(tex, size, p + dx * b.x + dy * b.y, fw, lim) + crispTap(tex, size, p - dx * b.x - dy * b.y, fw, lim));
}
float crispTexelPx(float texels) { return texels / max(crispFw, 1e-4) * uCrispPassPx; }
float crispMetrePx(vec3 worldPos, float metres) {
  if (metres <= 0.0) return 1e4;
  float mpp = max(length(dFdx(worldPos)), length(dFdy(worldPos)));
  return metres / max(mpp, 1e-7) * uCrispPassPx;
}
vec2 crispRoute(float cls, float outPx) {
  vec4 r = crispRule(cls);
  if (r.x < 0.5) return vec2(0.0);
  if (r.z > 0.0 && outPx < r.z) return vec2(0.0); // illegible at any resolution: part of the world
  return vec2(1.0, r.w * (r.x > 1.5 ? 1.0 : step(outPx / max(uCrispScenePx, 1e-4), r.y - 1e-3)));
}
// the dissolve band round dissolvePx: a fixed per-scene-pixel threshold (stable frame to frame, a pixel-art dissolve)
float crispKeep(float cls, float outPx) {
  vec4 r = crispRule(cls);
  if (r.x < 0.5) return 0.0;
  if (r.z <= 0.0) return 1.0;
  float k = smoothstep(r.z * 0.8, r.z * 1.25, outPx);
  float n = fract(52.9829189 * fract(dot(floor(gl_FragCoord.xy), vec2(0.06711056, 0.00583715))));
  return k > n ? 1.0 : 0.0;
}
vec4 crispMasked(vec3 col, float cls, float outPx) {
  if (uCrispPass > 0.5) {
    // (no dissolve here: the composite shows this layer only where the scene pass kept the code)
    vec4 r = crispRule(cls);
    if (r.x < 0.5 || r.w * (r.x > 1.5 ? 1.0 : step(outPx / max(uCrispScenePx, 1e-4), r.y - 1e-3)) < 0.5) discard;
    return vec4(col, CRISP_LAYER_MASKED);
  }
  return vec4(col, crispKeep(cls, outPx) > 0.5 ? CRISP_CODE : 1.0);
}
vec4 crispDepth(vec3 col, float cls, float outPx, float plainAlpha) {
  vec2 r = crispRoute(cls, outPx);
  bool layer = r.x * r.y > 0.5;
  if (uCrispPass > 0.5) { if (!layer) discard; return vec4(col, CRISP_LAYER_DEPTH); }
  if (layer) discard; // the crisp layer draws it at output resolution; the surface under it shows here
  return vec4(col, r.x > 0.5 ? CRISP_CODE : plainAlpha);
}
`;

/**
 * Vertex helper for a mesh whose vertices carry their class (the `crisp` attribute, importance.ts crispAttribute:
 * class code, feature metres). Call crispVertex() after gl_Position is set: it passes vCrisp on, and in the crisp
 * pass collapses every vertex whose class this rung keeps off the layer (so only the lettering is drawn there).
 * Fragment side: `varying vec2 vCrisp;` and crispDepth(col, vCrisp.x, crispMetrePx(worldPos, vCrisp.y), 1.0).
 */
export const CRISP_VERTEX_GLSL = /* glsl */ `
attribute vec2 crisp;
varying vec2 vCrisp;
void crispVertex() {
  vCrisp = crisp;
  vec4 r = crispRule(crisp.x);
  if (uCrispPass > 0.5 && (r.x < 0.5 || r.w < 0.5)) gl_Position = vec4(0.0, 0.0, 2.0, 1.0);
}
`;

/**
 * The stylize pass's reader (paste into the piece's stylize shader). crispExempt(a): 1 where the scene pixel is
 * an importance surface, so cel bands, the palette snap, the dither screen and ink skip it; it fades out under a
 * veil (glass or smoke in front take their own treatment). crispVeil(a): the veil over it (+ glass, - smoke).
 */
export const CRISP_DECODE_GLSL = /* glsl */ `
float crispExempt(float a) {
  return step(${f(CRISP_BAND[0])}, a) * step(a, ${f(CRISP_BAND[1])}) * (1.0 - smoothstep(0.05, 0.1, abs(a - ${f(CRISP_CODE)})));
}
float crispVeil(float a) { return step(${f(CRISP_BAND[0])}, a) * step(a, ${f(CRISP_BAND[1])}) * (a - ${f(CRISP_CODE)}); }
float crispVeilCov(float v) { return clamp(v > 0.0 ? v / 0.2 : -v / 0.08, 0.0, 1.0); }
`;

/**
 * The composite (paste into the piece's final pass after CRISP_DECODE_GLSL; or use createCrispComposite()).
 * crispComposite(col, uv) takes the styled frame's display colour at uv and lays the crisp layer over it:
 *   - a masked surface shows where the scene's own pixel carries the code; under glass or smoke it keeps its
 *     crisp lettering with the veil's share (at most half) laid over it;
 *   - a surface whose code a denser layer lifted out of the band is found by depth instead;
 *   - additive light in front of it (a glow, sparks) rides on the crisp colour, so no low-res ghost returns;
 *   - modelled lettering (LAYER_DEPTH) shows wherever it is no farther than the scene's depth, under its veil (read from the
 *     code of the surface under it: CRISP_CODE, 1 or a piece's own integer style class).
 * The crisp layer is linear HDR: CRISP_TONE maps it to display (default: hue-preserving ACES and gamma 2.2,
 * so a red headline stays red). Define CRISP_TONE(c) and CRISP_LIGHT (added HDR light, e.g. a flash) first to
 * match the piece's own grade.
 */
export const CRISP_COMPOSITE_GLSL = /* glsl */ `
uniform sampler2D tCrispScene; uniform sampler2D tCrispSceneDepth;
uniform sampler2D tCrispLayer; uniform sampler2D tCrispLayerDepth;
uniform vec2 uCrispLowRes;   // the scene's size in pixels
uniform vec4 uCrispCamera;   // near, far, orthographic (1/0), crisp layer on (1/0)
uniform float uCrispVeils;   // 1: veils, depth rescue, light and modelled lettering; 0: masked surfaces only
uniform float uCrispExposure;
float crispLinZ(float d) {
  float n = uCrispCamera.x, fa = uCrispCamera.y;
  if (uCrispCamera.z > 0.5) return n + d * (fa - n);
  float z = d * 2.0 - 1.0;
  return (2.0 * n * fa) / (fa + n - z * (fa - n));
}
vec3 crispAces(vec3 x) { return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0); }
vec3 crispToneDefault(vec3 hc) {
  float pk = max(max(hc.r, hc.g), max(hc.b, 1e-4));
  return pow(mix(hc * (crispAces(vec3(pk)).r / pk), crispAces(hc), 0.25), vec3(1.0 / 2.2));
}
#ifndef CRISP_TONE
#define CRISP_TONE(c) crispToneDefault(c)
#endif
vec3 crispComposite(vec3 col, vec2 uv) {
  if (uCrispCamera.w < 0.5) return col;
  vec4 sc = texture2D(tCrispScene, uv);
  float sa = sc.a;
  float m = crispExempt(sa);
  vec4 cr = texture2D(tCrispLayer, uv);
  vec3 add = vec3(0.0);
  if (uCrispVeils > 0.5 && cr.a > 0.01) {
    // is the crisp surface the one the scene shows here? (no farther than the scene's depth, give or take the
    // scene's own depth slope across one of its pixels -- the smaller one-sided step, so an occluder's edge does
    // not widen it -- and depth precision)
    float zc = crispLinZ(texture2D(tCrispLayerDepth, uv).r), zs = crispLinZ(texture2D(tCrispSceneDepth, uv).r);
    vec2 st = 1.0 / uCrispLowRes;
    float zl = crispLinZ(texture2D(tCrispSceneDepth, uv - vec2(st.x, 0.0)).r), zr = crispLinZ(texture2D(tCrispSceneDepth, uv + vec2(st.x, 0.0)).r);
    float zd = crispLinZ(texture2D(tCrispSceneDepth, uv - vec2(0.0, st.y)).r), zu = crispLinZ(texture2D(tCrispSceneDepth, uv + vec2(0.0, st.y)).r);
    float slope = max(min(abs(zr - zs), abs(zs - zl)), min(abs(zu - zs), abs(zs - zd)));
    float vis = step(zc, zs + slope + 0.001 + 0.0002 * zs);
    bool inBand = sa >= ${f(CRISP_BAND[0])} && sa < ${f(CRISP_BAND[1])};
    float veilCov = inBand ? crispVeilCov(sa - ${f(CRISP_CODE)}) : 0.0;
    if (abs(cr.a - CRISP_LAYER_DEPTH_C) < 0.2) {
      // modelled lettering: the depth test alone, under its veil. The scene shows the surface under the lettering here, so
      // its code is that surface's: 1 or a piece's own style class (an integer), with the veil riding on it
      if (sa >= ${f(CRISP_BAND[1])}) veilCov = crispVeilCov(sa - floor(sa + 0.5));
      m = vis * (1.0 - 0.5 * veilCov);
      cr.a = 1.0;
    } else {
      m = inBand ? 1.0 - 0.5 * veilCov : vis * 0.75 * step(${f(CRISP_BAND[1])}, sa);
      // additive light in front: the scene's pixel brighter than anything the crisp layer has inside it
      vec2 sp = (floor(uv * uCrispLowRes) + 0.5) / uCrispLowRes, q = 0.3 / uCrispLowRes;
      vec3 cmx = max(max(texture2D(tCrispLayer, sp + vec2(-q.x, -q.y)).rgb, texture2D(tCrispLayer, sp + vec2(q.x, -q.y)).rgb),
                     max(texture2D(tCrispLayer, sp + vec2(-q.x, q.y)).rgb, texture2D(tCrispLayer, sp + vec2(q.x, q.y)).rgb));
      add = max(sc.rgb - cmx * 1.08 - 0.02, 0.0);
    }
  }
  if (m <= 0.0) return col;
  vec3 hc = (cr.rgb + add) * uCrispExposure;
#ifdef CRISP_LIGHT
  hc += CRISP_LIGHT;
#endif
  return mix(col, CRISP_TONE(hc), m * clamp(cr.a, 0.0, 1.0));
}
`.replace("CRISP_LAYER_DEPTH_C", f(LAYER_DEPTH));
