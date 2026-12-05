// One sizing rule for nail plates, fingers and toes alike: a nail is sized from its digit's DISTAL PHALANX (the width
// of the digit across the nail's own station, not the digit's widest point), and covers about 75-85 % of it; the bed
// (cuticle -> hyponychium) runs a set share of that width per digit. Used by entity/footwear (toenails) and meant for
// entity/character-look (fingernails), so a toe and a finger of the same person follow the same anatomy.
//
// Shares (adult, measured nail plate / distal digit width; plate bed length / plate width):
//   hallux 0.80 / 0.92   lesser toe 0.76 / 0.78   thumb 0.80 / 1.05   finger 0.78 / 1.15
export type NailDigit = "hallux" | "toe" | "thumb" | "finger";

export const NAIL_SHARE: Readonly<Record<NailDigit, { readonly width: number; readonly bed: number }>> = {
  hallux: { width: 0.8, bed: 0.92 },
  toe: { width: 0.76, bed: 0.78 },
  thumb: { width: 0.8, bed: 1.05 },
  finger: { width: 0.78, bed: 1.15 },
};

/**
 * The nail plate's width and bed length (m) for a digit whose distal phalanx is `distalWidth` wide across the nail's
 * station. `dorsal` (optional): the width of the digit's flat top there (where the skin turns past ~55 deg); the plate
 * never wraps past 95 % of it. The share is clamped to the 75-85 % law.
 */
export function nailPlateSize(digit: NailDigit, distalWidth: number, dorsal?: number, share?: number): { width: number; bed: number } {
  const s = NAIL_SHARE[digit], k = Math.max(0.75, Math.min(0.85, share ?? s.width));
  let width = k * distalWidth;
  if (dorsal !== undefined && dorsal > 0) width = Math.min(width, 0.95 * dorsal);
  return { width, bed: s.bed * width };
}

// ------------------------------------------------------------------------------------------------ the polish's clip
// Lacquer is a film on the plate's TOP, never its walls, underside or the skin: it stops a hairline short of the
// cuticle and of the lateral folds (a painted nail shows a thin bare rim there) and runs out to the free edge, where it
// ends on the plate's own edge. Both shaders (toenails here, fingernails in character-look) clip with the same rule,
// so neither leaks "slivers" of colour past a tip or up a side wall.
//   across: -1 .. 1 over the plate's width   along: 0 at the cuticle .. 1 at the free edge   (the plate's own coords)
export const NAIL_POLISH_GAP = {
  /** the bare hairline at the cuticle, in mm, and at each lateral fold */
  cuticleMm: 0.35, sideMm: 0.25,
} as const;

/** Polish cover 0..1 at a point of a plate `widthMm` wide and `lengthMm` long (cuticle -> free edge); `top` false for
 *  the plate's walls and underside (no polish). The smooth edge is `aaMm` wide (a pixel's footprint in a shader). */
export function nailPolishClip(across: number, along: number, widthMm: number, lengthMm: number, top = true, aaMm = 0.05): number {
  if (!top) return 0;
  const sm = (e0: number, e1: number, x: number) => { const t = Math.max(0, Math.min(1, (x - e0) / (e1 - e0))); return t * t * (3 - 2 * t); };
  const fromCut = along * lengthMm - NAIL_POLISH_GAP.cuticleMm, fromSide = (1 - Math.abs(across)) * widthMm / 2 - NAIL_POLISH_GAP.sideMm;
  // (the cuticle's own arc: the gap follows the plate's root, so it is measured along the plate, not across it)
  return sm(-aaMm, aaMm, fromCut) * sm(-aaMm, aaMm, fromSide) * (along <= 1 ? 1 : 0);
}

/** The same clip in GLSL (identical numbers): include once, call nailPolishClip(across, along, widthMm, lengthMm, top). */
export const NAIL_POLISH_CLIP_GLSL = /* glsl */ `
float nailPolishClip(float across, float along, float widthMm, float lengthMm, float top) {
  if (top < 0.5) return 0.0;
  float fromCut = along * lengthMm - ${NAIL_POLISH_GAP.cuticleMm.toFixed(3)};
  float fromSide = (1.0 - abs(across)) * widthMm * 0.5 - ${NAIL_POLISH_GAP.sideMm.toFixed(3)};
  float aaC = max(0.02, fwidth(fromCut)), aaS = max(0.02, fwidth(fromSide));
  return smoothstep(-aaC, aaC, fromCut) * smoothstep(-aaS, aaS, fromSide) * step(along, 1.0);
}
`;

// ------------------------------------------------------------------------------------------------ the lesser toes' folds
/** The share of the plate's width the lateral nail fold hoods over, per toe 1..5 (the fourth and fifth toes' nails
 *  are small and half-buried in the fold, the fifth turned out with its toe); fingers: none. */
export const NAIL_FOLD_HOOD: readonly number[] = [0, 0, 0.04, 0.16, 0.32];
/** The share of the plate's width each lateral fold covers on every digit (the plate's sides run under the folds:
 *  the visible nail is narrower than the plate, about 70 % of the digit for an 80 % plate). */
export const NAIL_FOLD_TUCK = 0.05;
