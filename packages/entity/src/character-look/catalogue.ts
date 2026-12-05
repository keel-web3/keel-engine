// [look-variety] The LOOK generator's entries for the shared character catalogue (pairing/character/SYSTEM.md §7: primitives,
// recipes, characters under one taxonomy). Built from the live tables, so it cannot drift from what lookOf seeds. The draft
// shape until the catalogue's own schema / API lands (recipe architect); then this is the registration payload.
import { EYE_COLOURS, CONTACT_COLOURS } from "./iris.ts";
import { NATURAL_SHADES, DYE_COLOURS, PLACEMENTS, NEON_DYES } from "./pigment.ts";
import { NAIL_SHAPES, NAIL_LENGTHS, SHAPE_MIN_LENGTH } from "./nails.ts";
import { POLISH_KINDS, POLISH_COLOURS } from "./polish.ts";
import { EYEWEAR_SHAPES, FRAME_FINISHES, LENSES } from "./eyewear.ts";
import { CHAIN_GAUGES, CHAIN_TYPES, NECKLACE_LENGTHS, NECKLACE_METALS, PENDANT_KINDS, lengthName } from "./necklace.ts";
import { BEARD_RELATIONS, HEADWEAR_KINDS, lookOf, type CharacterLook } from "./recipe.ts";

export interface CataloguePrimitive {
  readonly id: string;
  readonly type: "number" | "enum" | "rgb" | "bool";
  readonly description: string;
  readonly range?: readonly [number, number];
  readonly unit?: string;
  readonly values?: readonly string[];
}
export interface CatalogueRecipe {
  readonly id: string;
  readonly description: string;
  /** the primitives this recipe sets (its defaults) */
  readonly sets: Readonly<Record<string, unknown>>;
  /** measured share of seeded characters wearing it (token ids 0..n-1, per frame); absent: commission-only */
  readonly rarity?: { readonly f?: number; readonly m?: number };
}
export interface CatalogueCategory {
  readonly id: string;
  readonly owner: "look-variety";
  readonly description: string;
  /** what a portrait reader looks for to pick a recipe here */
  readonly features: string;
  readonly primitives: readonly CataloguePrimitive[];
  readonly recipes: readonly CatalogueRecipe[];
}

const names = (o: object) => Object.keys(o);

/** Measured rarity: the share of token ids 0..n-1 (per frame) whose seeded look falls in each recipe. */
function measure(n: number, key: (l: CharacterLook) => string[]): Map<string, { f: number; m: number }> {
  const out = new Map<string, { f: number; m: number }>();
  for (const frame of ["f", "m"] as const) for (let id = 0; id < n; id++) {
    for (const k of key(lookOf(id, { frame }))) {
      const e = out.get(k) ?? { f: 0, m: 0 };
      e[frame] += 1 / n;
      out.set(k, e);
    }
  }
  return out;
}
const r3 = (v: number | undefined) => (v === undefined ? undefined : Math.round(v * 1000) / 1000);

/** The LOOK categories (hair colour and dye, facial-hair colour, eyes, nails and polish, eyewear, make-up, headwear). */
export function lookCatalogue(n = 3000): readonly CatalogueCategory[] {
  const rar = measure(n, (l) => {
    const h = l.hair, ks: string[] = [];
    if (h.colour.mode === "pigment" && h.colour.shade) ks.push(`look.hair.shade/${h.colour.shade}`);
    if (h.dye) {
      ks.push(`look.hair.dye.placement/${h.dye.placement}`);
      const dn = Object.entries(DYE_COLOURS).find(([, c]) => c.every((v, i) => Math.abs(v - h.dye!.colour[i]!) < 1e-6))?.[0];
      ks.push(dn ? `look.hair.dye.colour/${dn}` : "look.hair.dye.colour/natural-shade");
    } else ks.push("look.hair.dye/none");
    ks.push(`look.nails.shape/${l.hands.nails.shape}`, `look.nails.polish/${l.hands.polish.kind}`);
    ks.push(l.eyewear ? `look.eyewear.shape/${l.eyewear.shape}` : "look.eyewear/none");
    ks.push(`look.headwear/${l.headwear?.kind ?? "none"}`);
    const nk = l.necklace;
    if (!nk) ks.push("accessories.necklace/none");
    else ks.push(`accessories.necklace.length/${lengthName(nk.length)}`, `accessories.necklace.chain/${nk.chain}`, `accessories.necklace.pendant/${nk.pendant.kind}`);
    ks.push(l.makeup.liner > 0 ? "look.makeup/liner" : l.makeup.lip ? "look.makeup/lip" : "look.makeup/none");
    return ks;
  });
  const R = (id: string) => { const e = rar.get(id); return e ? { f: r3(e.f), m: r3(e.m) } : undefined; };
  const rec = (id: string, description: string, sets: Record<string, unknown>): CatalogueRecipe => {
    const rarity = R(id);
    return rarity ? { id, description, sets, rarity } : { id, description, sets };
  };
  return [
    {
      id: "look.hair.colour", owner: "look-variety",
      description: "Natural scalp-hair colour from melanin (eumelanin / pheomelanin, Chiang-style absorption), greying and sun lightening.",
      features: "Overall hue and depth of the hair in neutral light; how much grey; lighter sun-bleached lengths.",
      primitives: [
        { id: "hair.pigment.eu", type: "number", range: [0, 9], description: "eumelanin concentration (black-brown)" },
        { id: "hair.pigment.pheo", type: "number", range: [0, 1], description: "pheomelanin concentration (red-yellow)" },
        { id: "hair.pigment.grey", type: "number", range: [0, 1], description: "share of unpigmented strands" },
        { id: "hair.pigment.sun", type: "number", range: [0, 1], description: "sun lightening toward the tips" },
        { id: "hair.pigment.jitter", type: "number", range: [0, 0.4], description: "per-strand melanin spread" },
      ],
      recipes: names(NATURAL_SHADES).map((s) => rec(`look.hair.shade/${s}`, `natural ${s.replace(/-/g, " ")}`, { "hair.pigment.eu": (NATURAL_SHADES as any)[s].eu, "hair.pigment.pheo": (NATURAL_SHADES as any)[s].pheo })),
    },
    {
      id: "look.hair.dye", owner: "look-variety",
      description: "Dye over the natural colour: a lift (bleach), a deposit colour, a placement mask, fade and regrowth; shaded per strand along the length.",
      features: "A colour that no melanin makes (pink, blue, green ...) or a natural shade that disagrees with the roots; where it sits (all over, streaks, ends, face-framing, a split).",
      primitives: [
        { id: "hair.dye.colour", type: "rgb", description: "deposit colour (linear)" },
        { id: "hair.dye.colour2", type: "rgb", description: "second colour (two-tone / peekaboo)" },
        { id: "hair.dye.lift", type: "number", range: [0, 1], description: "bleach before the deposit" },
        { id: "hair.dye.deposit", type: "number", range: [0, 1], description: "deposit strength" },
        { id: "hair.dye.fade", type: "number", range: [0, 1], description: "wash-out toward the tips" },
        { id: "hair.dye.regrowth", type: "number", range: [0, 0.05], unit: "m", description: "natural roots grown out" },
        { id: "hair.dye.placement", type: "enum", values: PLACEMENTS, description: "where the dye sits" },
        { id: "hair.dye.params", type: "number", description: "placement amount, softness, value, seed (0..1 each)" },
      ],
      recipes: [
        rec("look.hair.dye/none", "undyed", {}),
        ...PLACEMENTS.map((p) => rec(`look.hair.dye.placement/${p}`, `dye placement: ${p}`, { "hair.dye.placement": p })),
        ...names(DYE_COLOURS).map((c) => rec(`look.hair.dye.colour/${c}`, `${NEON_DYES.includes(c as any) ? "neon " : ""}${c.replace(/-/g, " ")} dye`, { "hair.dye.colour": (DYE_COLOURS as any)[c] })),
        rec("look.hair.dye.colour/natural-shade", "a natural shade dyed over the natural colour", {}),
      ],
    },
    {
      id: "look.facial-hair.colour", owner: "look-variety",
      description: "Beard / stubble colour against the scalp hair (shape and density: the hair engineer's facial-hair category).",
      features: "Beard same as the hair, darker, salted with grey, or dyed with it.",
      primitives: [{ id: "hair.facial.relation", type: "enum", values: BEARD_RELATIONS, description: "how the beard's pigment relates to the scalp's" }],
      recipes: BEARD_RELATIONS.map((b) => rec(`look.facial-hair.colour/${b}`, `beard ${b}`, { "hair.facial.relation": b })),
    },
    {
      id: "look.eyes", owner: "look-variety",
      description: "Iris colour from stromal melanin and structure; heterochromia (sector / complete); coloured contacts.",
      features: "Iris hue in neutral light; two different eyes or a sector; an unnatural lens.",
      primitives: [
        { id: "eyes.iris", type: "enum", values: names(EYE_COLOURS), description: "iris colour family" },
        { id: "eyes.heterochromia", type: "enum", values: ["none", "sector", "complete"], description: "heterochromia" },
        { id: "eyes.contacts", type: "enum", values: ["none", ...names(CONTACT_COLOURS)], description: "coloured contact lens" },
      ],
      recipes: names(EYE_COLOURS).map((e) => rec(`look.eyes.iris/${e}`, `${e.replace(/-/g, " ")} eyes`, { "eyes.iris": e })),
    },
    {
      id: "look.nails", owner: "look-variety",
      description: "Fingernail plates from the finger's anatomy (plate ~75-80 % of the fingertip, bed ~half the distal phalanx); the style sets only the free edge; shared polish (fingers and toes).",
      features: "Free-edge length and outline; polish finish and colour; chips.",
      primitives: [
        { id: "hands.nails.shape", type: "enum", values: NAIL_SHAPES, description: "free-edge outline" },
        { id: "hands.nails.length", type: "number", range: [0.0002, 0.0105], unit: "m", description: "free edge past the fingertip (mean finger)" },
        { id: "hands.polish.kind", type: "enum", values: POLISH_KINDS, description: "finish" },
        { id: "hands.polish.colour", type: "rgb", description: "lacquer colour (linear)" },
        { id: "hands.polish.chip", type: "number", range: [0, 1], description: "chipped / grown out" },
        { id: "toePolish", type: "enum", values: ["match", "own"], description: "toenails match the fingers or carry their own" },
      ],
      recipes: [
        ...NAIL_SHAPES.map((s) => rec(`look.nails.shape/${s}`, `${s} nails`, { "hands.nails.shape": s, "hands.nails.length": Math.max(SHAPE_MIN_LENGTH[s], NAIL_LENGTHS.short) })),
        ...names(NAIL_LENGTHS).map((l) => rec(`look.nails.length/${l}`, `${l} nails`, { "hands.nails.length": (NAIL_LENGTHS as any)[l] })),
        ...POLISH_KINDS.map((k) => rec(`look.nails.polish/${k}`, `${k} polish`, { "hands.polish.kind": k })),
        ...names(POLISH_COLOURS).map((c) => rec(`look.nails.colour/${c}`, `${c.replace(/-/g, " ")} polish`, { "hands.polish.colour": (POLISH_COLOURS as any)[c] })),
      ],
    },
    {
      id: "accessories.eyewear", owner: "look-variety",
      description: "Glasses fitted through the face landmarks: outline shape, rim / bridge / temple style, frame finish, lens tint / gradient / mirror.",
      features: "Glasses or not; outline (aviator, round, cat-eye ...); frame colour and material; clear or sun lens.",
      primitives: [
        { id: "eyewear.shape", type: "enum", values: EYEWEAR_SHAPES, description: "outline shape" },
        { id: "eyewear.frame", type: "enum", values: names(FRAME_FINISHES), description: "frame finish" },
        { id: "eyewear.lens", type: "enum", values: names(LENSES), description: "lens" },
        { id: "eyewear.sizeK", type: "number", range: [0.9, 1.12], description: "size against the face" },
      ],
      recipes: [rec("look.eyewear/none", "no glasses", {}), ...EYEWEAR_SHAPES.map((s) => rec(`look.eyewear.shape/${s}`, `${s} glasses`, { "eyewear.shape": s }))],
    },
    {
      id: "accessories.necklace", owner: "look-variety",
      description: "A chain simulated onto the wearer: its length (the jeweller's named lengths are ranges of one primitive), chain type and gauge, metal, pendant; where it rests comes from the chain sim against the outer shell (skin, collar), never authored.",
      features: "Necklace or not; how low it sits (choker on the neck, princess at the collarbones, matinee on the chest, opera below); chain thickness and type; pendant.",
      primitives: [
        { id: "necklace.length", type: "number", range: [NECKLACE_LENGTHS.collar[0], NECKLACE_LENGTHS.opera[1]], unit: "m", description: "the loop's full length" },
        { id: "necklace.chain", type: "enum", values: CHAIN_TYPES, description: "chain type" },
        { id: "necklace.gauge", type: "number", range: [CHAIN_GAUGES.fine, CHAIN_GAUGES.heavy], unit: "m", description: "chain width" },
        { id: "necklace.metal", type: "enum", values: names(NECKLACE_METALS), description: "metal" },
        { id: "necklace.pendant.kind", type: "enum", values: PENDANT_KINDS, description: "pendant" },
        { id: "necklace.pendant.size", type: "number", range: [0, 0.035], unit: "m", description: "pendant's largest dimension" },
        { id: "necklace.pendant.mass", type: "number", range: [0, 12], unit: "g", description: "pendant mass (pulls the front's V)" },
      ],
      recipes: [
        rec("accessories.necklace/none", "no necklace", {}),
        ...names(NECKLACE_LENGTHS).map((l) => { const [a, b] = (NECKLACE_LENGTHS as any)[l]; return rec(`accessories.necklace.length/${l}`, `${l} necklace (${Math.round(a * 100)}-${Math.round(b * 100)} cm)`, { "necklace.length": +((a + b) / 2).toFixed(3) }); }),
        ...CHAIN_TYPES.map((c) => rec(`accessories.necklace.chain/${c}`, `${c} chain`, { "necklace.chain": c })),
        ...PENDANT_KINDS.map((k) => rec(`accessories.necklace.pendant/${k}`, k === "none" ? "plain chain" : `${k} pendant`, { "necklace.pendant.kind": k })),
      ],
    },
    {
      id: "look.makeup", owner: "look-variety",
      description: "Lip colour and gloss; eyeliner on the lash line and lid shadow on the lid masks (the masks ride the face engineer's lids).",
      features: "Lipstick colour; liner; lid colour.",
      primitives: [
        { id: "makeup.lip", type: "rgb", description: "lip colour (none: natural)" },
        { id: "makeup.lipGloss", type: "number", range: [0.2, 4], description: "gloss" },
        { id: "makeup.liner", type: "number", range: [0, 1], description: "eyeliner strength" },
        { id: "makeup.shadow", type: "number", range: [0, 1], description: "lid shadow strength" },
        { id: "makeup.shadowColour", type: "rgb", description: "lid colour" },
        { id: "makeup.linerColour", type: "rgb", description: "liner colour" },
      ],
      recipes: [rec("look.makeup/none", "no make-up", {}), rec("look.makeup/lip", "lip colour only", {}), rec("look.makeup/liner", "liner and lid shadow", {})],
    },
    {
      id: "accessories.headwear", owner: "look-variety",
      description: "Head covering (his today: her simulated ponytail can't go under a hat yet). Hair compression under it: the hair engineer.",
      features: "Cap, knit beanie or bare head; its colour.",
      primitives: [{ id: "headwear.kind", type: "enum", values: HEADWEAR_KINDS, description: "head covering" }, { id: "headwear.colour", type: "rgb", description: "its colour" }],
      recipes: HEADWEAR_KINDS.map((k) => rec(`look.headwear/${k}`, k === "none" ? "bare head" : k, { "headwear.kind": k })),
    },
  ];
}
