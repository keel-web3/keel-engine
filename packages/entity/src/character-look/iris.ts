// Eye colour as an iris model. There is no blue or green pigment in an iris: the colour is
//   - the stroma's scattering (Tyndall / Rayleigh off collagen, blue when the stroma is thin and sparse, grey when it
//     is dense with larger fibres), seen through
//   - the anterior layer's melanin (eumelanin: brown; much of it is dark brown, a little over blue gives hazel), and
//   - lipochrome (a yellow pigment: over blue it makes green, with some melanin amber / hazel).
// The two colours the skin shader draws (character-material.ts uIris outer, uIris2 the collarette round the pupil)
// come from those three numbers per zone. Central heterochromia is just a collarette with its own pigments. Complete
// heterochromia gives the second eye its own pigments; sectoral a wedge. Coloured contacts are an accessory over it.
// Linear albedo, in the film's skin-shader range (Her's blue-grey [0.095, 0.125, 0.155], Him's brown [0.04, 0.032, 0.02]).
import { dexp } from "@keel-engine/core";
import type { RGB } from "./pigment.ts";

export interface IrisPigments {
  /** anterior-layer eumelanin, 0 (blue/grey) .. 1 (dark brown) */
  readonly melanin: number;
  /** lipochrome (yellow), 0 .. 1 */
  readonly lipochrome: number;
  /** stroma density: 0 thin (vivid blue) .. 1 dense (grey) */
  readonly scatter: number;
}

export interface IrisSpec {
  /** the outer iris */
  readonly outer: IrisPigments;
  /** the collarette round the pupil (central heterochromia when it differs from the outer) */
  readonly inner: IrisPigments;
  /** how far the collarette reaches, 0.1 .. 0.6 of the iris (0.42 today) */
  readonly collarette: number;
  /** the dark limbal ring, 0 none .. 1 strong (0.65 is today's) */
  readonly limbal: number;
  /** crypts (darker pits), 0 .. 1 (today's ~0.35) */
  readonly crypts: number;
  /** radial fibre contrast, 0 .. 1 (today's ~0.65) */
  readonly fibres: number;
  /** pupil scale, 0.8 .. 1.3 */
  readonly pupil: number;
  /** complete heterochromia: the other (right) eye's pigments */
  readonly otherEye?: { readonly outer: IrisPigments; readonly inner: IrisPigments } | undefined;
  /** sectoral heterochromia: a wedge (angle rad from up, half-width rad) of other pigments */
  readonly sector?: { readonly angle: number; readonly width: number; readonly pigments: IrisPigments; readonly eye: "left" | "right" | "both" } | undefined;
}

/** Coloured contact lenses (an accessory over any iris): a printed pattern, a clear pupil zone. */
export interface ContactLens {
  readonly colour: RGB;
  /** 0 .. 1 how much of the natural iris the print covers */
  readonly opacity: number;
  readonly pattern: "solid" | "starburst" | "dots" | "limbal-ring";
  /** a printed dark limbal ring, 0 .. 1 */
  readonly ring: number;
}

const BLUE: RGB = [0.055, 0.11, 0.25];      // thin, sparse stroma: Tyndall blue
const GREY: RGB = [0.15, 0.16, 0.17];       // dense stroma: grey
const BROWN: RGB = [0.11, 0.06, 0.028];     // anterior melanin's own back-scatter
const YELLOW_ABS: RGB = [0.15, 0.5, 2.6];   // lipochrome's absorption
const YELLOW_REF: RGB = [0.035, 0.05, 0.0]; // lipochrome's own (golden-green) back-scatter
const MEL_ABS: RGB = [1.7, 2.8, 5.5];       // eumelanin (as hair, scaled to the anterior layer)

/** The albedo of an iris zone. */
export function irisColour(p: IrisPigments): RGB {
  const out: number[] = [];
  for (let i = 0; i < 3; i++) {
    const base = BLUE[i]! + (GREY[i]! - BLUE[i]!) * p.scatter;
    const through = base * dexp(-p.lipochrome * YELLOW_ABS[i]!) * dexp(-p.melanin * MEL_ABS[i]!);
    const gold = YELLOW_REF[i]! * p.lipochrome * (1 - 0.5 * p.melanin);
    const brown = BROWN[i]! * p.melanin * (1 - 0.55 * p.melanin);
    out.push(through + gold + brown);
  }
  return [out[0]!, out[1]!, out[2]!];
}

/** Named natural eye colours (the commission vocabulary): outer and collarette pigments. */
export const EYE_COLOURS = {
  "dark-brown": { outer: { melanin: 1, lipochrome: 0.2, scatter: 0.5 }, inner: { melanin: 1, lipochrome: 0.35, scatter: 0.5 } },
  brown: { outer: { melanin: 0.75, lipochrome: 0.3, scatter: 0.5 }, inner: { melanin: 0.85, lipochrome: 0.45, scatter: 0.5 } },
  "light-brown": { outer: { melanin: 0.5, lipochrome: 0.45, scatter: 0.5 }, inner: { melanin: 0.65, lipochrome: 0.55, scatter: 0.5 } },
  amber: { outer: { melanin: 0.3, lipochrome: 0.85, scatter: 0.4 }, inner: { melanin: 0.4, lipochrome: 0.9, scatter: 0.4 } },
  hazel: { outer: { melanin: 0.22, lipochrome: 0.55, scatter: 0.35 }, inner: { melanin: 0.6, lipochrome: 0.6, scatter: 0.4 } },
  green: { outer: { melanin: 0.0, lipochrome: 0.6, scatter: 0.12 }, inner: { melanin: 0.22, lipochrome: 0.7, scatter: 0.2 } },
  "grey-green": { outer: { melanin: 0.02, lipochrome: 0.4, scatter: 0.55 }, inner: { melanin: 0.15, lipochrome: 0.5, scatter: 0.7 } },
  blue: { outer: { melanin: 0.0, lipochrome: 0.02, scatter: 0.12 }, inner: { melanin: 0.05, lipochrome: 0.12, scatter: 0.25 } },
  "dark-blue": { outer: { melanin: 0.06, lipochrome: 0.0, scatter: 0.05 }, inner: { melanin: 0.1, lipochrome: 0.1, scatter: 0.15 } },
  "blue-grey": { outer: { melanin: 0.02, lipochrome: 0.04, scatter: 0.55 }, inner: { melanin: 0.06, lipochrome: 0.15, scatter: 0.75 } },
  grey: { outer: { melanin: 0.02, lipochrome: 0.05, scatter: 0.95 }, inner: { melanin: 0.08, lipochrome: 0.15, scatter: 0.95 } },
} as const satisfies Record<string, { outer: IrisPigments; inner: IrisPigments }>;
export type EyeColour = keyof typeof EYE_COLOURS;

/** Contacts: the printed colour vocabulary (linear, as the iris albedo). */
export const CONTACT_COLOURS = {
  "honey": [0.16, 0.1, 0.03], "grey": [0.16, 0.17, 0.18], "sapphire": [0.03, 0.08, 0.3], "emerald": [0.03, 0.17, 0.07],
  "violet": [0.12, 0.04, 0.26], "white-out": [0.5, 0.5, 0.5], "red": [0.3, 0.01, 0.015], "ice": [0.25, 0.33, 0.4],
} as const satisfies Record<string, RGB>;

/** The iris's two shader colours (outer, collarette) for the left eye, and the right eye's when different. */
export function irisUniforms(spec: IrisSpec): { iris: RGB; iris2: RGB; irisR: RGB; iris2R: RGB } {
  const iris = irisColour(spec.outer), iris2 = irisColour(spec.inner);
  const o = spec.otherEye;
  return { iris, iris2, irisR: o ? irisColour(o.outer) : iris, iris2R: o ? irisColour(o.inner) : iris2 };
}

/**
 * The iris shader block for character-material.ts (LOOK_EYE). Replaces the colour and pattern of the legacy iris:
 * per-eye colours (complete heterochromia), the collarette's reach, crypts, fibres, limbal ring, pupil scale, a sector,
 * and contacts (print over the iris, clear pupil zone). Inputs: t (0 pupil edge .. 1 limbus), phi, ang, RI, RP, side
 * (1 the left eye, +x), the noise vn3. Uniforms: uIrisR, uIris2R, uEyeP (collarette, limbal, crypts, fibres),
 * uEyeSec (angle, width, eye: 1 left 2 right 3 both, on), uEyeSecC, uContact (opacity, ring, pattern, on), uContactC.
 */
export const IRIS_GLSL = /* glsl */ `
vec3 lookIris(float t, float phi, float ang, float side, vec3 p) {
  vec3 outer = side > 0.0 ? uIris : uIrisR, inner = side > 0.0 ? uIris2 : uIris2R;
  float fib = vn3(vec3(phi * 22.0, t * 3.0, 1.7)) * 0.6 + vn3(vec3(phi * 55.0, t * 7.0, 4.1)) * 0.4;
  float crypt = smoothstep(0.62, 0.8, vn3(vec3(phi * 9.0, t * 9.0, 9.3)));
  // the collarette's ragged edge
  float cr = uEyeP.x + (fib - 0.5) * 0.35 * uEyeP.x / 0.42;
  vec3 c = mix(inner, outer, smoothstep(cr * 0.24, cr, t + 0.0 * fib));
  // sectoral: a wedge of other pigment, from the pupil out
  if (uEyeSec.w > 0.5 && (uEyeSec.z > 2.5 || (uEyeSec.z < 1.5 ? side > 0.0 : side < 0.0))) {
    float da = abs(mod(phi - uEyeSec.x + 3.14159, 6.28318) - 3.14159);
    c = mix(c, uEyeSecC, 1.0 - smoothstep(uEyeSec.y * 0.8, uEyeSec.y * 1.15 + 0.05 * fib, da));
  }
  c *= 1.0 - uEyeP.w * 0.54 + uEyeP.w * 1.0 * fib;           // fibres (0.65: the legacy 0.7 + 0.65 fib)
  c *= 1.0 - uEyeP.z * smoothstep(0.2, 0.4, t) * crypt;      // crypts
  c *= mix(1.0, 1.0 - uEyeP.y, smoothstep(0.78, 1.0, t));    // the limbal ring
  if (uContact.w > 0.5) {
    // a printed contact: the pupil zone clear, the print over the iris, a printed limbal ring
    float pat = uContact.z < 0.5 ? 1.0 : (uContact.z < 1.5 ? 0.55 + 0.45 * step(0.45, fract(phi * 9.549 + vn3(vec3(phi * 30.0, t * 4.0, 2.0)))) :
                (uContact.z < 2.5 ? step(0.35, vn3(vec3(phi * 40.0, t * 14.0, 5.0))) : 0.0));
    float zone = smoothstep(0.08, 0.22, t);
    vec3 pc = uContactC * (0.85 + 0.3 * fib);
    c = mix(c, pc, uContact.x * pat * zone);
    c = mix(c, uContactC * 0.15, uContact.y * smoothstep(0.82, 0.95, t));
  }
  return c;
}
`;
