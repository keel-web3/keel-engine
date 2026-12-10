// scratch (never committed): where pushSurfaceOut's time goes on a raked (seated-like) blockboot, and the raked test's
// pre-push worst per RIDE_UP.front
import { buildShoe, FOOT_MEAN, PROGRAMS, RES } from "@keel-engine/entity/footwear";
import { placedShoe, shoeField, placedValue, placedDistance } from "./src/garment/shoe-field.ts";
import { HemDrape, hemSurface, pushSurfaceOut, RIDE_UP } from "./src/garment/hem-drape.ts";
const b = buildShoe(FOOT_MEAN, PROGRAMS.blockboot, RES[2]), field = shoeField(b);
const CUT = { kneeR: 0.067, hemR: 0.064, brk: 0.055 };
const mk = (lean: number, bend: boolean) => {
  const pose = bend ? placedShoe({ side: 1, t: [0, 0, 0], bend: { axis: [1, 0, 0], angle: 0.6, y0: 0, y1: 0.075 } }) : placedShoe({ side: 1, t: [0, 0, 0] });
  return { knee: [0, 0.42 * Math.cos(lean), 0.42 * Math.sin(lean)] as any, ankle: [0, 0, 0] as any, forward: [0, 0, 1] as any, shoe: { field, pose }, floorY: b.stance.floor, dt: 1 / 60, tier: "hero" as const, kneeFlex: lean ? Math.PI / 2 : 0, hipFlex: lean ? Math.PI / 2 : 0 };
};
for (const front of [0, 0.5]) {
  (RIDE_UP as any).back = front;
  for (const [name, f] of [["stand", mk(0, false)], ["raked", mk(0.6, false)], ["raked+bend", mk(0.6, true)]] as const) {
    const h = new HemDrape({ fit: "straight", kneeR: CUT.kneeR, hemR: CUT.hemR, breakAllowance: CUT.brk, seed: 7 });
    for (let i = 0; i < 30; i++) h.step(mk(0, false));
    for (let i = 0; i < 40; i++) h.step(f);
    const s = hemSurface(h), p0 = Float64Array.from(s.p);
    const r = pushSurfaceOut(h, s, f.shoe);
    // timing: full push, value-only lookups over all samples, inv only
    const T = 200; let t0 = performance.now();
    for (let i = 0; i < T; i++) { s.p.set(p0); pushSurfaceOut(h, s, f.shoe); }
    const push = (performance.now() - t0) / T;
    const q: any = [0, 0, 0], o: any = [0, 0, 0], n: any = [0, 0, 0];
    t0 = performance.now(); for (let i = 0; i < T; i++) for (let k = 0; k < s.rows * s.cols; k++) { q[0] = p0[k * 3]; q[1] = p0[k * 3 + 1]; q[2] = p0[k * 3 + 2]; f.shoe.pose.inv(q, o); }
    const inv = (performance.now() - t0) / T;
    t0 = performance.now(); for (let i = 0; i < T; i++) for (let k = 0; k < s.rows * s.cols; k++) { q[0] = p0[k * 3]; q[1] = p0[k * 3 + 1]; q[2] = p0[k * 3 + 2]; placedValue(f.shoe, q); }
    const val = (performance.now() - t0) / T;
    t0 = performance.now(); for (let i = 0; i < T; i++) for (let k = 0; k < s.rows * s.cols; k++) { q[0] = p0[k * 3]; q[1] = p0[k * 3 + 1]; q[2] = p0[k * 3 + 2]; placedDistance(f.shoe, q, n); }
    const dist = (performance.now() - t0) / T;
    console.log(`back ${front} ${name}: pre-push worst ${(r.worst * 1000).toFixed(2)} mm moved ${r.count} checked ${r.checked}/${s.rows * s.cols} | push ${push.toFixed(3)} ms; all ${s.rows * s.cols} samples: inv ${inv.toFixed(3)} value ${val.toFixed(3)} distance ${dist.toFixed(3)} ms`);
  }
}
