// The procedural KNIT material (SYSTEM.md section 12; accessories owns it, scarves, gloves and sweaters reuse it). Geometry carries only the macro
// form; the stitch is made in the shader from the recipe and the seed, no baked image (the generative rule):
//   - stitch-space relief: knit columns with the stitch V, purl grooves, brioche/fisherman stagger, stockinette columns, as a normal bump,
//     faded with the pixel footprint so it never aliases into moire;
//   - per-stitch yarn variation (slubs, heathering) in the albedo, grooves darkened;
//   - a fibre sheen lobe (soft, broad, low specular) and a fuzz term toward the silhouette;
//   - a shell-fur mode (kind 3) for pom-poms and fluffy yarn: discarded shells over the same surface.
// The interface (per vertex, a vec4 attribute "knit" = (cos az, sin az, course s, columns Wt); plus the cotton material's own inputs):
//   az: the direction round the item's axis (cos/sin so there is no seam), s: the course coordinate in STITCH ROWS from the cast-on edge along the
//   strand, Wt: the number of rib periods round the item at this height (decreases toward a crown). For fur: (nx, ny, shell fraction 0..1, 0).
// Uniforms: uKnitA = (kind, amplitude m, sheen, fuzz), kind 0 rib, 1 stockinette, 2 brioche / fisherman, 3 fur;
//           uKnitB = (heather, seed, groove darkening, fur strand freq 1/m). The GLSL below patches the SKYWAY character cotton shader.
import { publishedStream } from "../../species.ts";

export type KnitKind = "rib" | "jersey" | "brioche" | "fur";
export interface KnitParams {
  readonly kind: KnitKind;
  /** relief amplitude (m): rib 1.1 mm, chunky 1.9 mm, jersey 0.5 mm */
  readonly amp: number;
  /** fibre sheen lobe, 0 none .. 1 strong (wool 0.35, acrylic 0.2, mohair 0.6) */
  readonly sheen: number;
  /** fuzz toward the silhouette, 0 .. 1 (wool 0.35, mohair 0.9) */
  readonly fuzz: number;
  /** yarn heathering, 0 solid .. 1 strongly flecked */
  readonly heather: number;
  readonly seed: number;
  /** rib periods round the item at the brim (the decreases then converge toward the crown) */
  readonly columns: number;
}
export const KNIT_KIND_CODE: Readonly<Record<KnitKind, number>> = { rib: 0, jersey: 1, brioche: 2, fur: 3 };
export const YARNS = ["wool", "acrylic", "mohair"] as const;
export type Yarn = (typeof YARNS)[number];
/** Yarn presets (UNVERIFIED art values). */
export const YARN_LOOK: Readonly<Record<Yarn, { sheen: number; fuzz: number; heather: number }>> = {
  wool: { sheen: 0.35, fuzz: 0.4, heather: 0.5 }, acrylic: { sheen: 0.22, fuzz: 0.2, heather: 0.18 }, mohair: { sheen: 0.6, fuzz: 0.95, heather: 0.4 },
};
/** A seeded yarn for a knit item. */
export function seedYarn(seed: unknown): Yarn {
  const f = publishedStream(seed, "accessories.knit.yarn").f();
  return f < 0.5 ? "wool" : f < 0.85 ? "acrylic" : "mohair";
}
export function knitParams(kind: KnitKind, amp: number, yarn: Yarn, seed: number, columns = 100): KnitParams { return { kind, amp, ...YARN_LOOK[yarn], seed, columns }; }

export const KNIT_GLSL = {
  vertDecl: `attribute vec4 knit;\nvarying vec4 vKnit;\n`,
  vertPass: `  vKnit = knit;\n`,
  fragDecl: /* glsl */ `
varying vec4 vKnit;
uniform vec4 uKnitA;   // kind, amplitude (m), sheen, fuzz
uniform vec4 uKnitB;   // heather, seed, groove darkening, fur strands per metre
float kHash(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7)) + uKnitB.y) * 43758.5453); }
float knoise(vec2 p) { vec2 i = floor(p), f = fract(p); f = f * f * (3.0 - 2.0 * f); return mix(mix(kHash(i), kHash(i + vec2(1.0, 0.0)), f.x), mix(kHash(i + vec2(0.0, 1.0)), kHash(i + vec2(1.0, 1.0)), f.x), f.y); }
float gVF = 1.0, gRF = 1.0;   // gRF: the column ridge itself fades to its mean when a rib period is under ~3 px (it would moire)
   // the V stitch fades out when a stitch row is under ~4 px (it would shimmer)
// relief 0..1 of one column set: W rib periods round, s stitch rows
float kCol(float x, float s) {
  float fx = x - floor(x);
  float c = 0.5 + 0.5 * cos(6.2831853 * (fx - 0.5));
  float kind = uKnitA.x;
  if (kind < 0.5) {            // 1x1 rib: knit columns stand proud as stacked V chevrons, purl columns sit recessed in shadow
    float wj = kHash(vec2(floor(x), 7.0)) - 0.5;                 // each wale its own width
    float ridge = smoothstep(0.30 + 0.10 * wj, 0.78 + 0.06 * wj, c);                    // purl groove wide and flat-bottomed
    float q = s + 2.2 * abs(fx - 0.5);   // the V: two slanted half-loops per stitch, meeting at the column centre
    float v = 0.5 + 0.5 * cos(6.2831853 * q);
    float ply = 0.5 + 0.5 * cos(6.2831853 * (s * 3.0 + 4.0 * (fx - 0.5)));        // the yarn's plies: fine slanted twist lines along the column
    return mix(0.62, ridge * mix(1.0, 0.55 + 0.45 * pow(max(v, 0.0), 1.6), gVF) * mix(1.0, 0.82 + 0.18 * ply, gVF * gVF) * (0.9 + 0.1 * c), gRF);       // column relief ~5x the course relief
  } else if (kind < 1.5) {     // stockinette: every column a row of Vs, courses still faint
    float q = s + 1.1 * abs(fx - 0.5);
    float tri = abs(fract(q) - 0.5) * 2.0;
    return (0.7 + 0.3 * c) * (0.78 + 0.22 * smoothstep(0.0, 1.0, tri));
  }
  // brioche / fisherman's rib: plump vertical ribs of stacked loops, deep soft grooves, every other column half a stitch down
  float stag = 0.5 * mod(floor(x), 2.0);
  float q = (s * 0.6) + stag + 1.8 * abs(fx - 0.5);
  float ridge = pow(smoothstep(0.10, 0.80, c), 1.3);
  float ply = 0.5 + 0.5 * cos(6.2831853 * (s * 2.2 + 3.0 * (fx - 0.5)));
  return mix(0.6, ridge * (0.68 + 0.32 * (0.5 + 0.5 * cos(6.2831853 * q))) * mix(1.0, 0.84 + 0.16 * ply, gVF * gVF), gRF);
}
// the column coordinate. Columns are meridians (constant az), so the count round the item must be an integer; it falls toward the crown in a FEW
// geometric steps (x0.85 each), and across each step the old and new column sets cross-fade over a short band. (Many single decreases made a ring
// of staggered jumps, a brick wall; a continuous count made the columns spiral.)
float knitH(vec4 k) {
  float W0 = max(uKnitB.w, 8.0), u = atan(k.y, k.x) * 0.15915494 + 0.5;
  gRF = 1.0 - smoothstep(0.14, 0.42, fwidth(u * W0));
  float li = log(W0 / max(k.w, 6.0)) / 0.1625189;           // ln(1/0.85)
  float i0 = floor(li), f = li - i0;
  float Wa = floor(W0 * pow(0.85, i0) + 0.5), Wb = floor(W0 * pow(0.85, i0 + 1.0) + 0.5);
  float m = smoothstep(0.42, 0.58, f);
  float ha = kCol(u * Wa, k.z);
  if (m <= 0.0) return ha;
  float hb = kCol(u * Wb, k.z);
  return m >= 1.0 ? hb : mix(ha, hb, m);
}
`,
  // replaces the cotton albedo line; N may be perturbed (it is a plain local), alb is the cotton's own variable
  fragAlbedo: /* glsl */ `
#ifdef KNIT
  if (!gl_FrontFacing) N = -N;
  vec3 alb = uAlbedo * (1.0 - 0.5 * max(cavity, vMask.x));   // the knit makes its own weave: the cotton's woven checker would fight it
#else
  vec3 alb = uAlbedo * (0.85 + 0.3 * weave) * (1.0 - 0.5 * max(cavity, vMask.x));
#endif
  float knitFade = 0.0;
#ifdef KNIT
  if (uKnitA.x < 2.5) {
    gVF = 1.0 - smoothstep(0.22, 0.55, fwidth(vKnit.z));
    float kh = knitH(vKnit);
    float az0 = atan(vKnit.y, vKnit.x), Wf = max(uKnitB.w, 8.0);
    float foot = max(max(fwidth(vKnit.z), fwidth(az0 * 0.15915494 * Wf)), 1e-4);   // stitch rows / rib periods per pixel
    knitFade = 1.0 - smoothstep(0.16, 0.5, foot);
    // screen-space bump from the relief (Mikkelsen), amplitude in metres, faded by the footprint
    vec3 dpx = dFdx(vWorld), dpy = dFdy(vWorld);
    vec3 r1 = cross(dpy, N), r2 = cross(N, dpx);
    float det = dot(dpx, r1);
    float dbx = dFdx(kh) * uKnitA.y * knitFade, dby = dFdy(kh) * uKnitA.y * knitFade;
    float lim = 1.6 * max(length(dpx), length(dpy));          // slope cap: no needle normals (fireflies)
    dbx = clamp(dbx, -lim, lim); dby = clamp(dby, -lim, lim);
    if (abs(det) > 1e-14) { vec3 Nb = normalize(abs(det) * N - sign(det) * (dbx * r1 + dby * r2)); if (dot(Nb, N) > 0.25) N = Nb; }
    // grooves darker (occlusion), per-stitch slubs, heathering by column and stitch
    float g = mix(1.0, 0.45 + 0.55 * kh, uKnitB.z * (0.35 + 0.65 * knitFade));
    float sc = floor(vKnit.z), colI = floor((az0 * 0.15915494 + 0.5) * Wf * 2.0);
    float slub = kHash(vec2(colI, sc));
    float heat = kHash(vec2(colI * 0.37 + 11.0, floor(vKnit.z * 0.25)));
    float colV = kHash(vec2(floor((az0 * 0.15915494 + 0.5) * Wf), 3.0));
    float fib = kHash(vec2(floor((az0 * 0.15915494 + 0.5) * Wf * 5.0), floor(vKnit.z * 4.0)));   // fibre-scale breakup
    float slow = knoise(vec2((az0 * 0.15915494 + 0.5) * 9.0, vKnit.z * 0.11));   // tension / dye-lot drift: slow, a few stitches wide and many rows tall
    alb *= (0.9 + 0.2 * slow) * g * (1.0 + 0.20 * (slub - 0.5) + 0.20 * (colV - 0.5) + 0.20 * (fib - 0.5) * (0.5 + 0.5 * knitFade)) * (1.0 + uKnitB.x * 0.3 * (heat - 0.5));
  }
#endif
`,
  fragSheen: /* glsl */ `
#ifdef KNIT
  if (uKnitA.x < 2.5) {
    // a fibre sheen: broad, soft, low specular, strongest where the fibres lie across the light (grazing and half-vector)
    float sh = min(pow(clamp(1.0 - NdV, 0.0, 1.0), 2.0), 0.55) * clamp(dot(N, L) * 0.5 + 0.5, 0.0, 1.0);
    col += mix(vec3(1.0), alb * 5.0, 0.6) * uKeyColor * sh * uKnitA.z * 0.22;
    col += mix(vec3(1.0), alb * 5.0, 0.5) * uKeyColor * pow(clamp(dot(N, H), 0.0, 1.0), 6.0) * clamp(dot(N, L), 0.0, 1.0) * uKnitA.z * 0.05;
    // fuzz: loose fibres standing off the surface lift the silhouette
    float fz = min(pow(clamp(1.0 - NdV, 0.0, 1.0), 2.5), 0.4) * (0.6 + 0.8 * kHash(vec2(floor(vKnit.z * 3.0), floor(atan(vKnit.y, vKnit.x) * 60.0))));
    col += (alb * 3.0 + vec3(0.02)) * (uKeyColor * 0.4 + ambientAt(N)) * fz * uKnitA.w * 0.5;
  }
#endif
`,
  // fur mode (a pom): discard the shells' gaps; vKnit = (nx, ny, shell fraction, 0)
  fragFur: /* glsl */ `
#ifdef KNIT
  if (uKnitA.x > 2.5) {
    float sf = vKnit.z;
    vec3 cell = vObj * uKnitB.w;
    vec3 ci = floor(cell), cf = fract(cell) - 0.5;
    float rnd = kHash(ci.xy + ci.z * 17.0);
    float len = 0.55 + 0.45 * rnd;                       // each strand has its own length
    float rad = length(cf) * 1.7;
    float ft = clamp((sf - 0.5) / 0.5, 0.0, 1.0);          // the inner half is a solid body; only the outer shells are sparse fibres
    float cov = uKnitA.y > 0.0 ? uKnitA.y : 1.0;                  // fibre coverage (1 for a pom, a few % for the knit halo)
    if (ft > 0.0 && (kHash(ci.xy * 1.7 + ci.zz) > cov || ft > len || rad > (1.0 - 0.75 * ft / max(len, 0.05)) + 0.15)) discard;
    alb *= mix(0.30, 1.05, pow(sf, 0.8)) * (0.85 + 0.3 * kHash(ci.yz));
  }
#endif
`,
} as const;
