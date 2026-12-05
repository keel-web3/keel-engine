// [look-variety] First-cut registration of @keel-engine/entity/character-look (skyway/bay07-look). The look engineer
// replaces this with lookCatalogue() emitting these types (agreed in NOTES 13:35); the generator stays lookOf.
import type { Pack, Primitive, Recipe } from "../types.ts";
import { derivePrimitives, type PrimitiveMeta } from "../derive.ts";
import { leavesOf, recipe, slug, type Mod } from "./util.ts";

const O = "look-variety";
const nodeOf = (p: string): string =>
  p.startsWith("look.hair.dye") ? "hair.dye" : p.startsWith("look.hair.facial") ? "facial-hair.colour" : p.startsWith("look.hair") ? "hair.colour"
  : p.startsWith("look.eyes") ? "look.eyes" : p.startsWith("look.hands.nails") ? "look.nails" : p.startsWith("look.hands.polish") || p.startsWith("look.toePolish") ? "look.polish"
  : p.startsWith("look.eyewear") ? "accessories.eyewear" : p.startsWith("look.headwear") ? "accessories.headwear" : p.startsWith("look.makeup") ? "look.makeup" : "look";
const stageOf = (p: string): string => p.startsWith("look.hands.nails") ? "look.nails" : p.startsWith("look.eyewear") && !/\.(frame|metal|lens)/.test(p) ? "look.eyewear" : p === "look.headwear.kind" ? "look.headwear" : "look.material";

const META: Record<string, PrimitiveMeta> = {
  "look.version": { type: { kind: "enum", values: ["keel.character.look@1"] }, description: "look record version", vis128: "none" },
  "look.hair.colour.mode": { type: { kind: "enum", values: ["rgb", "pigment"] }, description: "how the hair colour is given: rgb (a hand-tuned root/mid/tip ramp, the saved characters) or pigment (melanin model, everyone else)", vis128: "none" },
  "look.hair.colour.pigment.melanin.eu": { type: { kind: "number", lo: 0, hi: 9, unit: "eumelanin" }, scale: { kind: "log", jnd: 0.05 }, description: "eumelanin at the root: 0 platinum .. 0.3 brown .. 2 soft black .. 9 blue-black (black-brown pigment)", vis128: "high", tier: "core" },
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
  "look.headwear.kind": { type: { kind: "enum", values: ["none", "cap", "beanie"] }, description: "headwear over the hair", vis128: "high", tier: "core" },
  "look.headwear.colour": { type: { kind: "rgb" }, description: "cap crown / knit colour (linear)", vis128: "high", tier: "core" },
};

export function lookPack(L: Mod, samples = 60): Pack {
  const recs = [L.HER_LOOK, L.HIM_LOOK];
  for (let i = 0; i < samples; i++) recs.push(L.lookOf(i, { frame: i % 2 ? "m" : "f" }));
  const primitives: Primitive[] = derivePrimitives({ section: "look", owner: O, samples: recs, meta: META, node: nodeOf, stage: stageOf, leaves: [/^look\.eyes\.(iris|iris2|contacts)$/, /^look\.toePolish$/, /^look\.eyewear\.(outline|centre|hinge|frame|metal|lens)$/, /^look\.makeup\.lip$/] });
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
  R.push(recipe("look.makeup", "bare", O, "no make-up", { "look.makeup.lip": null, "look.makeup.liner": 0, "look.makeup.shadow": 0 }, { features: ["natural lips, no liner"] }));
  R.push(recipe("look.makeup", "red-lip-liner", O, "red lip with liner and lid shadow", { "look.makeup.lip": [0.42, 0.03, 0.065], "look.makeup.lipGloss": 2.6, "look.makeup.liner": 1, "look.makeup.shadow": 1 }, { features: ["red lips", "dark eyeliner"] }));
  R.push(recipe("look.makeup", "smoky", O, "smoky eye, nude lip", { "look.makeup.lip": [0.33, 0.15, 0.13], "look.makeup.liner": 0.9, "look.makeup.shadow": 0.9, "look.makeup.shadowColour": [0.06, 0.05, 0.055] }, { features: ["dark smoky lids"] }));
  return {
    id: "look", owner: O, version: "1.0.0", description: "keel.character@1 look: hair colour and dye, eyes, nails and polish, eyewear, make-up, headwear (first cut by the recipe architect; the look engineer takes it over)",
    primitives, recipes: R,
    generators: [{ section: "look", seed: (seed, frame) => L.lookOf(seed, { frame }), validate: () => [] }],
  };
}
