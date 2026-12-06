// [footwear] Her's seeded shoe pool (SYSTEM.md 9.y, owner 2026-12-05): the family is drawn from the mint seed by these
// weights, never hand-picked; the footwear generator (aa62943b33fa078da) varies each family by seed (sole height 4-8 cm
// front with heel and pitch to match, sole style flatform / lug / wedge / stacked, upper and closure lace / strap /
// buckle / mary-jane, tint within the family's palette, material matte / patent / suede). Every recipe stays DRAFT
// (never drawn by a seed) until footwear's look gate (24-seed sheet + each family full size standing, mid-stride and
// seated, critic >= 7). Him keeps the chelsea. Sandals need the bare-foot layer and cannot take a tucked hem (9.x).
import type { Pack } from "../types.ts";
import { recipe } from "./util.ts";

const O = "footwear", N = "footwear.family";
export const FOOTWEAR_FAMILIES = ["normal-platform", "pink-platform", "platform-sandal", "pink-tennies"] as const;
/** The owner's starting weights for Her (frame f); 0 for m (Him keeps the chelsea). */
export const HER_SHOE_POOL: Readonly<Record<(typeof FOOTWEAR_FAMILIES)[number], number>> = { "normal-platform": 0.4, "pink-platform": 0.32, "platform-sandal": 0.25, "pink-tennies": 0.03 };
const TXT: Record<string, [string, string[], string[]]> = {
  "normal-platform": ["normal platform shoe, black / white / neutral", ["a chunky platform sole", "black, white or neutral upper"], ["closed"]],
  "pink-platform": ["pink platform shoe", ["a chunky platform sole", "pink upper"], ["closed"]],
  "platform-sandal": ["platform sandal: bare toes on a platform sole, straps", ["bare toes and nails", "straps over the foot", "platform sole"], ["open", "bare-foot"]],
  "pink-tennies": ["pink tennies (sneakers), really rare", ["pink canvas or leather sneaker", "laces"], ["closed"]],
};
export const FOOTWEAR_POOL_PACK: Pack = {
  id: "footwear-pool", owner: O, version: "0.1.0", description: "Her's seeded shoe pool (SYSTEM.md 9.y): family weights; draft until footwear's look gate",
  primitives: [{
    id: "footwear.family", node: N, owner: O, type: { kind: "enum", values: [...FOOTWEAR_FAMILIES] }, stage: "footwear.last", status: "draft",
    description: "the shoe family drawn from the pool: normal-platform, pink-platform, platform-sandal (open, bare-foot layer), pink-tennies",
    vis128: "high", tier: "core",
    // 9.x: tucked needs a shaft at least as high as the ankle; a sandal has none
    allowed: [{ path: "wardrobe.bottom.hem", in: ["tucked"], values: ["normal-platform", "pink-platform", "pink-tennies"] }],
  }],
  recipes: FOOTWEAR_FAMILIES.map((f) => recipe(N, f, O, `${TXT[f]![0]} (Her's pool weight ${HER_SHOE_POOL[f]})`, { "footwear.family": f }, { features: TXT[f]![1], tags: ["pool:her", ...TXT[f]![2]], status: "draft", rarity: { f: HER_SHOE_POOL[f], m: 0 } })),
};
