// The bare foot's shader: the body's skin (the character skin's model: per-channel wrapped diffuse with a warm
// terminator, a two-lobe oily specular, pores), the foot's own skin (plantar, heel callus, ball and toe pads, the toes'
// dorsal knuckle wrinkles and plantar creases), the nail plates and their polish. Everything comes from barefoot.ts's
// attributes; polish and skin tone are uniforms (polishUniformValues, barefootUniformValues), so a polish change is a
// uniform change. The host supplies the same lights and environment as the shoe shader:
//   uniforms uKeyDir, uKeyColor, uNeon, uRim, uFogColor, uFogDensity, and GLSL vec3 footwearEnv(vec3 dir, float rough)
import type { BarefootMesh, BarefootRecipe } from "./barefoot.ts";
import type { Polish } from "./polish.ts";
import { polishUniformValues } from "./polish.ts";
import { NAIL_POLISH_CLIP_GLSL } from "../nail-plate.ts";

export const BAREFOOT_VERT = /* glsl */ `
attribute float mat;
attribute vec4 crease;
attribute vec4 zone;
attribute vec4 nail;
attribute vec3 rest;
varying vec3 vWorld;
varying vec3 vN;
varying vec3 vRest;
varying vec4 vCrease;
varying vec4 vZone;
varying vec4 vNail;
varying float vMat;
void main() {
  vec4 wp = modelMatrix * vec4(position, 1.0);
  vWorld = wp.xyz;
  vN = normalize(mat3(modelMatrix) * normal);
  vRest = rest; vCrease = crease; vZone = zone; vNail = nail; vMat = mat;
  gl_Position = projectionMatrix * viewMatrix * wp;
}
`;

export const BAREFOOT_FRAG_HEAD = /* glsl */ `
uniform vec3 uKeyDir;
uniform vec3 uKeyColor;
uniform vec3 uNeon;
uniform vec3 uRim;
uniform vec3 uFogColor;
uniform float uFogDensity;
uniform vec3 uSkin;
uniform float uSkinRough;
uniform float uCallus;
uniform float uPolishKind;
uniform vec3 uPolishCol;
uniform vec3 uPolishAccent;
uniform float uPolishFinish;
uniform float uPolishMetal;
uniform float uPolishGlitter;
uniform float uPolishChip;
uniform float uPolishPattern;
uniform float uPolishNeon;
varying vec3 vWorld;
varying vec3 vN;
varying vec3 vRest;
varying vec4 vCrease;
varying vec4 vZone;
varying vec4 vNail;
varying float vMat;
${NAIL_POLISH_CLIP_GLSL}`;

export const BAREFOOT_FRAG_BODY = /* glsl */ `
#define PI 3.14159265
float bh(vec3 p) { return fract(sin(dot(p, vec3(127.1, 311.7, 74.7))) * 43758.5453); }
float bn3(vec3 p) {
  vec3 i = floor(p), f = fract(p); f = f * f * (3.0 - 2.0 * f);
  return mix(mix(mix(bh(i), bh(i + vec3(1, 0, 0)), f.x), mix(bh(i + vec3(0, 1, 0)), bh(i + vec3(1, 1, 0)), f.x), f.y),
             mix(mix(bh(i + vec3(0, 0, 1)), bh(i + vec3(1, 0, 1)), f.x), mix(bh(i + vec3(0, 1, 1)), bh(i + vec3(1, 1, 1)), f.x), f.y), f.z);
}
float bh2(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
float bn2(vec2 p) {
  vec2 i = floor(p), f = fract(p); f = f * f * (3.0 - 2.0 * f);
  return mix(mix(bh2(i), bh2(i + vec2(1, 0)), f.x), mix(bh2(i + vec2(0, 1)), bh2(i + vec2(1, 1)), f.x), f.y);
}
// detail of a period (m) fades out before it would shimmer
float bFade(float per) { float px = length(fwidth(vWorld)); return clamp(2.0 - 2.5 * px / per, 0.0, 1.0); }
// the ambient: the env's diffuse lobe, averaged over a wider spread (a host env with a hard horizon would otherwise
// draw contour bands across the skin's slow curvature)
vec3 bAmb(vec3 n) {
  vec3 c = footwearEnv(n, 1.0) * 0.4;
  c += footwearEnv(normalize(n + vec3(0.0, 0.22, 0.0)), 1.0) * 0.3;
  c += footwearEnv(normalize(n - vec3(0.0, 0.22, 0.0)), 1.0) * 0.3;
  return c;
}
float bGgx(float NoH, float a) { float a2 = a * a; float d = NoH * NoH * (a2 - 1.0) + 1.0; return a2 / (PI * d * d); }

void main() {
  vec3 N0 = normalize(vN);
  if (!gl_FrontFacing) N0 = -N0;
  vec3 V = normalize(cameraPosition - vWorld);
  vec3 p = vRest;
  float H = 0.0, cav = 0.0;
  vec3 alb = uSkin;
  float rough = uSkinRough, oil = 1.0, isNail = 0.0, polished = 0.0, metal = 0.0, f0 = 0.028, coat = 0.0, coatRough = 0.5;
  vec3 emit = vec3(0.0);
  float tone = bn3(p * 90.0) * 0.5 + bn3(p * 23.0) * 0.5;               // blotchy undertone
  alb *= mix(vec3(0.96, 0.97, 1.0), vec3(1.04, 1.0, 0.97), tone);

  if (vMat < 0.5 || vMat > 2.5) {
    // ---------------------------------------------------------------- skin
    float plantar = vZone.x, heel = vZone.y, pad = vZone.z, toePad = vZone.w;
    // the sole: paler, yellower, thicker (rough, dry); the heel's and ball's callus a waxy yellow-grey
    alb = mix(alb, alb * vec3(1.28, 1.12, 0.98), plantar * 0.75);
    alb = mix(alb, alb * vec3(1.18, 0.88, 0.8), toePad * 0.35);          // the toes' pads flush with blood
    float cal = clamp(heel + pad * 0.6, 0.0, 1.0) * (0.5 + uCallus);
    alb = mix(alb, vec3(0.62, 0.5, 0.36) * (0.7 + 0.3 * tone), cal * 0.45);
    rough = mix(rough, 0.72, clamp(plantar * 0.7 + cal, 0.0, 1.0));
    oil = 1.0 - clamp(plantar * 0.5 + cal * 0.6, 0.0, 0.85);
    // pores and the fine skin lines (dermatoglyphic ridges on the sole and pads)
    float fpor = bFade(0.0006);
    H += (bn3(p * 2600.0) - 0.5) * 0.00002 * fpor + (bn3(p * 700.0) - 0.5) * 0.00004 * bFade(0.002);
    float ridge = sin(dot(p, vec3(9000.0, 0.0, 3500.0)) + bn3(p * 300.0) * 9.0);
    H += ridge * 0.000006 * clamp(plantar + toePad, 0.0, 1.0) * bFade(0.0009);
    // the toes' joints: dorsal knuckle wrinkles (a few curved lines over each joint), plantar creases (one deep line)
    if (vCrease.w > 0.5) {
      float dors = smoothstep(0.1, 0.6, vCrease.z), plan = smoothstep(0.05, -0.45, vCrease.z);
      for (int k = 0; k < 2; k++) {
        float s = (k == 0 ? vCrease.x : vCrease.y) * 1000.0;                 // mm along, 0 at the joint
        float j = vCrease.w * 7.1 + float(k) * 3.3;
        float wob = (bn3(p * 400.0 + j) - 0.5) * 0.9;
        float band = exp(-s * s / (k == 0 ? 5.0 : 7.0));
        float lines = 0.5 + 0.5 * cos((s + wob) * 2.0 * PI / 0.95);
        float wr = band * pow(lines, 3.0) * dors * bFade(0.0012);
        H -= wr * 0.00006; cav += wr * 0.35;
        alb = mix(alb, alb * vec3(0.84, 0.74, 0.72), band * dors * 0.35); // the knuckle's darker, redder skin
        float cr = exp(-(s + wob * 0.3) * (s + wob * 0.3) / 0.12) * plan;  // the plantar crease
        H -= cr * 0.00012; cav += cr * 0.55;
      }
    }
    if (vMat > 2.5) {
      // the nail fold (eponychium / cuticle): a touch pinker and drier; the cuticle edge where it meets the plate
      alb *= vec3(1.04, 0.92, 0.9);
      rough = max(rough, 0.55);
    }
  } else {
    // ---------------------------------------------------------------- the nail plate
    isNail = 1.0;
    float u = vNail.x, v = vNail.y, past = vNail.z, face = vNail.w;
    // natural: the pink bed through a translucent keratin plate, a pale lunula at the root of the big nails,
    // the free edge off-white where it leaves the bed, faint lengthwise ridges
    vec3 bed = mix(uSkin, uSkin * vec3(1.12, 0.84, 0.86), 0.7) + vec3(0.015, 0.0, 0.0);
    bed = mix(bed, vec3(0.5, 0.45, 0.42) * (uSkin.r / 0.33), 0.22);           // the keratin's milky cast over the bed
    bed *= 0.9 + 0.1 * smoothstep(1.0, 0.6, abs(u));                           // the plate thins over the sides
    float lun = smoothstep(0.24, 0.12, v + 0.35 * u * u) * (vCrease.w < 1.5 ? 1.0 : 0.25);
    vec3 plate = mix(bed, vec3(0.72, 0.62, 0.58), lun * 0.6);
    float freeE = smoothstep(-0.25, 0.25, past);
    plate = mix(plate, vec3(0.58, 0.54, 0.46) * (0.6 + 0.4 * uSkin.r / 0.33), freeE);
    plate = mix(plate, plate * vec3(1.06, 1.02, 0.95), smoothstep(-1.2, -0.2, past) * (1.0 - freeE) * 0.6);  // the hyponychium's pale band
    float rid = bn2(vec2(u * 14.0, v * 1.5 + vRest.y * 400.0));
    float ridH = (rid - 0.5) * 0.000005 * bFade(0.0012);
    alb = plate * (0.96 + 0.06 * rid);
    rough = 0.26; oil = 1.0; f0 = 0.04;
    if (face > 0.5 && face < 1.5) { alb = mix(bed, vec3(0.7, 0.66, 0.6), freeE) * 0.8; rough = 0.6; }
    // ---- polish: a film on the plate's top only, a hairline short of the cuticle and the lateral folds (the shared
    // clip, nail-plate.ts; vZone.xy carries the plate's width and length in mm)
    if (uPolishKind < 0.5 || face > 0.5) H += ridH;
    if (uPolishKind > 0.5 && face < 0.5) {
      float edge = nailPolishClip(u, v, vZone.x, vZone.y, 1.0);
      // chips: bites out of the free edge, then scuffs over the plate (placed by the pattern so feet differ)
      vec2 cq = vec2(u * 3.2 + uPolishPattern * 31.0, vCrease.w * 3.7);
      float bite = bn2(cq * 2.0) * 0.7 + bn2(cq * 7.0) * 0.3;
      // bites out of the free edge: deeper and more of them with wear (a fresh coat keeps its edge)
      float depth = max(0.0, uPolishChip - 0.06) * 0.5 * smoothstep(0.62 - uPolishChip * 0.3, 0.95, bite);
      float chipped = step(1.0 - v + 0.004, depth) * step(0.02, uPolishChip);
      // worn patches: a few large flakes off the plate (worn polish lifts in sheets, not specks)
      float sn = bn2(vec2(u * 2.4, v * 2.8) + uPolishPattern * 17.0 + vCrease.w * 5.3) * 0.8 + bn2(vec2(u * 9.0, v * 9.0) + vCrease.w * 2.1) * 0.2;
      float scuff = step(1.0 - uPolishChip * 0.28, sn);
      float cover = edge * (1.0 - max(chipped, scuff * step(0.2, uPolishChip)));
      H += ridH * (1.0 - cover);                                         // a lacquer levels the ridges
      if (cover > 0.0) {
        polished = cover;
        vec3 pc = uPolishCol;
        float k = uPolishKind;
        if (k > 3.5) {
          // french: a sheer pink base, the white tip over the free edge to a smile line
          float smile = smoothstep(-0.12, 0.12, past + 1.3 - 1.5 * u * u);
          pc = mix(mix(plate, uPolishCol * vec3(1.0, 0.86, 0.86), 0.3), uPolishAccent, smile);
        } else if (k > 2.5) {
          // glitter: flakes (0.3 mm) in a tinted base, each its own tilt; they flash in the key and the env
          vec3 g = vRest * 3200.0 + uPolishPattern * 100.0;
          vec3 gi = floor(g);
          float r1 = bh(gi), r2 = bh(gi + 7.3), r3 = bh(gi + 3.1);
          vec3 fn = normalize(N0 + (vec3(r1, r2, r3) - 0.5) * 1.6);
          vec3 L = normalize(uKeyDir);
          float flash = pow(max(dot(reflect(-V, fn), L), 0.0), 60.0) * step(1.0 - uPolishGlitter, r3);
          vec3 envF = footwearEnv(reflect(-V, fn), 0.15) * step(1.0 - uPolishGlitter * 0.8, r1);
          emit += uPolishAccent * (uKeyColor * flash * 1.6 + envF * 0.9) * cover;
          pc = mix(uPolishCol, uPolishAccent * 0.6, 0.35 * uPolishGlitter);
        }
        alb = mix(alb, pc, cover);
        metal = uPolishMetal * cover;
        coat = cover;
        coatRough = mix(0.5, 0.045, uPolishFinish);
        rough = coatRough;
        // a lacquer pools a little thicker at the middle, a meniscus at its edges
        H += cover * 0.00002 * (1.0 - u * u);
        if (uPolishNeon > 0.5) emit += pc * 0.16 * cover;
      }
    }
  }
  // ---------------------------------------------------------------- bump (surface gradient)
  vec3 dpdx = dFdx(vWorld), dpdy = dFdy(vWorld);
  float dHx = dFdx(H), dHy = dFdy(H);
  vec3 r1 = cross(dpdy, N0), r2 = cross(N0, dpdx);
  float det = dot(dpdx, r1);
  vec3 grad = sign(det) * (dHx * r1 + dHy * r2);
  vec3 N = normalize(abs(det) * N0 - grad);
  // ---------------------------------------------------------------- light
  vec3 L = normalize(uKeyDir), Hh = normalize(L + V);
  float NoL = dot(N, L), NoV = clamp(dot(N, V), 1e-3, 1.0), NoH = clamp(dot(N, Hh), 0.0, 1.0);
  float fres = pow(1.0 - NoV, 5.0);
  float occ = 1.0 - clamp(cav, 0.0, 1.0) * 0.6;
  vec3 R = reflect(-V, N);
  vec3 col;
  if (isNail < 0.5) {
    // skin: per-channel wrapped diffuse (light travels further in red), a warm terminator band, the env ambient
    float NoL0 = dot(N0, L);
    vec3 NdL = mix(vec3(NoL), vec3(NoL0), vec3(0.85, 0.45, 0.2));
    vec3 wrapW = vec3(0.55, 0.3, 0.2);
    vec3 diff = clamp((NdL + wrapW) / (1.0 + wrapW), 0.0, 1.0); diff *= diff;
    diff += vec3(0.27, 0.085, 0.03) * smoothstep(-0.35, 0.05, NdL.x) * smoothstep(0.45, 0.0, NdL.x);
    vec3 amb = bAmb(N) * 0.55 + uNeon * (0.65 + 0.35 * N.y) * 0.5;
    col = alb * (uKeyColor * diff * 0.62 + amb * occ);
    float a = max(rough * rough, 0.04);
    float F = 0.028 + 0.5 * fres;
    float spec = (bGgx(NoH, a) * 0.6 + bGgx(NoH, a * 0.6) * 0.4) * max(NoL, 0.0) * F;
    col += uKeyColor * spec * oil * 0.15 * occ;
    col += footwearEnv(R, max(0.6, rough)) * (0.015 + 0.2 * fres) * oil * 0.35 * occ;
    col += alb * uRim * pow(1.0 - NoV, 3.0) * 0.35;                       // the vellus haze at grazing
  } else {
    // nail plate: a translucent, lightly glossy keratin; polish a clear coat over its colour (or a chrome film)
    float diffN = clamp((NoL + 0.25) / 1.25, 0.0, 1.0);
    vec3 amb = bAmb(N) * 0.55 + uNeon * (0.65 + 0.35 * N.y) * 0.5;
    vec3 base = alb * (uKeyColor * diffN * 0.62 + amb) * occ;
    vec3 dn = fwidth(N);
    float a = clamp(rough * rough + clamp(dot(dn, dn) * 2.0, 0.0, 0.3), 0.006, 1.0);   // no sub-pixel glints
    if (metal > 0.5) {
      // a chrome film: the env mirrored, tinted, with the key's own reflection as a bright streak
      float streak = pow(max(dot(R, L), 0.0), 24.0);
      base = alb * (footwearEnv(R, 0.08) * 1.6 + uKeyColor * streak * 1.8 + uKeyColor * bGgx(NoH, a) * 0.15 * max(NoL, 0.0) + amb * 0.1);
      base += alb * smoothstep(0.1, 0.0, abs(R.y - 0.05)) * 0.25;        // the horizon line, a chrome's tell
    }
    float F = f0 + (1.0 - f0) * fres;
    vec3 spec = uKeyColor * bGgx(NoH, a) * max(NoL, 0.0) * 0.25 * F + footwearEnv(R, rough) * F * (1.0 - rough * 0.8) * mix(0.6, 1.0, coat);
    col = base + spec * (1.0 - metal * 0.7) + emit;
    col += uRim * fres * 0.25;
  }
  float fog = exp(-length(cameraPosition - vWorld) * uFogDensity);
  col = mix(uFogColor, col, fog);
  gl_FragColor = vec4(col, 1.0);
}
`;

/** The foot's shaders, with the host's environment function `vec3 footwearEnv(vec3 dir, float rough)`. */
export function barefootShaders(envGLSL: string): { vertexShader: string; fragmentShader: string } {
  return { vertexShader: BAREFOOT_VERT, fragmentShader: BAREFOOT_FRAG_HEAD + envGLSL + BAREFOOT_FRAG_BODY };
}
export const BAREFOOT_GLSL = { vert: BAREFOOT_VERT, head: BAREFOOT_FRAG_HEAD, body: BAREFOOT_FRAG_BODY };

export interface SkinTone { readonly albedo: readonly number[]; readonly rough: number }
/** The shader's uniform values (plain; the host wraps them): skin tone, the foot's callus, the polish. */
export function barefootUniformValues(tone: SkinTone, recipe: BarefootRecipe, polish: Polish): Record<string, number | number[]> {
  return { uSkin: [...tone.albedo], uSkinRough: tone.rough, uCallus: recipe.callus, ...polishUniformValues(polish) };
}

/** The mesh's attributes as the shader names them; `rest` is the rest position (the skin's detail rides the foot). */
export function barefootAttributes(mesh: BarefootMesh): Record<string, { array: Float32Array; size: number }> {
  return {
    mat: { array: mesh.mat, size: 1 }, crease: { array: mesh.crease, size: 4 }, zone: { array: mesh.zone, size: 4 },
    nail: { array: mesh.nail, size: 4 }, rest: { array: mesh.positions, size: 3 },
  };
}
