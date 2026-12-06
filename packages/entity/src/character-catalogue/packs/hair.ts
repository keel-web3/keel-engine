// [hair] First-cut registration of @keel-engine/entity/character-hair (skyway/bay07-hair d9cc7422): the cut family,
// lengths, texture with its curl, tie, bangs, part, loss, and the 15 beard programs. Named styles (hair.style/*)
// compose them. The hair engineer takes this file over and adds styles as they land (ponytail family, braids...).
import type { Pack, Primitive, Recipe, Value } from "../types.ts";
import { derivePrimitives, type PrimitiveMeta } from "../derive.ts";
import { recipe, uni, type Mod } from "./util.ts";

const O = "hair";
const nodeOf = (p: string): string =>
  p.startsWith("hair.beard") ? "facial-hair.style" : p.startsWith("hair.style.length") ? "hair.length" : p.startsWith("hair.style.curl") || p === "hair.style.texture" || p === "hair.style.frizz" ? "hair.texture"
  : p === "hair.style.tie" ? "hair.tie" : p.startsWith("hair.style.bangs") ? "hair.bangs" : p.startsWith("hair.style.part") ? "hair.part"
  : p === "hair.style.recession" || p === "hair.style.thinning" ? "hair.loss" : p === "hair.style.tuck" ? "hair.tuck" : p.startsWith("hair.style.drape") ? "hair.drape" : "hair.cut";
const stageOf = (p: string): string => (p.startsWith("hair.beard") ? "hair.beard" : "hair.groom");
const m = (lo: number, hi: number, d: string, o: PrimitiveMeta = {}): PrimitiveMeta => ({ type: { kind: "number", lo, hi, unit: "m" }, scale: { kind: "log", jnd: Math.max(0.001, lo * 0.15) }, description: d, vis128: "high", tier: "core", ...o });
const f01 = (d: string, vis: PrimitiveMeta["vis128"] = "medium", tier: "core" | "detail" = "core"): PrimitiveMeta => ({ type: { kind: "number", lo: 0, hi: 1, unit: "" }, scale: { kind: "linear", jnd: 0.08 }, description: d, vis128: vis, tier });

export function hairPack(H: Mod, samples = 80): Pack {
  const META: Record<string, PrimitiveMeta> = {
    "hair.style.cut": { type: { kind: "enum", values: [...H.CUTS] }, description: "the style family: long, mid, lob, bob, shag, pixie, crop, quiff, slick-back, undercut, buzz, fade, afro, bald", vis128: "high", tier: "core" },
    "hair.style.length.top": m(0, 1, "straightened length on the crown (m)"),
    "hair.style.length.front": m(0, 1, "straightened length over the forehead (m)"),
    "hair.style.length.sides": m(0, 1, "straightened length at the sides (m)"),
    "hair.style.length.back": m(0, 1, "straightened length at the back (m): 0.5 mid-back, 0.3 shoulder blades, 0.2 shoulders, 0.12 chin"),
    "hair.style.part.kind": { type: { kind: "enum", values: [...H.PARTS] }, description: "parting", vis128: "medium", tier: "core" },
    "hair.style.part.x": { type: { kind: "number", lo: -0.06, hi: 0.06, unit: "m" }, description: "parting line x in head space (+ the character's left)", vis128: "medium" },
    "hair.style.texture": { type: { kind: "enum", values: [...H.TEXTURES] }, description: "straight, wavy (S-waves), curly (ringlets), coily (tight coils)", vis128: "high", tier: "core" },
    "hair.style.curl.radius": m(0, 0.03, "curl helix radius (m); 0 straight", { vis128: "medium" }),
    "hair.style.curl.pitch": m(0, 0.4, "curl pitch along the strand (m): short = tight", { vis128: "medium", tier: "detail" }),
    "hair.style.volume": f01("0 sleek .. 1 big: root lift and thickness", "high"),
    "hair.style.layering": f01("0 one length .. 1 heavily layered"),
    "hair.style.bangs.kind": { type: { kind: "enum", values: [...H.BANGS] }, description: "fringe: none, blunt, curtain, side-swept, wispy", vis128: "high", tier: "core" },
    "hair.style.bangs.length": m(0, 0.2, "fringe length (m)", { vis128: "medium" }),
    "hair.style.tuck": { type: { kind: "json", shape: '"none" | "under:<layer>[@region+region]" (entity/contact parseTuck; the region list is exactly what the checker tucks)' }, description: "where the hair lies in the clothing stack: none = over the outermost layer; under:outer@collar+upper-back = tucked into the back collar; under:outer = inside an open outer layer", vis128: "medium", tier: "detail" },
    "hair.style.tie": { type: { kind: "enum", values: [...H.TIES] }, description: "none, ponytail, high-ponytail, low-ponytail, bun, top-knot, braid", vis128: "high", tier: "core" },
    "hair.style.fade.height": m(0, 0.1, "fade / undercut height above the hairline (m)", { vis128: "medium" }),
    "hair.style.fade.length": m(0, 0.05, "fade / undercut side length (m)", { vis128: "medium", tier: "detail" }),
    "hair.style.recession": f01("0 full hairline .. 1 bald on top", "high"),
    "hair.style.thinning": f01("diffuse thinning over the crown", "medium"),
    "hair.style.density": { type: { kind: "number", lo: 0.5, hi: 1.5, unit: "x" }, description: "strands per area (1 typical)", vis128: "medium", tier: "detail" },
    "hair.style.frizz": f01("frizz and flyaways", "low", "detail"),
    "hair.style.sweep": { type: { kind: "number", lo: -1, hi: 1, unit: "" }, description: "comb direction: -1 forward .. 0 natural .. 1 slicked back", vis128: "medium", tier: "core" },
    "hair.style.legacy": { type: { kind: "enum", values: ["her", "him"] }, description: "the saved film groom (rendered by the film's own code)", vis128: "none" },
    "hair.beard.kind": { type: { kind: "enum", values: [...H.BEARDS] }, description: "facial-hair program", vis128: "high", tier: "core" },
    "hair.beard.length.chin": m(0, 0.15, "beard length at the chin (m)"),
    "hair.beard.length.cheek": m(0, 0.05, "beard length on the cheeks (m)"),
    "hair.beard.length.moustache": m(0, 0.05, "moustache length (m)"),
    "hair.beard.density": f01("patchy .. dense", "high"),
    "hair.beard.sideburns": f01("sideburns: none .. full to the jaw", "medium"),
    "hair.beard.cheekLine": f01("cheek line low (trimmed) .. high (natural)", "low", "detail"),
    "hair.beard.neckline": f01("neckline natural .. crisp", "low", "detail"),
    "hair.beard.legacy": { type: { kind: "enum", values: ["him"] }, description: "the saved film beard", vis128: "none" },
  };
  const recs: unknown[] = [H.HER_HAIR, H.HIM_HAIR];
  for (let i = 0; i < samples; i++) recs.push(H.hairOf(i, { frame: i % 2 ? "m" : "f" }));
  const primitives: Primitive[] = derivePrimitives({ section: "hair", owner: O, samples: recs, meta: META, node: nodeOf, stage: stageOf });
  const R: Recipe[] = [];
  const CUT_TXT: Record<string, [string, string[]]> = {
    long: ["long hair past the shoulder blades", ["ends at mid-back or chest"]], mid: ["shoulder-to-collarbone length", ["ends at the collarbone"]], lob: ["long bob at the collarbone", ["blunt ends near the shoulders"]],
    bob: ["chin-length bob", ["ends at the jaw"]], shag: ["layered shag", ["choppy layers, shorter on top"]], pixie: ["pixie cut", ["very short, longer on top"]],
    crop: ["textured crop", ["short all over, a little longer on top"]], quiff: ["quiff", ["short sides, front swept up"]], "slick-back": ["slicked back", ["combed straight back"]],
    undercut: ["undercut", ["longer top, shaved sides"]], buzz: ["buzz cut", ["a few mm all over"]], fade: ["skin fade", ["sides fade to skin"]], afro: ["afro", ["round full volume of curls or coils"]], bald: ["bald", ["no hair on top"]],
  };
  const LEN: Record<string, [number, number]> = { long: [0.38, 0.62], mid: [0.22, 0.34], lob: [0.17, 0.24], bob: [0.11, 0.17], shag: [0.16, 0.3], pixie: [0.015, 0.03], crop: [0.012, 0.02], quiff: [0.012, 0.025], "slick-back": [0.06, 0.1], undercut: [0.003, 0.008], buzz: [0.003, 0.009], fade: [0.004, 0.012], afro: [0.1, 0.22], bald: [0.002, 0.005] };
  for (const c of H.CUTS as string[]) R.push(recipe("hair.cut", c, O, CUT_TXT[c]?.[0] ?? c, { "hair.style.cut": c }, { features: CUT_TXT[c]?.[1] ?? [], bias: { "hair.style.length.back": uni(...(LEN[c] ?? [0.1, 0.3])) }, open: ["hair.style.length.top", "hair.style.length.front", "hair.style.length.sides", "hair.style.length.back", "hair.style.volume", "hair.style.layering"], rarity: { f: 1, m: 1 } }));
  for (const t of H.TEXTURES as string[]) { const cr = H.CURL_RANGES[t]; R.push(recipe("hair.texture", t, O, `${t} hair`, { "hair.style.texture": t }, { features: [{ straight: "hangs straight", wavy: "loose S-waves", curly: "defined ringlets", coily: "tight coils, strong shrinkage" }[t] ?? t], bias: { "hair.style.curl.radius": uni(cr.radius[0], cr.radius[1]), "hair.style.curl.pitch": uni(cr.pitch[0], cr.pitch[1]) }, open: ["hair.style.curl.radius", "hair.style.curl.pitch", "hair.style.frizz"] })); }
  const TIE_TXT: Record<string, string> = { none: "worn loose", ponytail: "ponytail at the back of the head", "high-ponytail": "high ponytail at the crown", "low-ponytail": "low ponytail at the nape", bun: "bun at the back", "top-knot": "top knot on the crown", braid: "single braid down the back" };
  for (const t of H.TIES as string[]) R.push(recipe("hair.tie", t, O, TIE_TXT[t] ?? t, { "hair.style.tie": t }, { features: [TIE_TXT[t] ?? t], ...(t === "none" ? {} : { excludes: ["hair.cut/buzz", "hair.cut/fade", "hair.cut/bald", "hair.cut/crop", "hair.cut/pixie"] }) }));
  for (const b of H.BANGS as string[]) R.push(recipe("hair.bangs", b, O, b === "none" ? "no fringe" : `${b} fringe`, { "hair.style.bangs.kind": b, ...(b === "none" ? { "hair.style.bangs.length": 0 } : {}) }, { features: [b === "none" ? "forehead clear" : `${b} fringe over the forehead`], open: b === "none" ? [] : ["hair.style.bangs.length"] }));
  for (const p of H.PARTS as string[]) R.push(recipe("hair.part", p, O, p === "none" ? "no parting" : `${p} parting`, { "hair.style.part.kind": p }, { features: [p === "none" ? "no visible parting" : `parting on the ${p}`], open: ["hair.style.part.x"] }));
  for (const k of H.BEARDS as string[]) {
    const L = (H.BEARD_LEN as Record<string, { chin: [number, number]; cheek: [number, number]; mous: [number, number] }> | undefined)?.[k];
    const sets: Record<string, Value> = { "hair.beard.kind": k };
    R.push(recipe("facial-hair.style", k, O, k === "none" ? "clean shaven" : k.replace(/-/g, " "), sets, { features: [k === "none" ? "no facial hair" : `${k.replace(/-/g, " ")} facial hair`], ...(L ? { bias: { "hair.beard.length.chin": uni(L.chin[0], L.chin[1]), "hair.beard.length.cheek": uni(L.cheek[0], L.cheek[1]), "hair.beard.length.moustache": uni(L.mous[0], L.mous[1]) } } : {}), open: k === "none" ? [] : ["hair.beard.length.chin", "hair.beard.length.cheek", "hair.beard.length.moustache", "hair.beard.density"] }));
  }
  // named styles: compositions of the parts (the owner's "hair.style/over-shoulder-ponytail" family lands here)
  const S = (slug: string, d: string, uses: string[], sets: Record<string, Value>, features: string[]) => R.push(recipe("hair.style", slug, O, d, sets, { uses, features, tags: ["named-style"] }));
  S("sleek-centre-ponytail", "long sleek hair, centre part, mid ponytail (Her's film style)", ["hair.cut/long", "hair.texture/wavy", "hair.tie/ponytail", "hair.part/centre", "hair.bangs/none"], { "hair.style.volume": 0.25, "hair.style.sweep": 0.4 }, ["hair pulled back into a tail", "centre parting", "smooth crown"]);
  S("high-ponytail", "long hair in a high ponytail", ["hair.cut/long", "hair.tie/high-ponytail", "hair.part/none", "hair.bangs/none"], { "hair.style.sweep": 0.8 }, ["tail from the crown", "hair swept up from the face"]);
  S("low-ponytail", "long hair in a low ponytail at the nape", ["hair.cut/long", "hair.tie/low-ponytail", "hair.part/centre"], {}, ["tail at the nape"]);
  S("long-braid", "long hair in a single braid", ["hair.cut/long", "hair.tie/braid", "hair.part/centre"], {}, ["a plait down the back"]);
  S("curtain-bang-shag", "layered shag with curtain bangs", ["hair.cut/shag", "hair.texture/wavy", "hair.bangs/curtain", "hair.tie/none"], { "hair.style.layering": 0.8 }, ["choppy layers", "fringe parted in the middle"]);
  S("blunt-bob", "chin bob with a blunt fringe", ["hair.cut/bob", "hair.texture/straight", "hair.bangs/blunt", "hair.tie/none"], { "hair.style.layering": 0.05 }, ["chin-length blunt ends", "straight fringe"]);
  S("coily-afro", "full rounded afro of coils", ["hair.cut/afro", "hair.texture/coily", "hair.tie/none", "hair.part/none"], { "hair.style.volume": 0.9 }, ["round volume", "tight coils"]);
  S("skin-fade-crop", "skin fade with a textured top", ["hair.cut/fade", "hair.texture/straight", "hair.part/none", "hair.bangs/none"], {}, ["sides faded to skin", "short top"]);
  S("buzz", "even buzz cut", ["hair.cut/buzz", "hair.texture/straight", "hair.part/none", "hair.bangs/none"], {}, ["a few millimetres all over"]);
  S("slick-back", "slicked back mid-length", ["hair.cut/slick-back", "hair.texture/straight", "hair.part/none"], { "hair.style.sweep": 1 }, ["combed straight back, wet look"]);
  // tucks (SYSTEM.md §9, hair engineer): every option DRAFT (resolvable by a pick, never drawn by a seed) until its look
  // gate >= 7; inside and one-side stay draft until the wardrobe has a real open outer layer (coordinator, 2026-12-05)
  if (recs.some((r) => (r as { style?: { tuck?: unknown } }).style?.tuck !== undefined)) {
    const CHECK = "wardrobe.outer.closure (draft field: the clothing engineer's jacket closure state) and SKYWAY driver.ts tuckOptionsOf (Driver.tuckOptions(), a reason per option) until the wardrobe publishes openings";
    const OPEN = "valid only if the outer layer is open down the front from collar to hem (< 20 % of the front centre line covered)";
    const T: [string, string, string, string, string[]][] = [
      ["over", "none", "hair over the outermost layer", "always valid", ["hair lying over the jacket or top"]],
      ["collar", "under:outer@collar+upper-back", "tucked into the back collar: in at the collar, down the back inside the garment, compressed at the collar", "valid if the outermost garment stands off the skin at the back collar by >= 3 mm (a compressed lock) less its wall", ["hair disappearing into the back of the collar"]],
      ["inside", "under:outer", "inside an open outer layer, over the layer below, the lengths coming out at the opening", OPEN, ["hair inside an open jacket"]],
      ["side.l", "under:outer@shoulder.l+upper-arm.l", "left side inside the open outer layer, right side over it", OPEN, ["hair inside the jacket on the left only"]],
      ["side.r", "under:outer@shoulder.r+upper-arm.r", "right side inside the open outer layer, left side over it", OPEN, ["hair inside the jacket on the right only"]],
    ];
    for (const [sl, v, d, rule, feat] of T) {
      const open = sl === "inside" || sl.startsWith("side");
      R.push(recipe("hair.tuck", sl, O, d, { "hair.style.tuck": v }, { features: feat, status: "draft", valid: { rule, checker: CHECK }, tags: open ? ["needs-open-outer"] : ["gating"], ...(open ? { requires: ['prim:wardrobe.outer.closure="open"'] } : {}) }));
    }
  }
  // hair.drape/front.l, front.r (approved, own look gate): registered when the groom's drape field lands in the record
  return {
    id: "hair", owner: O, version: "1.0.0", description: "keel.character@1 hair style and beard (first cut by the recipe architect; the hair engineer takes it over)",
    primitives, recipes: R,
    generators: [{ section: "hair", seed: (seed, frame) => H.hairOf(seed, { frame }), validate: (s) => (H.validateHair(s) as { check: string; detail: string }[]).map((i) => `${i.check}: ${i.detail}`) }],
  };
}
