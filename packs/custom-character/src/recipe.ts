// keel/character/custom: ONE fixed, hand-authored 1/1 character as KEEL codec data.
//
// A custom character is not generative: its recipe is authored once (characters/<slug>/spec.json), encoded once, and
// the same bytes are the token's on-chain data, the gallery resolver's input and the game's character. The recipe
// names everything the KEEL / SKYWAY character pipeline builds a person from, on top of one of the film's base rigs:
//
//   base      the base head and rig the face deforms ("him" / "her": SKYWAY's sculpted drivers)
//   face      keel.character.face@1: age + the face fields as population z-scores (sparse: only what differs from 0)
//   neck      keel.character@1 body.neck, z-scores (sparse)
//   skin      the tone (linear albedo) and marks
//   hair      keel.character@1 hair.style (the cut and its lengths) + hair.beard (the facial hair program)
//   look      keel.character.look@1: facial-hair pigment, brows, eyes, lips, eyewear, headwear
//   wardrobe  the top garment recipe (garment-recipes.ts TopRecipeId) and its colour / wear
//   prop      a signature held prop, gripped through the hand IK
//   idles     signature idles: picks (and weights) from the idle library
//   mint      the mint art: pose, expression, scene and camera
//
// Bytes: [format][codec bits]. Format 4 (pins.ts) stores only the pins: generator slot ids and values. Formats 1-3
// are frozen schemas that still decode (LEGACY_FORMATS), upgraded into the same view: old tokens never need re-minting.
import { array, constant, decodeRaw, encodeRaw, enumOf, fixed, int, named, string, struct, tuple, uint, withDefault } from "@keel-engine/codec/runtime";
import type { Infer } from "@keel-engine/codec/runtime";
import { FACE_FIELDS, NECK_FIELDS } from "@keel-engine/entity/character-face";
import { BEARDS, BEARD_TEXTURES, CUTS } from "@keel-engine/entity/character-hair";

// ------------------------------------------------------------------ vocabularies (append only: an index is a byte value)
export const BASES = ["him", "her"] as const;
export const TOPS = ["him-tee-crew", "him-tee-vneck", "him-tee-relaxed", "him-sweatshirt", "him-tank"] as const;
/** the tops format 4 can pin (format 1-3's TOPS frozen inside their schemas; append here) */
export const TOPS4 = [...TOPS, "a-shirt"] as const;
export const HEADWEAR = ["none", "cap", "beanie", "fez"] as const;
export const EYEWEAR = ["none", "him-round", "her-aviator"] as const;
export const PROPS = ["none", "knife"] as const;
export const PROP_VARIANTS = ["bread", "doner", "cleaver", "chef"] as const;
/** format 4's prop variants (formats 1-3 frozen on PROP_VARIANTS; append-only) */
export const PROP_VARIANTS4 = [...PROP_VARIANTS, "bread-wavy"] as const;
/** the idle library: KEEL's fidgets, then the signature ones (added to the idle layers as characters need them) */
/** The idle fidgets as formats 1-3 froze them (entity/idles IDLE_FIDGETS before the idle performer appended face, neck,
 *  smoke and regrip): the enum's order is part of the encoded recipe, so it is spelled out, never spread from a live list.
 *  New fidgets go after "shrug" in a new format. */
const IDLE_FIDGETS_V1 = ["hair", "glasses", "sleeve", "phone", "keys", "tap", "mirror"] as const;
export const IDLES = [...IDLE_FIDGETS_V1, "prop-flourish", "hat-adjust", "wipe-hands", "shrug"] as const;
export const MINT_POSES = ["stand", "prop-up"] as const;
/** format 4's mint poses (formats 1-3 frozen on MINT_POSES; append-only) */
export const MINT_POSES4 = [...MINT_POSES, "yell"] as const;
export const MINT_SCENES = ["studio", "kebab-shop"] as const;
export const MINT_CAMERAS = ["three-quarter", "front"] as const;
export const MINT_LIGHTS = ["studio", "shop-warm"] as const;

// ------------------------------------------------------------------ codec pieces
/** a z-score on a 0.05 grid, -3.2 .. 3.15 (7 bits) */
const z = fixed(-3.2, 3.15, 0.05);
/** a 0..1 dial in 1/32 steps (5 bits) */
const u5 = fixed(0, 1, 1 / 32);
/** a linear colour, stored as sqrt(linear) in 8 bits per channel (perceptually even) */
const rgb = tuple([uint(8), uint(8), uint(8)]);
/** metres 0 .. 0.6 in 0.5 mm (11 bits): hair and beard lengths */
const len = fixed(0, 0.6, 0.0005);

const V1_FIELDS = {
  kind: constant("keel.character.custom"),
  slug: string({ max: 32 }),
  name: string({ max: 48 }),
  base: enumOf(BASES, { capacity: 4 }),
  face: struct({
    age: uint(7),
    z: array(tuple([enumOf(FACE_FIELDS, { capacity: 64 }), z]), { max: 63 }),
    /** hooded / monolid are 0..1 amounts, not z-scores */
    hooded: withDefault(u5, 0),
    monolid: withDefault(u5, 0),
  }),
  neck: array(tuple([enumOf(NECK_FIELDS, { capacity: 16 }), z]), { max: 15 }),
  skin: struct({
    albedo: rgb,
    stubble: fixed(0, 2, 1 / 16), pores: fixed(0, 2, 1 / 16), ageSpots: u5, flush: u5, freckles: u5,
  }),
  hair: struct({
    cut: enumOf(CUTS, { capacity: 32 }),
    length: tuple([len, len, len, len]),
    recession: u5, density: fixed(0, 1.5, 1 / 32),
    beard: struct({
      kind: enumOf(BEARDS, { capacity: 32 }),
      length: tuple([len, len, len]),
      density: u5, sideburns: u5, cheekLine: u5, neckline: u5,
      texture: enumOf(BEARD_TEXTURES), coarse: u5,
    }),
  }),
  look: struct({
    /** facial hair: root melanin (eu, pheo), grey share, per-strand jitter; and the moustache's darker share */
    facial: struct({ eu: fixed(0, 4, 1 / 32), pheo: fixed(0, 2, 1 / 32), grey: u5, jitter: fixed(0, 0.6, 1 / 64), moustacheDark: u5 }),
    brows: rgb, iris: rgb, iris2: rgb, lip: rgb, lipGloss: fixed(0, 4, 1 / 8),
    eyewear: enumOf(EYEWEAR, { capacity: 16 }),
    headwear: struct({ kind: enumOf(HEADWEAR, { capacity: 16 }), colour: rgb, tilt: int(6), back: uint(5), height: u5 }),
  }),
  wardrobe: struct({ top: enumOf(TOPS, { capacity: 32 }), colour: rgb, wear: u5 }),
  prop: struct({ kind: enumOf(PROPS, { capacity: 16 }), variant: enumOf(PROP_VARIANTS, { capacity: 16 }), scale: fixed(0.5, 2, 1 / 32), handle: rgb, hand: enumOf(["right", "left"]) }),
  idles: array(tuple([enumOf(IDLES, { capacity: 64 }), fixed(0, 4, 1 / 8)]), { max: 7 }),
  mint: struct({
    pose: enumOf(MINT_POSES, { capacity: 16 }),
    scene: enumOf(MINT_SCENES, { capacity: 16 }),
    camera: enumOf(MINT_CAMERAS, { capacity: 8 }),
    light: enumOf(MINT_LIGHTS, { capacity: 8 }),
    /** the held expression: brows up, eyes wide, mouth open, smile (-1 .. 1) */
    expression: struct({ brows: fixed(-1, 1, 1 / 32), eyes: fixed(-1, 1, 1 / 32), mouthOpen: u5, smile: fixed(-1, 1, 1 / 32) }),
    /** head turn / tilt / nod in degrees */
    head: tuple([int(6), int(6), int(6)]),
  }),
};

/** Format 1 (frozen: its bytes must decode forever). */
export const CharacterRecipeV1 = named("keel/character/custom", struct(V1_FIELDS), { version: 1, doc: "A fixed, hand-authored 1/1 character: body, face, groom, look, wardrobe, signature prop and idles, mint pose and scene." });

/** Format 2's addition: the finer controls the likeness rounds needed (every future 1/1 uses them). */
const V2_DETAIL = struct({
  /** headwear proportions: the crown's height (m) and the top's radius over the rim's (a fez 0.95, a flower pot 0.7) */
  headwear: struct({ crown: fixed(0.04, 0.2, 0.0025), top: fixed(0.5, 1, 1 / 64) }),
  /** the beard by zone: grey share in the moustache, chin and cheeks; the cheek line's crispness (0 feathered .. 1 a
   *  trimmed edge) */
  beard: struct({ grey: tuple([u5, u5, u5]), edge: u5 }),
  /** the brows' fill (0 the renderer's default sparse hairs .. 2 a solid groomed brow) and the hairs' thickness */
  brows: struct({ density: fixed(0, 2, 1 / 32), hair: fixed(0.5, 2, 1 / 32) }),
});

/** Format 2 (frozen): format 1 plus `detail`. */
export const CharacterRecipeV2 = named("keel/character/custom", struct({
  ...V1_FIELDS,
  detail: V2_DETAIL,
}), { version: 2, doc: "A fixed, hand-authored 1/1 character (format 1 + headwear proportions, beard zones, brow density)." });

/** Format 3's extension keys (FROZEN with format 3: format 4 stores every control as a pin, pins.ts SLOTS). */
export const EXT_KEYS = [
  /** the skull (fractions of its own size): length front to back, breadth, height above the brows, the crown's
   *  roundness (0 the base's shape .. 1 the cranium pulled to a sphere) */
  "skullLength", "skullBreadth", "skullHeight", "crownRound",
  /** the held expression: a one-sided smile (+ the character's left corner, - the right), the upper lids raised
   *  (0 .. 1, wide-eyed), the brows' lift (m, past the face's own height) */
  "smirk", "lidRaise", "browLift",
  /** the brows' strand texture over their fill (0 .. 1) */
  "browHair",
  /** the neck's length change (m: the head pivot up + / down -) */
  "neckLength",
  /** a soft belly (m forward at the navel) */
  "belly",
  /** headwear: how deep the rim sits below the skull's top along its axis (m; 0 = the crown-derived default), and a
   *  diameter scale over the fitted rim (fraction) */
  "hatPerch", "hatDiameter",
  /** a male chest's slight soft fullness (0 .. 1) */
  "chestSoft",
] as const;
export type ExtKey = (typeof EXT_KEYS)[number];

/** Format 3: format 2 plus `ext`, a sparse list of named scalar controls (EXT_KEYS). */
export const CharacterRecipeV3 = named("keel/character/custom", struct({
  ...V1_FIELDS,
  detail: V2_DETAIL,
  ext: array(tuple([enumOf(EXT_KEYS, { capacity: 256 }), fixed(-2, 2, 1 / 512)]), { max: 63 }),
}), { version: 3, doc: "A fixed, hand-authored 1/1 character (format 2 + ext: named scalar controls, append-only keys)." });

export type CharacterRecipeV1Data = Infer<typeof CharacterRecipeV1>;
export type CharacterRecipeV2Data = Infer<typeof CharacterRecipeV2>;
export type CharacterRecipeV3Data = Infer<typeof CharacterRecipeV3>;

type V1 = CharacterRecipeV1Data;
type RGB8 = [number, number, number];
/**
 * The typed VIEW of a 1/1's pins (format 4 stores only the pins, pins.ts): every generator slot the character sets,
 * at the codec's grid, with the frozen defaults (pins.ts DEFAULT_RECIPE) where it sets nothing. The runtime reads this
 * view; it is never stored. Formats 1-3 decode into it (their `detail` and `ext` become the named slots below).
 */
export interface CharacterRecipe {
  readonly kind: "keel.character.custom";
  readonly slug: string;
  readonly name: string;
  readonly base: V1["base"];
  readonly face: V1["face"] & {
    /** the skull (fractions of its own size): length front to back, breadth, height above the brows, the crown's
     *  roundness (0 the base's shape .. 1 pulled to a sphere) */
    readonly skull: { readonly length: number; readonly breadth: number; readonly height: number; readonly round: number };
    /** the philtrum lengthened (m): the mouth and the chin carried down below the nose (0 the face's own) */
    readonly philtrum: number;
    /** the iris' diameter over the base's (1 the base's ~11.8 mm) */
    readonly iris: number;
    /** caricature: every face and neck z pin scaled away from the population's mean (1 = as pinned) */
    readonly caricature: number;
  };
  readonly neck: V1["neck"];
  readonly body: {
    /** the neck's length change (m: the head pivot up + / down -) */
    readonly neckLength: number;
    /** head-forward posture (m: the head and neck carried forward of the shoulders +, back -; 0 the base's own) */
    readonly neckForward: number;
    /** a soft belly (m forward at the navel) */
    readonly belly: number;
    /** a male chest's slight soft fullness (0 .. 1) */
    readonly chestSoft: number;
    /** broader shoulders (m per side: the joints, deltoid and trapezius' end out) */
    readonly shoulderWidth: number;
    /** longer arms (m, shoulder to wrist) */
    readonly armLength: number;
    /** arm muscle definition (0 .. 1: fuller, peaked deltoid, biceps, triceps, forearm) */
    readonly armMuscle: number;
  };
  readonly skin: V1["skin"] & {
    /** weathered skin (0 .. 1): drier and matte, the pores' relief, broken forehead lines, a sun-warm tone */
    readonly weathered: number;
  };
  readonly hair: V1["hair"];
  readonly look: Omit<V1["look"], "headwear"> & {
    readonly headwear: V1["look"]["headwear"] & {
      /** the crown's height (m) and the top's radius over the rim's */
      readonly crown: number; readonly top: number;
      /** how deep the rim sits below the skull's top along its axis (m; 0 = the crown-derived default), and a diameter
       *  scale over the fitted rim (fraction) */
      readonly perch: number; readonly diameter: number;
    };
    /** the beard by zone: grey share (moustache, chin, cheek) and the cheek line's crispness */
    readonly beardZones: { readonly grey: RGB8; readonly edge: number };
    /** the brows: fill (0 the renderer's sparse hairs .. 2 solid), hair thickness, strand texture over the fill */
    readonly browGroom: { readonly density: number; readonly hair: number; readonly strands: number };
  };
  readonly wardrobe: Omit<V1["wardrobe"], "top"> & {
    readonly top: (typeof TOPS4)[number];
    /** how close the top follows the body (0 the garment's own ease .. 1 a knit clinging at its minimum gap) */
    readonly cling: number;
    /** a U-scoop neckline's depth below the jugular notch (m; 0 the garment's own neckline) */
    readonly scoop: number;
  };
  readonly prop: Omit<V1["prop"], "variant"> & { readonly variant: (typeof PROP_VARIANTS4)[number] };
  readonly idles: V1["idles"];
  readonly mint: Omit<V1["mint"], "expression" | "pose"> & {
    readonly pose: (typeof MINT_POSES4)[number];
    readonly expression: V1["mint"]["expression"] & {
      /** a one-sided smile (+ the character's left corner), the upper lids raised (0 .. 1), the brows' lift (m) */
      readonly smirk: number; readonly lidRaise: number; readonly browLift: number;
      /** [appended, format 4] shared expression shapes (0 .. 1, 0 none): the brows lowered and drawn together (the
       *  corrugator), the brows raised high, the nose wrinkled, the mouth squared wide (a yell: the jaw dropped, the upper
       *  lip raised, the lower depressed), the lips rounded into an "O", and the teeth and mouth's interior shown */
      readonly browLower: number; readonly browRaise: number; readonly noseWrinkle: number; readonly mouthSquare: number; readonly mouthO: number; readonly teeth: number;
    };
  };
}

/** Format 3's ext control (0 when absent). */
const ext3 = (r: CharacterRecipeV3Data, k: ExtKey): number => r.ext.find(([key]) => key === k)?.[1] ?? 0;

/** Format 3 read as the view: `detail` and `ext` become their named slots. */
export function upgradeV3(r: CharacterRecipeV3Data): CharacterRecipe {
  const { detail: D, ext: _e, ...v1 } = r;
  const x = (k: ExtKey) => ext3(r, k);
  return {
    ...v1,
    skin: { ...v1.skin, weathered: 0 },
    face: { ...v1.face, skull: { length: x("skullLength"), breadth: x("skullBreadth"), height: x("skullHeight"), round: x("crownRound") }, philtrum: 0, iris: 1, caricature: 1 },
    body: { neckLength: x("neckLength"), neckForward: 0, belly: x("belly"), chestSoft: x("chestSoft"), shoulderWidth: 0, armLength: 0, armMuscle: 0 },
    look: {
      ...v1.look,
      headwear: { ...v1.look.headwear, crown: D.headwear.crown, top: D.headwear.top, perch: x("hatPerch"), diameter: x("hatDiameter") },
      beardZones: { grey: [...D.beard.grey] as RGB8, edge: D.beard.edge },
      browGroom: { density: D.brows.density, hair: D.brows.hair, strands: x("browHair") },
    },
    wardrobe: { ...v1.wardrobe, cling: 0, scoop: 0 },
    mint: { ...v1.mint, expression: { ...v1.mint.expression, smirk: x("smirk"), lidRaise: x("lidRaise"), browLift: x("browLift"), browLower: 0, browRaise: 0, noseWrinkle: 0, mouthSquare: 0, mouthO: 0, teeth: 0 } },
  };
}
/** Format 2 read as format 3 (no ext controls). */
export function upgradeV2(r: CharacterRecipeV2Data): CharacterRecipeV3Data {
  return { ...r, ext: [] };
}
/** Format 1 read as format 2: the detail its fields imply (the fez's crown from `height`, the moustache's darker share
 *  from `moustacheDark`, the renderer's default brows). */
export function upgradeV1(r: CharacterRecipeV1Data): CharacterRecipeV2Data {
  const g = r.look.facial.grey;
  const q = (v: number, step: number) => Math.round(v / step) * step;
  return {
    ...r,
    detail: {
      headwear: { crown: q(0.085 + 0.06 * r.look.headwear.height, 0.0025), top: q(0.8, 1 / 64) },
      beard: { grey: [q(g * (1 - r.look.facial.moustacheDark), 1 / 32), g, g], edge: 0.5 },
      brows: { density: 0, hair: 1 },
    },
  };
}

/** Format 3 bytes (frozen; the compatibility tests and any tool that must write the old format). */
export function encodeCharacterV3(r: CharacterRecipeV3Data): Uint8Array { return withFormat(3, encodeRaw(CharacterRecipeV3, r)); }
/** Format 2 bytes (frozen). */
export function encodeCharacterV2(r: CharacterRecipeV2Data): Uint8Array { return withFormat(2, encodeRaw(CharacterRecipeV2, r)); }
/** Format 1 bytes (frozen). */
export function encodeCharacterV1(r: CharacterRecipeV1Data): Uint8Array { return withFormat(1, encodeRaw(CharacterRecipeV1, r)); }
export function withFormat(format: number, body: Uint8Array): Uint8Array {
  const out = new Uint8Array(body.length + 1);
  out[0] = format;
  out.set(body, 1);
  return out;
}
/** Formats 1-3 (frozen) read as the view. Format 4 is pins.ts. */
export const LEGACY_FORMATS: Record<number, (b: Uint8Array) => CharacterRecipe> = {
  1: (b) => upgradeV3(upgradeV2(upgradeV1(decodeRaw(CharacterRecipeV1, b)))),
  2: (b) => upgradeV3(upgradeV2(decodeRaw(CharacterRecipeV2, b))),
  3: (b) => upgradeV3(decodeRaw(CharacterRecipeV3, b)),
};

// ------------------------------------------------------------------ colour + value helpers
export const toRgb8 = (c: readonly number[]): [number, number, number] => c.map((v) => Math.max(0, Math.min(255, Math.round(Math.sqrt(Math.max(0, v)) * 255)))) as [number, number, number];
export const fromRgb8 = (c: readonly number[]): [number, number, number] => c.map((v) => (v / 255) ** 2) as [number, number, number];
export const toHex = (b: Uint8Array) => Array.from(b, (x) => x.toString(16).padStart(2, "0")).join("");
export const fromHex = (h: string) => Uint8Array.from((h.replace(/^0x/, "").match(/../g) ?? []).map((x) => parseInt(x, 16)));
