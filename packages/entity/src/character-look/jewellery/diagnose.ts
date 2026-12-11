// Jewellery diagnose: one finding shape for every program (clipping, floating, wrong layer, size outside its band,
// swept tunnels), each naming the rule and the file and function that owns the fix (SYSTEM.md sections 3, 9 and 10).
export interface JewelleryFinding {
  readonly rule: string;
  /** what was measured (in `unit`) */
  readonly value: number;
  /** the pass limit: value >= limit unless `max` */
  readonly limit: number;
  readonly max?: boolean;
  readonly unit: "mm" | "g" | "deg" | "bool" | "count" | "ms";
  readonly ok: boolean;
  /** the item (side, site, kind) the finding is about */
  readonly item: string;
  readonly owner: string;
  readonly note?: string;
}
export const OWNER = {
  site: "entity/character-look/jewellery/ear.ts: resolveSite",
  hoop: "entity/character-look/jewellery/ear.ts: solveHoop",
  drop: "entity/character-look/jewellery/ear.ts: DropSim",
  build: "entity/character-look/jewellery/ear.ts: earringParts",
  seed: "entity/character-look/jewellery/ear.ts: seedEarJewellery",
  watch: "entity/character-look/jewellery/watch.ts: fitWatch",
  strap: "entity/character-look/jewellery/watch.ts: strapPath",
  ring: "entity/character-look/jewellery/ring.ts: fitRings",
  ringBuild: "entity/character-look/jewellery/ring.ts: ringParts",
  ringSeed: "entity/character-look/jewellery/ring.ts: seedRings",
  layer: "entity/character-look/jewellery/layers.ts: JEWELLERY_LAYERS",
} as const;
export function finding(rule: string, item: string, value: number, limit: number, unit: JewelleryFinding["unit"], owner: string, o: { max?: boolean; note?: string } = {}): JewelleryFinding {
  const ok = o.max ? value <= limit : value >= limit;
  return { rule, item, value: +value.toFixed(3), limit, unit, ok, owner, ...(o.max ? { max: true } : {}), ...(o.note ? { note: o.note } : {}) };
}
export const failed = (fs: readonly JewelleryFinding[]) => fs.filter((f) => !f.ok);

/** The collision contract's layer order (SYSTEM.md section 9): jewellery is an accessory, outside the outermost garment. */
export const JEWELLERY_LAYERS = ["skin", "base", "mid", "outer", "accessory"] as const;
export type JewelleryLayer = (typeof JEWELLERY_LAYERS)[number];
/** Where each piece sits in the stack (a watch may be worn under the cuff: then its layer is the one it is under + 0.5). */
export const LAYER_OF = { earring: "accessory", piercing: "skin", necklace: "accessory", bracelet: "accessory", ring: "accessory", watch: "accessory" } as const;
