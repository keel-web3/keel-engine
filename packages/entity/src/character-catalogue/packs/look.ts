// [look-variety] First-cut registration of @keel-engine/entity/character-look (skyway/bay07-look). The look engineer
// replaces this with lookCatalogue() emitting these types (agreed in NOTES 13:35); the generator stays lookOf.
import type { Pack, Primitive, Recipe, Value } from "../types.ts";
import { derivePrimitives, type PrimitiveMeta } from "../derive.ts";
import { leavesOf, recipe, slug, type Mod } from "./util.ts";
import { LOOK_SLOTS } from "./slots.ts";

const O = "look-variety";
const nodeOf = (p: string): string =>
  p.startsWith("look.hair.dye") ? "hair.dye" : p.startsWith("look.hair.facial") ? "facial-hair.colour" : p.startsWith("look.hair") ? "hair.colour"
  : p.startsWith("look.eyes") ? "look.eyes" : p.startsWith("look.hands.nails") ? "look.nails" : p.startsWith("look.hands.polish") || p.startsWith("look.toePolish") ? "look.polish"
  : p.startsWith("look.necklace") ? "accessories.jewellery.necklace" : p.startsWith("look.eyewear") ? "accessories.eyewear" : p.startsWith("look.headwear") ? "accessories.headwear" : p.startsWith("look.makeup") ? "look.makeup" : "look";
const stageOf = (p: string): string => p === "look.necklace.metal" ? "jewellery.material" : p.startsWith("look.necklace") ? "jewellery.fit" : p.startsWith("look.hands.nails") ? "look.nails" : p.startsWith("look.eyewear") && !/\.(frame|metal|lens)/.test(p) ? "look.eyewear" : p === "look.headwear.kind" ? "look.headwear" : "look.material";

const NECK_PRIOR = { unverified: "seed weights in character-look/necklace.ts (wear rate f 0.62 / m 0.34, length, chain, metal and pendant weights): a studio estimate, not a measured population" } as const;
const META: Record<string, PrimitiveMeta> = {
  "look.version": { type: { kind: "enum", values: ["keel.character.look@1"] }, description: "look record version", vis128: "none" },
  "look.hair.colour.mode": { type: { kind: "enum", values: ["rgb", "pigment"] }, description: "how the hair colour is given: rgb (a hand-tuned root/mid/tip ramp, the saved characters) or pigment (melanin model, everyone else)", vis128: "none" },
  "look.hair.colour.pigment.melanin.eu": { type: { kind: "number", lo: 0, hi: 10.35, unit: "eumelanin" }, scale: { kind: "log", jnd: 0.05 }, description: "eumelanin at the root: 0 platinum .. 0.3 brown .. 2 soft black .. 9 blue-black (black-brown pigment; seeds jitter ±15 %, so up to 10.35)", vis128: "high", tier: "core" },
  "look.hair.colour.pigment.melanin.pheo": { type: { kind: "number", lo: 0, hi: 1.5, unit: "pheomelanin" }, scale: { kind: "linear", jnd: 0.04 }, description: "pheomelanin (red-yellow): 0 ash .. 0.2 warm brown .. 0.45 copper/ginger .. 0.6 mahogany", vis128: "high", tier: "core" },
  "look.hair.colour.pigment.grey": { type: { kind: "number", lo: 0, hi: 1, unit: "share" }, scale: { kind: "linear", jnd: 0.06 }, description: "share of grey/white strands: 0 none, 0.3 salt and pepper, 0.95 silver", vis128: "high", tier: "core" },
  "look.hair.colour.pigment.sun": { type: { kind: "number", lo: 0, hi: 1, unit: "" }, description: "sun lightening toward the tips", vis128: "medium", tier: "core" },
  "look.hair.colour.pigment.jitter": { type: { kind: "number", lo: 0, hi: 1, unit: "" }, description: "per-strand colour variation", vis128: "low" },
  "look.hair.colour.root": { type: { kind: "rgb" }, description: "saved ramp: root colour (linear)", vis128: "high" },
  "look.hair.colour.mid": { type: { kind: "rgb" }, description: "saved ramp: mid-length colour (linear)", vis128: "high" },
  "look.hair.colour.tip": { type: { kind: "rgb" }, description: "saved ramp: tip colour (linear)", vis128: "high" },
  "look.hair.dye": { type: { kind: "present" }, description: "the hair is dyed (false: natural colour only)", vis128: "high", tier: "core" },
  "look.hair.dye.colour": { type: { kind: "rgb" }, description: "the dye colour on a fully lifted base (linear RGB)", vis128: "high", tier: "core" },
  "look.hair.dye.placement": { type: { kind: "enum", values: ["full", "streaks", "highlights", "balayage", "ombre", "money-pieces", "two-tone", "peekaboo", "tips"] }, description: "where the dye sits: full head, streaks, fine highlights, painted balayage, ombre (ends), money pieces (face-framing front), two-tone (split), peekaboo (under layer), tips", vis128: "high", tier: "core" },
  "look.hair.dye.lift": { type: { kind: "number", lo: 0, hi: 1, unit: "" }, description: "bleach before the dye: 0 none .. 1 white base", vis128: "medium", tier: "core" },
  "look.hair.dye.fade": { type: { kind: "number", lo: 0, hi: 1, unit: "" }, description: "how washed out the dye is", vis128: "medium", tier: "core" },
  "look.hair.dye.regrowth": { type: { kind: "number", lo: 0, hi: 0.1, unit: "m" }, description: "natural roots grown out (m)", vis128: "medium", tier: "core" },
  "look.hair.brows": { type: { kind: "rgb" }, description: "brow hair colour (linear); follows the natural shade", vis128: "medium", tier: "core" },
  "look.hair.facial.mode": { type: { kind: "enum", values: ["rgb", "pigment"] }, description: "beard colour mode", vis128: "none" },
  "look.hair.facial.dyed": { type: { kind: "bool" }, description: "the beard carries the hair's dye", vis128: "high", tier: "core" },
  "look.hair.facial.pigment.grey": { type: { kind: "number", lo: 0, hi: 1, unit: "share" }, description: "grey share in the beard", vis128: "high", tier: "core" },
  "look.eyes.mode": { type: { kind: "enum", values: ["rgb", "iris"] }, description: "eye colour mode: rgb (saved) or the iris model", vis128: "none" },
  "look.eyes.iris": { type: { kind: "json", shape: "RGB (rgb mode) | IrisSpec {outer, inner, collarette, limbal, crypts, fibres, pupil, otherEye?, sector?}" }, description: "the iris: in iris mode stroma melanin, lipochrome and scatter for the outer iris and the collarette, plus heterochromia", vis128: "medium", tier: "detail" },
  "look.eyes.name": { type: { kind: "json", shape: "string" }, description: "the iris colour family's name (dark-brown, hazel, blue...)", vis128: "medium" },
  "look.eyes.contacts": { type: { kind: "json", shape: "null | ContactLens" }, description: "coloured contact lenses or null", vis128: "medium" },
  "look.hands.nails.shape": { type: { kind: "enum", values: ["square", "squoval", "round", "oval", "almond", "coffin", "stiletto"] }, description: "nail plate shape at the free edge", vis128: "low", tier: "core" },
  "look.hands.nails.length": { type: { kind: "number", lo: 0.0002, hi: 0.014, unit: "m" }, scale: { kind: "log", jnd: 0.0004 }, description: "free edge past the fingertip (m): 0.0003 trimmed, 0.0012 short, 0.0025 medium, 0.0045 long, 0.007 extra-long", vis128: "low", tier: "core" },
  "look.hands.polish.kind": { type: { kind: "enum", values: ["none", "clear", "cream", "metallic", "chrome", "glitter", "french"] }, description: "polish kind", vis128: "low", tier: "core" },
  "look.hands.polish.colour": { type: { kind: "rgb" }, description: "lacquer colour (linear); for none: the bare bed", vis128: "low", tier: "core" },
  "look.hands.polish.chip": { type: { kind: "number", lo: 0, hi: 1, unit: "" }, description: "chipped / grown out", vis128: "none" },
  "look.toePolish": { type: { kind: "json", shape: '"match" | PolishSpec' }, description: "toenail polish: \"match\" the hands or its own polish (read by footwear)", vis128: "none" },
  "look.eyewear": { type: { kind: "present" }, description: "wears glasses or sunglasses", vis128: "high", tier: "core" },
  "look.eyewear.shape": { type: { kind: "enum", values: ["aviator", "wayfarer", "round", "cat-eye", "rectangular", "oversized", "rimless", "browline", "sport-wrap", "visor"] }, description: "frame shape", vis128: "high", tier: "core" },
  "look.eyewear.frame": { type: { kind: "json", shape: "FrameMaterial" }, description: "frame material and colour (acetate, metal, pattern)", vis128: "medium" },
  "look.eyewear.lens": { type: { kind: "json", shape: "LensSpec" }, description: "lens tint, gradient, mirror", vis128: "medium" },
  "look.eyewear.sizeK": { type: { kind: "number", lo: 0.7, hi: 1.4, unit: "x head width" }, description: "frame width over the head's", vis128: "medium", tier: "core" },
  "look.makeup.lip": { type: { kind: "json", shape: "null | RGB" }, description: "lip colour (linear) or null for natural", vis128: "medium", tier: "core" },
  "look.makeup.lipGloss": { type: { kind: "number", lo: 0, hi: 5, unit: "" }, description: "lip gloss 0.5 matte .. 4 wet", vis128: "low" },
  "look.makeup.liner": { type: { kind: "number", lo: 0, hi: 1, unit: "" }, description: "eyeliner strength", vis128: "medium", tier: "core" },
  "look.makeup.shadow": { type: { kind: "number", lo: 0, hi: 1, unit: "" }, description: "lid shadow strength", vis128: "medium", tier: "core" },
  // the necklace (character-look/necklace.ts, look variety's P0 under the jewellery engineer's node; SYSTEM.md §10).
  // Its seed weights are a studio estimate, not a measured population, so every prior here is unverified (amber).
  "look.necklace": { status: "draft", type: { kind: "present" }, description: "wears a necklace (false: none)", vis128: "high", tier: "core", prior: NECK_PRIOR },
  "look.necklace.length": { status: "draft", type: { kind: "number", lo: 0.3, hi: 0.86, unit: "m" }, scale: { kind: "linear", jnd: 0.01 }, description: "the chain's full loop length (m): collar 0.30-0.33, choker 0.35-0.38, princess 0.42-0.48 (rests at the collarbones), matinee 0.50-0.60 (top of the chest), opera 0.70-0.86", vis128: "medium", tier: "core", prior: NECK_PRIOR },
  "look.necklace.chain": { status: "draft", type: { kind: "enum", values: ["cable", "curb", "rope", "box", "snake", "bead", "figaro"] }, description: "chain type: cable (round links), curb (flat twisted links), rope (twisted strands), box (square links), snake (smooth tube), bead, figaro (long-short pattern)", vis128: "low", tier: "core", prior: NECK_PRIOR },
  "look.necklace.gauge": { status: "draft", type: { kind: "number", lo: 0.0007, hi: 0.0024, unit: "m" }, scale: { kind: "log", jnd: 0.0002 }, description: "chain width (m): fine 0.7 mm, light 1.1, medium 1.6, heavy 2.4", vis128: "low", tier: "detail", prior: NECK_PRIOR },
  "look.necklace.metal": { status: "draft", type: { kind: "enum", values: ["gold", "rose-gold", "silver", "platinum", "gunmetal"] }, description: "metal of chain and pendant", vis128: "medium", tier: "core", prior: NECK_PRIOR },
  "look.necklace.pendant": { status: "draft", type: { kind: "json", shape: "PendantSpec {kind: none|coin|drop|bar|solitaire|locket|cross|initial, size m (largest dimension, 0-0.035), mass g (0-12)}" }, description: "the pendant hanging at the front, or kind none", vis128: "medium", tier: "core", prior: NECK_PRIOR },
  "look.headwear.kind": { type: { kind: "enum", values: ["none", "cap", "beanie", "fez"] }, description: "headwear over the hair (fez: a fitted felt fez, perched)", vis128: "high", tier: "core" },
  "look.headwear.colour": { type: { kind: "rgb" }, description: "cap crown / knit colour (linear)", vis128: "high", tier: "core" },
};

export function lookPack(L: Mod, samples = 60): Pack {
  const recs = [L.HER_LOOK, L.HIM_LOOK];
  for (let i = 0; i < samples; i++) recs.push(L.lookOf(i, { frame: i % 2 ? "m" : "f" }));
  const primitives: Primitive[] = [...derivePrimitives({ section: "look", owner: O, samples: recs, meta: META, node: nodeOf, stage: stageOf, leaves: [/^look\.eyes\.(iris|iris2|contacts)$/, /^look\.toePolish$/, /^look\.eyewear\.(outline|centre|hinge|frame|metal|lens)$/, /^look\.makeup\.lip$/, /^look\.necklace\.pendant$/] }), ...LOOK_SLOTS];
  const R: Recipe[] = [];
  for (const [name, m] of Object.entries(L.NATURAL_SHADES as Record<string, { eu: number; pheo: number }>))
    R.push(recipe("hair.colour", slug(name), O, `natural ${name.replace(/-/g, " ")} hair`, { "look.hair.colour.mode": "pigment", "look.hair.colour.pigment.melanin.eu": m.eu, "look.hair.colour.pigment.melanin.pheo": m.pheo }, { features: [`${name.replace(/-/g, " ")} hair in neutral light`], tags: ["natural"], rarity: { f: 1, m: 1 }, open: ["look.hair.colour.pigment.grey", "look.hair.colour.pigment.sun"] }));
  R.push(recipe("hair.colour", "salt-and-pepper", O, "dark hair with a third grey", { "look.hair.colour.mode": "pigment", "look.hair.colour.pigment.grey": 0.45 }, { features: ["mixed dark and grey strands"], rarity: { f: 0.3, m: 0.6 } }));
  R.push(recipe("hair.colour", "silver", O, "fully grey / silver hair", { "look.hair.colour.mode": "pigment", "look.hair.colour.pigment.grey": 0.95 }, { features: ["silver-white hair"], rarity: { f: 0.2, m: 0.3 } }));
  const dyeBase = { "look.hair.dye": true, "look.hair.dye.lift": 0.92, "look.hair.dye.deposit": 1, "look.hair.dye.fade": 0.1, "look.hair.dye.glow": 0, "look.hair.dye.regrowth": 0, "look.hair.dye.params": [0.5, 0.5, 0.5, 0.37], "look.hair.dye.colour": [0.72, 0.12, 0.3] };
  const PLACE: Record<string, string> = { full: "the whole head dyed", streaks: "bold chunky streaks", highlights: "fine highlights through the lengths", balayage: "painted, sun-kissed lengths darker at the root", ombre: "dark roots fading into dyed ends", "money-pieces": "two bright face-framing front sections", "two-tone": "split dye, one colour each side", peekaboo: "colour hidden in the under layer", tips: "dyed ends only" };
  for (const [p, d] of Object.entries(PLACE)) R.push(recipe("hair.dye", p, O, d, { ...dyeBase, "look.hair.dye.placement": p, "look.hair.dye.params": [p === "money-pieces" ? 0.8 : 0.5, 0.5, p === "streaks" ? 5 : 0.5, 0.37] }, { features: [d], open: ["look.hair.dye.lift", "look.hair.dye.fade", "look.hair.dye.regrowth"], requires: ["node:hair.colour"] }));
  for (const [name, rgb] of Object.entries(L.DYE_COLOURS as Record<string, number[]>)) R.push(recipe("hair.dye-colour", slug(name), O, `${name.replace(/-/g, " ")} dye`, { "look.hair.dye.colour": rgb }, { features: [`${name} coloured sections`], tags: ["unnatural"], requires: ["node:hair.dye"] }));
  for (const rel of ["match", "darker", "grey-salted", "dyed"]) R.push(recipe("facial-hair.colour", rel, O, `beard colour: ${rel}`, rel === "dyed" ? { "look.hair.facial.mode": "pigment", "look.hair.facial.dyed": true } : { "look.hair.facial.mode": "pigment", "look.hair.facial.dyed": false }, { features: [rel === "match" ? "beard the same colour as the hair" : rel === "darker" ? "beard darker than the hair" : rel === "grey-salted" ? "beard greyer than the hair" : "beard dyed with the hair"] }));
  for (const [name, e] of Object.entries(L.EYE_COLOURS as Record<string, { outer: unknown; inner: unknown }>))
    R.push(recipe("look.eyes", slug(name), O, `${name.replace(/-/g, " ")} eyes`, { "look.eyes.mode": "iris", "look.eyes.iris": { outer: e.outer, inner: e.inner, collarette: 0.42, limbal: 0.65, crypts: 0.35, fibres: 0.65, pupil: 1 }, "look.eyes.name": name, "look.eyes.contacts": null }, { features: [`${name} iris`], rarity: { f: 1, m: 1 } }));
  for (const s of ["square", "squoval", "round", "oval", "almond", "coffin", "stiletto"]) for (const [ln, m] of Object.entries(L.NAIL_LENGTHS as Record<string, number>)) {
    if ((L.SHAPE_MIN_LENGTH?.[s] ?? 0) > m) continue;
    R.push(recipe("look.nails", `${s}-${ln}`, O, `${ln.replace("-", " ")} ${s} nails`, { "look.hands.nails.shape": s, "look.hands.nails.length": m, "look.hands.nails.thumb": m * 0.78 }, { features: [`${s} nail tips`, `${ln} free edge`] }));
  }
  for (const k of ["none", "clear", "cream", "metallic", "chrome", "glitter", "french"]) for (const [cn, rgb] of Object.entries(L.POLISH_COLOURS as Record<string, number[]>)) {
    if ((k === "none" || k === "clear") !== (cn === "bare-bed")) continue;
    if (k === "chrome" && !["silver", "gold", "rose-gold", "gunmetal"].includes(cn)) continue;
    const spec = L.polish(k, rgb, k === "french" ? { tip: L.POLISH_COLOURS.white ?? [0.9, 0.9, 0.88] } : {});
    R.push(recipe("look.polish", k === "none" || k === "clear" ? k : `${k}.${slug(cn)}`, O, k === "none" ? "bare nails" : `${k} ${cn.replace(/-/g, " ")} polish`, leavesOf("look.hands.polish", spec), { features: [k === "none" ? "unpolished nails" : `${cn} ${k} nails`] }));
  }
  for (const s of L.EYEWEAR_SHAPES as string[]) {
    const sun = !["rimless", "browline"].includes(s);
    const spec = L.eyewear(s, s === "aviator" || s === "rimless" ? "gold" : "black-acetate", sun ? "smoke" : "clear");
    R.push(recipe("accessories.eyewear", slug(s), O, `${s.replace(/-/g, " ")} ${sun ? "sunglasses" : "glasses"}`, { "look.eyewear": true, ...leavesOf("look.eyewear", spec, (p) => /\.(outline|centre|hinge|frame|metal|lens)$/.test(p)) }, { features: [`${s} frame shape`], open: ["look.eyewear.frame", "look.eyewear.lens", "look.eyewear.sizeK"] }));
  }
  R.push(recipe("accessories.eyewear", "none", O, "no glasses", { "look.eyewear": false }, { features: ["no glasses"] }));
  R.push(recipe("accessories.headwear", "none", O, "bare head", { "look.headwear.kind": "none", "look.headwear.colour": [0, 0, 0] }, { features: ["no hat"] }));
  R.push(recipe("accessories.headwear", "cap", O, "baseball cap", { "look.headwear.kind": "cap" }, { features: ["a peaked cap"], open: ["look.headwear.colour"] }));
  R.push(recipe("accessories.headwear", "beanie", O, "knit beanie", { "look.headwear.kind": "beanie" }, { features: ["a knit beanie"], open: ["look.headwear.colour"] }));
  // (made for Kebab Guy, 2026-12-10: a generator asset, pin-only (assets.ts randomPick false) until registered)
  R.push(recipe("accessories.headwear", "fez", O, "red felt fez: short flat-topped crown, perched back on the crown", { "look.headwear.kind": "fez" }, { features: ["a short red felt fez worn far back"], tags: ["custom:kebab-guy"], open: ["look.headwear.colour", "look.headwear.crown", "look.headwear.top", "look.headwear.perch", "look.headwear.diameter", "look.headwear.back", "look.headwear.tilt"] }));
  // necklace recipes, when the look module has the necklace (skyway/bay07-look f876a091 on); rarity = the seed's own
  // weights (wear rate x band share), cited as an unverified prior
  // the necklace is not integrated yet (keel-integ-b5): its fields and recipes stay draft and unreferenced
  const n0 = R.length;
  if (L.NECKLACE_LENGTHS && L.HER_NECKLACE) {
    const N = "accessories.jewellery.necklace", wear = { f: 0.62, m: 0.34 };
    const BAND: Record<string, { f: number; m: number }> = { collar: { f: 0.04, m: 0 }, choker: { f: 0.16, m: 0.06 }, princess: { f: 0.46, m: 0.3 }, matinee: { f: 0.24, m: 0.46 }, opera: { f: 0.1, m: 0.18 } };
    const BAND_TXT: Record<string, string> = { collar: "tight round the neck", choker: "at the base of the neck", princess: "at the collarbones", matinee: "on the upper chest", opera: "long, to the sternum or below" };
    const open = ["look.necklace.chain", "look.necklace.gauge", "look.necklace.metal", "look.necklace.pendant"];
    // a pick is a complete necklace (keel.character@1 has no partial sub-record: a seed that drew none has nothing to
    // overlay), so every recipe starts from a plain one: princess-length light gold cable, no pendant
    const base: Record<string, Value> = { "look.necklace": true, ...leavesOf("look.necklace", { length: 0.45, chain: "cable", gauge: 0.0011, metal: "gold", pendant: { kind: "none", size: 0, mass: 0 } }, (p) => p === "look.necklace.pendant") };
    R.push(recipe(N, "none", O, "no necklace", { "look.necklace": false }, { features: ["bare neck, no chain"], rarity: { f: 1 - wear.f, m: 1 - wear.m }, prior: NECK_PRIOR }));
    for (const [band, [a, b]] of Object.entries(L.NECKLACE_LENGTHS as Record<string, [number, number]>)) {
      const w = BAND[band] ?? { f: 0, m: 0 };
      R.push(recipe(N, band, O, `${band} necklace, ${BAND_TXT[band] ?? band} (${Math.round(a * 100)}-${Math.round(b * 100)} cm loop)`, { ...base, "look.necklace.length": +((a + b) / 2).toFixed(3) }, { features: [`a chain ${BAND_TXT[band] ?? band}`], open, rarity: { f: +(w.f * wear.f).toFixed(4), m: +(w.m * wear.m).toFixed(4) }, prior: NECK_PRIOR }));
    }
    for (const c of L.CHAIN_TYPES as string[]) R.push(recipe(N, c, O, `${c} chain`, { ...base, "look.necklace.chain": c }, { features: [`a ${c} chain`], open: ["look.necklace.length", "look.necklace.gauge", "look.necklace.metal", "look.necklace.pendant"] }));
    for (const k of (L.PENDANT_KINDS as string[]).filter((k) => k !== "none")) R.push(recipe(N, `pendant-${k}`, O, `necklace with a ${k} pendant`, { ...base, "look.necklace.pendant": { kind: k, size: k === "solitaire" ? 0.006 : 0.015, mass: k === "solitaire" ? 0.5 : 1.5 } }, { features: [`a ${k} pendant at the front`], open: ["look.necklace.length", "look.necklace.chain", "look.necklace.metal"] }));
    R.push(recipe(N, "her-saved", O, "Her's saved necklace: thin gold cable, 43 cm, 15 mm sun coin", { "look.necklace": true, ...leavesOf("look.necklace", L.HER_NECKLACE, (p) => p === "look.necklace.pendant") }, { features: ["thin gold chain", "small gold coin pendant below the notch"], tags: ["saved"] }));
  }
  for (let i = n0; i < R.length; i++) R[i] = { ...R[i]!, status: "draft" };
  R.push(recipe("look.makeup", "bare", O, "no make-up", { "look.makeup.lip": null, "look.makeup.liner": 0, "look.makeup.shadow": 0 }, { features: ["natural lips, no liner"] }));
  R.push(recipe("look.makeup", "red-lip-liner", O, "red lip with liner and lid shadow", { "look.makeup.lip": [0.42, 0.03, 0.065], "look.makeup.lipGloss": 2.6, "look.makeup.liner": 1, "look.makeup.shadow": 1 }, { features: ["red lips", "dark eyeliner"] }));
  R.push(recipe("look.makeup", "smoky", O, "smoky eye, nude lip", { "look.makeup.lip": [0.33, 0.15, 0.13], "look.makeup.liner": 0.9, "look.makeup.shadow": 0.9, "look.makeup.shadowColour": [0.06, 0.05, 0.055] }, { features: ["dark smoky lids"] }));
  return {
    id: "look", owner: O, version: "1.0.0", description: "keel.character@1 look: hair colour and dye, eyes, nails and polish, eyewear, make-up, headwear (first cut by the recipe architect; the look engineer takes it over)",
    primitives, recipes: R,
    generators: [{ section: "look", seed: (seed, frame) => L.lookOf(seed, { frame }), validate: () => [] }],
  };
}
