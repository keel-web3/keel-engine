// The FACE and SKIN catalogue for the character recipe architect (SYSTEM.md §7: categories, primitives with a perceptual
// description and a range, named recipes a portrait matches first and then fine-tunes). Generated from the live tables
// (anthro.ts FIELD_RANGES / PRIORS, recipe.ts SHAPE_Z, commission.ts FEATURE_WORDS, skin.ts TONE_NAMES), so a rename
// there is a rename here. Same shape as character-look's lookCatalogue: { schema, source, categories: [{ id, owner,
// description, features, primitives: [{ id, type, range | values, unit, description }], recipes: [{ id, description,
// sets, rarity: { f, m } }] }] }. Ids follow keel.character@1 paths: face.var.<field>, skin.tone.*, skin.marks.*.
// A recipe id's last segment is the commission word: a portrait match on a recipe id can be sent as a commission as is.
// Rarity: the share of token ids 0..n-1 per frame that carry the recipe (measured, the seeding is conditional).
import { FACE_FIELDS, FIELD_RANGES, LINEAGES, PRIORS, type FaceField, type Lineage } from "./anthro.ts";
import { FACE_SHAPES, SHAPE_Z, faceOf, skinOf, type CharacterFace, type CharacterSkin, type FaceShape } from "./recipe.ts";
import { FEATURE_WORDS } from "./commission.ts";
import { TONE_NAMES, UNDERTONES, melaninOfMonk, monkOf } from "./skin.ts";
import { validateFace } from "./validate.ts";
import { NECK_FIELDS, NECK_RANGES, BODY_BASES, BASE_MEANS, neckOf, type NeckField } from "./neck.ts";

export interface CataloguePrimitive { readonly id: string; readonly type: "number" | "enum"; readonly range?: readonly [number, number]; readonly values?: readonly string[]; readonly unit?: string; readonly description: string }
export interface CatalogueRecipe { readonly id: string; readonly description: string; readonly sets: Readonly<Record<string, number | string>>; readonly rarity: { readonly f: number; readonly m: number } }
export interface CatalogueCategory { readonly id: string; readonly owner: string; readonly description: string; readonly features: string; readonly primitives: readonly CataloguePrimitive[]; readonly recipes: readonly CatalogueRecipe[] }

/** What a reader sees at each end of a field (low, high). */
const ENDS: Readonly<Record<FaceField, readonly [string, string]>> = {
  eyeSize: ["smaller eyes", "larger eyes"], eyeSpacing: ["close-set", "wide-set"], eyeHeight: ["eyes lower in the face", "eyes higher in the face"],
  canthalTilt: ["outer corners down (downturned)", "outer corners up (upturned)"], eyeDepth: ["deep-set", "prominent"],
  creaseHeight: ["low lid crease", "high lid crease"], hooded: ["no hood", "brow tissue hoods the crease"], monolid: ["visible crease", "no crease, full upper lid"],
  browHeight: ["low brows", "high brows"], browArch: ["straight brows", "arched brows"], browThick: ["thin brows", "thick brows"], browRidge: ["flat brow ridge", "heavy brow ridge"],
  lashLength: ["short lashes", "long lashes"], lashCurl: ["straight lashes", "curled lashes"], lashDensity: ["sparse lashes", "full lashes"],
  noseBridge: ["low, flat bridge", "high bridge"], noseWidth: ["narrow nose", "wide nose"], dorsum: ["scooped profile", "humped profile"],
  tipProjection: ["tip close to the face", "projecting tip"], tipRotation: ["drooping tip", "upturned tip"], tipWidth: ["fine tip", "bulbous tip"],
  alarWidth: ["narrow nostrils", "wide nostrils"], nostrilFlare: ["tight nostrils", "flared nostrils"],
  cheekboneHeight: ["low cheekbones", "high cheekbones"], cheekboneProm: ["flat cheekbones", "prominent cheekbones"], cheekFull: ["lean cheeks", "full cheeks"], cheekHollow: ["no hollow", "hollow under the cheekbone"],
  upperLip: ["thin upper lip", "full upper lip"], lowerLip: ["thin lower lip", "full lower lip"], mouthWidth: ["small mouth", "wide mouth"], cupidBow: ["flat cupid's bow", "defined cupid's bow"],
  jawWidth: ["narrow, soft jaw", "wide, square jaw"], chinLength: ["short chin", "long chin"], chinProjection: ["receding chin", "strong, projecting chin"], chinWidth: ["pointed chin", "broad chin"], cleft: ["no cleft", "cleft chin"],
  faceWidth: ["narrow face", "broad face (cheekbone width)"], midface: ["short middle third", "long middle third"], foreheadSlope: ["sloped forehead", "full, upright forehead"],
  earSize: ["small ears", "large ears"], earProtrusion: ["ears flat to the head", "protruding ears"], nasolabialDepth: ["smooth smile lines", "deep smile lines"], underEye: ["smooth under-eye", "tear trough / under-eye hollow"],
};

const REGIONS: readonly { id: string; words?: (keyof typeof FEATURE_WORDS)[]; fields: FaceField[]; description: string; features: string }[] = [
  { id: "face.eyes", words: ["eyes"], fields: ["eyeSize", "eyeSpacing", "eyeHeight", "canthalTilt", "eyeDepth", "creaseHeight", "hooded", "monolid"], description: "The eyes' size, spacing, height, tilt, depth in the orbit and the upper lid (crease, hooding, monolid with its epicanthic fold).", features: "Eye width against the face, the gap between the eyes, the line through the corners, how much lid shows above the lashes and where its crease sits." },
  { id: "face.brows-lashes", words: ["brows", "lashes"], fields: ["browHeight", "browArch", "browThick", "browRidge", "lashLength", "lashCurl", "lashDensity"], description: "Brow shape, height and density, the brow ridge, lash length, curl and density (shape only: their colour is look's hair.brows).", features: "Brow height over the eye, arch, thickness, the bone under it; lash length, curl and fullness." },
  { id: "face.nose", words: ["nose"], fields: ["noseBridge", "noseWidth", "dorsum", "tipProjection", "tipRotation", "tipWidth", "alarWidth", "nostrilFlare"], description: "The nose: bridge height, width, profile (hump or scoop), tip projection, rotation and width, the nostrils.", features: "Bridge height between the eyes, width at the nostrils, profile line, how far and which way the tip points, tip roundness." },
  { id: "face.cheeks", words: ["cheeks"], fields: ["cheekboneHeight", "cheekboneProm", "cheekFull", "cheekHollow"], description: "Cheekbone height and prominence, cheek fullness, the hollow under the cheekbone.", features: "Where the cheekbone's highlight sits and how much it stands out; full or lean cheeks; a shadow under the bone." },
  { id: "face.mouth", words: ["lips"], fields: ["upperLip", "lowerLip", "mouthWidth", "cupidBow"], description: "Each lip's fullness, the mouth's width, the cupid's bow (lip colour is look's makeup).", features: "Vermilion height of each lip, mouth corners against the pupils, how sharp the bow is." },
  { id: "face.jaw-chin", words: ["jaw"], fields: ["jawWidth", "chinLength", "chinProjection", "chinWidth", "cleft"], description: "Jaw width and angle, chin length, projection and width, a cleft.", features: "Jaw width at the angles against the cheekbones, chin height under the lip, chin in profile, chin shape." },
  { id: "face.proportions", words: ["forehead"], fields: ["faceWidth", "midface", "foreheadSlope"], description: "The face's breadth, the middle third's length, the forehead's slope.", features: "Face width against height, eye-to-mouth distance, the forehead in profile." },
  { id: "face.ears", words: ["ears"], fields: ["earSize", "earProtrusion"], description: "Ear size and how far the ears stand off the head.", features: "Ear height against the nose, the ears seen from the front." },
  { id: "face.age-cues", fields: ["nasolabialDepth", "underEye"], description: "Soft-tissue age cues: the smile lines, the tear trough (drawn from the face's age; skin age spots are skin.marks).", features: "Depth of the fold from nose to mouth corner, the hollow under the eyes." },
];

const prim = (f: FaceField): CataloguePrimitive => {
  const r = FIELD_RANGES[f], [lo, hi] = ENDS[f];
  return { id: `face.var.${f}`, type: "number", range: [r.lo, r.hi], unit: r.unit, description: `${lo} .. ${hi} (0 = the base face; 1 SD = ${r.sd} ${r.unit}). ${r.what}` };
};
const setsOfZ = (z: Partial<Record<FaceField, number>>) => Object.fromEntries(Object.entries(z).map(([f, v]) => [`face.var.${f}`, f === "hooded" || f === "monolid" ? Math.min(1, v!) : +(v! * FIELD_RANGES[f as FaceField].sd).toPrecision(4)]));

/** The catalogue, rarities measured over token ids 0..n-1 (both frames). */
export function faceCatalogue(n = 3000): { schema: string; source: string; categories: CatalogueCategory[] } {
  const pop: Record<"f" | "m", { face: CharacterFace; skin: CharacterSkin }[]> = { f: [], m: [] };
  for (const frame of ["f", "m"] as const) for (let s = 0; s < n; s++) {
    const f0 = faceOf(s, { frame }), sk = skinOf(s, { frame, face: f0 });
    pop[frame].push({ face: validateFace(f0, sk, { fix: true }).face, skin: sk });
  }
  const rate = (pred: (p: { face: CharacterFace; skin: CharacterSkin }) => boolean) => ({ f: +(pop.f.filter(pred).length / n).toFixed(3), m: +(pop.m.filter(pred).length / n).toFixed(3) });
  const zOf = (face: CharacterFace, f: FaceField) => (f === "hooded" || f === "monolid" ? face.var[f] : face.var[f] / FIELD_RANGES[f].sd);
  // (a word "reads" on a face when every field it moves is at least 60 % of the word's push, the same way)
  const reads = (z: Partial<Record<FaceField, number>>) => (p: { face: CharacterFace }) => {
    const e = Object.entries(z) as [FaceField, number][];
    return e.length > 0 && e.every(([f, v]) => (v === 0 ? Math.abs(zOf(p.face, f)) < 0.5 : Math.sign(zOf(p.face, f)) === Math.sign(v) && Math.abs(zOf(p.face, f)) >= 0.6 * Math.abs(v)));
  };
  const cats: CatalogueCategory[] = [];
  cats.push({
    id: "face.shape", owner: "face-variety", description: "The face's overall shape: a named archetype is a set of offsets over the proportions, jaw, chin and cheek fields.",
    features: "The outline in front view: width at the forehead, cheekbones and jaw against the face's height; where it is widest.",
    primitives: [{ id: "face.shape", type: "enum", values: FACE_SHAPES, description: "the archetype the face was drawn around (fields still vary per person)" }],
    recipes: FACE_SHAPES.map((s: FaceShape) => ({ id: `face.shape/${s}`, description: `${s} face`, sets: { "face.shape": s, ...setsOfZ(SHAPE_Z[s]) }, rarity: rate((p) => p.face.shape === s) })),
  });
  cats.push({
    id: "face.lineage", owner: "face-variety",
    description: "Population priors: the average offsets of the features, lid crease prevalence and skin-tone range measured across adults of a broad region (Farkas et al. 2005). A starting point for a likeness, never a rule: every field still varies per person, priors blend (mixed ancestry is the common case) and any field can be set directly.",
    features: "Use only as a first guess for a portrait, then fit the individual features; never infer it from anything but the face itself.",
    primitives: [{ id: "face.lineage.a", type: "enum", values: LINEAGES, description: "the main prior" }, { id: "face.lineage.b", type: "enum", values: LINEAGES, description: "a second prior blended in" }, { id: "face.lineage.w", type: "number", range: [0, 0.5], description: "the second prior's share" }],
    recipes: LINEAGES.map((l: Lineage) => ({ id: `face.lineage/${l}`, description: `population prior: ${l.replace(/-/g, " ")} (Monk ${PRIORS[l].mst[0]}-${PRIORS[l].mst[1]})`, sets: { "face.lineage.a": l, "face.lineage.w": 0, ...setsOfZ(PRIORS[l].z) }, rarity: rate((p) => p.face.lineage?.a === l) })),
  });
  for (const R of REGIONS) cats.push({
    id: R.id, owner: "face-variety", description: R.description, features: R.features, primitives: R.fields.map(prim),
    recipes: (R.words ?? []).flatMap((g) => Object.entries(FEATURE_WORDS[g]!).map(([w, z]) => ({
      id: `${R.id}/${(R.words!.length > 1 ? g + "-" : "") + w}`, description: `${w.replace(/-/g, " ")} ${g}`, sets: setsOfZ(z),
      // (a word with no offsets is the base's own shape: it reads when the region's fields all sit within 1 SD)
      rarity: rate(Object.keys(z).length ? reads(z) : (p) => R.fields.every((f) => Math.abs(zOf(p.face, f)) < 1)) }))),
  });
  const monk = (p: { skin: CharacterSkin }) => (p.skin.tone.mode === "model" ? monkOf(p.skin.tone.spec.melanin) : NaN);
  cats.push({
    id: "skin.tone", owner: "face-variety",
    description: "Skin colour from a melanin index on the Monk Skin Tone scale (CC-BY, Google / Ellis Monk) with blood (rosiness), carotene and an undertone; one albedo for the face, neck and hands. Read under neutral light, the lit cheek.",
    features: "The lit cheek's colour in neutral light; whether it leans pink (cool), golden (warm) or green-grey (olive).",
    primitives: [
      { id: "skin.tone.melanin", type: "number", range: [0, 1], description: "0 = Monk 1 (lightest) .. 1 = Monk 10 (deepest)" },
      { id: "skin.tone.undertone", type: "enum", values: UNDERTONES, description: "cool (pink), neutral, warm (golden), olive" },
      { id: "skin.tone.undertoneK", type: "number", range: [0, 1], description: "undertone strength" },
      { id: "skin.tone.blood", type: "number", range: [-1, 1], description: "rosiness against the scale's" },
      { id: "skin.tone.carotene", type: "number", range: [-1, 1], description: "golden yellowness against the scale's" },
    ],
    recipes: [
      ...Array.from({ length: 10 }, (_, i) => ({ id: `skin.tone/monk-${i + 1}`, description: `Monk scale ${i + 1}`, sets: { "skin.tone.melanin": +melaninOfMonk(i + 1).toFixed(4) }, rarity: rate((p) => Math.round(monk(p)) === i + 1) })),
      ...Object.entries(TONE_NAMES).map(([nm, m]) => ({ id: `skin.tone/${nm}`, description: nm.replace(/-/g, " "), sets: { "skin.tone.melanin": +melaninOfMonk(m).toFixed(4) }, rarity: rate((p) => Math.abs(monk(p) - m) < 0.5) })),
      ...UNDERTONES.map((u) => ({ id: `skin.undertone/${u}`, description: `${u} undertone`, sets: { "skin.tone.undertone": u, "skin.tone.undertoneK": u === "neutral" ? 0 : 0.8 }, rarity: rate((p) => p.skin.tone.mode === "model" && p.skin.tone.spec.undertone === u) })),
    ],
  });
  cats.push({
    id: "skin.marks", owner: "face-variety",
    description: "Marks on the skin, all shader uniforms (no rebuild): freckles, moles, acne, scars, flush / rosacea, vitiligo, pores, age spots, his stubble shadow.",
    features: "Freckle density and spread, moles (where, size, raised), active acne, scars, redness over the cheeks and nose, depigmented patches, visible pores, sun / age spots, beard shadow.",
    primitives: [
      { id: "skin.marks.freckles.density", type: "number", range: [0, 1], description: "none .. dense" }, { id: "skin.marks.freckles.spread", type: "enum", values: ["nose-cheeks", "face"], description: "over the nose and cheeks only, or the whole face" },
      { id: "skin.marks.moles", type: "number", range: [0, 8], description: "moles and beauty marks: head-space x, y, size, darkness, raised (commission sites by name)" },
      { id: "skin.marks.acne", type: "number", range: [0, 1], description: "active acne" }, { id: "skin.marks.scars", type: "number", range: [0, 2], description: "linear scars: position, angle, length, width" },
      { id: "skin.marks.flush", type: "number", range: [0, 1], description: "flush .. rosacea" }, { id: "skin.marks.vitiligo", type: "number", range: [0, 0.7], description: "depigmented area" },
      { id: "skin.marks.pores", type: "number", range: [0.4, 1.8], description: "fine .. visible pores and texture (1 = the shader's)" }, { id: "skin.marks.ageSpots", type: "number", range: [0, 1], description: "sun / age spots" },
      { id: "skin.marks.stubble", type: "number", range: [0, 1.2], description: "his beard shadow (0 = clean shaven, 1 = the shader's)" },
    ],
    recipes: [
      { id: "skin.marks/clear", description: "clear skin", sets: { "skin.marks.freckles.density": 0, "skin.marks.acne": 0, "skin.marks.flush": 0 }, rarity: rate((p) => p.skin.marks.freckles.density === 0 && p.skin.marks.acne === 0 && p.skin.marks.flush === 0 && p.skin.marks.moles.length === 0) },
      { id: "skin.marks/light-freckles", description: "light freckles over the nose and cheeks", sets: { "skin.marks.freckles.density": 0.45, "skin.marks.freckles.spread": "nose-cheeks" }, rarity: rate((p) => p.skin.marks.freckles.density > 0 && p.skin.marks.freckles.spread === "nose-cheeks") },
      { id: "skin.marks/heavy-freckles", description: "heavy freckles over the whole face", sets: { "skin.marks.freckles.density": 1, "skin.marks.freckles.spread": "face" }, rarity: rate((p) => p.skin.marks.freckles.spread === "face" && p.skin.marks.freckles.density > 0) },
      { id: "skin.marks/beauty-mark", description: "one or two moles", sets: { "skin.marks.moles": 1 }, rarity: rate((p) => p.skin.marks.moles.length >= 1 && p.skin.marks.moles.length <= 2) },
      { id: "skin.marks/acne", description: "active acne", sets: { "skin.marks.acne": 0.7 }, rarity: rate((p) => p.skin.marks.acne > 0) },
      { id: "skin.marks/scar", description: "a scar", sets: { "skin.marks.scars": 1 }, rarity: rate((p) => p.skin.marks.scars.length > 0) },
      { id: "skin.marks/rosacea", description: "flush / rosacea", sets: { "skin.marks.flush": 0.8 }, rarity: rate((p) => p.skin.marks.flush >= 0.6) },
      { id: "skin.marks/vitiligo", description: "vitiligo", sets: { "skin.marks.vitiligo": 0.4 }, rarity: rate((p) => p.skin.marks.vitiligo > 0) },
      { id: "skin.marks/age-spots", description: "sun / age spots", sets: { "skin.marks.ageSpots": 0.8 }, rarity: rate((p) => p.skin.marks.ageSpots > 0) },
      { id: "skin.marks/clean-shaven", description: "clean shaven (no beard shadow)", sets: { "skin.marks.stubble": 0 }, rarity: rate((p) => p.skin.marks.stubble < 0.5) },
    ],
  });
  // body.neck: the neck's shape on top of the proportion record's neck length (segment `neck`, the skeleton's)
  const necks = { f: pop.f.map((p, s) => neckOf(s, { frame: "f", age: p.face.age })), m: pop.m.map((p, s) => neckOf(s, { frame: "m", age: p.face.age })) };
  const nrate = (pred: (v: Readonly<Record<NeckField, number>>, base: string | null) => boolean) => ({ f: +(necks.f.filter((n) => pred(n.var, n.base)).length / n).toFixed(3), m: +(necks.m.filter((q) => pred(q.var, q.base)).length / n).toFixed(3) });
  cats.push({
    id: "body.neck", owner: "face-variety",
    description: "The neck's shape on top of its length (the length is body.proportion's `neck` segment, which the skeleton reads): breadth and depth, the Adam's apple, the sternocleidomastoid, the trapezius' slope and bulk, the platysmal bands and neck lines as age cues, fullness under the chin. Offsets from the saved character's neck; the body base sets the means.",
    features: "Neck width against the jaw and shoulders, the throat in profile (Adam's apple, the chin-to-neck angle), the muscle cords at the sides, how the neck flares into the shoulders, lines and bands with age.",
    primitives: [
      { id: "body.neck.base", type: "enum", values: [...BODY_BASES], description: "the body base whose means the fields draw round (slim, athletic, average, curvy, heavy)" },
      ...NECK_FIELDS.map((f) => { const R = NECK_RANGES[f]; return { id: `body.neck.${f}`, type: "number" as const, range: [R.lo, R.hi] as const, unit: R.unit, description: `${R.ends[0]} .. ${R.ends[1]} (0 = the saved neck; 1 SD = ${R.sd} ${R.unit}). ${R.what}` }; }),
    ],
    recipes: [
      ...BODY_BASES.map((b) => ({ id: `body.neck/${b}`, description: `${b} build's neck`, sets: { "body.neck.base": b, ...Object.fromEntries(Object.entries(BASE_MEANS[b]).map(([f, v]) => [`body.neck.${f}`, v!])) }, rarity: nrate((_, base) => base === b) })),
      { id: "body.neck/swan", description: "long-looking slender neck", sets: { "body.neck.width": -0.1, "body.neck.depth": -0.08, "body.neck.trapSlope": -0.25, "body.neck.trapMass": -0.4 }, rarity: nrate((v) => v.width <= -0.08 && v.trapMass <= -0.2) },
      { id: "body.neck/bull", description: "thick, muscular neck", sets: { "body.neck.width": 0.15, "body.neck.depth": 0.12, "body.neck.trapMass": 0.7, "body.neck.scm": 0.002 }, rarity: nrate((v) => v.width >= 0.12 && v.trapMass >= 0.4) },
      { id: "body.neck/adams-apple", description: "prominent Adam's apple", sets: { "body.neck.laryngeal": 0.006 }, rarity: nrate((v) => v.laryngeal >= 0.0055) },
      { id: "body.neck/smooth-throat", description: "smooth throat", sets: { "body.neck.laryngeal": 0 }, rarity: nrate((v) => v.laryngeal <= 0.001) },
      { id: "body.neck/defined", description: "visible neck muscles", sets: { "body.neck.scm": 0.0022 }, rarity: nrate((v) => v.scm >= 0.0018) },
      { id: "body.neck/double-chin", description: "full under the chin", sets: { "body.neck.submental": 0.009 }, rarity: nrate((v) => v.submental >= 0.007) },
      { id: "body.neck/neck-lines", description: "horizontal neck lines", sets: { "body.neck.creases": 0.7 }, rarity: nrate((v) => v.creases >= 0.5) },
      { id: "body.neck/platysmal-bands", description: "visible platysmal bands (age)", sets: { "body.neck.platysma": 0.7 }, rarity: nrate((v) => v.platysma >= 0.5) },
    ],
  });
  return { schema: "keel.character.catalogue@1 (draft, same shape as character-look lookCatalogue)", source: "@keel-engine/entity/character-face faceCatalogue()", categories: cats };
}
void FACE_FIELDS;
