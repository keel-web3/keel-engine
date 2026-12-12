// The FACE and SKIN fields of a keel.character@1 recipe. The face is the existing head (SKYWAY human.ts) with seeded,
// anatomically grounded variety on it: every field a smooth, bounded deformation keyed off the head's measured
// landmarks, in head-space units (anthro.ts). The skin is a tone on the Monk scale with an undertone (skin.ts) and its
// marks (freckles, moles, acne, scars, flush, vitiligo, pores, age spots, stubble shadow), all uniforms on the shader.
// Every field is explicit (a commission, a saved character) or seeded from its own stream, choiceStream(seed,
// "face.<field>") / "skin.<field>", so pinning one never moves another. Pure, deterministic: fixed-order arithmetic on
// 16-bit stream draws (normal draws are Irwin-Hall sums, no transcendental functions), no time, no other RNG.
import { fnv1a32 } from "@keel-engine/core";
import type { Stream, Weighted } from "@keel-engine/core";
import { publishedStream } from "../species.ts";
import { FACE_FIELDS, FIELD_RANGES, LINEAGES, PRIORS, type FaceField, type Lineage } from "./anthro.ts";
import { skinAlbedo, type RGB, type SkinToneSpec, type Undertone, UNDERTONES, melaninOfMonk } from "./skin.ts";

/** The base body's frame (BIBLE §2.1: a fit choice, never a gender label): which base head the face is built on. */
export type Frame = "f" | "m";
export type FaceShape = "oval" | "round" | "square" | "heart" | "long" | "diamond";
export const FACE_SHAPES: readonly FaceShape[] = ["oval", "round", "square", "heart", "long", "diamond"];

export type FaceVarRecord = Readonly<Record<FaceField, number>>;
export const ZERO_VAR: FaceVarRecord = Object.fromEntries(FACE_FIELDS.map((f) => [f, 0])) as unknown as FaceVarRecord;

export interface CharacterFace {
  readonly version: "keel.character.face@1";
  /** the population prior(s) the face was drawn around (null: a saved face, explicit) */
  readonly lineage: { readonly a: Lineage; readonly b: Lineage; readonly w: number } | null;
  readonly shape: FaceShape | null;
  /** adult age in years (age cues: nasolabial folds, tear trough, age spots) */
  readonly age: number;
  /** the deformation of the base head (anthro.ts units); all zero = the base's own face */
  readonly var: FaceVarRecord;
}

export interface Mole { readonly x: number; readonly y: number; readonly size: number; readonly dark: number; readonly raised: number }
export interface Scar { readonly x: number; readonly y: number; readonly angle: number; readonly length: number; readonly width: number }
export interface SkinMarks {
  /** freckles: density 0..1, over the nose and cheeks only or the whole face */
  readonly freckles: { readonly density: number; readonly spread: "nose-cheeks" | "face" };
  /** moles and beauty marks (head-space x, y on the face's front: the engine projects them onto the skin) */
  readonly moles: readonly Mole[];
  readonly acne: number;
  readonly scars: readonly Scar[];
  /** flush / rosacea 0..1 (the redness map lifted) */
  readonly flush: number;
  /** vitiligo coverage 0..1 and its pattern's offset */
  readonly vitiligo: number; readonly vitiligoSeed: number;
  /** pore / texture strength (1 = the shader's) */
  readonly pores: number;
  readonly ageSpots: number;
  /** stubble / facial hair shadow over the base's stubble zone (1 = the shader's; the base's own zone) */
  readonly stubble: number;
}

export type SkinTone = { readonly mode: "rgb"; readonly albedo: RGB } | { readonly mode: "model"; readonly spec: SkinToneSpec };
export interface CharacterSkin {
  readonly version: "keel.character.skin@1";
  readonly tone: SkinTone;
  readonly marks: SkinMarks;
}

export const NO_MARKS: SkinMarks = { freckles: { density: 0, spread: "nose-cheeks" }, moles: [], acne: 0, scars: [], flush: 0, vitiligo: 0, vitiligoSeed: 0, pores: 1, ageSpots: 0, stubble: 1 };

// ---------------------------------------------------------------- saved recipes (today's, exactly)
export const HER_FACE: CharacterFace = { version: "keel.character.face@1", lineage: null, shape: null, age: 27, var: ZERO_VAR };
export const HIM_FACE: CharacterFace = { version: "keel.character.face@1", lineage: null, shape: null, age: 34, var: ZERO_VAR };
/** her: fair and warm with light freckles (driver.ts characterSkin, freckle 1); him: warm medium-fair, stubble */
export const HER_SKIN: CharacterSkin = { version: "keel.character.skin@1", tone: { mode: "rgb", albedo: [0.52, 0.35, 0.25] }, marks: { ...NO_MARKS, freckles: { density: 1, spread: "nose-cheeks" } } };
export const HIM_SKIN: CharacterSkin = { version: "keel.character.skin@1", tone: { mode: "rgb", albedo: [0.42, 0.29, 0.21] }, marks: NO_MARKS };

export const albedoOf = (s: CharacterSkin): RGB => (s.tone.mode === "rgb" ? s.tone.albedo : skinAlbedo(s.tone.spec));

// ---------------------------------------------------------------- seeded draws
const W = <T,>(e: readonly (readonly [T, number])[]): Weighted<T> => e;
const S = (seed: unknown, field: string): Stream => publishedStream(seed, field);
/** A standard normal draw by Irwin-Hall (4 uniforms): pure arithmetic, bounded to +-3.46. */
const zOf = (r: Stream): number => (r.f() + r.f() + r.f() + r.f() - 2) * 1.7320508075688772;
const clampF = (f: FaceField, v: number) => Math.min(FIELD_RANGES[f].hi, Math.max(FIELD_RANGES[f].lo, v));

/** Face shapes: offsets in SD units. */
export const SHAPE_Z: Readonly<Record<FaceShape, Partial<Record<FaceField, number>>>> = {
  oval: {},
  round: { faceWidth: 1, jawWidth: 0.8, chinLength: -0.8, cheekFull: 1, chinWidth: 0.5, midface: -0.4 },
  square: { jawWidth: 1.6, chinWidth: 1, chinLength: 0.2, cheekFull: -0.2, cheekboneProm: 0.2 },
  heart: { faceWidth: 0.8, jawWidth: -1.2, chinWidth: -1, cheekboneProm: 0.6, foreheadSlope: 0.4 },
  long: { midface: 1.2, chinLength: 1, faceWidth: -0.8, jawWidth: -0.3 },
  diamond: { cheekboneProm: 1.2, faceWidth: 0.8, jawWidth: -0.8, chinWidth: -0.6, foreheadSlope: -0.4 },
};
const SHAPE_W: Weighted<FaceShape> = W([["oval", 30], ["round", 16], ["square", 16], ["heart", 14], ["long", 12], ["diamond", 12]]);
/** The collection's spread over the population priors ("variances galore": every region well represented). */
export const LINEAGE_W: Weighted<Lineage> = W(LINEAGES.map((l) => [l, 1] as const));

/** The distinctiveness budget: the root-sum-square of a face's own z-scores (seeded fields). Past it the seeded
 *  fields shrink toward the population mean: a real, attractive face, never a caricature. */
export const DISTINCT_MAX = 6;
/** The person's own spread over the population's SD (the owner: "variances galore"; bounded by DISTINCT_MAX). */
export const VARIETY_GAIN = 1.2;

export type FacePins = Partial<Omit<CharacterFace, "var" | "version">> & { readonly var?: Partial<Record<FaceField, number>> };
export type SkinPins = { readonly tone?: SkinTone; readonly marks?: Partial<SkinMarks> };

function seedLineage(seed: unknown): { a: Lineage; b: Lineage; w: number } {
  const r = S(seed, "face.lineage");
  const a = r.weighted(LINEAGE_W);
  // most people are a blend; ~45 % near one prior
  const mixed = r.f() < 0.55;
  const b = mixed ? r.weighted(LINEAGE_W) : a;
  return { a, b, w: mixed ? 0.25 + r.f() * 0.5 : 0 };
}
const blendZ = (L: { a: Lineage; b: Lineage; w: number }, f: FaceField) => (PRIORS[L.a].z[f] ?? 0) * (1 - L.w) + (PRIORS[L.b].z[f] ?? 0) * L.w;
const blendP = (L: { a: Lineage; b: Lineage; w: number }, k: "monolid" | "hooded" | "freckles") => PRIORS[L.a][k] * (1 - L.w) + PRIORS[L.b][k] * L.w;

/** A face from a seed: lineage prior, face shape, age, then every field from its own stream (pins override). */
export function faceOf(seed: unknown, opts: { frame: Frame }, pins: FacePins = {}): CharacterFace {
  const lineage = pins.lineage === undefined ? seedLineage(seed) : pins.lineage;
  const shape = pins.shape === undefined ? S(seed, "face.shape").weighted(SHAPE_W) : pins.shape;
  const ar = S(seed, "face.age");
  const age = pins.age ?? Math.round(19 + ar.f() * 26 + ar.f() * ar.f() * 22);
  const ageK = Math.min(1, Math.max(0, (age - 26) / 36));
  const z: Partial<Record<FaceField, number>> = {};
  for (const f of FACE_FIELDS) {
    if (f === "hooded" || f === "monolid" || f === "cleft" || f === "nasolabialDepth" || f === "underEye" || f === "cheekHollow") continue;
    const r = S(seed, `face.${f}`);
    z[f] = VARIETY_GAIN * zOf(r) + (lineage ? blendZ(lineage, f) : 0) + (shape ? SHAPE_Z[shape][f] ?? 0 : 0);
  }
  // age within the adult range: the lips thin a little, the brows thin, the tip droops a touch
  z.upperLip! -= 0.5 * ageK; z.lowerLip! -= 0.3 * ageK; z.browThick! -= 0.4 * ageK; z.tipRotation! -= 0.4 * ageK;
  if (opts.frame === "m") { z.lashLength! -= 0.3; z.browRidge! += 0.3; }
  // the distinctiveness budget over the continuous fields (the priors' offsets count: a strong prior plus a strong draw
  // is still bounded)
  let ss = 0; for (const f of Object.keys(z) as FaceField[]) ss += z[f]! * z[f]!;
  const k = Math.sqrt(ss) > DISTINCT_MAX ? DISTINCT_MAX / Math.sqrt(ss) : 1;
  const v: Record<string, number> = {};
  for (const f of Object.keys(z) as FaceField[]) v[f] = clampF(f, z[f]! * k * FIELD_RANGES[f].sd);
  // the lid's crease: monolid (the prior's prevalence) and lateral hooding (more with age)
  {
    const r = S(seed, "face.monolid");
    const p = lineage ? blendP(lineage, "monolid") : 0.02;
    v.monolid = r.f() < p ? 0.55 + 0.45 * r.f() : r.f() < 0.15 ? 0.2 * r.f() : 0;
    const h = S(seed, "face.hooded");
    const ph = (lineage ? blendP(lineage, "hooded") : 0.2) + 0.35 * ageK;
    v.hooded = h.f() < ph ? Math.min(1, 0.25 + 0.6 * h.f() + 0.3 * ageK) * (1 - 0.6 * v.monolid) : 0;
  }
  { const r = S(seed, "face.cleft"); v.cleft = r.f() < 0.08 ? 0.0005 + 0.0007 * r.f() : 0; }
  { const r = S(seed, "face.cheekHollow"); v.cheekHollow = clampF("cheekHollow", Math.max(0, zOf(r) * 0.00025 + 0.00015 + 0.0003 * ageK - 0.0002 * Math.max(0, z.cheekFull! * k))); }
  { const r = S(seed, "face.nasolabialDepth"); v.nasolabialDepth = clampF("nasolabialDepth", Math.max(0, 0.00055 * ageK + zOf(r) * 0.00008)); }
  { const r = S(seed, "face.underEye"); v.underEye = clampF("underEye", Math.max(0, 0.0003 * ageK + zOf(r) * 0.00006 + (lineage ? blendZ(lineage, "underEye") * 0.00008 : 0))); }
  const pv = pins.var ?? {};
  for (const f of FACE_FIELDS) if (pv[f] !== undefined) v[f] = clampF(f, pv[f]!);
  return { version: "keel.character.face@1", lineage, shape, age, var: v as unknown as FaceVarRecord };
}

// ---------------------------------------------------------------- skin
const MOLE_SITES: readonly (readonly [number, number, number, number, number])[] = [
  // [x, y, spread x, spread y, weight] (head space; the base's eyes at y 0.019, the mouth's corners ~ +-0.018, -0.04..-0.05)
  [0.04, -0.02, 0.012, 0.012, 5],    // cheek
  [0.016, -0.03, 0.005, 0.004, 3],   // above the lip (a beauty mark)
  [0.02, -0.065, 0.01, 0.008, 2],    // chin
  [0.05, -0.05, 0.01, 0.012, 2],     // jaw
  [0.025, 0.05, 0.02, 0.012, 2],     // forehead
  [0.042, 0.008, 0.006, 0.005, 2],   // beside the eye
  [0.012, -0.012, 0.004, 0.006, 1],  // the nose's side
  [0.035, -0.1, 0.02, 0.012, 2],     // neck
];

export function skinOf(seed: unknown, opts: { frame: Frame; face?: CharacterFace }, pins: SkinPins = {}): CharacterSkin {
  const L = opts.face?.lineage ?? seedLineage(seed);
  const age = opts.face?.age ?? 30, ageK = Math.min(1, Math.max(0, (age - 26) / 36));
  let tone: SkinTone;
  if (pins.tone) tone = pins.tone;
  else {
    const r = S(seed, "skin.tone");
    const pa = PRIORS[L.a].mst, pb = PRIORS[L.b].mst;
    const lo = pa[0] * (1 - L.w) + pb[0] * L.w, hi = pa[1] * (1 - L.w) + pb[1] * L.w;
    // (one in six anywhere on the scale: every tone well represented)
    const monk = r.f() < 0.17 ? 0.5 + 10 * r.f() : lo - 0.45 + (hi - lo + 0.9) * r.f();
    const uw = [0, 1, 2, 3].map((i) => PRIORS[L.a].undertone[i]! * (1 - L.w) + PRIORS[L.b].undertone[i]! * L.w);
    const undertone = r.weighted(W(UNDERTONES.map((u, i) => [u, uw[i]!] as const))) as Undertone;
    tone = { mode: "model", spec: { melanin: melaninOfMonk(monk), undertone, undertoneK: undertone === "neutral" ? 0 : 0.4 + 0.6 * r.f(), blood: (r.f() - 0.5) * 1.2, carotene: (r.f() - 0.5) * 1.0 } };
  }
  const m = tone.mode === "model" ? tone.spec.melanin : 0.3;
  const P = pins.marks ?? {};
  const fr = S(seed, "skin.freckles");
  const pf = blendP(L, "freckles") * (m < 0.35 ? 1.3 : 0.5) + 0.04;
  const freckles = P.freckles ?? (fr.f() < pf ? { density: 0.25 + 0.75 * fr.f(), spread: fr.f() < 0.7 ? "nose-cheeks" as const : "face" as const } : { density: 0, spread: "nose-cheeks" as const });
  const mr = S(seed, "skin.moles");
  const nM = mr.weighted(W([[0, 40], [1, 30], [2, 15], [3, 10], [4, 5]] as const));
  const moles: Mole[] = [];
  for (let i = 0; i < nM; i++) {
    const s = mr.weighted(W(MOLE_SITES.map((q, j) => [j, q[4]] as const)));
    const q = MOLE_SITES[s]!, side = mr.f() < 0.5 ? -1 : 1;
    moles.push({ x: side * Math.max(0.004, q[0] + (mr.f() - 0.5) * 2 * q[2]), y: q[1] + (mr.f() - 0.5) * 2 * q[3], size: 0.0007 + 0.0012 * mr.f() * mr.f(), dark: 0.45 + 0.55 * mr.f(), raised: mr.f() < 0.3 ? 0.5 + 0.5 * mr.f() : 0 });
  }
  const ar = S(seed, "skin.acne"); const acne = P.acne ?? (ar.f() < 0.14 * (1.2 - 0.6 * ageK) ? 0.2 + 0.8 * ar.f() : 0);
  const sr = S(seed, "skin.scars"); const scars: Scar[] = [];
  if (P.scars) scars.push(...P.scars); else if (sr.f() < 0.06) {
    const sites: readonly (readonly [number, number])[] = [[0.05, 0.0], [0.03, 0.045], [0.045, -0.04], [0.012, 0.035], [0.02, -0.07]];
    const q = sr.pick(sites), side = sr.f() < 0.5 ? -1 : 1;
    scars.push({ x: side * q[0], y: q[1] + (sr.f() - 0.5) * 0.01, angle: (sr.f() - 0.5) * 2.4, length: 0.006 + 0.018 * sr.f(), width: 0.0007 + 0.0008 * sr.f() });
  }
  const flr = S(seed, "skin.flush"); const flush = P.flush ?? (flr.f() < 0.1 * (m < 0.35 ? 1.6 : 0.5) ? 0.3 + 0.7 * flr.f() : 0);
  const vr = S(seed, "skin.vitiligo"); const vit = P.vitiligo ?? (vr.f() < 0.012 ? 0.15 + 0.45 * vr.f() : 0); const vitiligoSeed = P.vitiligoSeed ?? Math.floor(vr.f() * 997);
  const pr = S(seed, "skin.pores"); const pores = P.pores ?? Math.min(1.6, Math.max(0.5, 1 + zOf(pr) * 0.2 + 0.2 * ageK));
  const asr = S(seed, "skin.ageSpots"); const ageSpots = P.ageSpots ?? (ageK > 0.4 && asr.f() < 0.6 * (m < 0.5 ? 1 : 0.4) ? (ageK - 0.3) * (0.5 + 0.5 * asr.f()) : 0);
  const str = S(seed, "skin.stubble"); const stubble = P.stubble ?? (opts.frame === "m" ? 0.35 + 0.65 * str.f() : 0);
  return { version: "keel.character.skin@1", tone, marks: { freckles, moles: P.moles ?? moles, acne, scars, flush, vitiligo: vit, vitiligoSeed, pores, ageSpots, stubble } };
}

// ---------------------------------------------------------------- stage keys
const h8 = (v: unknown): string => fnv1a32(JSON.stringify(v)).toString(16).padStart(8, "0");
/** Each stage hashes only the fields it reads: a tone or a mark never rebuilds the head; a shape change never the body. */
export function faceStages(face: CharacterFace, skin: CharacterSkin, frame: Frame): { "face.shape": string; "skin.tone": string; "skin.marks": string } {
  return { "face.shape": h8([frame, FACE_FIELDS.map((f) => face.var[f])]), "skin.tone": h8(skin.tone), "skin.marks": h8(skin.marks) };
}

/** Each field's z-score against its population SD (the commission's and the validator's common unit). */
export const zScore = (f: FaceField, v: number): number => v / FIELD_RANGES[f].sd;
export { FACE_FIELDS };
