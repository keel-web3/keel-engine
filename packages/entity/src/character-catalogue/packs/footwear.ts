// [footwear] First-cut registration of @keel-engine/entity/footwear (skyway/bay07-footwear 678fae7a): 15 programs,
// their colourways, 5 upper materials, and the geometry fields (the last's cache key). The footwear engineer takes it over.
import type { Pack, Recipe } from "../types.ts";
import { derivePrimitives, type PrimitiveMeta } from "../derive.ts";
import { leavesOf, recipe, type Mod } from "./util.ts";

const O = "footwear";
const TXT: Record<string, string> = {
  sneaker: "court sneaker on a stitched cupsole", hightop: "basketball high-top over the ankle", runner: "running shoe on a thick foam midsole", slipon: "canvas slip-on with elastic gores",
  chelsea: "Chelsea boot with side gores", combat: "laced combat boot to mid-shin, lug sole", blockboot: "block-heel ankle boot with a side zip", loafer: "penny loafer", driver: "driving moccasin",
  mule: "block-heel mule, backless", slide: "pool slide, one wide band", flipflop: "flip-flop, thong post", strappy: "strappy heeled sandal with an ankle strap", gladiator: "flat gladiator sandal to mid-shin", platform: "platform sandal",
};
export function footwearPack(F: Mod, samples = 60): Pack {
  const META: Record<string, PrimitiveMeta> = {
    "footwear.geometry.program": { type: { kind: "enum", values: Object.keys(F.PROGRAMS) }, description: "the shoe program", vis128: "high", tier: "core", node: "footwear.program" },
    "footwear.geometry.toe": { type: { kind: "enum", values: ["round", "almond", "square"] }, description: "toe shape", vis128: "low", tier: "core" },
    "footwear.geometry.heel": { type: { kind: "number", lo: 0, hi: 0.12, unit: "m" }, scale: { kind: "linear", jnd: 0.006 }, description: "floor to the heel seat (m): 0.013 flat .. 0.055 block .. 0.085 platform", vis128: "medium", tier: "core" },
    "footwear.geometry.sole": { type: { kind: "number", lo: 0, hi: 0.06, unit: "m" }, description: "forefoot stack under the ball (m)", vis128: "medium", tier: "core" },
    "footwear.geometry.shaft": { type: { kind: "number", lo: -0.06, hi: 0.2, unit: "m" }, scale: { kind: "linear", jnd: 0.01 }, description: "collar / shaft top over the ankle joint (m; negative: below the ankle)", vis128: "high", tier: "core" },
    "footwear.geometry.spring": { type: { kind: "number", lo: 0, hi: 0.03, unit: "m" }, description: "toe rise off the floor (m)", vis128: "low" },
    "footwear.geometry.eyelets": { type: { kind: "int", lo: 0, hi: 14 }, description: "lace pairs", vis128: "low" },
    "footwear.look.suede": { type: { kind: "number", lo: 0, hi: 1, unit: "" }, description: "0 smooth leather .. 1 suede / nubuck", vis128: "low", tier: "core" },
    "footwear.look.gloss": { type: { kind: "number", lo: 0, hi: 1, unit: "" }, description: "leather gloss 0 matte .. 1 polished", vis128: "low", tier: "core" },
    "footwear.look.material": { type: { kind: "enum", values: [...F.UPPER_MATERIALS] }, description: "upper material", vis128: "low", tier: "core", node: "footwear.material" },
  };
  for (const s of F.SLOTS as string[]) META[`footwear.look.palette.${s}`] = { type: { kind: "rgb" }, description: `colour of the ${s} panel (linear)`, vis128: s === "upper" || s === "outsole" ? "high" : "medium", tier: s === "upper" || s === "outsole" ? "core" : "detail", node: "footwear.colourway" };
  const recs: unknown[] = []; for (let i = 0; i < samples; i++) recs.push(F.footwearOf(i));
  const primitives = derivePrimitives({ section: "footwear", owner: O, samples: recs, meta: META, node: (p) => (p.startsWith("footwear.look") ? "footwear.colourway" : "footwear.fit"), stage: (p) => (p.startsWith("footwear.look") ? "footwear.material" : "footwear.last") });
  const R: Recipe[] = [];
  for (const [id, g] of Object.entries(F.PROGRAMS as Record<string, object>)) {
    R.push(recipe("footwear.program", id, O, TXT[id] ?? id, leavesOf("footwear.geometry", g), { features: [TXT[id] ?? id], tags: [F.OPEN_PROGRAMS.has(id) ? "open" : "closed"], rarity: { f: 1, m: F.OPEN_PROGRAMS.has(id) && id !== "slide" && id !== "flipflop" ? 0.3 : 1 } }));
    (F.PALETTES[id] as readonly (readonly [object, number, number])[]).forEach(([pal, suede, gloss], i) =>
      R.push(recipe("footwear.colourway", `${id}.${i + 1}`, O, `${id} colourway ${i + 1}`, { ...leavesOf("footwear.look.palette", pal), "footwear.look.suede": suede, "footwear.look.gloss": gloss }, { requires: [`footwear.program/${id}`], features: ["upper and sole colours of this colourway"] })));
  }
  for (const mtl of F.UPPER_MATERIALS as string[]) R.push(recipe("footwear.material", mtl, O, `${mtl} upper`, { "footwear.look.material": mtl }, { features: [{ leather: "smooth leather sheen", suede: "napped matte suede", canvas: "woven canvas", rubber: "moulded rubber", patent: "mirror-gloss patent" }[mtl] ?? mtl] }));
  return { id: "footwear", owner: O, version: "1.0.0", description: "keel.character@1 footwear (first cut by the recipe architect; the footwear engineer takes it over)", primitives, recipes: R, generators: [{ section: "footwear", seed: (seed) => F.footwearOf(seed) }] };
}
