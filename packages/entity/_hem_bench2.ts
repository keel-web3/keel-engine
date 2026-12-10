// scratch (never committed): the raked test's deepest pre-push sample, and the bend inverse's secant steps
import { buildShoe, FOOT_MEAN, PROGRAMS, RES } from "@keel-engine/entity/footwear";
import { placedShoe, shoeField, placedValue } from "./src/garment/shoe-field.ts";
import { HemDrape, hemSurface, RIDE_UP } from "./src/garment/hem-drape.ts";
const b = buildShoe(FOOT_MEAN, PROGRAMS.blockboot, RES[2]), field = shoeField(b);
const mk = (lean: number) => ({ knee: [0, 0.42 * Math.cos(lean), 0.42 * Math.sin(lean)] as any, ankle: [0, 0, 0] as any, forward: [0, 0, 1] as any, shoe: { field, pose: placedShoe({ side: 1, t: [0, 0, 0] }) }, floorY: b.stance.floor, dt: 1 / 60, tier: "hero" as const, kneeFlex: lean ? Math.PI / 2 : 0, hipFlex: lean ? Math.PI / 2 : 0 });
for (const back of [0, 0.25, 0.5]) {
  (RIDE_UP as any).back = back;
  const h = new HemDrape({ fit: "straight", kneeR: 0.067, hemR: 0.064, breakAllowance: 0.055, seed: 7 });
  for (let i = 0; i < 30; i++) h.step(mk(0));
  for (let i = 0; i < 40; i++) h.step(mk(0.6));
  const s = hemSurface(h), half = h.spec.wall / 2; let worst = 0, wk = -1;
  for (let k = 0; k < s.rows * s.cols; k++) { const d = placedValue(mk(0.6).shoe, [s.p[k * 3]!, s.p[k * 3 + 1]!, s.p[k * 3 + 2]!]); if (half - d > worst) { worst = half - d; wk = k; } }
  const r = Math.floor(wk / s.cols), c = wk % s.cols, i = Math.round(r / 2), j = Math.floor(c / 3);
  const parts: string[] = [];
  for (let ii = Math.max(0, i - 1); ii <= Math.min(h.R - 1, i + 1); ii++) for (let jj = j - 1; jj <= j + 2; jj++) { const k = ii * h.N + (jj + h.N) % h.N; parts.push(`(${ii},${(jj + h.N) % h.N}) d=${(placedValue(mk(0.6).shoe, [h.x[k * 3]!, h.x[k * 3 + 1]!, h.x[k * 3 + 2]!]) * 1000).toFixed(1)} c=${h.contact[k]}`); }
  console.log(`back ${back}: worst ${(worst * 1000).toFixed(2)} mm at r${r} c${c} (y ${s.p[wk * 3 + 1]!.toFixed(3)}), rad ${(h.rad * 1000).toFixed(1)}; particles ${parts.join(" ")}`);
}
// secant steps of the bend inverse over a seated hem's samples
let steps = 0, calls = 0;
const pose = placedShoe({ side: 1, t: [0, 0, 0], bend: { axis: [1, 0, 0], angle: 0.6, y0: 0, y1: 0.075 } });
const inv = pose.inv.bind(pose);
for (let k = 0; k < 2000; k++) { const y = 0.12 * (k / 2000), q: any = [0.04 * Math.sin(k), y, 0.05 * Math.cos(k * 1.3)]; const o: any = [0, 0, 0]; const t0 = performance.now(); inv(q, o); steps += performance.now() - t0; calls++; }
console.log(`inv mean ${(steps / calls * 1000).toFixed(3)} us over ${calls}`);
