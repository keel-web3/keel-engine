// [idle] First-cut registration of the idle animator's seeded personality (@keel-engine/entity idles.ts,
// skyway/bay07-idles fd8a1088): IdleStyle's fields under performance.idle.*, personality archetypes as biased recipes.
import type { Pack, Recipe } from "../types.ts";
import { derivePrimitives, type PrimitiveMeta } from "../derive.ts";
import { recipe, uni, type Mod } from "./util.ts";

const O = "idle";
export function idlePack(I: Mod, samples = 30): Pack {
  const f = (d: string, lo = 0, hi = 1): PrimitiveMeta => ({ type: { kind: "number", lo, hi, unit: "" }, description: d, vis128: "medium", tier: "core" });
  const META: Record<string, PrimitiveMeta> = {
    "performance.idle.energy": f("0 calm .. 1 restless: tempo, shift and step rates"),
    "performance.idle.tempo": f("overall idle tempo (x)", 0.5, 1.5),
    "performance.idle.stepChance": f("chance of a step on a weight shift", 0, 0.9),
    "performance.idle.poiShare": f("share of glances at points of interest (curiosity)", 0, 0.95),
    "performance.idle.fatigue": f("how much they tire (slumps, resets)", 0, 1.5),
    "performance.idle.breathsPerMin": f("breaths per minute", 10, 18),
  };
  const recs: unknown[] = [{ idle: I.IDLE_STYLE }]; for (let i = 0; i < samples; i++) recs.push({ idle: I.idlePersonality(i) });
  const primitives = derivePrimitives({ section: "performance", owner: O, samples: recs, meta: META, node: () => "performance.idle", stage: () => "performance.idle", leaves: [/\.(shiftEvery|shiftTime|stepTime|settleEvery|fixation|blinkEvery|fidgetEvery|holdEvery|holdTime|fatigueEvery|resetTime)$/] });
  const R: Recipe[] = [
    recipe("performance.idle", "calm", O, "calm: slow shifts, few fidgets", {}, { bias: { "performance.idle.energy": uni(0, 0.3), "performance.idle.stepChance": uni(0.1, 0.25) }, features: ["still, composed posture"], rarity: { f: 1, m: 1 }, status: "draft" }),
    recipe("performance.idle", "restless", O, "restless: frequent shifts and steps", {}, { bias: { "performance.idle.energy": uni(0.7, 1), "performance.idle.stepChance": uni(0.4, 0.8) }, features: ["shifting weight, fidgeting"], rarity: { f: 1, m: 1 }, status: "draft" }),
    recipe("performance.idle", "curious", O, "curious: looks around a lot", {}, { bias: { "performance.idle.poiShare": uni(0.6, 0.9) }, features: ["looking around"], rarity: { f: 1, m: 1 }, status: "draft" }),
    recipe("performance.idle", "tired", O, "tires quickly", {}, { bias: { "performance.idle.fatigue": uni(1, 1.5) }, features: ["slumping"], rarity: { f: 1, m: 1 }, status: "draft" }),
  ];
  return { id: "idle", owner: O, version: "1.0.0", description: "performance.idle: seeded idle personality (first cut; the idle animator takes it over)", primitives, recipes: R, generators: [{ section: "performance", seed: (seed) => ({ idle: I.idlePersonality(seed) }) }] };
}
