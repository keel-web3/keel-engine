// The portrait commission's FACE and SKIN vocabulary: the words a commission agent maps a photo or a description onto.
// Every word resolves to the same fields the seeded faces use, in SD units of each field (anthro.ts); a measured value
// (head-space units) or a z-score is accepted for any field. Unset fields stay seeded.
import { FIELD_RANGES, type FaceField } from "./anthro.ts";
import type { FacePins, FaceShape, Mole, SkinMarks, SkinPins, Scar } from "./recipe.ts";
import { TONE_NAMES, melaninOfMonk, toneOfColour, type RGB, type Undertone } from "./skin.ts";

type Z = Partial<Record<FaceField, number>>;
/** Feature words -> z-scores (and the 0..1 fields as values). */
export const FEATURE_WORDS: Readonly<Record<string, Readonly<Record<string, Z>>>> = {
  eyes: {
    "almond": {}, "round": { eyeSize: 1.2, creaseHeight: 0.8 }, "big": { eyeSize: 1.8 }, "small": { eyeSize: -1.6 },
    "hooded": { hooded: 0.8 }, "monolid": { monolid: 1, creaseHeight: -1 }, "deep-set": { eyeDepth: 2, browRidge: 1 }, "prominent": { eyeDepth: -1.8 },
    "wide-set": { eyeSpacing: 1.8 }, "close-set": { eyeSpacing: -1.8 }, "upturned": { canthalTilt: 1.8 }, "downturned": { canthalTilt: -1.8 },
  },
  nose: {
    "straight": { dorsum: 0 }, "roman": { dorsum: 2, noseBridge: 1.5, tipProjection: 0.6 }, "aquiline": { dorsum: 2.2, tipRotation: -1.6, noseBridge: 1.2 },
    "button": { tipProjection: -1, tipRotation: 1.5, tipWidth: 1, noseBridge: -0.6, noseWidth: -0.5 }, "snub": { dorsum: -1.6, tipRotation: 2.1 },
    "upturned": { tipRotation: 2 }, "drooping": { tipRotation: -2 }, "wide": { alarWidth: 2, noseWidth: 1, nostrilFlare: 1 }, "narrow": { alarWidth: -1.6, noseWidth: -1.4, tipWidth: -1 },
    "flat-bridge": { noseBridge: -2.2 }, "high-bridge": { noseBridge: 2 }, "bulbous-tip": { tipWidth: 2, tipProjection: 0.5 }, "nubian": { alarWidth: 1.6, noseBridge: 0.6, tipProjection: 0.5, nostrilFlare: 0.8 },
    "long": { tipRotation: -1, midface: 1.2 }, "short": { tipRotation: 1, midface: -1.2 },
  },
  lips: { "full": { upperLip: 1.8, lowerLip: 1.8 }, "thin": { upperLip: -1.8, lowerLip: -1.4 }, "full-lower": { lowerLip: 2 }, "wide": { mouthWidth: 1.8 }, "small": { mouthWidth: -1.8 }, "defined-bow": { cupidBow: 2 }, "flat-bow": { cupidBow: -2 } },
  jaw: { "square": { jawWidth: 2, chinWidth: 1.2 }, "soft": { jawWidth: -1, chinWidth: -0.6 }, "strong-chin": { chinProjection: 2, chinWidth: 0.8 }, "receding-chin": { chinProjection: -2 }, "long-chin": { chinLength: 2 }, "short-chin": { chinLength: -1.8 }, "pointed-chin": { chinWidth: -2 } },
  cheeks: { "high-cheekbones": { cheekboneHeight: 1.8, cheekboneProm: 1.6 }, "low-cheekbones": { cheekboneHeight: -1.8 }, "hollow": { cheekHollow: 2.2, cheekFull: -1 }, "full": { cheekFull: 2 }, "wide": { faceWidth: 1.8 } },
  brows: { "straight": { browArch: -2 }, "arched": { browArch: 2 }, "thick": { browThick: 2 }, "thin": { browThick: -2 }, "high": { browHeight: 2 }, "low": { browHeight: -2 }, "heavy-brow-ridge": { browRidge: 2 } },
  lashes: { "long": { lashLength: 2 }, "short": { lashLength: -2 }, "curled": { lashCurl: 2 }, "straight": { lashCurl: -2 }, "full": { lashDensity: 2 }, "sparse": { lashDensity: -2 } },
  ears: { "big": { earSize: 2 }, "small": { earSize: -2 }, "protruding": { earProtrusion: 3 }, "flat": { earProtrusion: -1.5 } },
  forehead: { "sloped": { foreheadSlope: -2 }, "full": { foreheadSlope: 2 } },
};

export type MoleSite = "left-cheek" | "right-cheek" | "above-lip-left" | "above-lip-right" | "chin" | "left-jaw" | "right-jaw" | "forehead" | "beside-left-eye" | "beside-right-eye" | "neck";
const SITES: Readonly<Record<MoleSite, readonly [number, number]>> = {
  "left-cheek": [0.04, -0.02], "right-cheek": [-0.04, -0.02], "above-lip-left": [0.016, -0.03], "above-lip-right": [-0.016, -0.03], "chin": [0.008, -0.068],
  "left-jaw": [0.052, -0.05], "right-jaw": [-0.052, -0.05], "forehead": [0.02, 0.055], "beside-left-eye": [0.044, 0.008], "beside-right-eye": [-0.044, 0.008], "neck": [0.03, -0.1],
};

export interface CommissionFace {
  shape?: FaceShape;
  age?: number;
  /** feature words per region, e.g. { nose: ["roman"], eyes: ["hooded", "wide-set"] } */
  features?: { [K in keyof typeof FEATURE_WORDS]?: string[] };
  /** any field as a z-score (population SDs) */
  z?: Z;
  /** any field measured (head-space units) */
  measured?: Z;
}
export interface CommissionSkin {
  /** a named tone, a Monk scale number (1..10) or the measured linear colour of lit cheek skin */
  tone?: keyof typeof TONE_NAMES | number | RGB;
  undertone?: Undertone;
  freckles?: "none" | "light" | "heavy" | { density: number; spread: "nose-cheeks" | "face" };
  moles?: { at: MoleSite | [number, number]; size?: number; raised?: boolean }[];
  acne?: number; scars?: { at: MoleSite | [number, number]; angle?: number; length?: number }[];
  flush?: number; vitiligo?: number; pores?: number; ageSpots?: number; stubble?: number;
}

/** A commission's face words -> FacePins (the words' z-scores summed per field, then to head-space units). */
export function commissionFacePins(c: CommissionFace): FacePins {
  const z: Z = { ...(c.z ?? {}) };
  for (const [region, words] of Object.entries(c.features ?? {})) for (const w of words ?? []) {
    const add = FEATURE_WORDS[region]?.[w];
    if (!add) throw new Error(`commission: unknown ${region} word "${w}"`);
    for (const [f, v] of Object.entries(add) as [FaceField, number][]) z[f] = (z[f] ?? 0) + v;
  }
  const v: Z = {};
  for (const [f, zz] of Object.entries(z) as [FaceField, number][]) v[f] = f === "hooded" || f === "monolid" ? Math.min(1, zz) : zz * FIELD_RANGES[f].sd;
  for (const [f, m] of Object.entries(c.measured ?? {}) as [FaceField, number][]) v[f] = m;
  return { ...(c.shape ? { shape: c.shape } : {}), ...(c.age !== undefined ? { age: c.age } : {}), var: v };
}

export function commissionSkinPins(c: CommissionSkin): SkinPins {
  const pins: { tone?: NonNullable<SkinPins["tone"]>; marks?: Partial<SkinMarks> } = {};
  if (c.tone !== undefined) {
    if (Array.isArray(c.tone)) { const t = toneOfColour(c.tone as RGB); pins.tone = { mode: "model", spec: c.undertone ? { ...t, undertone: c.undertone, undertoneK: 0.8 } : t }; }
    else { const monk = typeof c.tone === "number" ? c.tone : TONE_NAMES[c.tone as string]!; const u = c.undertone ?? (c.tone === "olive-medium" ? "olive" : "neutral"); pins.tone = { mode: "model", spec: { melanin: melaninOfMonk(monk), undertone: u, undertoneK: u === "neutral" ? 0 : 0.8, blood: 0, carotene: 0 } }; }
  }
  const m: { -readonly [K in keyof SkinMarks]?: SkinMarks[K] } = {};
  if (c.freckles) m.freckles = c.freckles === "none" ? { density: 0, spread: "nose-cheeks" } : c.freckles === "light" ? { density: 0.45, spread: "nose-cheeks" } : c.freckles === "heavy" ? { density: 1, spread: "face" } : c.freckles;
  const at = (a: MoleSite | [number, number]) => (Array.isArray(a) ? a : SITES[a]);
  if (c.moles) m.moles = c.moles.map((q): Mole => { const [x, y] = at(q.at); return { x, y, size: q.size ?? 0.0012, dark: 0.85, raised: q.raised ? 0.8 : 0 }; });
  if (c.scars) m.scars = c.scars.map((q): Scar => { const [x, y] = at(q.at); return { x, y, angle: q.angle ?? 0.4, length: q.length ?? 0.015, width: 0.0011 }; });
  for (const k of ["acne", "flush", "vitiligo", "pores", "ageSpots", "stubble"] as const) if (c[k] !== undefined) m[k] = c[k]!;
  if (Object.keys(m).length) pins.marks = m;
  return pins;
}
