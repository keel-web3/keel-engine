// Wardrobe spike (P1): fabric shading from the pattern.
//
// One shader for a garment's shell. Everything it draws comes from the pattern the garment was cut from:
//   pat    the flat-pattern position (m): weave, knit loops, rib wales, quilting channels and topstitch dashes live in
//          cloth space, so they follow the grain and stretch with the cloth instead of swimming in object space;
//   grain  the warp direction in 3D (dP/d pattern-y): the satin's anisotropic highlight runs along it;
//   cloth  x: distance to the nearest sewn seam (cm), y: to the nearest free edge (cm), z: fabric, w: quilt spacing;
//   layer  0 the outside, 1 the inside (lining / the back of the knit), 2 the rolled edge (a hem, a fold, a cuff).
// Fabrics: 0 cotton jersey (Charlie sheen, knit loops + heather, soft wrap), 1 rib knit (wales across the band, sheen),
// 2 nylon satin over batting (anisotropic GGX along the grain, channel quilting from the pattern, topstitching),
// 4 metal (the zip). Seams are ridges, hems are a second ply with a coverstitch, all from the cloth attributes.
// Detail fades with its screen frequency (no shimmer at 128 px). The host supplies the lights and an environment:
//   uniforms uKeyDir, uKeyColor, uNeon (hemisphere fill), uRim (fresnel rim), uFogColor, uFogDensity, uSkin (CPU skin)
//   GLSL     vec3 fabricEnv(vec3 dir, float rough)   (the world's radiance, rough 0 mirror .. 1 diffuse)

export const FABRIC_VERT = /* glsl */ `
attribute vec2 pat;
attribute vec3 grain;
attribute vec4 cloth;
attribute float layer;
varying vec3 vWorld;
varying vec3 vN;
varying vec3 vG;
varying vec2 vPat;
varying vec4 vCloth;
varying float vLayer;
void main() {
  vec4 wp = modelMatrix * vec4(position, 1.0);
  vWorld = wp.xyz;
  vN = normalize(mat3(modelMatrix) * normal);
  vG = mat3(modelMatrix) * grain;
  vPat = pat; vCloth = cloth; vLayer = layer;
  gl_Position = projectionMatrix * viewMatrix * wp;
}
`;

export const FABRIC_FRAG_HEAD = /* glsl */ `
uniform vec3 uKeyDir;
uniform vec3 uKeyColor;
uniform vec3 uNeon;
uniform vec3 uRim;
uniform vec3 uFogColor;
uniform float uFogDensity;
uniform vec3 uJersey;
uniform vec3 uRib;
uniform vec3 uSatin;
uniform vec3 uLining;
uniform vec3 uThread;
uniform vec3 uMetal;
uniform float uDetail;
uniform float uFlat;
varying vec3 vWorld;
varying vec3 vN;
varying vec3 vG;
varying vec2 vPat;
varying vec4 vCloth;
varying float vLayer;
`;

export const FABRIC_FRAG_BODY = /* glsl */ `
#define PI 3.14159265
float fh(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
float fn2(vec2 p) {
  vec2 i = floor(p), f = fract(p); f = f * f * (3.0 - 2.0 * f);
  return mix(mix(fh(i), fh(i + vec2(1.0, 0.0)), f.x), mix(fh(i + vec2(0.0, 1.0)), fh(i + vec2(1.0, 1.0)), f.x), f.y);
}
// fade a pattern whose period is 'per' (in pattern metres) by its size on screen
float detailFade(float per) {
  float px = max(fwidth(vPat.x), fwidth(vPat.y));
  return clamp(1.0 - (px / per - 0.25) / 0.35, 0.0, 1.0) * uDetail;
}
float D_charlie(float NoH, float a) {
  float inv = 1.0 / a;
  float s2 = max(1.0 - NoH * NoH, 1e-4);
  return (2.0 + inv) * pow(s2, inv * 0.5) / (2.0 * PI);
}
float V_neubelt(float NoV, float NoL) { return clamp(1.0 / (4.0 * (NoL + NoV - NoL * NoV)), 0.0, 1.0); }
float D_ggxAniso(float NoH, float ToH, float BoH, float at, float ab) {
  float a2 = at * ab;
  vec3 v = vec3(ab * ToH, at * BoH, a2 * NoH);
  float w2 = a2 / dot(v, v);
  return a2 * w2 * w2 / PI;
}
float D_ggx(float NoH, float a) { float a2 = a * a; float d = NoH * NoH * (a2 - 1.0) + 1.0; return a2 / (PI * d * d); }

void main() {
  vec3 N0 = normalize(vN);
  vec3 V = normalize(cameraPosition - vWorld);
  if (!gl_FrontFacing) N0 = -N0;
  int fab = int(vCloth.z + 0.5);
  bool inside = vLayer > 0.5 && vLayer < 1.5;
  bool rim = vLayer > 1.5;
  float seamD = vCloth.x * 0.01, freeD = vCloth.y * 0.01, quilt = vCloth.w * 0.01;
  // height field (m) in cloth space, bumped through screen derivatives (Mikkelsen's surface gradient)
  float H = 0.0;
  float cav = 0.0;
  float thread = 0.0;
  vec3 alb;
  vec2 p = vPat;
  if (fab == 4) {
    alb = uMetal;
  } else if (fab == 0) {
    // jersey: knit wales along the warp (1.1 mm), courses across; heather from two-tone yarn
    float fd = detailFade(0.0011);
    float u = p.x / 0.0011, v = p.y / 0.0009;
    float loopV = abs(fract(u + 0.5 * step(0.5, fract(v * 0.5))) - 0.5);
    H += (0.5 - loopV) * 0.00012 * fd;
    float heather = fn2(p * vec2(900.0, 300.0)) * 0.6 + fn2(p * 70.0) * 0.4;
    alb = uJersey * (0.9 + 0.2 * heather);
    // coverstitched turned hem: two needle lines and the ply step
    float c1 = smoothstep(0.0009, 0.0, abs(freeD - 0.019)), c2 = smoothstep(0.0009, 0.0, abs(freeD - 0.0125));
    float dash = step(0.35, fract((p.x + p.y) / 0.0032));
    thread = max(c1, c2) * dash * detailFade(0.004) * step(vCloth.y, 3.0);
    H += smoothstep(0.0215, 0.0195, freeD) * 0.0004 * step(vCloth.y, 3.0);
    cav += max(c1, c2) * 0.25 * step(vCloth.y, 3.0);
  } else if (fab == 1) {
    // rib knit: 2x2 wales running across the band, a darker gully between them
    float fd = detailFade(0.0045);
    float w = p.x / 0.0045;
    float prof = 0.5 + 0.5 * cos(w * 2.0 * PI);
    H += prof * 0.0007 * fd;
    cav += (1.0 - prof) * 0.35 * fd;
    float heather = fn2(p * vec2(300.0, 900.0));
    alb = uRib * (0.93 + 0.14 * heather) * (1.0 - 0.18 * (1.0 - prof) * fd);
  } else {
    // satin over batting: channel quilting from the pattern, puffed between the stitch lines
    alb = uSatin;
    if (quilt > 0.0) {
      float s = p.y / quilt;
      float f = fract(s);
      float puff = sqrt(max(1.0 - (2.0 * f - 1.0) * (2.0 * f - 1.0), 0.0));
      float fq = detailFade(quilt * 0.5);
      // keep the puff off the seams (the channels end at them)
      float edge = smoothstep(0.004, 0.02, min(seamD, freeD));
      H += puff * 0.0022 * edge * (0.35 + 0.65 * fq);
      float groove = smoothstep(0.12, 0.0, min(f, 1.0 - f));
      cav += groove * 0.45 * edge;
      float dash = step(0.3, fract((p.x) / 0.0034));
      thread += groove * dash * edge * detailFade(0.004) * 0.6;
    }
    // satin weave micro-structure: long floats along the warp
    alb *= 0.96 + 0.08 * fn2(p * vec2(4000.0, 220.0)) * detailFade(0.0006);
  }
  // seams: the allowance pressed to one side (a ridge), the stitch gully at the seam line, a topstitch beside it
  if (fab != 4) {
    H += smoothstep(0.009, 0.0015, seamD) * smoothstep(0.0, 0.0015, seamD) * (fab == 2 ? 0.0012 : 0.0005);
    cav += smoothstep(0.0025, 0.0, seamD) * 0.5;
    if (fab == 2) {
      float ts = smoothstep(0.0008, 0.0, abs(seamD - 0.0055));
      float dash = step(0.3, fract((p.x + p.y) / 0.0036));
      thread = max(thread, ts * dash * detailFade(0.004));
      H += ts * 0.00025;
    }
  }
  H *= (1.0 - uFlat);
  vec3 dpdx = dFdx(vWorld), dpdy = dFdy(vWorld);
  float dHx = dFdx(H), dHy = dFdy(H);
  vec3 r1 = cross(dpdy, N0), r2 = cross(N0, dpdx);
  float det = dot(dpdx, r1);
  vec3 grad = sign(det) * (dHx * r1 + dHy * r2);
  vec3 N = normalize(abs(det) * N0 - grad);
  if (rim || inside) N = N0;
  // specular AA: widen the roughness by the normal's screen variance
  vec3 dn = fwidth(N);
  float nvar = clamp(dot(dn, dn) * 2.0, 0.0, 0.35);

  vec3 L = normalize(uKeyDir);
  vec3 Hh = normalize(L + V);
  float NoL = dot(N, L), NoV = clamp(dot(N, V), 1e-3, 1.0), NoH = clamp(dot(N, Hh), 0.0, 1.0);
  float ao = 1.0 - cav * 0.6;
  if (inside) { alb = fab == 2 ? uLining : alb * 0.6; ao *= 0.45; }
  if (rim) ao *= 0.85;
  alb = mix(alb, uThread, clamp(thread, 0.0, 1.0) * (fab == 2 ? 1.0 : 0.85));
  vec3 amb = fabricEnv(N, 1.0) * 0.55 + uNeon * (0.5 + 0.5 * N.y) * 0.35;
  vec3 col;
  float fres = pow(1.0 - NoV, 4.0);
  if (fab == 4) {
    vec3 R = reflect(-V, N);
    float a = 0.28;
    col = alb * (fabricEnv(R, a) * 0.9 + uKeyColor * D_ggx(NoH, a) * 0.25 * max(NoL, 0.0) + amb * 0.2);
  } else if (fab == 2) {
    // satin: a soft diffuse under a clear anisotropic lobe along the warp, plus a sheen at grazing angles
    vec3 T = vG - N * dot(vG, N);
    T = length(T) > 1e-5 ? normalize(T) : normalize(cross(N, vec3(0.0, 0.0, 1.0)));
    vec3 Bt = cross(N, T);
    float at = clamp(0.6 + nvar, 0.0, 1.0), ab = clamp(0.2 + nvar, 0.0, 1.0);
    float diff = clamp((NoL + 0.2) / 1.2, 0.0, 1.0);
    float D = D_ggxAniso(NoH, dot(T, Hh), dot(Bt, Hh), at, ab);
    float spec = D * clamp(NoL, 0.0, 1.0) * 0.25 / max(NoV, 0.2);
    // the environment along the same lobe: average a few reflections fanned along the warp
    vec3 R = reflect(-V, N);
    vec3 envS = (fabricEnv(normalize(R + T * 0.45), 0.55) + fabricEnv(R, 0.5) + fabricEnv(normalize(R - T * 0.45), 0.55)) / 3.0;
    float F = 0.04 + 0.96 * pow(1.0 - NoV, 5.0);
    col = alb * (uKeyColor * diff * 0.62 + amb) * ao;
    col += (uKeyColor * spec * 0.26 + envS * (0.025 + F * 0.22)) * mix(vec3(1.0), alb * 1.2 + 0.25, 0.55) * ao;
    col += uRim * fres * 0.9 * ao;
  } else {
    // knits: wrapped diffuse, a Charlie sheen lobe for the fibre fuzz, a fainter rim
    float wrap = 0.35;
    float diff = clamp((NoL + wrap) / (1.0 + wrap), 0.0, 1.0);
    float sheenR = fab == 1 ? 0.45 : 0.6;
    vec3 sheenC = mix(alb, vec3(1.0), 0.35) * (fab == 1 ? 0.45 : 0.3);
    float Ds = D_charlie(NoH, sheenR) * V_neubelt(NoV, max(NoL, 0.0)) * max(NoL, 0.0);
    col = alb * (uKeyColor * diff * 0.62 + amb) * ao;
    col += sheenC * uKeyColor * Ds * ao;
    col += sheenC * fabricEnv(N, 0.8) * pow(1.0 - NoV, 3.0) * 0.38 * ao;
    col += uRim * fres * 0.12 * ao;
  }
  float fog = exp(-length(cameraPosition - vWorld) * uFogDensity);
  col = mix(uFogColor, col, fog);
  gl_FragColor = vec4(col, 1.0);
}
`;

/** The garment shaders, with the host's environment function. */
export function fabricShaders(envGLSL: string): { vertexShader: string; fragmentShader: string } {
  return { vertexShader: FABRIC_VERT, fragmentShader: FABRIC_FRAG_HEAD + envGLSL + FABRIC_FRAG_BODY };
}
export const FABRIC_GLSL = { vert: FABRIC_VERT, head: FABRIC_FRAG_HEAD, body: FABRIC_FRAG_BODY };
