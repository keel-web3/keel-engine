// [speech] SYSTEM.md §13: the mouth's anatomy as keel.character@1 `face.mouth.*` (teeth, occlusion, gums, tongue), the
// generator @keel-engine/entity/character-face mouth/recipe.ts mouthOf. Data only (the catalogue compiles on its own;
// the architect wires the generator and the stage `face.mouth <- face.shape, skin.tone`). One scalar per primitive. Every
// field and recipe is draft at rarity 0 until the mouth's look gate (on the integrated face) reaches 7. Priors carry one
// provenance each; the unverified ones show amber. Geometry the catalogue cannot see (overlap, bite, lips) is checked by
// mouth/diagnose.ts diagnoseMouth.
import type { Pack, Primitive, TaxonomyNode } from "../types.ts";
import { recipe } from "./util.ts";

const O = "speech";
const STAGE = "face.mouth";
const CHECK = "packages/entity/src/character-face/mouth/diagnose.ts diagnoseMouth (mouth.occlusion, mouth.bite, mouth.contacts, mouth.behind-lips, mouth.lip-through-teeth, mouth.shell, mouth.jaw-range)";
const U = (s: string) => ({ unverified: s });

const NODES: TaxonomyNode[] = [
  { id: "face.mouth", parent: "face", title: "Mouth", owner: O, coOwners: ["face-variety"], pick: "none", priors: true, description: "teeth, gums and tongue behind the lips: generated from the recipe and the face's mouth landmarks", features: ["teeth shown in a smile", "gaps, crowding, a gold tooth", "overbite or underbite in profile"] },
  { id: "face.mouth.teeth", parent: "face.mouth", title: "Teeth", owner: O, pick: "one", optional: true, priors: true, description: "the teeth's look: shape, size, spacing, crowding, wear, shade and marks", features: ["incisor shape", "gaps", "crowding", "worn or chipped edges", "gold or silver crowns", "a missing tooth"] },
  { id: "face.mouth.occlusion", parent: "face.mouth", title: "Bite", owner: O, pick: "one", optional: true, priors: true, description: "how the upper and lower teeth meet: overjet, overbite, Angle class", features: ["overbite", "underbite (lower teeth in front)", "edge-to-edge"] },
  { id: "face.mouth.gums", parent: "face.mouth", title: "Gums", owner: O, pick: "none", priors: true, description: "gum tone and how much gum a smile shows", features: ["gummy smile"] },
];

const num = (id: string, node: string, lo: number, hi: number, unit: string, jnd: number, description: string, prior: Primitive["prior"], dflt: Primitive["default"], vis: Primitive["vis128"] = "none", tier: Primitive["tier"] = "detail", scale: "linear" | "lstar" = "linear"): Primitive => ({
  id, node, owner: O, stage: STAGE, status: "draft", type: { kind: "number", lo, hi, unit }, scale: { kind: scale, jnd }, description, vis128: vis, tier, ...(prior ? { prior } : {}), ...(dflt ? { default: dflt } : {}), valid: { rule: "geometry checked on the built mouth", checker: CHECK },
});

const PRIMS: Primitive[] = [
  { id: "face.mouth.teeth.shape", node: "face.mouth.teeth", owner: O, stage: STAGE, status: "draft", type: { kind: "enum", values: ["square", "ovoid", "tapered"] }, description: "the upper central incisors' outline: square (straight sides), ovoid (rounded), tapered (narrowing to the edge)", vis128: "none", tier: "core", default: { any: { kind: "weighted", values: [["square", 1], ["ovoid", 1], ["tapered", 1]] } }, prior: U("a third each; no population survey cited yet") },
  num("face.mouth.teeth.size", "face.mouth.teeth", -0.15, 0.15, "fraction", 0.03, "crown size against the population mean (0 = mean; one SD 0.06 = ~0.5 mm on an 8.5 mm upper central); + is bigger", U("width SD ~0.5 mm from dental-anatomy crown tables (citation pending)"), { any: { kind: "normal", mean: 0, sd: 0.06 } }, "none", "core"),
  num("face.mouth.teeth.spacing", "face.mouth.teeth", 0, 0.0025, "m", 0.0003, "a midline gap (diastema) between the upper centrals, metres; 0 = none", U("~10 % carry a 0.5-2 mm midline diastema (prevalence varies widely between surveys)"), undefined, "low", "core"),
  num("face.mouth.teeth.gaps", "face.mouth.teeth", 0, 0.0006, "m", 0.0002, "a generalised gap at every contact, metres", U("~8 % generalised spacing"), undefined),
  num("face.mouth.teeth.crowding", "face.mouth.teeth", 0, 1, "", 0.1, "how much the teeth are rotated and staggered where they do not fit the arch (0 straight .. 1 heavily crowded)", U("skewed low; ~1 in 3 visibly crowded"), undefined, "none", "core"),
  num("face.mouth.teeth.wear", "face.mouth.teeth", 0, 1, "", 0.1, "incisal edges and cusps flattened, mamelons gone, crowns up to ~1 mm shorter (0 young .. 1 heavily worn); rises with face.age", U("rises with age"), undefined),
  num("face.mouth.teeth.shadeL", "face.mouth.teeth", 58, 90, "L*", 1.5, "enamel lightness, CIELAB L* (a VITA shade label is derived from L*, b*); falls with age", U("spectrophotometric shade surveys (citation pending): L* ~80 young, darker with age"), undefined, "low", "core", "lstar"),
  num("face.mouth.teeth.shadeB", "face.mouth.teeth", 4, 30, "b*", 1.5, "enamel yellowness, CIELAB b*; rises with age", U("spectrophotometric shade surveys (citation pending): b* ~13 young, yellower with age"), undefined, "low", "core"),
  { id: "face.mouth.teeth.marks", node: "face.mouth.teeth", owner: O, stage: STAGE, status: "draft", type: { kind: "json", shape: "[{ tooth: FDI 11..48, kind: missing | gold | chipped | silver-crown, k?: chip size 0..1 }] (one mark per tooth)" }, description: "per-tooth marks: missing (third molars are often absent), gold or silver crowns, chipped incisal corners", vis128: "none", tier: "core", prior: U("rare gold/silver crowns and chips; third molars absent ~25 % per quadrant"), valid: { rule: "one mark per tooth; FDI permanent numbers only", checker: "packages/entity/src/character-face/mouth/recipe.ts validateMouth" } },
  num("face.mouth.occlusion.overjet", "face.mouth.occlusion", -0.004, 0.009, "m", 0.0005, "horizontal overlap of the upper incisors in front of the lower, metres (negative: the lower in front, a reverse overjet); must be at least 1.2 mm + overbite/2 when the overbite is positive (class I/II)", U("~2-3 mm normal; class II larger"), undefined, "low", "core"),
  num("face.mouth.occlusion.overbite", "face.mouth.occlusion", -0.003, 0.007, "m", 0.0005, "vertical overlap of the upper incisors over the lower, metres (negative: an open bite)", U("~2-3 mm normal"), undefined, "none", "core"),
  { id: "face.mouth.occlusion.class", node: "face.mouth.occlusion", owner: O, stage: STAGE, status: "draft", type: { kind: "enum", values: ["I", "II", "III"] }, description: "Angle class: I neutral, II the lower jaw behind (an overjet, a receding chin), III the lower jaw forward (an underbite or edge to edge)", vis128: "low", tier: "core", default: { any: { kind: "weighted", values: [["I", 75], ["II", 20], ["III", 5]] } }, prior: U("class II ~20 %, class III ~5 % (varies by population; citation pending)"), valid: { rule: "class III with overjet over 1 mm, or class II under 3 mm, is invalid", checker: "packages/entity/src/character-face/mouth/recipe.ts validateMouth" } },
  num("face.mouth.gums.show", "face.mouth.gums", 0, 1, "", 0.1, "gummy-smile tendency: how far a smile lifts the upper lip off the gum (0 none .. 1 a lot)", U("a gummy smile in ~10 %, more common in women"), undefined),
  { id: "face.mouth.gums.tone", node: "face.mouth.gums", owner: O, stage: STAGE, status: "draft", type: { kind: "rgb" }, description: "gum colour, linear rgb; unset: derived from skin.tone (coral pink, pigmented toward brown with melanin)", vis128: "none", tier: "detail", prior: { derived: "gumTone(mouth, melanin) from skin.tone" } },
  num("face.mouth.tongue.size", "face.mouth", -0.15, 0.15, "fraction", 0.03, "tongue size against the mean", U("no survey"), { any: { kind: "normal", mean: 0, sd: 0.05 } }),
];

const R = [
  recipe("face.mouth.teeth", "gap-toothed", O, "a midline gap between the front teeth", { "face.mouth.teeth.spacing": 0.0015 }, { features: ["a visible gap between the upper front teeth"], open: ["face.mouth.teeth.spacing"], status: "draft", prior: U("diastema prevalence") }),
  recipe("face.mouth.teeth", "gold-incisor", O, "a gold crown on an upper front tooth", { "face.mouth.teeth.marks": [{ tooth: 21, kind: "gold" }] }, { features: ["a gold front tooth"], status: "draft", prior: U("rare") }),
  recipe("face.mouth.teeth", "worn", O, "worn, flat edges and a darker, yellower shade", { "face.mouth.teeth.wear": 0.7 }, { features: ["flat worn edges", "yellowed teeth"], open: ["face.mouth.teeth.wear", "face.mouth.teeth.shadeL", "face.mouth.teeth.shadeB"], bias: { "face.mouth.teeth.shadeL": { kind: "normal", mean: 72, sd: 3 }, "face.mouth.teeth.shadeB": { kind: "normal", mean: 19, sd: 2 } }, status: "draft", prior: U("age") }),
  recipe("face.mouth.teeth", "crowded", O, "crooked, crowded front teeth", { "face.mouth.teeth.crowding": 0.6 }, { features: ["crooked front teeth"], open: ["face.mouth.teeth.crowding"], status: "draft", prior: U("crowding prevalence") }),
  recipe("face.mouth.teeth", "chipped", O, "a chipped upper front tooth", { "face.mouth.teeth.marks": [{ tooth: 11, kind: "chipped", k: 0.6 }] }, { features: ["a chipped front tooth"], status: "draft", prior: U("rare") }),
  recipe("face.mouth.occlusion", "class-i", O, "a neutral bite (~2.5 mm overjet and overbite)", { "face.mouth.occlusion.class": "I", "face.mouth.occlusion.overjet": 0.0025, "face.mouth.occlusion.overbite": 0.0025 }, { features: ["a neutral bite"], status: "draft", prior: U("most people") }),
  recipe("face.mouth.occlusion", "overbite", O, "class II: the upper teeth well in front of the lower (~5.5 mm overjet)", { "face.mouth.occlusion.class": "II", "face.mouth.occlusion.overjet": 0.0055, "face.mouth.occlusion.overbite": 0.0035 }, { features: ["prominent upper teeth", "a receding chin"], status: "draft", prior: U("~20 %") }),
  recipe("face.mouth.occlusion", "underbite", O, "class III: the lower teeth in front of the upper", { "face.mouth.occlusion.class": "III", "face.mouth.occlusion.overjet": -0.003, "face.mouth.occlusion.overbite": 0.0015 }, { features: ["lower teeth in front", "a strong chin"], status: "draft", prior: U("~5 %") }),
  recipe("face.mouth.occlusion", "edge-to-edge", O, "class III edge to edge: the incisors meet tip to tip", { "face.mouth.occlusion.class": "III", "face.mouth.occlusion.overjet": 0.0002, "face.mouth.occlusion.overbite": 0 }, { features: ["front teeth meeting edge to edge"], status: "draft", prior: U("~2-3 %") }),
];

export const MOUTH_PACK: Pack = {
  id: "speech/mouth", owner: O, version: "0.1.0",
  description: "SYSTEM.md §13 mouth anatomy (draft): face.mouth teeth, occlusion, gums, tongue; generator mouth/recipe.ts mouthOf, checks mouth/diagnose.ts",
  nodes: NODES, primitives: PRIMS, recipes: R,
};
