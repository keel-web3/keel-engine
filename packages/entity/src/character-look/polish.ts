// Nail polish: ONE parameter set for fingernails and toenails (agreed with the footwear engineer in pairing/NOTES.md).
// A recipe's hands.polish and footwear.toePolish are both a PolishSpec; toePolish "match" reuses the hands' value.
// The shader contract: a nail surface carries mask.y = -1 and mask.x = 0 cuticle .. 1 free edge (and, with the look
// block, mask.w = 1 past the fingertip / toe tip, the free edge). POLISH_GLSL is the one shading block both include.
import type { RGB } from "./pigment.ts";

export const POLISH_KINDS = ["none", "clear", "cream", "metallic", "chrome", "glitter", "french"] as const;
export type PolishKind = (typeof POLISH_KINDS)[number];

export interface PolishSpec {
  readonly kind: PolishKind;
  /** the lacquer colour (linear); for "none": the natural nail bed's tint over the skin */
  readonly colour: RGB;
  /** 0 matte .. 1 gel gloss */
  readonly gloss: number;
  /** metallic flake 0 .. 1 (chrome: 1) */
  readonly metal: number;
  /** glitter density 0 .. 1 and its colour */
  readonly glitter: number;
  readonly glitterColour: RGB;
  /** french: the tip colour and how much of the free edge it covers (0 .. 1 of the plate) */
  readonly tip: RGB;
  readonly tipWidth: number;
  /** chipped / grown out, 0 fresh .. 1 badly chipped */
  readonly chip: number;
}

/** The shader's gloss (uNailGloss: his bare nails 0.35 .. her lacquer 4) from a 0..1 gloss: x 4 (exact both ways). */
export const glossUniform = (g: number): number => g * 4;
export const glossOfUniform = (u: number): number => Math.min(1, Math.max(0, u / 4));

const lin = (h: string): RGB => {
  const c = (i: number) => { const v = parseInt(h.slice(1 + i, 3 + i), 16) / 255; return v <= 0.04045 ? v / 12.92 : Math.pow((v + 0.055) / 1.055, 2.4); };
  return [c(0), c(2), c(4)];
};
/** The colour vocabulary (sRGB hex -> linear): nudes, reds, darks, neons, metallics, pastels. */
export const POLISH_COLOURS = {
  "bare-bed": [0.38, 0.24, 0.21],
  "nude-beige": lin("#D9B49A"), "nude-pink": lin("#E2A9A2"), "nude-mocha": lin("#9C6B55"), "nude-cocoa": lin("#6E4536"),
  "classic-red": lin("#B3101E"), "cherry": [0.28, 0.004, 0.025], "oxblood": lin("#4A0D16"), "coral": lin("#F0624D"), "hot-pink": lin("#FF2D86"),
  "black": lin("#151316"), "navy": lin("#1A1F45"), "plum": lin("#4B1B3F"), "forest": lin("#163A2A"), "charcoal": lin("#3A3A40"),
  "neon-pink": lin("#FF1FA9"), "neon-green": lin("#7BFF2A"), "neon-orange": lin("#FF6A13"), "neon-yellow": lin("#E8FF1A"), "electric-blue": lin("#1F4BFF"),
  "lilac": lin("#B9A2E0"), "baby-blue": lin("#A9CBEF"), "mint": lin("#A8E6C9"), "butter": lin("#F2E3A0"), "white": lin("#F2EFEA"),
  "gold": lin("#C9A04A"), "silver": lin("#B9BCC2"), "rose-gold": lin("#C98F7E"), "gunmetal": lin("#5A5D63"),
} as const satisfies Record<string, RGB>;
export type PolishColour = keyof typeof POLISH_COLOURS;

export const BARE: PolishSpec = { kind: "none", colour: POLISH_COLOURS["bare-bed"], gloss: 0.0875, metal: 0, glitter: 0, glitterColour: [1, 1, 1], tip: [0.85, 0.83, 0.8], tipWidth: 0, chip: 0 };
/** A polish with sensible defaults per kind. */
export function polish(kind: PolishKind, colour: RGB, o: Partial<PolishSpec> = {}): PolishSpec {
  const d: Record<PolishKind, Partial<PolishSpec>> = {
    none: { gloss: 0.0875 }, clear: { gloss: 0.85 }, cream: { gloss: 0.9 }, metallic: { gloss: 0.9, metal: 0.55 },
    chrome: { gloss: 1, metal: 1 }, glitter: { gloss: 0.95, glitter: 0.6, glitterColour: [1, 0.95, 0.9] }, french: { gloss: 0.9, tip: lin("#F4F1EA"), tipWidth: 0.32 },
  };
  return { ...BARE, ...d[kind], kind, colour, ...o };
}

/**
 * The polish shader block (character-material.ts LOOK_NAIL; the toe shader includes the same). In: the albedo under it
 * (the natural nail over the skin), u (mask.x 0 cuticle .. 1 free edge), free (1 past the finger's tip), the rest
 * position p for the noise, and the base specular N. Out: the albedo, and in pol.x the lacquer's gloss, pol.y metal,
 * pol.z glitter sparkle (0..1 per fragment). Uniforms: uNailColor, uNailGloss (legacy: 0.2 .. 4), uNailLook
 * (kind id, metal, glitter, chip), uNailGlitC, uNailTip (rgb), uNailTipW.
 *   kind ids: 0 none, 1 clear, 2 cream, 3 metallic, 4 chrome, 5 glitter, 6 french.
 */
export const POLISH_GLSL = /* glsl */ `
vec3 lookPolish(vec3 natural, float u, float free, vec3 p, out vec3 pol) {
  float kind = uNailLook.x;
  // the natural nail: the bed's pink over the skin, a paler lunula at the cuticle, the white free edge past the tip
  vec3 bed = mix(natural, natural * vec3(1.06, 0.86, 0.86), 0.5);
  bed = mix(bed, vec3(0.62, 0.55, 0.52) * dot(natural, vec3(0.6, 0.3, 0.1)) * 2.2, smoothstep(0.14, 0.04, u) * 0.35);
  bed = mix(bed, vec3(0.78, 0.76, 0.72) * 0.66, smoothstep(0.35, 0.85, free));   // (an ivory free edge, not a white sliver)
  // chips: worn off at the free edge first, and a few flakes
  // (the edge wears in a ragged band whose depth grows with chip; a flake or two off the body only when badly chipped)
  // (a chip is a few smooth scallops, not a torn sawtooth: low-frequency noise only on the edge line)
  float chipN = vn3(p * 1400.0);   // (flakes: one octave; a finer one aliased into dark single-pixel notches)
  // (two low octaves on the edge line: irregular scallops of different depths, never a regular row)
  float edgeN = vn3(p * 600.0) * 0.65 + vn3(p * 1700.0 + 3.1) * 0.35;
  float edge = 1.0 - uNailLook.w * 0.3 + (edgeN - 0.5) * 0.38;   // (patchy wear along the tip: deeper in a scallop or two, intact between)
  // (a soft worn edge, not a hard sticker cut: the lacquer thins out over ~7% of the plate)
  float chipped = uNailLook.w > 0.0 ? max(smoothstep(edge - 0.07, edge + 0.07, u), smoothstep(chipN - 0.04, chipN + 0.04, uNailLook.w * 0.22 - 0.06)) : 0.0;
  float lac = kind < 0.5 ? 0.0 : (kind < 1.5 ? 0.15 : 1.0);
  lac *= 1.0 - chipped;
  // (the polish starts just past the cuticle: a hairline of bare plate, the lunula's edge, shows under it)
  lac *= smoothstep(0.05, 0.07, u);   // (past the eponychium, which covers to u 0.035, and its crease)
  vec3 c = uNailColor;
  if (kind > 5.5) {
    // french: a natural / sheer pink body and an opaque tip band
    float tip = smoothstep(1.0 - uNailTipW - 0.02, 1.0 - uNailTipW + 0.02, u + 0.06 * sin(p.z * 900.0) * 0.0);
    c = mix(mix(bed, uNailColor, 0.55), uNailTip, tip);
  }
  vec3 a = mix(bed, c, lac);
  // (where it chipped, the plate under the lacquer: a dulled, stained ivory, not a bright notch)
  a = mix(a, mix(bed * vec3(0.78, 0.70, 0.64), c, 0.22), chipped * smoothstep(0.35, 0.85, free) * step(1.5, kind));   // (a warm worn tip, lacquer ground into it: no pale strip)
  // (a worn chip keeps a stain of the lacquer in the plate's grain: dark polish leaves a dull, darkened plate, not a bright rim)
  a = mix(a, mix(a, c, 0.3) * 0.94, chipped * step(1.5, kind) * step(kind, 5.5));
  // glitter: sparse flakes in their own colour, each catching the light at its own angle
  float gl = 0.0;
  if (uNailLook.z > 0.0) {
    vec3 cell = floor(p * 3200.0);
    float hh = fract(sin(dot(cell, vec3(12.9898, 78.233, 37.719))) * 43758.5453);
    gl = step(1.0 - uNailLook.z * 0.6, hh) * lac;
    a = mix(a, uNailGlitC * 0.6, gl * 0.7);
  }
  pol = vec3(lac * uNailGloss + (1.0 - lac) * mix(0.35, 0.18, chipped * step(1.5, kind)), uNailLook.y * lac, gl);   // (a chip is matte: no rim highlight)
  return a;
}
`;
