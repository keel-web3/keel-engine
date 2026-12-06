// [footwear] Her's seeded shoe pool (SYSTEM.md 9.y, owner 2026-12-05): the family is drawn from the mint seed by these
// weights, never hand-picked; the footwear generator (aa62943b33fa078da) varies each family by seed (sole height 4-8 cm
// front with heel and pitch to match, sole style flatform / lug / wedge / stacked, upper and closure lace / strap /
// buckle / mary-jane, tint within the family's palette, material matte / patent / suede). Every recipe stays DRAFT
// (never drawn by a seed) until footwear's look gate (24-seed sheet + each family full size standing, mid-stride and
// seated, critic >= 7). Him keeps the chelsea. Sandals need the bare-foot layer and cannot take a tucked hem (9.x).
import type { Dist, Pack, Primitive } from "../types.ts";
import { recipe } from "./util.ts";

const O = "footwear", N = "footwear.family";
export const FOOTWEAR_FAMILIES = ["normal-platform", "pink-platform", "platform-sandal", "pink-tennies"] as const;
/** The owner's starting weights for Her. Scoped to Her (SKYWAY skyway/src/character-recipes.ts footwear.family/her-pool),
 *  not to frame f: the family recipes here carry rarity 0; the footwear generator reads a footwear.family pick, else
 *  draws from this table. Him keeps the chelsea. */
export const HER_SHOE_POOL: Readonly<Record<(typeof FOOTWEAR_FAMILIES)[number], number>> = { "normal-platform": 0.4, "pink-platform": 0.32, "platform-sandal": 0.25, "pink-tennies": 0.03 };
const TXT: Record<string, [string, string[], string[]]> = {
  "normal-platform": ["normal platform shoe, black / white / neutral", ["a chunky platform sole", "black, white or neutral upper"], ["closed"]],
  "pink-platform": ["pink platform shoe", ["a chunky platform sole", "pink upper"], ["closed"]],
  "platform-sandal": ["platform sandal: bare toes on a platform sole, straps", ["bare toes and nails", "straps over the foot", "platform sole"], ["open", "bare-foot"]],
  "pink-tennies": ["pink tennies (sneakers), really rare", ["pink canvas or leather sneaker", "laces"], ["closed"]],
};
export const SOLE_STYLES = ["flatform", "lug", "wedge", "stacked"] as const;
export const CLOSURES = ["lace", "strap", "buckle", "mary-jane"] as const;
export const POOL_MATERIALS = ["matte", "patent", "suede"] as const;
const W = (vs: readonly string[]): Dist => ({ kind: "weighted", values: vs.map((v) => [v, 1] as const) });
/** per-family seeded variance (the footwear generator maps these onto KEEL footwear geometry and look; SKYWAY
 *  footwear.ts herShoeOf draws within it) */
export const POOL_VARIANCE: Readonly<Record<(typeof FOOTWEAR_FAMILIES)[number], { style: readonly (typeof SOLE_STYLES)[number][]; closure: readonly (typeof CLOSURES)[number][]; material: readonly (typeof POOL_MATERIALS)[number][] }>> = {
  "normal-platform": { style: SOLE_STYLES, closure: CLOSURES, material: POOL_MATERIALS },
  "pink-platform": { style: SOLE_STYLES, closure: CLOSURES, material: POOL_MATERIALS },
  "platform-sandal": { style: ["flatform", "wedge", "stacked"], closure: ["strap", "buckle"], material: POOL_MATERIALS },
  "pink-tennies": { style: ["flatform"], closure: ["lace"], material: ["matte", "suede"] },
};
const P = (id: string, type: Primitive["type"], description: string, vis128: Primitive["vis128"] = "high", scale?: Primitive["scale"]): Primitive =>
  ({ id, node: N, owner: O, type, stage: "footwear.last", status: "draft", description: `DRAFT (footwear generator maps it): ${description}`, vis128, tier: "core", ...(scale ? { scale } : {}) });
export const FOOTWEAR_POOL_PACK: Pack = {
  id: "footwear-pool", owner: O, version: "0.1.0", description: "Her's seeded shoe pool (SYSTEM.md 9.y): family weights; draft until footwear's look gate",
  primitives: [{
    id: "footwear.family", node: N, owner: O, type: { kind: "enum", values: [...FOOTWEAR_FAMILIES] }, stage: "footwear.last", status: "draft",
    description: "the shoe family drawn from the pool: normal-platform, pink-platform, platform-sandal (open, bare-foot layer), pink-tennies",
    vis128: "high", tier: "core",
    // 9.x: tucked needs a shaft at least as high as the ankle; a sandal has none
    allowed: [{ path: "wardrobe.bottom.hem", in: ["tucked"], values: ["normal-platform", "pink-platform", "pink-tennies"] }],
  },
  P("footwear.pool.soleFront", { kind: "number", lo: 0.04, hi: 0.08, unit: "m" }, "platform sole height at the front (m), 0.04-0.08; heel and pitch follow", "high", { kind: "linear", jnd: 0.004 }),
  { ...P("footwear.pool.soleStyle", { kind: "enum", values: [...SOLE_STYLES] }, "sole style: flatform (level slab), lug (cleated), wedge (rising to the heel), stacked (layered heel)"), stage: "footwear.last" },
  { ...P("footwear.pool.closure", { kind: "enum", values: [...CLOSURES] }, "upper closure: lace, strap, buckle, mary-jane (a strap across the instep)"), stage: "footwear.last" },
  { ...P("footwear.pool.tint", { kind: "number", lo: 0, hi: 1, unit: "" }, "tint: position within the family's palette (0 its first colour .. 1 its last)", "high", { kind: "linear", jnd: 0.08 }), stage: "footwear.material" },
  { ...P("footwear.pool.material", { kind: "enum", values: [...POOL_MATERIALS] }, "upper finish: matte, patent, suede", "medium"), stage: "footwear.material" },
  ],
  recipes: FOOTWEAR_FAMILIES.map((f) => recipe(N, f, O, `${TXT[f]![0]} (in Her's pool at ${HER_SHOE_POOL[f]})`, { "footwear.family": f }, { features: TXT[f]![1], tags: ["pool:her", ...TXT[f]![2]], status: "draft", rarity: { f: 0, m: 0 },
    open: ["footwear.pool.soleFront", "footwear.pool.soleStyle", "footwear.pool.closure", "footwear.pool.tint", "footwear.pool.material"],
    bias: { "footwear.pool.soleFront": { kind: "uniform", lo: 0.04, hi: 0.08 }, "footwear.pool.soleStyle": W(POOL_VARIANCE[f].style), "footwear.pool.closure": W(POOL_VARIANCE[f].closure), "footwear.pool.tint": { kind: "uniform", lo: 0, hi: 1 }, "footwear.pool.material": W(POOL_VARIANCE[f].material) } })),
};
