// Metals and stones shared by every jewellery program (linear sRGB albedo, the METAL shader's F0; densities in kg/m^3).
import type { V3 } from "./geom.ts";

export const JEWELLERY_METALS = {
  gold: { rgb: [0.98, 0.76, 0.36], density: 15600 },            // 14 k yellow
  "rose-gold": { rgb: [0.95, 0.62, 0.5], density: 14500 },
  "white-gold": { rgb: [0.87, 0.86, 0.82], density: 14800 },
  silver: { rgb: [0.9, 0.9, 0.88], density: 10400 },             // 925
  platinum: { rgb: [0.78, 0.78, 0.8], density: 21400 },
  titanium: { rgb: [0.55, 0.55, 0.58], density: 4500 },
  steel: { rgb: [0.72, 0.72, 0.74], density: 7900 },
  gunmetal: { rgb: [0.32, 0.32, 0.34], density: 7900 },
} as const satisfies Record<string, { rgb: V3; density: number }>;
export type JewelleryMetal = keyof typeof JEWELLERY_METALS;
export const JEWELLERY_METAL_NAMES = Object.keys(JEWELLERY_METALS) as JewelleryMetal[];

export const STONES = {
  diamond: { rgb: [0.93, 0.95, 0.98], density: 3520 },
  "cz-clear": { rgb: [0.9, 0.93, 0.97], density: 5600 },
  ruby: { rgb: [0.62, 0.02, 0.05], density: 4000 },
  sapphire: { rgb: [0.03, 0.08, 0.42], density: 4000 },
  emerald: { rgb: [0.02, 0.38, 0.14], density: 2750 },
  amethyst: { rgb: [0.34, 0.1, 0.5], density: 2650 },
  topaz: { rgb: [0.4, 0.72, 0.9], density: 3540 },
  garnet: { rgb: [0.42, 0.03, 0.06], density: 3900 },
  onyx: { rgb: [0.02, 0.02, 0.025], density: 2650 },
  opal: { rgb: [0.78, 0.86, 0.88], density: 2100 },
  turquoise: { rgb: [0.1, 0.55, 0.52], density: 2700 },
  pearl: { rgb: [0.92, 0.9, 0.84], density: 2700 },
  "black-pearl": { rgb: [0.12, 0.13, 0.15], density: 2700 },
} as const satisfies Record<string, { rgb: V3; density: number }>;
export type StoneName = keyof typeof STONES;
export const STONE_NAMES = Object.keys(STONES) as StoneName[];

export const GRAMS = (volume_m3: number, density: number) => volume_m3 * density * 1000;
