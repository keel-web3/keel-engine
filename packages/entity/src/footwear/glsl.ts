// Footwear: the shoe shader. Everything it draws comes from the mesh's attributes (mesh.ts) and the recipe's look:
//   mat, slot   the part's material and colour slot (sole, heel, laces, eyelets, lining, ...)
//   psdA/psdB   the upper's panels' signed distances (mm): the fragment takes the highest-layer panel it is inside, so
//               panel cuts are crisp lines whatever the triangle size; the panel's slot and material come from the
//               panel table uniforms (uP0..uP7: layer, slot, mat), the uncovered upper from uBase
//   pat         surface coordinates (m): leather grain, suede nap, perforations, tread, lace twist, gore rib, stack lines
//   seam        stitching: distance to the stitched edge (mm), distance along it (mm), rows, edge kind
// Colours are uniforms (uS0..uS9, the recipe's palette slots), so a colourway is a uniform change. Detail fades with
// its screen frequency (no shimmer at 128 px). The host supplies the lights and an environment, as for the fabric
// shader: uniforms uKeyDir, uKeyColor, uNeon, uRim, uFogColor, uFogDensity, and
//   GLSL vec3 footwearEnv(vec3 dir, float rough)   (the world's radiance, rough 0 mirror .. 1 diffuse)
import type { ShoeMesh } from "./mesh.ts";
import type { ShoeLook } from "./recipe.ts";
import { SLOTS } from "./recipe.ts";
import { MAT } from "./mesh.ts";
const SLOT_UPPER = SLOTS.indexOf("upper"), SLOT_OVERLAY = SLOTS.indexOf("overlay"), SLOT_ACCENT = SLOTS.indexOf("accent");

export const FOOTWEAR_VERT = /* glsl */ `
attribute float mat;
attribute float slot;
attribute vec2 pat;
attribute vec4 seam;
attribute vec4 psdA;
attribute vec4 psdB;
varying vec3 vWorld;
varying vec3 vN;
varying vec2 vPat;
varying vec4 vSeam;
varying vec4 vPsdA;
varying vec4 vPsdB;
varying float vMat;
varying float vSlot;
void main() {
  vec4 wp = modelMatrix * vec4(position, 1.0);
  vWorld = wp.xyz;
  vN = normalize(mat3(modelMatrix) * normal);
  vPat = pat; vSeam = seam; vPsdA = psdA; vPsdB = psdB; vMat = mat; vSlot = slot;
  gl_Position = projectionMatrix * viewMatrix * wp;
}
`;

export const FOOTWEAR_FRAG_HEAD = /* glsl */ `
uniform vec3 uKeyDir;
uniform vec3 uKeyColor;
uniform vec3 uNeon;
uniform vec3 uRim;
uniform vec3 uFogColor;
uniform float uFogDensity;
uniform vec3 uS0; uniform vec3 uS1; uniform vec3 uS2; uniform vec3 uS3; uniform vec3 uS4;
uniform vec3 uS5; uniform vec3 uS6; uniform vec3 uS7; uniform vec3 uS8; uniform vec3 uS9;
uniform vec3 uP0; uniform vec3 uP1; uniform vec3 uP2; uniform vec3 uP3;
uniform vec3 uP4; uniform vec3 uP5; uniform vec3 uP6; uniform vec3 uP7;
uniform vec2 uBase;
uniform float uSuede;
uniform float uGloss;
uniform float uDetail;
varying vec3 vWorld;
varying vec3 vN;
varying vec2 vPat;
varying vec4 vSeam;
varying vec4 vPsdA;
varying vec4 vPsdB;
varying float vMat;
varying float vSlot;
`;

export const FOOTWEAR_FRAG_BODY = /* glsl */ `
#define PI 3.14159265
float fh(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
float fn2(vec2 p) {
  vec2 i = floor(p), f = fract(p); f = f * f * (3.0 - 2.0 * f);
  return mix(mix(fh(i), fh(i + vec2(1.0, 0.0)), f.x), mix(fh(i + vec2(0.0, 1.0)), fh(i + vec2(1.0, 1.0)), f.x), f.y);
}
// cellular distance (leather pebble grain): distance to the nearest jittered cell point
float cell(vec2 p) {
  vec2 i = floor(p), f = fract(p); float d = 8.0;
  for (int y = -1; y <= 1; y++) for (int x = -1; x <= 1; x++) {
    vec2 o = vec2(float(x), float(y)); vec2 r = o + vec2(fh(i + o), fh(i + o + 17.0)) - f; d = min(d, dot(r, r));
  }
  return sqrt(d);
}
float detailFade(float per) {
  float px = max(fwidth(vPat.x), fwidth(vPat.y));
  return clamp(1.0 - (px / per - 0.25) / 0.35, 0.0, 1.0) * uDetail;
}
float D_ggx(float NoH, float a) { float a2 = a * a; float d = NoH * NoH * (a2 - 1.0) + 1.0; return a2 / (PI * d * d); }
float D_charlie(float NoH, float a) { float inv = 1.0 / a; float s2 = max(1.0 - NoH * NoH, 1e-4); return (2.0 + inv) * pow(s2, inv * 0.5) / (2.0 * PI); }
float V_neubelt(float NoV, float NoL) { return clamp(1.0 / (4.0 * (NoL + NoV - NoL * NoV)), 0.0, 1.0); }
vec3 slotCol(float s) {
  if (s < 0.5) return uS0; if (s < 1.5) return uS1; if (s < 2.5) return uS2; if (s < 3.5) return uS3; if (s < 4.5) return uS4;
  if (s < 5.5) return uS5; if (s < 6.5) return uS6; if (s < 7.5) return uS7; if (s < 8.5) return uS8; return uS9;
}
vec3 panelRow(int k) {
  if (k == 0) return uP0; if (k == 1) return uP1; if (k == 2) return uP2; if (k == 3) return uP3;
  if (k == 4) return uP4; if (k == 5) return uP5; if (k == 6) return uP6; return uP7;
}
float psdOf(int k) {
  if (k == 0) return vPsdA.x; if (k == 1) return vPsdA.y; if (k == 2) return vPsdA.z; if (k == 3) return vPsdA.w;
  if (k == 4) return vPsdB.x; if (k == 5) return vPsdB.y; if (k == 6) return vPsdB.z; return vPsdB.w;
}

void main() {
  vec3 N0 = normalize(vN);
  vec3 V = normalize(cameraPosition - vWorld);
  // a back face whose normal already faces the viewer is a fold in the leather (the skinned shell creases), not the
  // lining: keep its normal
  if (!gl_FrontFacing && dot(N0, V) < 0.0) N0 = -N0;
  // ---- which part: the upper's panels by their distances, else the vertex's own material and slot
  float slot = floor(vSlot + 0.5), matId = floor(vMat + 0.5);
  float edgeD = 99.0, layer = 0.0;
  bool upper = vPsdA.x > -60.0;
  if (upper) {
    float bestL = -1.0;
    slot = uBase.x; matId = uBase.y;
    for (int k = 0; k < 8; k++) {
      float sd = psdOf(k); vec3 P = panelRow(k);
      if (sd > 0.0 && P.x > bestL) { bestL = P.x; slot = P.y; matId = P.z; edgeD = sd; layer = P.x; }
    }
  }
  vec3 alb = slotCol(slot);
  vec2 p = vPat;
  float H = 0.0, cav = 0.0, rough = 0.5, spec = 0.04, sheen = 0.0, metal = 0.0;
  bool down = N0.y < -0.55;
  // smooth leather vs suede: the recipe's upper leather, or a suede part
  bool suede = matId > 0.5 && matId < 1.5 || ((matId < 0.5 || (matId > 10.5 && matId < 11.5)) && upper && uSuede > 0.5);
  if (suede) {
    // nap: fine fibres (0.25 mm), patches brushed lighter / darker (2 cm), a soft sheen lobe
    float fd = detailFade(0.0005);
    float fib = fn2(p * 3800.0) * 0.6 + fn2(p * 9000.0) * 0.4;
    float brush = fn2(p * 45.0 + 3.1) * 0.6 + fn2(p * 140.0) * 0.4;
    alb *= 0.86 + 0.22 * brush + 0.12 * (fib - 0.5) * fd;
    // (a mid-scale nap mottle, 1-2 mm, that survives where the fibres are under a pixel: suede, not satin)
    alb *= 0.93 + 0.1 * fn2(p * 700.0) * detailFade(0.0015);
    H += (fib - 0.5) * 0.00006 * fd;
    rough = 0.95; spec = 0.015; sheen = 0.4;
  } else if (matId < 0.5 || (matId > 10.5 && matId < 11.5) || (matId > 9.5 && matId < 10.5)) {
    // smooth calf: pebble grain (0.7 mm cells), a little tonal mottle, gloss from the recipe
    float fd = detailFade(0.0012);
    float c = cell(p * 1400.0);
    H += (c - 0.5) * 0.000035 * fd;
    cav += smoothstep(0.25, 0.0, c) * 0.06 * fd;
    alb *= 0.95 + 0.1 * fn2(p * 60.0);
    rough = mix(0.58, 0.3, uGloss); spec = 0.045;
    // patent (gloss past .85): a lacquered skin, the grain filled, a near-mirror coat
    if (uGloss > 0.85 && upper) { float pt = smoothstep(0.85, 0.95, uGloss); rough = mix(rough, 0.08, pt); spec = mix(spec, 0.06, pt); H *= 1.0 - pt; cav *= 1.0 - pt; }
    if (matId > 9.5 && matId < 10.5) { rough = 0.35; }                          // the dressed sole edge
    if (matId > 10.5) {
      // perforations: a 3.6 mm grid of 0.7 mm holes, staggered
      float fp = detailFade(0.0036);
      vec2 q = p / 0.0036; q.x += 0.5 * step(0.5, fract(q.y * 0.5));
      float r = length(fract(q) - 0.5) * 3.6;
      float hole = smoothstep(0.42, 0.3, r) * fp;
      cav += hole * 0.9; H -= hole * 0.0003;
    }
  } else if (matId > 1.5 && matId < 2.5) {
    // textile: a plain weave
    float fd = detailFade(0.0008);
    float w = sin(p.x * 7800.0) * sin(p.y * 7800.0);
    H += w * 0.00004 * fd; alb *= 0.92 + 0.08 * w * fd; rough = 0.85; sheen = 0.25;
    // the cloth at a distance: slubbed yarn (streaks along the weft, 1-3 mm) and a soft dyed mottle, so a canvas upper
    // reads as cloth where the weave is under a pixel
    float fs = detailFade(0.002);
    alb *= 0.95 + 0.07 * fn2(vec2(p.x * 900.0, p.y * 140.0)) * fs + 0.05 * fn2(p * 60.0);
    H += (fn2(vec2(p.x * 900.0, p.y * 140.0)) - 0.5) * 0.00006 * fs; sheen = 0.32;
  } else if (matId > 2.5 && matId < 4.5) {
    // rubber: the cupsole's wall (fine sanded texture), the outsole's tread underneath (herringbone)
    rough = 0.62; spec = 0.035;
    alb *= 0.96 + 0.06 * fn2(p * 900.0);
    if (down && matId > 3.5) {
      float fd = detailFade(0.004);
      float band = floor(p.y / 0.009);
      float u = p.x / 0.0035 + (mod(band, 2.0) < 0.5 ? 1.0 : -1.0) * fract(p.y / 0.009) * 2.6;
      float g = abs(fract(u) - 0.5);
      float groove = smoothstep(0.12, 0.2, g);
      H += groove * 0.0007 * fd; cav += (1.0 - groove) * 0.55 * fd;
    }
  } else if (matId > 4.5 && matId < 5.5) {
    metal = 1.0; rough = 0.3;
  } else if (matId > 5.5 && matId < 6.5) {
    // waxed cotton lace: a twisted rib
    float fd = detailFade(0.0012);
    float t = fract(p.x / 0.0011 + p.y * 2.0);
    H += (0.5 - abs(t - 0.5)) * 0.00012 * fd; cav += smoothstep(0.08, 0.0, abs(t - 0.5) - 0.42) * 0.3 * fd;
    rough = 0.7; sheen = 0.3;
  } else if (matId > 6.5 && matId < 7.5) {
    // elastic gore: fine ribs up the gusset
    float fd = detailFade(0.0012);
    float r = 0.5 + 0.5 * cos(p.x / 0.0011 * 2.0 * PI);
    H += r * 0.00015 * fd; cav += (1.0 - r) * 0.35 * fd; alb *= 0.85 + 0.15 * r;
    rough = 0.75; sheen = 0.35;
  } else if (matId > 7.5 && matId < 8.5) {
    rough = 0.8; cav += 0.25;                                                    // the lining, in its own shade
  } else if (matId > 8.5 && matId < 9.5) {
    // the stacked leather heel: lifts 4.5 mm, a darker glue line between, a little burnish on each
    float fd = detailFade(0.0045);
    float s = fract(p.y / 0.0045);
    float line = smoothstep(0.07, 0.0, min(s, 1.0 - s));
    cav += line * 0.18 * fd;                                                    // (no bump: at a distance its gradient flashed each line)
    alb *= 0.96 + 0.08 * fh(vec2(floor(p.y / 0.0045), 3.0));
    rough = 0.45;
  } else if (matId > 11.5) {
    // the leather sole: tan, smooth, a waist burnish
    rough = 0.55; alb *= 0.95 + 0.08 * fn2(p * 80.0);
  }
  // ---- a lapped edge throws a fine shadow line just outside it; the cut edge is burnished darker
  if (upper && layer > 0.5) cav += smoothstep(0.5, 0.0, edgeD) * 0.35 * detailFade(0.002);
  // ---- stitching: dashes 2.2 mm on 3.2 mm, 0.3 mm thread, rows by the edge kind
  float thread = 0.0;
  float rows = floor(vSeam.z + 0.5), kind = floor(vSeam.w + 0.5);
  if (rows > 0.5 && vSeam.x < 8.0) {
    float sx = vSeam.x, along = vSeam.y;
    float aa = max(fwidth(sx), 0.05);
    float o1 = (rows > 1.5 && kind != 2.0) ? 1.6 : (kind > 1.5 && kind < 2.5 ? 0.0 : 2.0);
    float o2 = (rows > 1.5 && kind != 2.0) ? 3.4 : -99.0;
    float l = max(smoothstep(0.3 + aa, 0.3 - aa, abs(sx - o1)), smoothstep(0.3 + aa, 0.3 - aa, abs(sx - o2)));
    float u = mod(along, 3.2);
    float dash = smoothstep(0.0, 0.25, u) * smoothstep(2.4, 2.15, u);
    float fd = detailFade(0.004);
    thread = l * dash * fd;
    H += thread * 0.00018;
    cav += l * (1.0 - dash) * 0.4 * fd;                                         // the needle holes between dashes
  }
  alb = mix(alb, uS7, clamp(thread, 0.0, 1.0));
  // ---- the bump (surface gradient from the height field)
  vec3 dpdx = dFdx(vWorld), dpdy = dFdy(vWorld);
  float dHx = dFdx(H), dHy = dFdy(H);
  vec3 r1 = cross(dpdy, N0), r2 = cross(N0, dpdx);
  float det = dot(dpdx, r1);
  vec3 grad = sign(det) * (dHx * r1 + dHy * r2);
  vec3 N = normalize(abs(det) * N0 - grad);
  vec3 dn = fwidth(N);
  float nvar = clamp(dot(dn, dn) * 2.0, 0.0, 0.3);
  // ---- light
  vec3 L = normalize(uKeyDir), Hh = normalize(L + V);
  float NoL = dot(N, L), NoV = clamp(dot(N, V), 1e-3, 1.0), NoH = clamp(dot(N, Hh), 0.0, 1.0);
  float ao = 1.0 - clamp(cav, 0.0, 1.0) * 0.7;
  float a = clamp(rough * rough + nvar, 0.02, 1.0);
  vec3 amb = footwearEnv(N, 1.0) * 0.55 + uNeon * (0.65 + 0.35 * N.y) * 0.5;
  float fres = pow(1.0 - NoV, 5.0);
  vec3 col;
  if (metal > 0.5) {
    vec3 R = reflect(-V, N);
    col = alb * (footwearEnv(R, a) * 0.9 + uKeyColor * D_ggx(NoH, a) * 0.25 * max(NoL, 0.0) + amb * 0.2) * ao;
  } else {
    float diff = clamp((NoL + 0.15) / 1.15, 0.0, 1.0);
    col = alb * (uKeyColor * diff * 0.62 + amb) * ao;
    float F = spec + (1.0 - spec) * fres;
    vec3 R = reflect(-V, N);
    float keySpec = D_ggx(NoH, a) * max(NoL, 0.0) * 0.25 * F;
    // a glossy dark upper (black patent): the key's highlight capped, so it stays a sheen on the leather, not a white
    // blown blob (the lacquer still reads from the environment reflection)
    if (upper && uGloss > 0.6) { float lum = dot(alb, vec3(0.2126, 0.7152, 0.0722)); keySpec = min(keySpec, mix(0.35, 1.6, smoothstep(0.02, 0.3, lum))); }
    col += (uKeyColor * keySpec + footwearEnv(R, rough) * min(F, 0.5) * (1.0 - rough) * 0.75) * ao;
    if (sheen > 0.0) {
      vec3 sc = mix(alb, vec3(1.0), 0.3) * sheen;
      col += sc * uKeyColor * D_charlie(NoH, 0.55) * V_neubelt(NoV, max(NoL, 0.0)) * max(NoL, 0.0) * ao;
    }
    col += uRim * fres * 0.4 * ao;
  }
  float fog = exp(-length(cameraPosition - vWorld) * uFogDensity);
  col = mix(uFogColor, col, fog);
  gl_FragColor = vec4(col, 1.0);
}
`;

/** The shoe shaders, with the host's environment function `vec3 footwearEnv(vec3 dir, float rough)`. */
export function footwearShaders(envGLSL: string): { vertexShader: string; fragmentShader: string } {
  return { vertexShader: FOOTWEAR_VERT, fragmentShader: FOOTWEAR_FRAG_HEAD + envGLSL + FOOTWEAR_FRAG_BODY };
}
export const FOOTWEAR_GLSL = { vert: FOOTWEAR_VERT, head: FOOTWEAR_FRAG_HEAD, body: FOOTWEAR_FRAG_BODY };

/** The shader's uniform values for a mesh (its panel table) in a look (colours, suede, gloss): plain arrays, the host
 *  wraps them as it likes ({ value }). A colourway change only changes these. */
export function footwearUniformValues(mesh: ShoeMesh, look: ShoeLook): Record<string, number | number[]> {
  const u: Record<string, number | number[]> = {};
  SLOTS.forEach((s, i) => { u[`uS${i}`] = [...look.palette[s]]; });
  // the upper's material (a look field): the base and the main-colour panels' leather / textile become it (canvas a
  // woven textile, rubber the cup's moulded rubber; suede and patent are leather with the suede / gloss uniforms)
  const swap = (slot: number, mat: number): number => {
    const m = look.material;
    if (!m || m === "leather" || m === "patent" || m === "suede") return mat;
    const upperish = slot === SLOT_UPPER || slot === SLOT_OVERLAY || slot === SLOT_ACCENT;
    if (!upperish || !(mat === MAT.leather || mat === MAT.suede || mat === MAT.perforated || mat === MAT.textile)) return mat;
    return m === "canvas" ? MAT.textile : MAT.cupRubber;
  };
  for (let k = 0; k < 8; k++) { const P = mesh.panels[k]; u[`uP${k}`] = P ? [P[0], P[1], swap(P[1], P[2])] : [-1, 0, 0]; }
  u.uBase = [mesh.base[0], swap(mesh.base[0], mesh.base[1])];
  u.uSuede = look.suede; u.uGloss = look.gloss; u.uDetail = 1;
  return u;
}

/** The mesh's attributes as the shader names them (psd split into two vec4s). */
export function footwearAttributes(mesh: ShoeMesh): Record<string, { array: Float32Array; size: number }> {
  const n = mesh.positions.length / 3, A = new Float32Array(n * 4), B = new Float32Array(n * 4);
  for (let i = 0; i < n; i++) for (let k = 0; k < 4; k++) { A[i * 4 + k] = mesh.psd[i * 8 + k]!; B[i * 4 + k] = mesh.psd[i * 8 + 4 + k]!; }
  return {
    mat: { array: mesh.mat, size: 1 }, slot: { array: mesh.slot, size: 1 }, pat: { array: mesh.pat, size: 2 },
    seam: { array: mesh.seam, size: 4 }, psdA: { array: A, size: 4 }, psdB: { array: B, size: 4 },
  };
}
