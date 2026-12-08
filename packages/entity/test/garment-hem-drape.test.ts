// garment/hem-drape and garment/shoe-field (SYSTEM.md §9.z): the shoe field is exact near the surface and solid inside
// (the foot), whether or not the mesh is watertight; it moves rigidly (and through footwear's bend and pitch) without a
// rebuild. The hem ring drapes round real KEEL shoes standing and with the shin raked: never into the shoe, no gap at
// the heel for straight and baggy cuts, skinny settles close, a long baggy hem stacks; deterministic, warm-started,
// tiered; the diagnose names hem.intersect, hem.gap (heel) and hem.state-illegal.
import { test } from "node:test";
import assert from "node:assert/strict";
import { buildShoe, FOOT_MEAN, PROGRAMS, RES, type BuiltShoe, type ProgramId } from "@keel-engine/entity/footwear";
import { buildShoeField, placedDistance, placedShoe, sampleField, shoeField, type FieldSurface, type PlacedField, type V3 } from "../src/garment/shoe-field.ts";
import { assignHemTiers, HEM_FRAME_CAP_MS, HEM_PHONE_MS, HEM_TIER_SOLVE, HemBudget, HemDrape, hemTierForPx, hemReport, hemSurface, hemTubeIndices, pushSurfaceOut, rideUp, RIDE_UP, denimLaws, type HemFit, type HemFrame } from "../src/garment/hem-drape.ts";

// a box as triangles; `hollow`: two nested boxes (a double wall) with the top face of both cut away (a collar opening)
function box(h: V3, c: V3 = [0, 0, 0], skipTop = false, flip = false): { P: number[]; I: number[] } {
  const P: number[] = [], I: number[] = [];
  const quad = (a: V3, b: V3, cc: V3, d: V3) => { const o = P.length / 3; P.push(...a, ...b, ...cc, ...d); if (flip) I.push(o, o + 2, o + 1, o, o + 3, o + 2); else I.push(o, o + 1, o + 2, o, o + 2, o + 3); };
  const v = (sx: number, sy: number, sz: number): V3 => [c[0] + sx * h[0], c[1] + sy * h[1], c[2] + sz * h[2]];
  quad(v(-1, -1, -1), v(1, -1, -1), v(1, -1, 1), v(-1, -1, 1));
  if (!skipTop) quad(v(-1, 1, -1), v(-1, 1, 1), v(1, 1, 1), v(1, 1, -1));
  quad(v(-1, -1, -1), v(-1, 1, -1), v(1, 1, -1), v(1, -1, -1));
  quad(v(-1, -1, 1), v(1, -1, 1), v(1, 1, 1), v(-1, 1, 1));
  quad(v(-1, -1, -1), v(-1, -1, 1), v(-1, 1, 1), v(-1, 1, -1));
  quad(v(1, -1, -1), v(1, 1, -1), v(1, 1, 1), v(1, -1, 1));
  return { P, I };
}
const surf = (b: { P: number[]; I: number[] }, tag: 0 | 1 = 0): FieldSurface => ({ positions: b.P, index: b.I, tag });

test("shoe field: exact near a closed box, signed, with a gradient pointing out", () => {
  const f = buildShoeField([surf(box([0.04, 0.03, 0.06]))], { cell: 0.004 });
  const g = new Float64Array(3);
  // 1 cm outside the +x face, on its middle
  let d = sampleField(f, 0.05, 0, 0, g);
  assert.ok(Math.abs(d - 0.01) < 0.0015, `outside ${d}`);
  assert.ok(g[0]! > 0.8, `gradient out ${[...g]}`);
  // 1 cm inside the +x face
  d = sampleField(f, 0.03, 0, 0, g);
  assert.ok(d < 0 && Math.abs(d + 0.01) < 0.003, `inside ${d}`);
  // deep inside (past the exact band): still negative, still a gradient toward the nearest face
  d = sampleField(f, 0.0, 0.0, 0.035, g);
  assert.ok(d < -0.015, `deep ${d}`);
  assert.ok(g[2]! > 0.5, `deep gradient toward +z ${[...g]}`);
});

test("shoe field: a double-walled shell open at the top floods as outside unless the foot is declared solid", () => {
  const outer = box([0.04, 0.05, 0.06], [0, 0, 0], true), inner = box([0.035, 0.05, 0.055], [0, 0.005, 0], true, true);
  const open = buildShoeField([surf(outer), surf(inner)], { cell: 0.004 });
  const g = new Float64Array(3);
  assert.ok(sampleField(open, 0, -0.01, 0, g) > 0, "the cavity reads outside through the opening");
  const solid = buildShoeField([surf(outer), surf(inner)], { cell: 0.004, solid: (x, y, z) => Math.abs(x) < 0.035 && Math.abs(z) < 0.055 && y < 0.045 && y > -0.045 });
  const d = sampleField(solid, 0, -0.01, 0, g);
  assert.ok(d < -0.02, `the cavity is solid (${d}), measured to the outer face, not the buried inner one`);
});

test("shoe field: tags, and placement (mirror, shaft bend, pitch, frame) round-trips without a rebuild", () => {
  const f = buildShoeField([surf(box([0.04, 0.03, 0.06])), surf(box([0.01, 0.01, 0.01], [0, 0.05, 0]), 1)], { cell: 0.004 });
  const tag = new Uint8Array(1), g = new Float64Array(3);
  sampleField(f, 0, 0.065, 0, g, tag); assert.equal(tag[0], 1, "near the skin box: skin");
  sampleField(f, 0.05, 0, 0, g, tag); assert.equal(tag[0], 0, "near the shoe: shoe");
  const c = Math.cos(0.4), s = Math.sin(0.4);
  const pose = placedShoe({ side: -1, R: [c, 0, -s, 0, 1, 0, s, 0, c], t: [0.3, 0.1, -0.2], bend: { axis: [1, 0, 0], angle: 0.5, y0: 0, y1: 0.075 }, pitch: 0.3, pivot: [0, -0.09, -0.06] });
  for (const p of [[0.02, 0.06, 0.01], [-0.03, -0.05, 0.12], [0.01, 0.09, -0.04]] as V3[]) {
    const q = pose.fwd(p, [0, 0, 0]), back = pose.inv(q, [0, 0, 0]);
    for (let k = 0; k < 3; k++) assert.ok(Math.abs(back[k]! - p[k]!) < 1e-6, `round trip ${p} -> ${back}`);
  }
  // the placed distance equals the built-frame distance at the mapped point
  const pf: PlacedField = { field: f, pose }, n: V3 = [0, 0, 0];
  const q = pose.fwd([0.05, 0, 0], [0, 0, 0]);
  assert.ok(Math.abs(placedDistance(pf, q, n) - 0.01) < 0.0015);
});

// ---- the ring on real KEEL shoes -------------------------------------------------------------------------------------
const shoes = new Map<ProgramId, { b: BuiltShoe; field: ReturnType<typeof shoeField> }>();
function shoe(p: ProgramId) {
  let s = shoes.get(p);
  if (!s) { const b = buildShoe(FOOT_MEAN, PROGRAMS[p], RES[2]); s = { b, field: shoeField(b) }; shoes.set(p, s); }
  return s;
}
// clothing's PANT_PROFILES (kneeShin, hemBooted) and a break per cut (PANT_BREAK_RANGE's upper half)
const CUT: Record<HemFit, { kneeR: number; hemR: number; brk: number }> = {
  skinny: { kneeR: 0.056, hemR: 0.046, brk: 0.01 }, slim: { kneeR: 0.061, hemR: 0.054, brk: 0.03 },
  straight: { kneeR: 0.067, hemR: 0.064, brk: 0.055 }, baggy: { kneeR: 0.079, hemR: 0.08, brk: 0.085 },
};
function frame(p: ProgramId, o: Partial<HemFrame> & { lean?: number } = {}): HemFrame {
  const s = shoe(p), lean = o.lean ?? 0, pose = placedShoe({ side: 1, t: [0, 0, 0] });
  return {
    knee: [0, 0.42 * Math.cos(lean), 0.42 * Math.sin(lean)], ankle: [0, 0, 0], forward: [0, 0, 1],
    shoe: { field: s.field, pose },
    floorY: s.b.stance.floor, dt: 1 / 60, tier: "hero", ...o,
  };
}
function settle(fit: HemFit, f: HemFrame, frames = 30, seed = 7, brk?: number) {
  const c = CUT[fit], h = new HemDrape({ fit, kneeR: c.kneeR, hemR: c.hemR, breakAllowance: brk ?? c.brk, seed });
  for (let i = 0; i < frames; i++) h.step(f);
  return h;
}
const edgeRadius = (h: HemDrape) => {
  let r = 0; const N = h.N, a = h.axis;
  for (let j = 0; j < N; j++) {
    const o = ((h.R - 1) * N + j) * 3, x = h.x[o]! - h.seam[0], y = h.x[o + 1]! - h.seam[1], z = h.x[o + 2]! - h.seam[2], t = x * a[0] + y * a[1] + z * a[2];
    r += Math.hypot(x - a[0] * t, y - a[1] * t, z - a[2] * t);
  }
  return r / N;
};

test("the hem surface and outer wall face out around a tilted shin", () => {
  const h = settle("baggy", frame("blockboot", {lean:.35}), 1);
  const surface = hemSurface(h);
  const indices = hemTubeIndices(surface.rows, surface.cols);
  for (let col = 0; col < surface.cols; col++) {
    const i=col*3;
    const radial = [surface.p[i]!-h.seam[0],surface.p[i+1]!-h.seam[1],surface.p[i+2]!-h.seam[2]];
    const normal = surface.n.subarray(i,i+3);
    const direction = radial.reduce((sum, axis, k) => sum + axis*normal[k]!, 0) / Math.hypot(...radial);
    assert.ok(direction > .8, `outward hem normal at column ${col}: ${direction}`);
    const faceDot=(start:number)=>{
      const [a,b,c]=Array.from(indices.subarray(start,start+3),vertex=>vertex%(surface.rows*surface.cols)*3);
      const u=[0,1,2].map(k=>surface.p[b!+k]!-surface.p[a!+k]!);
      const v=[0,1,2].map(k=>surface.p[c!+k]!-surface.p[a!+k]!);
      return (u[1]!*v[2]!-u[2]!*v[1]!)*normal[0]!
        +(u[2]!*v[0]!-u[0]!*v[2]!)*normal[1]!
        +(u[0]!*v[1]!-u[1]!*v[0]!)*normal[2]!;
    };
    assert.ok(faceDot(col*12)>0,`outer front face at column ${col}`);
    assert.ok(faceDot(col*12+6)<0,`inner front face at column ${col}`);
  }
});

test("standing over closed boots and a sneaker: never into the shoe, no heel gap for straight and baggy, a break at the front", { timeout: 60_000 }, () => {
  for (const p of ["chelsea", "blockboot", "sneaker"] as ProgramId[]) {
    for (const fit of ["straight", "baggy"] as HemFit[]) {
      const f = frame(p), h = settle(fit, f), s = hemSurface(h), pushed = pushSurfaceOut(h, s, f.shoe), rep = hemReport(h, f, { surface: s, pushed });
      assert.ok(pushed.worst < 0.008, `${p} ${fit}: the render pass pushed ${pushed.count} samples, worst ${pushed.worst}`);
      const bad = rep.findings.filter((x) => x.rule !== "hem.state-illegal");
      assert.deepEqual(bad, [], `${p} ${fit}: ${JSON.stringify(bad)}`);
      assert.ok(rep.frontContact, `${p} ${fit}: the front rests on the shoe`);
      assert.ok(rep.gapByCol[h.N / 2]! <= 0.003, `${p} ${fit}: the heel is covered (gap ${rep.gapByCol[h.N / 2]})`);
      // the back drapes lower than the front sits (over the front, and over the back)
      const yEdge = (j: number) => Math.min(h.x[((h.R - 1) * h.N + j) * 3 + 1]!, h.x[((h.R - 2) * h.N + j) * 3 + 1]!);
      assert.ok(yEdge(h.N / 2) < yEdge(0) + 0.002, `${p} ${fit}: back ${yEdge(h.N / 2)} vs front ${yEdge(0)}`);
    }
  }
});

test("skinny and slim settle close to the leg; a long baggy hem stacks; a short skinny over a low sneaker shows the gap rule", { timeout: 60_000 }, () => {
  for (const fit of ["skinny", "slim"] as HemFit[]) {
    const h = settle(fit, frame("chelsea"));
    assert.ok(edgeRadius(h) < CUT[fit].hemR + 0.008, `${fit} hem edge radius ${edgeRadius(h)}`);
    assert.equal(hemReport(h, frame("chelsea")).findings.filter((x) => x.rule === "hem.intersect").length, 0);
  }
  const f = frame("chelsea"), long = settle("baggy", f, 40, 7, 0.16), rep = hemReport(long, f);
  assert.equal(rep.state, "stack", `compression ${rep.compression} reversals ${rep.reversals}`);
  assert.equal(rep.findings.filter((x) => x.rule === "hem.intersect").length, 0, "a stack never goes into the shoe");
  // a skinny cut 4 cm short of the ankle over a sneaker: skin between the hem and the low collar, named at the heel
  const fs = frame("sneaker"), h = settle("skinny", fs, 30, 7, -0.04), r2 = hemReport(h, fs);
  const gap = r2.findings.find((x) => x.rule === "hem.gap");
  assert.ok(r2.state === "cropped" || gap, `state ${r2.state}`);
  if (r2.state !== "cropped") assert.match(gap!.where, /heel|deg/);
});

test("raked shin (seated-like), ride-up and re-settle: the hem lifts by the ride-up and stays out of the shoe", { timeout: 60_000 }, () => {
  const stand = frame("blockboot"), seated = frame("blockboot", { lean: 0.6, kneeFlex: Math.PI / 2, hipFlex: Math.PI / 2 });
  const h = settle("straight", stand);
  const L0 = h.length;
  for (let i = 0; i < 40; i++) h.step(seated);
  assert.ok(Math.abs(L0 - h.colLength[0]! - rideUp(Math.PI / 2, Math.PI / 2)) < 1e-12, "fixed length along the leg path less the ride-up (at the front)");
  assert.ok(Math.abs(rideUp(Math.PI / 2, 0) - RIDE_UP.knee * Math.PI / 2) < 1e-12);
  // the back keeps slack behind the bent knee: the heel column rides up by (1 - back) of the front's, the sides as the front
  const C = h.colLength, ru = rideUp(Math.PI / 2, Math.PI / 2);
  assert.ok(Math.abs(C[h.N / 2]! - C[0]! - RIDE_UP.back * ru) < 1e-9, `back ${C[h.N / 2]} front ${C[0]}`);
  assert.ok(Math.abs(C[h.N / 4]! - C[0]!) < 1e-9, `side ${C[h.N / 4]} front ${C[0]}`);
  const sf = hemSurface(h), pushed = pushSurfaceOut(h, sf, seated.shoe), rep = hemReport(h, seated, { surface: sf, pushed });
  assert.ok(pushed.worst < 0.008, `pushed ${JSON.stringify(pushed)}`);
  assert.equal(rep.findings.filter((x) => x.rule === "hem.intersect").length, 0, JSON.stringify(rep.findings));
  // back to standing: re-settles to the standing drape
  for (let i = 0; i < 60; i++) h.step(stand);
  const ref = settle("straight", stand, 60);
  let worst = 0; for (let k = 0; k < h.x.length; k++) worst = Math.max(worst, Math.abs(h.x[k]! - ref.x[k]!));
  assert.ok(worst < 0.03, `re-settles near the standing drape (worst ${worst})`);
});

test("deterministic per seed, warm-started per frame, seeded folds differ", () => {
  const f = frame("chelsea"), a = settle("baggy", f, 20, 11), b = settle("baggy", f, 20, 11), c = settle("baggy", f, 20, 12);
  assert.deepEqual(Buffer.from(a.x.buffer), Buffer.from(b.x.buffer), "same seed, same frames: byte-identical");
  assert.notDeepEqual(Buffer.from(a.x.buffer), Buffer.from(c.x.buffer), "another seed: other folds");
  // warm: small knee motion per frame moves the ring continuously (no re-init pops)
  const h = settle("straight", f, 20), prev = Float64Array.from(h.x);
  for (let i = 1; i <= 30; i++) {
    h.step({ ...f, knee: [0.01 * Math.sin(i * 0.2), 0.42, 0.02 * Math.sin(i * 0.15)] });
    assert.equal(h.stats.cold, false, "warm");
    let jump = 0; for (let k = 0; k < h.x.length; k++) jump = Math.max(jump, Math.abs(h.x[k]! - prev[k]!));
    assert.ok(jump < 0.02, `frame ${i}: ${jump}`);
    prev.set(h.x);
  }
});

test("tiers: far does nothing, mid conforms without dynamics or intersection, near runs fewer iterations", () => {
  const f = frame("chelsea"), c = CUT.baggy, h = new HemDrape({ fit: "baggy", kneeR: c.kneeR, hemR: c.hemR, breakAllowance: c.brk });
  assert.equal(h.step({ ...f, tier: "far" }), "far"); assert.equal(h.stats.ticks, 0); assert.equal(h.stats.lookups, 0);
  assert.equal(h.step({ ...f, tier: "mid" }), "mid"); assert.equal(h.stats.ticks, 0);
  const rep = hemReport(h, { ...f, tier: "mid" });
  assert.equal(rep.findings.filter((x) => x.rule === "hem.intersect").length, 0, JSON.stringify(rep.findings));
  // (warm frames: a 30 Hz tick runs every other 60 Hz frame; the frames between are carried)
  h.step({ ...f, tier: "near" });
  const near = [0, 1].map(() => { h.step({ ...f, tier: "near" }); return h.stats.iterations; });
  assert.deepEqual(near.slice().sort(), [0, HEM_TIER_SOLVE.near.iterations]);
  const hero = [0, 1].map(() => { h.step(f); return h.stats.iterations; });
  assert.deepEqual(hero.slice().sort(), [0, HEM_TIER_SOLVE.hero.iterations]);
});

test("diagnose: hem.state-illegal from the §9.x legality, laws from the class table, render push-out", () => {
  const f = frame("chelsea"), h = settle("straight", f);
  const rep = hemReport(h, f, { legality: (state, fit) => (fit === "straight" && state !== "over-break" && state !== "stack" ? "straight is always over" : fit === "straight" ? "test: forced" : null) });
  assert.ok(rep.findings.some((x) => x.rule === "hem.state-illegal" && x.where === "test: forced"));
  assert.equal(hemReport(h, f, { tucked: true }).state, "tucked");
  const L = denimLaws();
  assert.equal(L.wall, 0.0012, "fabric.denim 1.2 mm");
  assert.ok(L.skin.k < L.shoe.k + 0.5 && L.shoe.s > 0);
  const s = hemSurface(h); const pu = pushSurfaceOut(h, s, f.shoe);
  assert.equal(hemReport(h, f, { surface: s, pushed: pu }).pushed.count, pu.count, "the report logs the render push");
  const p: V3 = [0, 0, 0], n: V3 = [0, 0, 0];
  for (let k = 0; k < s.rows * s.cols; k++) { p[0] = s.p[k * 3]!; p[1] = s.p[k * 3 + 1]!; p[2] = s.p[k * 3 + 2]!; assert.ok(placedDistance(f.shoe!, p, n) >= h.spec.wall / 2 - 1e-4); }
});

test("budget: hero warm step per leg, mean over 60 Hz frames (reported; contactHero 1.0 ms a person at the phone proxy)", () => {
  const f = frame("chelsea"), h = settle("baggy", f, 10);
  for (let i = 0; i < 200; i++) h.step({ ...f, knee: [0.01 * Math.sin(i * 0.1), 0.42, 0.01] });
  const n = 1000, c0 = process.cpuUsage();
  for (let i = 0; i < n; i++) h.step({ ...f, knee: [0.01 * Math.sin(i * 0.1), 0.42, 0.01] });
  const cu = process.cpuUsage(c0), ms = (cu.user + cu.system) / 1e3 / n;
  console.log(`hem-drape hero warm step: ${ms.toFixed(4)} ms CPU per leg (${h.stats.constraints} projections, ${h.stats.lookups} field lookups)`);
  assert.ok(ms < 1, `${ms} ms`);
});

test("30 Hz ticks: a pair of legs alternates frames; a carried frame follows the leg and the shoe rigidly", () => {
  const f = frame("chelsea"), c = CUT.straight;
  const L = new HemDrape({ fit: "straight", kneeR: c.kneeR, hemR: c.hemR, breakAllowance: c.brk, phase: 0 });
  const Rr = new HemDrape({ fit: "straight", kneeR: c.kneeR, hemR: c.hemR, breakAllowance: c.brk, phase: 1 });
  L.step(f); Rr.step(f);
  for (let i = 0; i < 6; i++) {
    L.step(f); Rr.step(f);
    assert.equal((L.stats.iterations > 0 ? 1 : 0) + (Rr.stats.iterations > 0 ? 1 : 0), 1, `frame ${i}: exactly one leg ticks`);
  }
  // a frame with no tick due: the whole leg and its shoe moved 1 cm -> every particle moved 1 cm with them
  const h = settle("straight", f, 21);
  assert.ok(h.stats.iterations > 0, "(this frame ticked: the next has none due)");
  const before = Float64Array.from(h.x), d: V3 = [0.004, -0.003, 0.009];
  const moved: HemFrame = { ...f, knee: [f.knee[0] + d[0], f.knee[1] + d[1], f.knee[2] + d[2]], ankle: [d[0], d[1], d[2]], floorY: f.floorY + d[1],
    shoe: { field: f.shoe!.field, pose: placedShoe({ side: 1, t: [d[0], d[1], d[2]] }) } };
  h.step(moved);
  assert.equal(h.stats.iterations, 0, "a carried frame");
  let worst = 0; for (let k = 0; k < h.x.length; k++) worst = Math.max(worst, Math.abs(h.x[k]! - before[k]! - d[k % 3]!));
  assert.ok(worst < 1e-9, `rigid carry (worst ${worst})`);
});

test("budget: tiers by screen size; past the frame cap the farthest hero drops to near (a pinned hero last)", () => {
  assert.equal(hemTierForPx(600), "hero"); assert.equal(hemTierForPx(400), "near"); assert.equal(hemTierForPx(200), "mid"); assert.equal(hemTierForPx(100), "far");
  assert.ok(HEM_PHONE_MS.hero <= 1.0 && HEM_PHONE_MS.near <= 0.3 && HEM_FRAME_CAP_MS === 1.5);
  const one = assignHemTiers([{ id: "a", px: 700, distance: 2 }, { id: "b", px: 400, distance: 5 }]);
  assert.deepEqual([...one.values()], ["hero", "near"], "1.3 ms: under the cap");
  const two = assignHemTiers([{ id: "a", px: 700, distance: 2 }, { id: "b", px: 650, distance: 3 }]);
  assert.equal(two.get("a"), "hero"); assert.equal(two.get("b"), "near", "2.0 ms: the farther hero drops");
  const pinned = assignHemTiers([{ id: "a", px: 700, distance: 2 }, { id: "b", px: 650, distance: 3, pin: "hero" }]);
  assert.equal(pinned.get("b"), "hero"); assert.equal(pinned.get("a"), "near", "the shot's pinned hero keeps hero");
  const B = new HemBudget();
  assert.equal(B.tier(1, { id: "a", px: 700, distance: 2 }), "hero"); assert.equal(B.tier(1, { id: "b", px: 650, distance: 3 }), "hero", "first frame: each alone");
  assert.equal(B.tier(2, { id: "a", px: 700, distance: 2 }), "hero"); assert.equal(B.tier(2, { id: "b", px: 650, distance: 3 }), "near", "then capped together");
});

test("drawn depth: at every tier that draws cloth the drawn hem stays within 1 mm of the shoe (push-out per tier)", { timeout: 60_000 }, () => {
  for (const p of ["chelsea", "sneaker"] as ProgramId[]) for (const tier of ["hero", "near", "mid"] as const) {
    const f = { ...frame(p), tier }, c = CUT.baggy, h = new HemDrape({ fit: "baggy", kneeR: c.kneeR, hemR: c.hemR, breakAllowance: c.brk, seed: 7 });
    for (let i = 0; i < 30; i++) h.step(f);
    const s = hemSurface(h); pushSurfaceOut(h, s, f.shoe);
    const q: V3 = [0, 0, 0], n: V3 = [0, 0, 0]; let worst = 0;
    for (let k = 0; k < s.rows * s.cols; k++) { q[0] = s.p[k * 3]!; q[1] = s.p[k * 3 + 1]!; q[2] = s.p[k * 3 + 2]!; worst = Math.max(worst, h.spec.wall / 2 - placedDistance(f.shoe!, q, n)); }
    assert.ok(worst <= 0.001, `${p} ${tier}: drawn ${(worst * 1000).toFixed(2)} mm into the shoe`);
  }
});

test("drawn depth while the foot moves: push-out every frame (its temporal skip) keeps the drawn hem within 1 mm", { timeout: 60_000 }, () => {
  const base = frame("sneaker"), c = CUT.baggy;
  for (const tier of ["hero", "near"] as const) {
    const h = new HemDrape({ fit: "baggy", kneeR: c.kneeR, hemR: c.hemR, breakAllowance: c.brk, seed: 7 }), s0 = { s: undefined as ReturnType<typeof hemSurface> | undefined };
    let worst = 0, looked = 0;
    // (one placement moved through its translation, as a rig does: the push-out's skip carries across frames)
    const t: V3 = [0, 0, 0], pose = placedShoe({ side: 1, t });
    for (let i = 0; i < 90; i++) {
      // a step cycle: the foot swings 12 cm forward and lifts 4 cm, the knee with it
      const ph = i / 30 * Math.PI * 2, d: V3 = [0, Math.max(0, Math.sin(ph)) * 0.04, Math.sin(ph) * 0.06];
      const f: HemFrame = { ...base, tier, knee: [d[0], 0.42 + d[1], d[2] + 0.03 * Math.cos(ph)], ankle: d, floorY: base.floorY,
        shoe: { field: base.shoe!.field, pose } };
      t[0] = d[0]; t[1] = d[1]; t[2] = d[2];
      h.step(f);
      const s = s0.s = hemSurface(h, 3, 2, s0.s);
      pushSurfaceOut(h, s, f.shoe);
      const q: V3 = [0, 0, 0], n: V3 = [0, 0, 0];
      for (let k = 0; k < s.rows * s.cols; k++) { q[0] = s.p[k * 3]!; q[1] = s.p[k * 3 + 1]!; q[2] = s.p[k * 3 + 2]!; worst = Math.max(worst, h.spec.wall / 2 - placedDistance(f.shoe!, q, n)); looked++; }
    }
    assert.ok(worst <= 0.001, `${tier}: drawn ${(worst * 1000).toFixed(2)} mm into the shoe while moving`);
  }
});
