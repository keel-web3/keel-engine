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
