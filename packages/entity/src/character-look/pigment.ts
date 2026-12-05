// Hair colour as pigment: eumelanin (brown-black) and pheomelanin (red-yellow) absorbing inside the fibre, a dye
// deposited on top of a lifted (bleached) base, and how both change from root to tip.
//
// The physics, kept small enough to run per strand in a fragment shader:
//   - the fibre's absorption per channel is linear in the two melanins (d'Eon et al. 2011, Donner and Jensen):
//       sigma_a = eu * SIGMA_EU + pheo * SIGMA_PHEO
//   - the colour a full head of fibres shows after multiple scattering is exp(-K * sqrt(sigma_a)) (Chiang, Bitterli,
//     Tappan and Burley 2016, "A Practical and Controllable Hair and Fur Model", eq. 9 inverted at beta_n 0.3: K 5.888);
//   - the cuticle adds a small neutral reflectance on top, CUTICLE: black hair is neutral near-black, never red-black;
//   - grey is a share of strands with no melanin (keratin, a faint warm white), not a lighter colour;
//   - the sun breaks eumelanin faster than pheomelanin, so lengths that have seen more sun go lighter and warmer
//     ("brassy"): the tip keeps (1 - 0.7 sun) of its eumelanin and (1 - 0.3 sun) of its pheomelanin;
//   - bleach (lift) oxidises melanin in the dyed strands (eumelanin first); a dye then adds its own absorption.
//     A dye's absorption is solved from the colour it gives on a white (fully lifted) base, so any target colour
//     (natural or neon) is one dye, and a dark base under an unlifted dye shows only a tint, as it does in life.
//   - washes fade the deposit (semi-permanent unnatural dyes fade far faster than oxidative natural ones).
//
// Deterministic: plain arithmetic in a fixed order through core dmath (dexp, dsqrt is IEEE Math.sqrt).
// The GLSL in HAIR_PIGMENT_GLSL is the same maths, line for line.
import { datan2, dexp, dlog, dsin } from "@keel-engine/core";

export type RGB = readonly [number, number, number];

/** Eumelanin's absorption per unit concentration (d'Eon 2011 / Chiang 2016). */
export const SIGMA_EU: RGB = [0.419, 0.697, 1.37];
/** Pheomelanin's absorption per unit concentration. */
export const SIGMA_PHEO: RGB = [0.187, 0.4, 1.05];
/** exp(-K sqrt(sigma_a)): Chiang 2016's colour <-> absorption mapping at azimuthal roughness 0.3. */
export const PIGMENT_K = 5.888;
/** The cuticle's neutral reflectance (black hair's floor: matches the film's black buzz and beard, ~0.006). */
export const CUTICLE = 0.006;
/** An unpigmented (grey / white) strand: keratin, a faint warm white. */
export const KERATIN: RGB = [0.6, 0.585, 0.55];

export interface Melanin {
  /** eumelanin concentration, 0 (platinum) .. ~9 (blue-black) */
  readonly eu: number;
  /** pheomelanin concentration, 0 .. ~1.5 (deep copper) */
  readonly pheo: number;
}

/** The fibre's absorption for a melanin mix. */
export function absorption(m: Melanin): RGB {
  return [m.eu * SIGMA_EU[0] + m.pheo * SIGMA_PHEO[0], m.eu * SIGMA_EU[1] + m.pheo * SIGMA_PHEO[1], m.eu * SIGMA_EU[2] + m.pheo * SIGMA_PHEO[2]];
}
/** The colour (linear albedo) of hair with this absorption. */
export function colourOfAbsorption(s: RGB): RGB {
  const c = (x: number) => CUTICLE + (1 - CUTICLE) * dexp(-PIGMENT_K * Math.sqrt(Math.max(0, x)));
  return [c(s[0]), c(s[1]), c(s[2])];
}
/** The absorption that gives this colour (inverse of colourOfAbsorption; colours at or under the cuticle floor clamp). */
export function absorptionOfColour(c: RGB): RGB {
  const a = (x: number) => {
    const t = Math.min(0.999, Math.max(1e-4, (x - CUTICLE) / (1 - CUTICLE)));
    const r = -dlog(t) / PIGMENT_K;
    return r * r;
  };
  return [a(c[0]), a(c[1]), a(c[2])];
}
export const colourOfMelanin = (m: Melanin): RGB => colourOfAbsorption(absorption(m));

/** Named natural shades (the commission vocabulary; each a melanin mix). */
// (the brown ladder spaced by appearance: at the film's exposure and at 128 px, melanin over ~0.3 already reads as near-black,
// so the browns sit below it and the blacks above)
export const NATURAL_SHADES = {
  "blue-black": { eu: 9, pheo: 0.05 },
  black: { eu: 5.5, pheo: 0.1 },
  "soft-black": { eu: 2.0, pheo: 0.15 },
  "darkest-brown": { eu: 0.85, pheo: 0.22 },
  "dark-brown": { eu: 0.5, pheo: 0.22 },
  "medium-brown": { eu: 0.32, pheo: 0.2 },
  "chestnut": { eu: 0.22, pheo: 0.42 },
  "light-brown": { eu: 0.24, pheo: 0.15 },
  "dark-blonde": { eu: 0.2, pheo: 0.12 },
  "ash-blonde": { eu: 0.11, pheo: 0.02 },
  "golden-blonde": { eu: 0.05, pheo: 0.09 },
  blonde: { eu: 0.06, pheo: 0.05 },
  "light-blonde": { eu: 0.022, pheo: 0.03 },
  platinum: { eu: 0.006, pheo: 0.008 },
  "strawberry-blonde": { eu: 0.04, pheo: 0.16 },
  ginger: { eu: 0.004, pheo: 0.4 },
  copper: { eu: 0.01, pheo: 0.45 },
  auburn: { eu: 0.1, pheo: 0.5 },
  mahogany: { eu: 0.2, pheo: 0.6 },
} as const satisfies Record<string, Melanin>;
export type NaturalShade = keyof typeof NATURAL_SHADES;

/** Unnatural dye targets (their colour on a fully lifted base, linear). */
export const DYE_COLOURS = {
  pink: [0.72, 0.12, 0.3], "pastel-pink": [0.8, 0.42, 0.5], magenta: [0.6, 0.03, 0.32], red: [0.5, 0.02, 0.02],
  "cherry-red": [0.42, 0.01, 0.035], orange: [0.7, 0.2, 0.02], yellow: [0.78, 0.62, 0.06],
  blue: [0.03, 0.12, 0.6], "electric-blue": [0.02, 0.2, 0.75], "pastel-blue": [0.38, 0.55, 0.78], teal: [0.02, 0.36, 0.38],
  green: [0.05, 0.42, 0.1], "neon-green": [0.25, 0.75, 0.04], mint: [0.4, 0.72, 0.5],
  purple: [0.2, 0.03, 0.45], lavender: [0.5, 0.38, 0.72], violet: [0.32, 0.06, 0.62],
  silver: [0.55, 0.57, 0.6], "white-platinum": [0.72, 0.72, 0.7], "neon-pink": [0.9, 0.05, 0.42], "neon-orange": [0.95, 0.28, 0.02],
} as const satisfies Record<string, RGB>;
export type DyeColour = keyof typeof DYE_COLOURS;
/** Fluorescent ("neon") dyes glow a little in the film's UV-rich neon (a share of the ambient, never a light source). */
export const NEON_DYES: readonly DyeColour[] = ["neon-green", "neon-pink", "neon-orange", "electric-blue"];

/** Where a dye sits on the head (the strand mask: see placementMask). */
export const PLACEMENTS = ["full", "streaks", "highlights", "balayage", "ombre", "money-pieces", "two-tone", "peekaboo", "tips"] as const;
export type Placement = (typeof PLACEMENTS)[number];

export interface HairPigment {
  /** the natural melanin at the root */
  readonly melanin: Melanin;
  /** share of unpigmented (grey/white) strands, 0 .. 1 */
  readonly grey: number;
  /** sun-lightening of the lengths, 0 .. 1 (tips lose eumelanin faster than pheomelanin) */
  readonly sun: number;
  /** per-strand concentration jitter, 0 .. 0.6 (natural hair: 0.15 .. 0.3) */
  readonly jitter: number;
}

export interface HairDye {
  /** the dye's colour on a fully lifted base (linear) */
  readonly colour: RGB;
  /** bleach, 0 .. 1: eumelanin kept (1 - lift)^2.5, pheomelanin (1 - lift)^1.2 (1: a white base) */
  readonly lift: number;
  /** how much dye the strand holds, 0 .. 1 */
  readonly deposit: number;
  /** wash-out, 0 fresh .. 1 almost gone (the deposit x (1 - fade), faster toward the tips) */
  readonly fade: number;
  /** fluorescence in the neon, 0 .. 1 */
  readonly glow: number;
  readonly placement: Placement;
  /** placement parameters: [amount 0..1 (share / width), softness 0..1, a placement-specific value, seed 0..1] */
  readonly params: readonly [number, number, number, number];
  /** regrowth: natural roots grown out under the dye (m along the strand; 0 none) */
  readonly regrowth: number;
  /** the second colour of a two-tone / peekaboo (when absent: the natural hair) */
  readonly colour2?: RGB | undefined;
}

/** The melanin after lift (bleach): oxidation takes eumelanin far faster than pheomelanin (dark hair lifts through red
 *  and orange to yellow before it reaches pale): eu x (1 - lift)^2.5, pheo x (1 - lift)^1.2. */
export function lifted(m: Melanin, lift: number): Melanin {
  return { eu: m.eu * (1 - lift) ** 2.5, pheo: m.pheo * (1 - lift) ** 1.2 };
}

/** The natural strand's absorption at the fraction s along it (0 root .. 1 tip), with a jitter factor j (~1). */
export function naturalAbsorption(p: HairPigment, s: number, j = 1): RGB {
  const sun = p.sun * s * s;
  return absorption({ eu: p.melanin.eu * j * (1 - 0.7 * sun), pheo: p.melanin.pheo * j * (1 - 0.3 * sun) });
}

/** A dyed strand's colour at fraction s (0 root .. 1 tip), the dye's mask m (0 .. 1) already resolved. */
export function strandColour(p: HairPigment, dye: HairDye | null, s: number, m: number, j = 1): RGB {
  const nat = naturalAbsorption(p, s, j);
  if (!dye || m <= 0) return colourOfAbsorption(nat);
  const sun = p.sun * s * s;
  const base = absorption(lifted({ eu: p.melanin.eu * j * (1 - 0.7 * sun), pheo: p.melanin.pheo * j * (1 - 0.3 * sun) }, Math.min(1, Math.max(0, dye.lift + 0.06 * (s - 0.5)))));
  // (lifted(): eu x (1 - lift)^2.5, pheo x (1 - lift)^1.2, as the GLSL)
  const sd = absorptionOfColour(dye.colour);
  const dep = dye.deposit * (1 - dye.fade * (0.6 + 0.4 * s)) * (1.35 - 0.7 * s);   // (deep at the roots, washing out to the tips, as the GLSL)
  const dy: RGB = [base[0] + sd[0] * dep, base[1] + sd[1] * dep, base[2] + sd[2] * dep];
  return colourOfAbsorption([nat[0] + (dy[0] - nat[0]) * m, nat[1] + (dy[1] - nat[1]) * m, nat[2] + (dy[2] - nat[2]) * m]);
}

/** The mean colour of a head of hair at fraction s (grey share mixed in), for the validator and swatches. */
export function meanHairColour(p: HairPigment, dye: HairDye | null, s: number, m: number): RGB {
  const c = strandColour(p, dye, s, m);
  const g = p.grey;
  return [c[0] * (1 - g) + KERATIN[0] * g, c[1] * (1 - g) + KERATIN[1] * g, c[2] * (1 - g) + KERATIN[2] * g];
}

/** Fit a melanin mix to a measured (linear) hair colour: the commission's "hair colour from the photo". */
export function melaninOfColour(c: RGB): Melanin {
  // two unknowns, three channels: least squares on sqrt-space absorption over a coarse-to-fine grid (deterministic)
  const target = absorptionOfColour(c);
  const err = (eu: number, pheo: number) => {
    const s = absorption({ eu, pheo });
    let e = 0;
    for (let i = 0; i < 3; i++) { const d = Math.sqrt(s[i]!) - Math.sqrt(target[i]!); e += d * d; }
    return e;
  };
  let best = { eu: 0, pheo: 0 }, be = Infinity;
  const EU = (k: number) => 0.002 * Math.pow(10, k * 3.7 / 60), PH = (k: number) => k * 1.6 / 60;
  for (let a = 0; a <= 60; a++) for (let b = 0; b <= 60; b++) { const e = err(EU(a), PH(b)); if (e < be) { be = e; best = { eu: EU(a), pheo: PH(b) }; } }
  // refine
  let step = { eu: best.eu * 0.1, pheo: 0.02 };
  for (let it = 0; it < 40; it++) {
    let moved = false;
    for (const [du, dp] of [[1, 0], [-1, 0], [0, 1], [0, -1]] as const) {
      const eu = Math.max(0, best.eu + du * step.eu), pheo = Math.max(0, best.pheo + dp * step.pheo);
      const e = err(eu, pheo);
      if (e < be) { be = e; best = { eu, pheo }; moved = true; }
    }
    if (!moved) step = { eu: step.eu * 0.5, pheo: step.pheo * 0.5 };
  }
  return { eu: +best.eu.toFixed(5), pheo: +best.pheo.toFixed(5) };
}

/**
 * The strand mask of a placement (0 .. 1: how much of the dye this strand at fraction s carries).
 * root: the strand's root in head space from the skull's centre (x right of the head, y up, z forward; metres),
 * layer: 0 inner .. 1 outer, h: the strand's own hash 0 .. 1. Mirrors HAIR_PIGMENT_GLSL placementMask.
 */
export function placementMask(dye: HairDye, root: RGB, s: number, layer: number, h: number): number {
  const [amt, soft, v, sd] = dye.params;
  const ss = (a: number, b: number, x: number) => { const t = Math.min(1, Math.max(0, (x - a) / (b - a))); return t * t * (3 - 2 * t); };
  const fr = (x: number) => x - Math.floor(x);
  // a chunk: the 1.6 cm cell of the root (a painted section is a ribbon of neighbouring strands, not single hairs)
  const chunk = fr(dsin(Math.floor(root[0] * 62) * 12.9898 + Math.floor(root[1] * 62) * 78.233 + Math.floor(root[2] * 62) * 37.719) * 43758.5453);
  const ch = 0.75 * chunk + 0.25 * h;
  let m = 0;
  switch (dye.placement) {
    case "full": m = 1; break;
    case "streaks": {
      // bold bands by the root's angle round the head's vertical axis: N bands (v), each amt of its sector wide
      const az = datan2(root[0], root[2]) / (2 * Math.PI) + 0.5;
      const n = Math.max(2, Math.round(v));
      const b = fr(az * n + sd * 7.31);
      m = 1 - ss(amt * 0.5, amt * 0.5 + 0.03 + soft * 0.08, Math.abs(b - 0.5));
      break;
    }
    case "highlights": m = ch < amt * (0.55 + 0.45 * layer) ? 1 : 0; break;
    case "balayage": {
      // hand-painted sections: more on the outer layer and the front, rising toward the tips (v: where the paint starts)
      const front = ss(-0.06, 0.05, root[2]);
      const share = amt * (0.5 + 0.5 * layer) * (0.75 + 0.5 * front);
      m = (ch < share ? 1 : 0) * ss(v - 0.12 - soft * 0.2, v + 0.15 + soft * 0.2, s + (h - 0.5) * 0.15);
      break;
    }
    case "ombre": m = ss(v - 0.1 - soft * 0.25, v + 0.1 + soft * 0.25, s); break;
    case "tips": m = ss(1 - amt - 0.05 - soft * 0.1, 1 - amt + 0.05 + soft * 0.1, s); break;
    case "money-pieces": {
      // two face-framing sections either side of the front hairline (from the skull's centre: the front is z > 4 cm)
      const fx = Math.abs(root[0]);
      m = ss(0.035, 0.05, root[2]) * ss(0.003, 0.009, fx) * (1 - ss(0.026 + amt * 0.02, 0.034 + amt * 0.02, fx));
      break;
    }
    case "two-tone": {
      // v >= 0.5: the split dye (left / right); v < 0.5: the top over a natural underneath, split at a height by amt
      const t = (amt - 0.5) * 0.04;
      m = v >= 0.5 ? ss(-0.002, 0.002, root[0]) : ss(t - 0.006 - soft * 0.01, t + 0.006 + soft * 0.01, root[1]);
      break;
    }
    case "peekaboo": {
      // the underlayer at the sides and back, below a line by amt; the inner strands most (it shows as the hair moves and
      // at the sides under the outer layer)
      const t = -0.005 + amt * 0.03;
      m = (1 - ss(t - 0.008, t + 0.008, root[1])) * (1 - ss(0.03, 0.06, root[2])) * (1 - 0.6 * ss(0.5, 0.9, layer));
      break;
    }
  }
  // roots grown out: the dye starts `regrowth` along (as a share of a ~0.45 m length)
  if (dye.regrowth > 0) m *= ss(dye.regrowth / 0.45, dye.regrowth / 0.45 + 0.03, s);
  return Math.min(1, Math.max(0, m));
}

export const PLACEMENT_ID: Readonly<Record<Placement, number>> = { full: 1, streaks: 2, highlights: 3, balayage: 4, ombre: 5, "money-pieces": 6, "two-tone": 7, peekaboo: 8, tips: 9 };

/**
 * The strand shader's pigment block (src/hair-strands.ts patches it in when a groom's colour comes from a recipe).
 * Inputs: vS (0 root .. 1 tip), vRootP (the root from the skull centre, head space), layer, seed (0 .. 1), tint (0 .. 1).
 * Uniforms: uMel (eu, pheo, sun, jitter), uGrey, uDyeOn, uDyeSig (the dye's absorption), uDyeP (lift, deposit, fade, glow),
 * uDyeKind, uDyeQ (amount, softness, value, seed), uDyeRegrow, uDye2On, uDye2Sig.
 */
export const HAIR_PIGMENT_GLSL = /* glsl */ `
#define HP_K ${PIGMENT_K.toFixed(4)}
#define HP_CUT ${CUTICLE.toFixed(4)}
const vec3 HP_EU = vec3(${SIGMA_EU.map((v) => v.toFixed(4)).join(", ")});
const vec3 HP_PH = vec3(${SIGMA_PHEO.map((v) => v.toFixed(4)).join(", ")});
const vec3 HP_KERATIN = vec3(${KERATIN.map((v) => v.toFixed(4)).join(", ")});
vec3 hpColour(vec3 s) { return HP_CUT + (1.0 - HP_CUT) * exp(-HP_K * sqrt(max(s, vec3(0.0)))); }
float hpSS(float a, float b, float x) { return smoothstep(a, b, x); }
float hpMask(float kind, vec4 q, float regrow, vec3 root, float s, float layer, float h) {
  float amt = q.x, soft = q.y, v = q.z, sd = q.w, m = 0.0;
  float chunk = fract(sin(floor(root.x * 62.0) * 12.9898 + floor(root.y * 62.0) * 78.233 + floor(root.z * 62.0) * 37.719) * 43758.5453);
  float ch = 0.75 * chunk + 0.25 * h;
  if (kind < 1.5) m = 1.0;
  else if (kind < 2.5) {
    float az = atan(root.x, root.z) / 6.2831853 + 0.5;
    float n = max(2.0, floor(v + 0.5));
    float b = fract(az * n + sd * 7.31);
    m = 1.0 - hpSS(amt * 0.5, amt * 0.5 + 0.03 + soft * 0.08, abs(b - 0.5));
  } else if (kind < 3.5) m = step(ch, amt * (0.55 + 0.45 * layer));
  else if (kind < 4.5) {
    float front = hpSS(-0.06, 0.05, root.z);
    float share = amt * (0.5 + 0.5 * layer) * (0.75 + 0.5 * front);
    m = step(ch, share) * hpSS(v - 0.12 - soft * 0.2, v + 0.15 + soft * 0.2, s + (h - 0.5) * 0.15);
  } else if (kind < 5.5) m = hpSS(v - 0.1 - soft * 0.25, v + 0.1 + soft * 0.25, s);
  else if (kind < 6.5) {
    float fx = abs(root.x);
    m = hpSS(0.035, 0.05, root.z) * hpSS(0.003, 0.009, fx) * (1.0 - hpSS(0.026 + amt * 0.02, 0.034 + amt * 0.02, fx));
  } else if (kind < 7.5) {
    float t = (amt - 0.5) * 0.04;
    m = v >= 0.5 ? hpSS(-0.002, 0.002, root.x) : hpSS(t - 0.006 - soft * 0.01, t + 0.006 + soft * 0.01, root.y);
  } else if (kind < 8.5) {
    float t = -0.005 + amt * 0.03;
    m = (1.0 - hpSS(t - 0.008, t + 0.008, root.y)) * (1.0 - hpSS(0.03, 0.06, root.z)) * (1.0 - 0.6 * hpSS(0.5, 0.9, layer));
  } else m = hpSS(1.0 - amt - 0.05 - soft * 0.1, 1.0 - amt + 0.05 + soft * 0.1, s);
  if (regrow > 0.0) m *= hpSS(regrow / 0.45, regrow / 0.45 + 0.03, s);
  return clamp(m, 0.0, 1.0);
}
// the strand's albedo: natural melanin (sun-lightened toward the tip, jittered per strand), grey strands, the dye
vec3 hpStrand(float s, vec3 root, float layer, float seed, float tint, out float glowK) {
  float h = fract(seed * 91.17 + tint * 3.7);
  float j = 1.0 + (fract(seed * 37.31 + 0.13) - 0.5) * 2.0 * uMel.w;
  float sun = uMel.z * s * s;
  vec2 mel = vec2(uMel.x * j * (1.0 - 0.7 * sun), uMel.y * j * (1.0 - 0.3 * sun));
  vec3 nat = mel.x * HP_EU + mel.y * HP_PH;
  vec3 sig = nat;
  glowK = 0.0;
  if (uDyeOn > 0.5) {
    float m = hpMask(uDyeKind, uDyeQ, uDyeRegrow, root, s, layer, h);
    // per strand and along it, not a flat tint: each strand lifts and takes the dye a little differently, the porous
    // lengths lift further toward the tips (the mean over strands: the TS strandColour)
    float hl = fract(seed * 53.71 + 0.29), hd = fract(seed * 29.33 + 0.71);
    float lift = clamp(uDyeP.x + (hl - 0.5) * 0.14 + 0.06 * (s - 0.5), 0.0, 1.0);
    vec3 base = mel.x * pow(1.0 - lift, 2.5) * HP_EU + mel.y * pow(1.0 - lift, 1.2) * HP_PH;
    // (and the colour runs along the length: deep at the fresh roots, washing out toward the porous tips; a constant
    // deposit read as a flat tint on full colours)
    float dep = uDyeP.y * (1.0 - uDyeP.z * (0.6 + 0.4 * s)) * (0.72 + 0.56 * hd) * (1.35 - 0.7 * s);
    vec3 dy = base + uDyeSig * dep;
    // a two-tone's other side / a peekaboo's outer hair: the second colour where the mask is off (when set)
    if (uDye2On > 0.5) sig = base + uDye2Sig * dep;
    sig = mix(sig, dy, m);
    glowK = m * uDyeP.w * dep;
  }
  vec3 c = hpColour(sig);
  // grey: a share of strands carry no melanin (and, dyed, take the dye on a white base)
  float g = step(fract(seed * 13.13 + tint * 5.1), uGrey);
  vec3 gc = uDyeOn > 0.5 ? mix(HP_KERATIN, hpColour(uDyeSig * uDyeP.y * (1.0 - uDyeP.z)), hpMask(uDyeKind, uDyeQ, uDyeRegrow, root, s, layer, h)) : HP_KERATIN;
  return mix(c, gc, g);
}
`;
