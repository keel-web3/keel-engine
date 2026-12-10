// scratch (never committed): the bend inverse's root-table seed, on and off, on a seated (bent, raked) blockboot hem
import { buildShoe, FOOT_MEAN, PROGRAMS, RES } from "@keel-engine/entity/footwear";
import { placedShoe, shoeField, PLACED_STATS } from "./src/garment/shoe-field.ts";
import { HemDrape, hemSurface, pushSurfaceOut } from "./src/garment/hem-drape.ts";
const b = buildShoe(FOOT_MEAN, PROGRAMS.blockboot, RES[2]), field = shoeField(b);
const frame = (pose: any, i: number) => ({ knee: [0.01 * Math.sin(i * 0.2), 0.42 * Math.cos(0.6), 0.42 * Math.sin(0.6)] as any, ankle: [0, 0, 0] as any, forward: [0, 0, 1] as any, shoe: { field, pose }, floorY: b.stance.floor, dt: 1 / 60, tier: "hero" as const, kneeFlex: Math.PI / 2, hipFlex: Math.PI / 2 });
for (const seed of [false, true, false, true]) {
  PLACED_STATS.seed = seed;
  const pose = placedShoe({ side: 1, t: [0, 0, 0], bend: { axis: [1, 0, 0], angle: 0.6, y0: 0, y1: 0.075 } });
  const h = new HemDrape({ fit: "straight", kneeR: 0.067, hemR: 0.064, breakAllowance: 0.055, seed: 7 });
  const t0 = performance.now(); for (let i = 0; i < 40; i++) h.step(frame(pose, 0)); const cold = performance.now() - t0;
  PLACED_STATS.inverses = 0; PLACED_STATS.secantSteps = 0;
  let step = 0, surf = 0, push = 0; const F = 240; const s = hemSurface(h);
  for (let i = 1; i <= F; i++) {
    const f = frame(pose, i);
    let t = performance.now(); h.step(f); step += performance.now() - t;
    t = performance.now(); hemSurface(h, 3, 2, s); surf += performance.now() - t;
    t = performance.now(); pushSurfaceOut(h, s, f.shoe); push += performance.now() - t;
  }
  console.log(`seed ${seed}: per leg-frame step ${(step / F).toFixed(4)} surface ${(surf / F).toFixed(4)} push ${(push / F).toFixed(4)} ms; bend inverses ${PLACED_STATS.inverses} secant steps/inverse ${(PLACED_STATS.secantSteps / Math.max(1, PLACED_STATS.inverses)).toFixed(2)}; first build+settle ${cold.toFixed(1)} ms; x0 ${h.x[100]!.toFixed(12)}`);
}
