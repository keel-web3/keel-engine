// [tattoo] Inks and how they age. Colours are the ink's reflectance seen through a thin, untinted epidermis (linear RGB);
// the skin shader filters them through the wearer's own epidermis (melanin), so the same ink reads darker and less
// saturated on deeper skin, as real ink does. "skin" is not an ink: it erases (the open skin of a traditional
// highlight, a blackwork negative line).
import type { RGB } from "../pigment.ts";

export const INKS = {
  black: [0.018, 0.02, 0.026],
  grey: [0.018, 0.02, 0.026],          // (black diluted: a grey wash is black at a lower density, see INK_DENSITY)
  red: [0.42, 0.025, 0.03],
  "deep-red": [0.22, 0.012, 0.02],
  orange: [0.6, 0.16, 0.025],
  yellow: [0.72, 0.5, 0.05],
  green: [0.03, 0.2, 0.06],
  teal: [0.02, 0.17, 0.2],
  blue: [0.02, 0.06, 0.26],
  purple: [0.14, 0.04, 0.22],
  pink: [0.6, 0.16, 0.24],
  brown: [0.14, 0.06, 0.03],
  white: [0.7, 0.7, 0.68],
  skin: [0, 0, 0],
} as const satisfies Record<string, RGB>;
export type InkName = keyof typeof INKS;
export const INK_NAMES = Object.keys(INKS) as InkName[];
/** How densely each ink packs the dermis at full saturation (grey wash is diluted black; white barely covers). */
export const INK_DENSITY: Readonly<Record<InkName, number>> = {
  black: 0.97, grey: 0.45, red: 0.86, "deep-red": 0.88, orange: 0.8, yellow: 0.7, green: 0.85, teal: 0.84, blue: 0.86, purple: 0.86, pink: 0.78, brown: 0.86, white: 0.35, skin: 1,
};

/** Named palettes a style draws from (the first is the outline / dominant ink). */
export const PALETTES = {
  "black-only": ["black"],
  "black-grey": ["black", "grey"],
  traditional: ["black", "red", "yellow", "green"],
  "traditional-blue": ["black", "red", "yellow", "blue"],
  "traditional-warm": ["black", "red", "orange", "yellow", "brown"],
  "botanical-muted": ["black", "grey", "deep-red", "green"],
  "botanical-pink": ["black", "grey", "pink", "green"],
  "japanese-koi": ["black", "red", "orange", "blue", "teal"],
  "japanese-peony": ["black", "pink", "red", "teal", "green"],
  "fine-red": ["red"],
  "fine-black": ["black"],
} as const satisfies Record<string, readonly InkName[]>;
export type PaletteName = keyof typeof PALETTES;
export const PALETTE_NAMES = Object.keys(PALETTES) as PaletteName[];

/**
 * Ink ageing (a tattoo's seeded age, years). Rates are studio estimates, unverified: lines spread as ink migrates
 * (~0.04 mm a year, slowing), contrast falls (~0.8 % a year, floored at 74 %), black shifts toward blue-green as the carbon
 * settles and the dermis yellows over it, and reds, yellows and pinks fade fastest (they also lose the most to sun).
 */
export interface InkAge {
  /** extra line spread (mm, a Gaussian sigma added in the raster) */
  readonly spread: number;
  /** overall density factor 0..1 */
  readonly density: number;
  /** black's shift toward blue-green 0..1 */
  readonly blueShift: number;
  /** extra fade of the light colours (red, yellow, pink, orange) 0..1 */
  readonly colourFade: number;
  /** uneven loss over the years 0..1: the ink drops out in soft patches (~3 mm), the light colours most */
  readonly patchy: number;
}
export function inkAge(years: number): InkAge {
  const y = Math.max(0, years);
  return {
    spread: Math.min(0.4, 0.022 * y / (1 + y / 25)),   // (unverified: about 0.2 mm sigma by 12 years; heavy lines stay bold)
    density: Math.max(0.74, 1 - 0.008 * y),
    blueShift: Math.min(0.3, 0.008 * y),
    colourFade: Math.min(0.45, 0.016 * y),
    patchy: Math.min(0.35, 0.014 * y),
  };
}
const FADES: ReadonlySet<InkName> = new Set(["red", "yellow", "pink", "orange", "white"]);
/** An ink's linear colour and density after `age`. */
export function agedInk(ink: InkName, age: InkAge): { colour: RGB; density: number } {
  const c = INKS[ink];
  let col: [number, number, number] = [c[0], c[1], c[2]];
  let d = INK_DENSITY[ink] * age.density;
  if (ink === "black" || ink === "grey") {
    // carbon black seen through older dermis: a little lighter, toward blue-green
    const k = age.blueShift;
    col = [col[0] + (0.03 - col[0]) * k, col[1] + (0.06 - col[1]) * k, col[2] + (0.07 - col[2]) * k];
  }
  if (FADES.has(ink)) {
    // toward a desaturated, lighter version (the pigment breaks down; the skin shows through)
    const k = age.colourFade, y = 0.2126 * col[0] + 0.7152 * col[1] + 0.0722 * col[2];
    col = [col[0] + (y * 1.2 - col[0]) * k * 0.5, col[1] + (y * 1.2 - col[1]) * k * 0.5, col[2] + (y * 1.2 - col[2]) * k * 0.5];
    d *= 1 - k * 0.6;
  }
  return { colour: col, density: d };
}
