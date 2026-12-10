// scratch (never committed): pre-push worst and drawn depth, column-approximating vs column-interpolating surface
import { buildShoe, FOOT_MEAN, PROGRAMS, RES } from "@keel-engine/entity/footwear";
import { placedShoe, shoeField, placedValue } from "./src/garment/shoe-field.ts";
import { HemDrape, hemSurface, pushSurfaceOut, RIDE_UP } from "./src/garment/hem-drape.ts";
const CUT: any = { straight: { kneeR: 0.067, hemR: 0.064, brk: 0.055 }, baggy: { kneeR: 0.079, hemR: 0.08, brk: 0.085 } };
const fields = new Map<string, any>();
const shoe = (p: string) => { let s = fields.get(p); if (!s) { const b = buildShoe(FOOT_MEAN, (PROGRAMS as any)[p], RES[2]); s = { b, field: shoeField(b) }; fields.set(p, s); } return s; };
const mk = (p: string, lean: number) => { const s = shoe(p); return { knee: [0, 0.42 * Math.cos(lean), 0.42 * Math.sin(lean)] as any, ankle: [0, 0, 0] as any, forward: [0, 0, 1] as any, shoe: { field: s.field, pose: placedShoe({ side: 1, t: [0, 0, 0] }) }, floorY: s.b.stance.floor, dt: 1 / 60, tier: "hero" as const, kneeFlex: lean ? Math.PI / 2 : 0, hipFlex: lean ? Math.PI / 2 : 0 }; };
for (const interp of [true]) {

  const out: string[] = [];
  for (const [p, fit, lean, back] of [["blockboot", "straight", 0.6, 0], ["blockboot", "straight", 0.6, 0.25], ["blockboot", "straight", 0.6, 0.5], ["chelsea", "straight", 0, 0.5], ["chelsea", "baggy", 0, 0.5], ["sneaker", "baggy", 0, 0.5], ["blockboot", "baggy", 0, 0.5], ["chelsea", "baggy", 0.6, 0.5], ["sneaker", "straight", 0.6, 0.5]] as const) {
    (RIDE_UP as any).back = back;
    const c = CUT[fit], h = new HemDrape({ fit: fit as any, kneeR: c.kneeR, hemR: c.hemR, breakAllowance: c.brk, seed: 7 });
    for (let i = 0; i < 30; i++) h.step(mk(p, 0));
    if (lean) for (let i = 0; i < 40; i++) h.step(mk(p, lean));
    const f = mk(p, lean), s = hemSurface(h), r = pushSurfaceOut(h, s, f.shoe), half = h.spec.wall / 2;
    let drawn = 0; for (let k = 0; k < s.rows * s.cols; k++) { const d = placedValue(f.shoe, [s.p[k * 3]!, s.p[k * 3 + 1]!, s.p[k * 3 + 2]!]); if (half - d > drawn) drawn = half - d; }
    out.push(`${p}/${fit}/lean${lean}/back${back}: pre ${(r.worst * 1000).toFixed(2)} drawn ${(drawn * 1000).toFixed(2)}`);
  }
  console.log(`interp ${interp}: ${out.join(" | ")}`);
}
