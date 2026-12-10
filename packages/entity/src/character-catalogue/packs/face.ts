// [face-variety] First-cut registration of @keel-engine/entity/character-face (skyway/bay07-face, uncommitted at
// 13:40): the 43 anthropometric fields (FIELD_RANGES: SD, bounds, units and the reference text become each primitive's
// range, perceptual scale and AI description), face-shape archetypes (SHAPE_Z) and population priors (PRIORS) as
// recipes with biases, skin tone on the Monk scale and skin marks. The face-variety engineer takes it over.
import type { Dist, Pack, Primitive, Recipe, Value } from "../types.ts";
import { derivePrimitives, type PrimitiveMeta } from "../derive.ts";
import { recipe, type Mod } from "./util.ts";
import { FACE_SLOTS } from "./slots.ts";

const O = "face-variety";
const REGION: Record<string, string> = {
  eyeSize: "face.eyes", eyeSpacing: "face.eyes", eyeHeight: "face.eyes", canthalTilt: "face.eyes", eyeDepth: "face.eyes", creaseHeight: "face.eyes", hooded: "face.eyes", monolid: "face.eyes",
  browHeight: "face.brows", browArch: "face.brows", browThick: "face.brows", browRidge: "face.brows", lashLength: "face.lashes", lashCurl: "face.lashes", lashDensity: "face.lashes",
  noseBridge: "face.nose", noseWidth: "face.nose", dorsum: "face.nose", tipProjection: "face.nose", tipRotation: "face.nose", tipWidth: "face.nose", alarWidth: "face.nose", nostrilFlare: "face.nose",
  cheekboneHeight: "face.cheeks", cheekboneProm: "face.cheeks", cheekFull: "face.cheeks", cheekHollow: "face.cheeks",
  upperLip: "face.lips", lowerLip: "face.lips", mouthWidth: "face.lips", cupidBow: "face.lips",
  jawWidth: "face.jaw", chinLength: "face.jaw", chinProjection: "face.jaw", chinWidth: "face.jaw", cleft: "face.jaw",
  faceWidth: "face.shape", midface: "face.shape", foreheadSlope: "face.shape", earSize: "face.ears", earProtrusion: "face.ears", nasolabialDepth: "face.age", underEye: "face.age",
};
const VIS_HIGH = new Set(["faceWidth", "jawWidth", "chinLength", "noseWidth", "alarWidth", "noseBridge", "eyeSize", "upperLip", "lowerLip", "mouthWidth", "browThick", "monolid", "hooded", "cheekboneProm", "midface", "tipProjection", "dorsum"]);

export function facePack(Fc: Mod, samples = 60): Pack {
  const META: Record<string, PrimitiveMeta> = {
    "face.version": { type: { kind: "enum", values: ["keel.character.face@1"] }, description: "face record version", vis128: "none", node: "face" },
    "face.lineage": { type: { kind: "json", shape: "null | { a, b, w }" }, description: "the population prior(s) the face was drawn around (broad geographic regions, not identities); null for an explicit face", vis128: "none", node: "face.archetype" },
    "face.shape": { type: { kind: "json", shape: "null | oval | round | square | heart | long | diamond" }, description: "the face-shape archetype it was drawn from", vis128: "high", tier: "core", node: "face.archetype" },
    "face.age": { type: { kind: "number", lo: 18, hi: 80, unit: "years" }, scale: { kind: "linear", jnd: 4 }, description: "adult age in years (drives nasolabial folds, tear troughs, age spots)", vis128: "medium", tier: "core", node: "face.age" },
    "skin.version": { type: { kind: "enum", values: ["keel.character.skin@1"] }, description: "skin record version", vis128: "none", node: "skin" },
    "skin.tone": { type: { kind: "json", shape: '{ mode: "rgb", albedo } | { mode: "model", spec: { melanin 0..1 (Monk 1..10), undertone, undertoneK, blood, carotene } }' }, description: "skin tone: an explicit linear albedo (saved) or the melanin/haemoglobin/carotene model with an undertone", vis128: "high", tier: "detail", node: "skin.tone", stage: "skin.tone" },
    "skin.marks.freckles": { type: { kind: "json", shape: "{ density 0..1, spread: nose-cheeks | face }" }, description: "freckles: density and spread", vis128: "medium", tier: "core", node: "skin.marks", stage: "skin.marks" },
    "skin.marks.moles": { type: { kind: "json", shape: "[{ x, y, size, dark, raised }] head-space metres" }, description: "moles and beauty marks: position on the face front (head-space x +left, y up; eyes at y 0.019, mouth corners ~ +-0.018, -0.045), size, darkness, raised", vis128: "medium", tier: "core", node: "skin.marks", stage: "skin.marks" },
    "skin.marks.scars": { type: { kind: "json", shape: "[{ x, y, angle, length, width }]" }, description: "scars on the face", vis128: "medium", tier: "core", node: "skin.marks", stage: "skin.marks" },
  };
  for (const [f, r] of Object.entries(Fc.FIELD_RANGES as Record<string, { sd: number; lo: number; hi: number; unit: string; what: string }>))
    META[`face.var.${f}`] = { type: { kind: "number", lo: r.lo, hi: r.hi, unit: r.unit }, scale: { kind: "linear", jnd: r.sd / 2 }, description: `${r.what}. 0 = the base head; one SD = ${r.sd}${r.unit && !/^[0-9.]+\.\.[0-9.]+$/.test(r.unit) ? " " + r.unit : ""} (to think in SD: value = z x ${r.sd}; most faces lie within z -2..+2); + is more.`, vis128: VIS_HIGH.has(f) ? "high" : "medium", tier: "core", node: REGION[f] ?? "face.shape", default: { any: { kind: "normal", mean: 0, sd: r.sd } } };
  for (const k of ["acne", "flush", "vitiligo", "pores", "ageSpots", "stubble"]) META[`skin.marks.${k}`] = { type: { kind: "number", lo: 0, hi: 2, unit: "" }, description: `skin ${k} strength`, vis128: k === "vitiligo" || k === "stubble" ? "medium" : "low", tier: k === "pores" ? "detail" : "core", node: "skin.marks", stage: "skin.marks" };
  const faces: unknown[] = [Fc.HER_FACE, Fc.HIM_FACE], skins: unknown[] = [Fc.HER_SKIN, Fc.HIM_SKIN];
  for (let i = 0; i < samples; i++) { const fr = i % 2 ? "m" : "f"; const f = Fc.faceOf(i, { frame: fr }); faces.push(f); skins.push(Fc.skinOf(i, { frame: fr, face: f })); }
  const nodeOf = (p: string) => (p.startsWith("skin.") ? (p.startsWith("skin.marks") ? "skin.marks" : "skin.tone") : "face.shape");
  const stageOf = (p: string) => (p.startsWith("skin.marks") ? "skin.marks" : p.startsWith("skin.") ? "skin.tone" : "face.shape");
  const primitives: Primitive[] = [
    ...derivePrimitives({ section: "face", owner: O, samples: faces, meta: META, node: nodeOf, stage: stageOf }),
    ...derivePrimitives({ section: "skin", owner: O, samples: skins, meta: META, node: nodeOf, stage: stageOf, leaves: [/^skin\.tone$/] }),
    ...FACE_SLOTS,
  ];
  const R: Recipe[] = [];
  const bias = (z: Record<string, number>): Record<string, Dist> => Object.fromEntries(Object.entries(z).map(([f, k]) => { const r = Fc.FIELD_RANGES[f]; return [`face.var.${f}`, { kind: "normal", mean: k * r.sd, sd: r.sd }]; }));
  const SHAPE_TXT: Record<string, string> = { oval: "balanced oval, slightly narrower jaw than cheekbones", round: "round: wide, short chin, full cheeks", square: "square: wide angular jaw, strong chin", heart: "heart: wide cheekbones and forehead, narrow pointed chin", long: "long: tall midface and chin, narrower", diamond: "diamond: prominent cheekbones, narrow forehead and jaw" };
  for (const s of Fc.FACE_SHAPES as string[]) R.push(recipe("face.archetype", s, O, SHAPE_TXT[s] ?? s, { "face.shape": s }, { features: [SHAPE_TXT[s] ?? s], bias: bias(Fc.SHAPE_Z[s]), open: Object.keys(Fc.SHAPE_Z[s]).map((f) => `face.var.${f}`), rarity: { f: 1, m: 1 }, tags: ["shape"] }));
  for (const [l, p] of Object.entries(Fc.PRIORS as Record<string, { z: Record<string, number> }>))
    R.push(recipe("face.archetype", `prior.${l}`, O, `population prior ${l.replace(/-/g, " ")} (a broad region's mean offsets, mild; the person's own draw dominates)`, {}, { features: ["used as a prior only, never inferred from appearance alone"], bias: bias(p.z), open: Object.keys(p.z).map((f) => `face.var.${f}`), tags: ["prior"], rarity: { f: 0, m: 0 } }));
  for (let mst = 1; mst <= 10; mst++) for (const u of Fc.UNDERTONES as string[]) {
    const spec = { melanin: Fc.melaninOfMonk(mst), undertone: u, undertoneK: u === "neutral" ? 0 : 0.6, blood: 0, carotene: 0 };
    R.push(recipe("skin.tone", `monk-${mst}.${u}`, O, `Monk ${mst} skin, ${u} undertone`, { "skin.tone": { mode: "model", spec } as Value }, { features: [`skin lightness Monk ${mst} of 10`, `${u} undertone`] }));
  }
  R.push(recipe("skin.marks", "freckles-nose-cheeks", O, "light freckles over nose and cheeks", { "skin.marks.freckles": { density: 0.6, spread: "nose-cheeks" } }, { features: ["freckles across the nose and cheeks"] }));
  R.push(recipe("skin.marks", "freckles-face", O, "freckles over the whole face", { "skin.marks.freckles": { density: 0.8, spread: "face" } }, { features: ["freckles everywhere on the face"] }));
  R.push(recipe("skin.marks", "beauty-mark-lip", O, "a beauty mark above the lip", { "skin.marks.moles": [{ x: 0.016, y: -0.03, size: 0.0012, dark: 0.85, raised: 0 }] }, { features: ["a dark mark above the upper lip"], open: ["skin.marks.moles"] }));
  R.push(recipe("skin.marks", "clear", O, "clear skin, no marks", { "skin.marks.freckles": { density: 0, spread: "nose-cheeks" }, "skin.marks.moles": [], "skin.marks.scars": [], "skin.marks.acne": 0 }, { features: ["no visible marks"] }));
  // named feature shapes (portrait classification, commissions): each fixes its defining fields at z x SD; rarity 0, the
  // seeded face is the generator's own draw
  const FEATURES: Record<string, Record<string, [string, Record<string, number>]>> = {
    "face.eyes": { "almond-upturned": ["almond eyes, outer corners lifted", { canthalTilt: 1.5 }], "round-large": ["large round open eyes, visible lid crease", { eyeSize: 1.5, creaseHeight: 0.8 }], hooded: ["hooded lids: the fold covers the crease", { hooded: 1.8 }],
      monolid: ["monolid: no visible upper-lid crease", { monolid: 2 }], "deep-set": ["deep-set eyes under the brow", { eyeDepth: 1.5 }], "wide-set": ["eyes set wide apart", { eyeSpacing: 1.5 }], "close-set": ["eyes set close together", { eyeSpacing: -1.5 }], downturned: ["outer corners turned down", { canthalTilt: -1.5 }] },
    "face.brows": { "high-arched": ["high, arched brows", { browHeight: 1, browArch: 1.5 }], "straight-thick": ["straight, thick brows", { browArch: -1.2, browThick: 1.5 }], thin: ["thin brows", { browThick: -1.5 }], "heavy-ridge": ["a heavy brow ridge", { browRidge: 1.8 }], low: ["low brows close to the eyes", { browHeight: -1.3 }] },
    "face.nose": { "broad-flat": ["broad nose, low flat bridge, short tip", { noseWidth: 1.5, alarWidth: 1.5, noseBridge: -1.2, tipProjection: -1 }], "narrow-high": ["narrow nose with a high bridge", { noseWidth: -1.3, noseBridge: 1.5 }],
      aquiline: ["aquiline: a convex dorsum (hump), tip turned down", { dorsum: 1.8, tipRotation: -1 }], upturned: ["upturned tip, nostrils visible from the front", { tipRotation: 1.5 }], button: ["small rounded button nose", { tipWidth: 1, tipProjection: -1, noseBridge: -0.8 }], "long-projecting": ["long, projecting nose", { tipProjection: 1.5 }] },
    "face.cheeks": { "high-prominent": ["high, prominent cheekbones", { cheekboneHeight: 1.2, cheekboneProm: 1.5 }], full: ["full, soft cheeks", { cheekFull: 1.5 }], hollow: ["hollow cheeks under the cheekbones", { cheekHollow: 1.5, cheekFull: -1 }] },
    "face.lips": { full: ["full upper and lower lips", { upperLip: 1.5, lowerLip: 1.5 }], thin: ["thin lips", { upperLip: -1.5, lowerLip: -1.2 }], "wide-mouth": ["a wide mouth", { mouthWidth: 1.5 }], "small-mouth": ["a small mouth", { mouthWidth: -1.5 }], "defined-cupid": ["a sharply defined cupid's bow", { cupidBow: 1.8 }], "full-lower": ["a full lower lip, thinner upper", { lowerLip: 1.8, upperLip: -0.5 }] },
    "face.jaw": { "square-wide": ["a wide, square jaw", { jawWidth: 1.5, chinWidth: 1 }], "narrow-pointed": ["a narrow jaw tapering to a pointed chin", { jawWidth: -1.3, chinWidth: -1.2, chinLength: 0.8 }], "strong-chin": ["a strong, projecting chin", { chinProjection: 1.5, chinLength: 0.8 }], "receding-chin": ["a receding chin", { chinProjection: -1.5 }], cleft: ["a cleft chin", { cleft: 2 }] },
  };
  const ranges = Fc.FIELD_RANGES as Record<string, { sd: number; lo: number; hi: number }>;
  for (const [node, list] of Object.entries(FEATURES)) for (const [slug, [txt, z]] of Object.entries(list)) {
    const sets: Record<string, Value> = {};
    for (const [f, k] of Object.entries(z)) { const r = ranges[f]; if (r) sets[`face.var.${f}`] = Math.min(r.hi, Math.max(r.lo, k * r.sd)); }
    if (Object.keys(sets).length) R.push(recipe(node, slug, O, `${txt} (${Object.entries(z).map(([f, k]) => `${f} ${k > 0 ? "+" : ""}${k} SD`).join(", ")})`, sets, { features: [txt], open: Object.keys(sets) }));
  }
  R.push(recipe("face.archetype", "base", O, "the base head's own face (every field 0: Her's or Him's film face on their base)", { "face.version": "keel.character.face@1", "face.lineage": null, "face.shape": null, ...Object.fromEntries((Fc.FACE_FIELDS as string[]).map((f) => [`face.var.${f}`, 0])) }, { features: ["the saved film face"], tags: ["saved"] }));
  R.push(recipe("skin.marks", "none", O, "no marks at all (the shader's own pores, no stubble shadow)", Object.fromEntries(Object.entries(Fc.NO_MARKS as Record<string, Value>).map(([k, v]) => [`skin.marks.${k}`, v])), { features: ["even skin"] }));
  return {
    id: "face", owner: O, version: "1.0.0", description: "keel.character@1 face and skin (first cut by the recipe architect from the face engineer's uncommitted fields; they take it over)",
    primitives, recipes: R,
    generators: [
      { section: "face", seed: (seed, frame) => Fc.faceOf(seed, { frame }) },
      { section: "skin", after: ["face"], seed: (seed, frame, s) => Fc.skinOf(seed, { frame, face: s.face }) },
    ],
  };
}
