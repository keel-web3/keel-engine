// Generator slots added for custom 1/1 characters (Kebab Guy, 2026-12-10). Everything made for someone becomes a
// generator slot any character can use: a 1/1 pins it (keel/character/custom format 4), a generated character may
// roll it once it is registered in the collection's attribute set (assets.ts). None has a default, so none is seeded
// and no existing seed changes: until a version registers one, it is reachable only by a pin.
// Each list is spread into its owner's pack (body, face, look, wardrobe; performance and presentation below).
import type { Pack, Primitive } from "../types.ts";
import { recipe } from "./util.ts";

const num = (id: string, node: string, owner: string, stage: string, lo: number, hi: number, unit: string, description: string, vis128: Primitive["vis128"] = "high"): Primitive =>
  ({ id, node, owner, type: { kind: "number", lo, hi, unit }, stage, description, vis128, tier: "core" });
const en = (id: string, node: string, owner: string, stage: string, values: readonly string[], description: string): Primitive =>
  ({ id, node, owner, type: { kind: "enum", values: [...values] }, stage, description, vis128: "high", tier: "core" });

/** the neck fields (character-face/neck.ts NECK_FIELDS), as body.neck.<field> in their own units */
const NECK = ["width", "depth", "laryngeal", "scm", "trapSlope", "trapMass", "platysma", "creases", "submental"] as const;

export const BODY_SLOTS: readonly Primitive[] = [
  en("body.rig", "body.base", "anatomy", "body.basis", ["him", "her"], "the sculpted base rig the face and body deform (SKYWAY's Him or Her)"),
  num("body.belly", "body.build", "anatomy", "body.shape", -0.02, 0.12, "m", "a soft belly: forward at the navel (m)"),
  num("body.chestSoft", "body.build", "anatomy", "body.shape", 0, 1, "", "a male chest's soft fullness (0 the base's .. 1 soft)", "medium"),
  num("body.shoulder.width", "body.build", "anatomy", "body.shape", -0.02, 0.06, "m", "broader shoulders: the joints, deltoid and trapezius' end out (m per side)"),
  num("body.arm.length", "body.build", "anatomy", "body.shape", -0.06, 0.1, "m", "longer arms, shoulder to wrist (m; 55 % upper arm, 45 % forearm)"),
  num("body.arm.muscle", "body.build", "anatomy", "body.shape", 0, 1, "", "arm muscle definition: a fuller, peaked deltoid, biceps, triceps and forearm (0 the base's)", "medium"),
];
export const FACE_SLOTS: readonly Primitive[] = [
  num("face.lids.hooded", "face.eyes", "face-variety", "face.shape", 0, 1, "", "hooded upper lids (amount)", "medium"),
  num("face.lids.monolid", "face.eyes", "face-variety", "face.shape", 0, 1, "", "monolid (amount)", "medium"),
  num("face.skull.length", "face.shape", "face-variety", "face.shape", -0.5, 0.5, "fraction", "the cranium's length front to back above the brows (fraction of the base's)"),
  num("face.skull.breadth", "face.shape", "face-variety", "face.shape", -0.5, 0.5, "fraction", "the cranium's breadth (fraction)"),
  num("face.skull.height", "face.shape", "face-variety", "face.shape", -0.5, 0.5, "fraction", "the vault's height above the brows (fraction)"),
  num("face.skull.round", "face.shape", "face-variety", "face.shape", 0, 1, "", "the crown pulled toward a sphere: a broad dome (0 the base's)"),
  num("face.philtrum", "face.shape", "face-variety", "face.shape", -0.006, 0.0124, "m", "the philtrum lengthened: the mouth and the chin carried down below the nose (m)"),
  num("face.iris.size", "face.eyes", "face-variety", "face.shape", 0.75, 1.25, "x", "the iris' diameter over the base's", "medium"),
  num("face.caricature", "face.shape", "face-variety", "face.shape", 1, 1.75, "x", "caricature: the face and neck z pins scaled away from the population's mean (1 as pinned)"),
  num("skin.marks.weathered", "skin.marks", "face-variety", "skin.marks", 0, 1, "", "weathered skin: drier and matte with the oil in blotches, the pores' relief, broken forehead lines, sun-warm tone (0 none)", "medium"),
  ...NECK.map((f) => num(`body.neck.${f}`, "body.neck", "face-variety", "body.neck", -2, 2, "neck units", `neck ${f} (character-face NECK_RANGES units)`, "medium")),
  num("body.neck.length", "body.neck", "face-variety", "body.neck", -0.06, 0.06, "m", "the neck's length change: the head pivot up + / down - (m)"),
  num("body.neck.forward", "body.neck", "face-variety", "body.neck", -0.04, 0.06, "m", "head-forward posture: the head and neck carried ahead of the shoulders (m, 0 = ear over the shoulder)"),
];
export const LOOK_SLOTS: readonly Primitive[] = [
  num("look.hair.facial.moustacheDark", "facial-hair.colour", "look-variety", "look.material", 0, 1, "", "the moustache darker than the beard (share)", "medium"),
  { id: "look.hair.facial.zones.grey", node: "facial-hair.colour", owner: "look-variety", type: { kind: "tuple", length: 3, lo: 0, hi: 1 }, stage: "look.material", description: "grey share by beard zone: moustache, chin, cheek", vis128: "high", tier: "core" },
  num("look.hair.facial.zones.edge", "facial-hair.colour", "look-variety", "look.material", 0, 1, "", "the cheek line's crispness (0 feathered .. 1 trimmed)", "medium"),
  num("look.brows.density", "look", "look-variety", "look.material", 0, 2, "", "brow fill (0 sparse hairs .. 2 solid groomed)"),
  num("look.brows.hair", "look", "look-variety", "look.material", 0.5, 2, "x", "brow hair thickness", "medium"),
  num("look.brows.strands", "look", "look-variety", "look.material", 0, 1, "", "strand texture over the brow fill", "medium"),
  num("look.headwear.tilt", "accessories.headwear", "look-variety", "look.headwear", -32, 31, "deg", "headwear tilt to the side (deg)", "medium"),
  num("look.headwear.back", "accessories.headwear", "look-variety", "look.headwear", 0, 31, "deg", "headwear tipped back (deg)"),
  num("look.headwear.height", "accessories.headwear", "look-variety", "look.headwear", 0, 1, "", "headwear height dial (format 1)", "low"),
  num("look.headwear.crown", "accessories.headwear", "look-variety", "look.headwear", 0.04, 0.2, "m", "a fitted hat's crown height (m)"),
  num("look.headwear.top", "accessories.headwear", "look-variety", "look.headwear", 0.5, 1, "", "the crown top's radius over the rim's (a fez 0.93)"),
  num("look.headwear.perch", "accessories.headwear", "look-variety", "look.headwear", -0.02, 0.08, "m", "the rim's depth below the skull top along the hat's axis (m; 0 the crown's default)"),
  num("look.headwear.diameter", "accessories.headwear", "look-variety", "look.headwear", -0.4, 0.4, "fraction", "the rim diameter's scale over the fitted rim (fraction)"),
  en("accessories.prop.kind", "accessories.prop", "look-variety", "look.material", ["none", "knife"], "the held prop's kind (the held-prop registry's entry)"),
  en("accessories.prop.variant", "accessories.prop", "look-variety", "look.material", ["bread", "doner", "cleaver", "chef", "bread-wavy"], "the prop's variant (a knife's blade; append-only)"),
  num("accessories.prop.scale", "accessories.prop", "look-variety", "look.material", 0.5, 2, "x", "the prop's size over its registry size"),
  { id: "accessories.prop.handle", node: "accessories.prop", owner: "look-variety", type: { kind: "rgb" }, stage: "look.material", description: "the prop handle's colour (linear)", vis128: "medium", tier: "core" },
  en("accessories.prop.hand", "accessories.prop", "look-variety", "look.material", ["right", "left"], "the hand that holds it"),
];
export const WARDROBE_SLOTS: readonly Primitive[] = [
  { id: "wardrobe.top.recipe", node: "wardrobe.top", owner: "wardrobe", type: { kind: "json", shape: "a game top recipe id (SKYWAY garment-recipes.ts TopRecipeId)" }, stage: "wardrobe.drape", description: "the top garment recipe the game builds", vis128: "high", tier: "core" },
  num("wardrobe.top.wear", "wardrobe.top", "wardrobe", "wardrobe.material", 0, 1, "", "wear and fade", "low"),
  num("wardrobe.top.cling", "wardrobe.top", "wardrobe", "wardrobe.drape", 0, 1, "", "how close the top follows the body (0 its own ease .. 1 a knit clinging at its minimum gap)"),
  num("wardrobe.top.scoop", "wardrobe.top", "wardrobe", "wardrobe.drape", 0, 0.3, "m", "a U-scoop neckline's depth below the jugular notch (m; 0 the garment's own)"),
];

const SIGNATURE = ["hair", "glasses", "sleeve", "phone", "keys", "tap", "mirror", "prop-flourish", "hat-adjust", "wipe-hands", "shrug"] as const;
/** performance.expression / performance.signature (the idle owner) and the mint art's presentation */
export const PERFORMANCE_SLOTS_PACK: Pack = {
  id: "performance-slots", owner: "idle", version: "1.0.0", description: "held expression, signature idle weights and mint presentation slots (custom 1/1 characters; pin-only until registered)",
  nodes: [],
  primitives: [
    ...(["brows", "eyes", "smile"] as const).map((k) => num(`performance.expression.${k}`, "performance.expression", "idle", "performance.idle", -1, 1, "", `held expression: ${k} (-1 .. 1)`)),
    num("performance.expression.mouthOpen", "performance.expression", "idle", "performance.idle", 0, 1, "", "held expression: mouth open"),
    num("performance.expression.smirk", "performance.expression", "idle", "performance.idle", -1, 1, "", "a one-sided smile (+ the character's left corner)"),
    num("performance.expression.lidRaise", "performance.expression", "idle", "performance.idle", 0, 1, "", "upper lids raised (wide-eyed)"),
    num("performance.expression.browLift", "performance.expression", "idle", "performance.idle", 0, 0.02, "m", "the brows lifted past the face's own height (m)"),
    ...SIGNATURE.map((k) => num(`performance.signature.${k}`, "performance.signature", "idle", "performance.idle", 0, 4, "weight", `signature idle weight: ${k}`, "medium")),
    en("presentation.pose", "presentation", "presentation", "performance.idle", ["stand", "prop-up"], "mint pose"),
    en("presentation.scene", "presentation", "presentation", "performance.idle", ["studio", "kebab-shop"], "mint scene"),
    en("presentation.camera", "presentation", "presentation", "performance.idle", ["three-quarter", "front"], "mint camera"),
    en("presentation.light", "presentation", "presentation", "performance.idle", ["studio", "shop-warm"], "mint light"),
    { id: "presentation.head", node: "presentation", owner: "presentation", type: { kind: "tuple", length: 3, lo: -32, hi: 31 }, stage: "performance.idle", description: "mint head turn, tilt, nod (deg)", vis128: "medium", tier: "core" },
  ],
  recipes: [
    recipe("accessories.prop", "none", "look-variety", "empty hands", { "accessories.prop.kind": "none" }, { features: ["nothing in the hands"] }),
    recipe("accessories.prop", "knife-bread", "look-variety", "a big serrated bread knife (held-prop registry: knife/bread), power grip", { "accessories.prop.kind": "knife", "accessories.prop.variant": "bread" }, { features: ["a long serrated bread knife held upright"], tags: ["custom:kebab-guy"], open: ["accessories.prop.scale", "accessories.prop.handle", "accessories.prop.hand"] }),
    recipe("accessories.prop", "knife-bread-wavy", "look-variety", "a household bread knife: 21 cm wavy-scalloped blade, black riveted handle (held-prop registry: knife/bread-wavy), power grip", { "accessories.prop.kind": "knife", "accessories.prop.variant": "bread-wavy" }, { features: ["a wavy-edged bread knife with a black riveted handle"], tags: ["custom:kebab-guy"], open: ["accessories.prop.scale", "accessories.prop.handle", "accessories.prop.hand"] }),
  ],
};
