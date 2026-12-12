// The MOUTH fields of a keel.character@1 recipe (`face.mouth.*`): teeth, occlusion, gums and tongue. Every field is
// explicit (a commission, a saved character) or seeded from its own stream, choiceStream(seed, "face.mouth.<field>"),
// so pinning one never moves another. Pure and deterministic: fixed-order arithmetic on stream draws, no time, no other
// RNG. The record is data only; mouth/arch.ts and mouth/teeth.ts turn it (plus the face's MouthMarks) into geometry.
// Priors are marked in PRIOR_NOTES: "S" from a published survey or table (the citation), "U" a planning estimate (amber).
import type { Stream, Weighted } from "@keel-engine/core";
import { publishedStream } from "../../species.ts";
import type { CharacterFace } from "../recipe.ts";

/** FDI tooth number: quadrant 1 upper right, 2 upper left, 3 lower left, 4 lower right; position 1 central .. 8 third molar */
export type Fdi = number;
export type ToothShape = "square" | "ovoid" | "tapered";
export const TOOTH_SHAPES: readonly ToothShape[] = ["square", "ovoid", "tapered"];
export type ToothMarkKind = "missing" | "gold" | "chipped" | "silver-crown";
export interface ToothMark { readonly tooth: Fdi; readonly kind: ToothMarkKind; /** chip size 0..1 (chipped only) */ readonly k?: number }
export type OcclusionClass = "I" | "II" | "III";

export interface CharacterMouth {
  readonly version: "keel.character.mouth@1";
  readonly teeth: {
    readonly shape: ToothShape;
    /** crown size against the population mean (fraction; 0 = mean) */
    readonly size: number;
    /** midline diastema between the upper centrals (m) */
    readonly spacing: number;
    /** generalised interdental gap (m, each contact) */
    readonly gaps: number;
    /** 0..1: rotations and labio-lingual offsets where the teeth do not fit the arch */
    readonly crowding: number;
    /** 0..1: incisal edges and cusps flattened, mamelons gone, crowns up to ~1 mm shorter */
    readonly wear: number;
    /** enamel shade, CIELAB L* and b* (yellowness) */
    readonly shadeL: number;
    readonly shadeB: number;
    readonly marks: readonly ToothMark[];
  };
  readonly occlusion: {
    /** horizontal overlap of the upper incisors over the lower (m; negative: reverse overjet) */
    readonly overjet: number;
    /** vertical overlap (m; negative: open bite) */
    readonly overbite: number;
    readonly cls: OcclusionClass;
  };
  readonly gums: {
    /** 0..1 gummy-smile tendency: how far a smile lifts the upper lip off the gum */
    readonly show: number;
    /** linear rgb, or null: derived from the skin (gumTone) */
    readonly tone: readonly [number, number, number] | null;
  };
  readonly tongue: { readonly size: number };
}

export const MOUTH_RANGES = {
  size: { lo: -0.15, hi: 0.15, sd: 0.06 },
  spacing: { lo: 0, hi: 0.0025 },
  gaps: { lo: 0, hi: 0.0006 },
  crowding: { lo: 0, hi: 1 },
  wear: { lo: 0, hi: 1 },
  shadeL: { lo: 58, hi: 90 },
  shadeB: { lo: 4, hi: 30 },
  overjet: { lo: -0.004, hi: 0.009 },
  overbite: { lo: -0.003, hi: 0.007 },
  show: { lo: 0, hi: 1 },
  tongueSize: { lo: -0.15, hi: 0.15 },
} as const;

/** Where each prior comes from (catalogue provenance; U = unverified planning estimate, shows amber). */
export const PRIOR_NOTES: Readonly<Record<string, string>> = {
  "teeth.shape": "U: a third each of square, ovoid, tapered central-incisor outlines (no population survey cited yet)",
  "teeth.size": "S (planned citation): mesiodistal crown width SD ~0.5 mm on ~8.5 mm upper centrals (dental anatomy tables)",
  "teeth.spacing": "U: ~10 % carry a midline diastema of 0.5-2 mm (prevalence varies widely between surveys)",
  "teeth.gaps": "U: ~8 % generalised spacing",
  "teeth.crowding": "U: skewed low; ~1 in 3 visibly crowded",
  "teeth.wear": "U: rises with age",
  "teeth.shade": "U (planned S): L* falls and b* rises with age (spectrophotometric shade surveys)",
  "teeth.marks": "U: rare gold / silver crowns, chips, a missing front tooth; third molars absent ~25 % per quadrant",
  "occlusion": "U (planned S): overjet and overbite ~2-3 mm normal; class II ~20 %, class III ~5 %",
  "gums.show": "U: a gummy smile in ~10 %, more common in women",
  "tongue.size": "U",
};

const S = (seed: unknown, field: string): Stream => publishedStream(seed, `face.mouth.${field}`);
const zOf = (r: Stream): number => (r.f() + r.f() + r.f() + r.f() - 2) * 1.7320508075688772;
const clamp = (v: number, lo: number, hi: number) => Math.min(hi, Math.max(lo, v));
const W = <T,>(e: readonly (readonly [T, number])[]): Weighted<T> => e;

export type MouthPins = {
  readonly teeth?: Partial<CharacterMouth["teeth"]>;
  readonly occlusion?: Partial<CharacterMouth["occlusion"]>;
  readonly gums?: Partial<CharacterMouth["gums"]>;
  readonly tongue?: Partial<CharacterMouth["tongue"]>;
};

/** A mouth from a seed (pins override field by field). The face's age tilts wear and shade; the frame tilts gums.show. */
export function mouthOf(seed: unknown, opts: { frame: "f" | "m"; face?: CharacterFace }, pins: MouthPins = {}): CharacterMouth {
  const age = opts.face?.age ?? 30, ageK = clamp((age - 20) / 50, 0, 1);
  const P = pins.teeth ?? {}, O = pins.occlusion ?? {}, G = pins.gums ?? {}, T = pins.tongue ?? {};
  const shape = P.shape ?? S(seed, "teeth.shape").weighted(W(TOOTH_SHAPES.map((s) => [s, 1] as const)));
  const size = P.size ?? clamp(zOf(S(seed, "teeth.size")) * MOUTH_RANGES.size.sd, MOUTH_RANGES.size.lo, MOUTH_RANGES.size.hi);
  let spacing = P.spacing;
  if (spacing === undefined) { const r = S(seed, "teeth.spacing"); spacing = r.f() < 0.1 ? 0.0005 + 0.0015 * r.f() : 0; }
  let gaps = P.gaps;
  if (gaps === undefined) { const r = S(seed, "teeth.gaps"); gaps = r.f() < 0.08 ? 0.0001 + 0.0004 * r.f() : 0; }
  let crowding = P.crowding;
  if (crowding === undefined) { const r = S(seed, "teeth.crowding"); const u = r.f(); crowding = u < 0.66 ? 0.15 * r.f() : 0.15 + 0.75 * r.f() * r.f(); }
  if (gaps > 0) crowding = Math.min(crowding, 0.1);   // (spaced teeth are not crowded)
  let wear = P.wear;
  if (wear === undefined) { const r = S(seed, "teeth.wear"); wear = clamp(0.05 + 0.6 * ageK + 0.15 * zOf(r), 0, 1); }
  const shr = S(seed, "teeth.shade");
  const shadeL = P.shadeL ?? clamp(80 - 9 * ageK + 3 * zOf(shr), MOUTH_RANGES.shadeL.lo, MOUTH_RANGES.shadeL.hi);
  const shadeB = P.shadeB ?? clamp(13 + 7 * ageK + 2.5 * zOf(shr), MOUTH_RANGES.shadeB.lo, MOUTH_RANGES.shadeB.hi);
  let marks = P.marks;
  if (marks === undefined) {
    const r = S(seed, "teeth.marks"), m: ToothMark[] = [];
    for (const q of [1, 2, 3, 4]) if (r.f() < 0.25) m.push({ tooth: q * 10 + 8, kind: "missing" });
    if (r.f() < 0.03) m.push({ tooth: r.pick([11, 21, 12, 22, 13, 23]), kind: "gold" });
    if (r.f() < 0.02) m.push({ tooth: r.pick([14, 24, 15, 25, 16, 26]), kind: r.f() < 0.5 ? "gold" : "silver-crown" });
    if (r.f() < 0.05) m.push({ tooth: r.pick([11, 21, 12, 22]), kind: "chipped", k: 0.3 + 0.7 * r.f() });
    if (r.f() < 0.015) m.push({ tooth: r.pick([12, 22, 14, 24, 32, 42]), kind: "missing" });
    // (one mark per tooth: the first drawn wins, so a later draw on a marked tooth is dropped)
    marks = m.filter((k, i) => m.findIndex((q) => q.tooth === k.tooth) === i);
  }
  const occR = S(seed, "occlusion");
  const cls = O.cls ?? occR.weighted(W([["I", 75], ["II", 20], ["III", 5]] as const));
  // (class III is either edge to edge, overjet and overbite ~0, or a true reverse overjet: the upper incisors behind the
  // lower, labial to labial at least the lower crown's thickness, ~-2.5 mm, with a positive overbite. A small reverse
  // overjet with a positive overbite cannot be built: the crowns would overlap)
  const edge = cls === "III" && occR.f() < 0.5;
  const ojMean = cls === "II" ? 0.0055 : cls === "III" ? (edge ? 0.0002 : -0.003) : 0.0025;
  const obMean = cls === "III" ? (edge ? 0 : 0.0015) : cls === "II" ? 0.0035 : 0.0025;
  const sdK = cls === "III" ? (edge ? 0.2 : 0.6) : 1;
  const overjet = O.overjet ?? clamp(ojMean + 0.0009 * sdK * zOf(occR), MOUTH_RANGES.overjet.lo, MOUTH_RANGES.overjet.hi);
  const overbite = O.overbite ?? clamp(obMean + 0.0009 * sdK * zOf(occR), MOUTH_RANGES.overbite.lo, MOUTH_RANGES.overbite.hi);
  // (a deep bite needs room for the lower incisors behind the upper: overjet >= minOverjet(overbite), else the crowns
  // would overlap; a seeded draw is lifted to it, an explicit pin that breaks it is a validation error)
  const overjetF = O.overjet !== undefined || cls === "III" ? overjet : Math.max(overjet, minOverjet(overbite));
  let show = G.show;
  if (show === undefined) { const r = S(seed, "gums.show"); show = r.f() < (opts.frame === "f" ? 0.12 : 0.07) ? 0.5 + 0.5 * r.f() : 0.25 * r.f(); }
  const tone = G.tone === undefined ? null : G.tone;
  const tsize = T.size ?? clamp(zOf(S(seed, "tongue.size")) * 0.05, MOUTH_RANGES.tongueSize.lo, MOUTH_RANGES.tongueSize.hi);
  return {
    version: "keel.character.mouth@1",
    teeth: { shape, size, spacing, gaps, crowding, wear, shadeL, shadeB, marks },
    occlusion: { overjet: overjetF, overbite, cls },
    gums: { show, tone },
    tongue: { size: tsize },
  };
}

// ---------------------------------------------------------------- saved mouths (Her and Him: clean, class I)
export const HER_MOUTH: CharacterMouth = {
  version: "keel.character.mouth@1",
  teeth: { shape: "ovoid", size: -0.02, spacing: 0, gaps: 0, crowding: 0.04, wear: 0.08, shadeL: 82, shadeB: 11, marks: [] },
  occlusion: { overjet: 0.0025, overbite: 0.0025, cls: "I" },
  gums: { show: 0.15, tone: null },
  tongue: { size: 0 },
};
export const HIM_MOUTH: CharacterMouth = {
  version: "keel.character.mouth@1",
  teeth: { shape: "square", size: 0.02, spacing: 0, gaps: 0, crowding: 0.08, wear: 0.22, shadeL: 78, shadeB: 14, marks: [] },
  occlusion: { overjet: 0.0028, overbite: 0.0027, cls: "I" },
  gums: { show: 0.05, tone: null },
  tongue: { size: 0.02 },
};

/** The smallest overjet (m) a positive overbite can be built with: the upper incisor's thickness at the depth the lower
 *  edge reaches behind it (U, measured on the crown model: ~1.2 mm + half the overbite). */
export function minOverjet(overbite: number): number { return overbite > 0 ? 0.0012 + 0.5 * overbite : 0; }

/** Validity rules the catalogue cannot see (Primitive.valid / allowed): class against overjet, marks well-formed. */
export function validateMouth(m: CharacterMouth): string[] {
  const out: string[] = [];
  const R = MOUTH_RANGES, t = m.teeth, o = m.occlusion;
  const chk = (name: string, v: number, r: { lo: number; hi: number }) => { if (!(v >= r.lo && v <= r.hi)) out.push(`${name} ${v} outside [${r.lo}, ${r.hi}]`); };
  chk("teeth.size", t.size, R.size); chk("teeth.spacing", t.spacing, R.spacing); chk("teeth.gaps", t.gaps, R.gaps);
  chk("teeth.crowding", t.crowding, R.crowding); chk("teeth.wear", t.wear, R.wear); chk("teeth.shadeL", t.shadeL, R.shadeL); chk("teeth.shadeB", t.shadeB, R.shadeB);
  chk("occlusion.overjet", o.overjet, R.overjet); chk("occlusion.overbite", o.overbite, R.overbite); chk("gums.show", m.gums.show, R.show); chk("tongue.size", m.tongue.size, R.tongueSize);
  if (o.cls === "III" && o.overjet > 0.001) out.push("occlusion: class III with a positive overjet over 1 mm");
  if (o.cls === "II" && o.overjet < 0.003) out.push("occlusion: class II with an overjet under 3 mm");
  if (o.cls !== "III" && o.overjet < minOverjet(o.overbite) - 0.0001) out.push(`occlusion: overjet ${(o.overjet * 1000).toFixed(2)} mm is too small for an overbite of ${(o.overbite * 1000).toFixed(2)} mm (needs >= ${(minOverjet(o.overbite) * 1000).toFixed(2)} mm: the lower incisors must fit behind the upper)`);
  const seen = new Set<string>();
  for (const k of t.marks) {
    const q = Math.floor(k.tooth / 10), p = k.tooth % 10;
    if (q < 1 || q > 4 || p < 1 || p > 8) out.push(`teeth.marks: ${k.tooth} is not an FDI permanent tooth`);
    const key = `${k.tooth}`;
    if (seen.has(key)) out.push(`teeth.marks: tooth ${k.tooth} marked twice`);
    seen.add(key);
  }
  return out;
}

/** Linear RGB of the enamel from CIELAB (L*, a* ~ 0.5, b*), D65. */
export function enamelRgb(m: CharacterMouth): [number, number, number] {
  const L = m.teeth.shadeL, a = 0.5, b = m.teeth.shadeB;
  const fy = (L + 16) / 116, fx = fy + a / 500, fz = fy - b / 200;
  const inv = (f: number) => (f ** 3 > 0.008856 ? f ** 3 : (f - 16 / 116) / 7.787);
  const X = 0.95047 * inv(fx), Y = inv(fy), Z = 1.08883 * inv(fz);
  const r = 3.2406 * X - 1.5372 * Y - 0.4986 * Z, g = -0.9689 * X + 1.8758 * Y + 0.0415 * Z, bl = 0.0557 * X - 0.204 * Y + 1.057 * Z;
  return [clamp(r, 0, 1), clamp(g, 0, 1), clamp(bl, 0, 1)];
}

/** The gum tone: an explicit pin, else coral pink darkened toward brown with the skin's melanin (gingival pigmentation
 *  is more common in darker skin). `melanin` 0..1 (character-face skin model; ~0.3 for an rgb-only saved skin). */
export function gumTone(m: CharacterMouth, melanin: number): [number, number, number] {
  if (m.gums.tone) return [m.gums.tone[0], m.gums.tone[1], m.gums.tone[2]];
  const pink: [number, number, number] = [0.52, 0.17, 0.17], brown: [number, number, number] = [0.22, 0.08, 0.06];
  const k = clamp((melanin - 0.25) / 0.6, 0, 1) * 0.7;
  return [pink[0] + (brown[0] - pink[0]) * k, pink[1] + (brown[1] - pink[1]) * k, pink[2] + (brown[2] - pink[2]) * k];
}
