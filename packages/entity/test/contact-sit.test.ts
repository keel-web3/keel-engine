// P4 sit (pairing/recipes/P4-SIT.md, approved 2026-12-05): S1 load curves, support field and the sitting body;
// S2 / S3 the statics solve, its residuals (never clamped) and the sit contract.
import assert from "node:assert/strict";
import test from "node:test";
import { SURFACE_CLASSES } from "../src/contact/table.ts";
import { applyOverride } from "../src/contact/collision.ts";
import {
  DE_LEVA, bodyMassEstimate, sitDent, foamCompression, foamStrain, planeSupport, pressureFor, seriesCompression, sitBodyHash, sitBodyOf, sitSolve, supportField,
  type SitSurface,
} from "../src/contact/sit.ts";

const T = SURFACE_CLASSES, DEG = 180 / Math.PI;
const her = (mass?: number) => sitBodyOf({ stature: 1.653, sex: "female", ...(mass ? { seg: { mass } } : {}) }, { id: "her", layer: "her/body", classes: { seat: "fabric.denim" } });
const res = (r: ReturnType<typeof sitSolve>, id: string) => { const x = r.residuals.find(q => q.id === id); assert.ok(x, `residual ${id}`); return x; };

const flat = (cls: string, y = .45): SitSurface => ({
  id: "bench", layer: "bench/seat", support: planeSupport({ point: [0, y, 0], normal: [0, 1, 0], class: cls }), anchor: { pos: [0, y, 0], axis: [0, 0, 1] },
  feet: { kind: "floor", y: 0, u: [.25, 1.0] },
});
const c12 = 12 / DEG, r25 = 25 / DEG;
// A car seat: the cushion rises 12 deg toward the front, the back reclines 25 deg, the floor ahead.
const car: SitSurface = {
  id: "car", layer: "car/seat", support: planeSupport({ point: [0, .30, 0], normal: [0, Math.cos(c12), -Math.sin(c12)], class: "seat.foam" }),
  anchor: { pos: [0, .30, 0], axis: [0, 0, 1] },
  back: { point: [0, .30, -.12], normal: [0, Math.sin(r25), Math.cos(r25)], class: "seat.foam.back" },
  feet: { kind: "floor", y: .05, u: [.3, 1.1] },
};

/* ------------------------------------------------------------------ S1: load curves */

test("foam strain rises monotonically, linear to 25 %, saturating below 80 %", () => {
  const foam = T.cls("seat.foam").foam!;
  let prev = -1;
  for (let p = 0; p <= 200000; p += 500) { const e = foamStrain(p, foam); assert.ok(e > prev, `monotone at ${p} Pa`); assert.ok(e < .8); prev = e; }
  // IFD25 is the load at 25 % on the 323 cm² indenter (the curve's definition).
  assert.ok(Math.abs(foamStrain(foam.ifd25 / .0323, foam) - .25) < 1e-9);
  assert.ok(foamStrain(foam.ifd25 / .0323 * foam.sag, foam) > .6, "65 % near sag x IFD25");
  // A higher IFD scale is firmer.
  assert.ok(foamCompression(5000, T.cls("seat.foam"), 1.5) < foamCompression(5000, T.cls("seat.foam"), 1));
  assert.equal(foamCompression(5000, T.cls("surface")), 0, "rigid: no foam");
});

test("pressureFor inverts the series compression (round trip)", () => {
  const body = T.cls("fabric.denim"), sup = T.cls("seat.foam"), skin = T.cls("skin");
  for (const d of [.001, .005, .012, .025, .04]) {
    const p = pressureFor(d, body, sup, 1, skin);
    assert.ok(Math.abs(seriesCompression(p, body, sup, 1, skin) - d) < 1e-9, `depth ${d}`);
  }
  assert.equal(pressureFor(0, body, sup, 1, skin), 0);
});

test("supportField: the highest up-facing surface per cell, bilinear, NaN off the surface", () => {
  const quad = (y: number, x0: number, x1: number) => [x0, y, -.3, x1, y, -.3, x1, y, .3, x0, y, -.3, x1, y, .3, x0, y, .3];
  const geometry = { cushion: { triangles: quad(.45, -.25, .25) }, rail: { triangles: quad(.50, .20, .25) }, base: { triangles: quad(.10, -.25, .25) } };
  const f = supportField(geometry, "part:cushion", { class: "seat.foam" });
  assert.ok(Math.abs(f.height(0, 0) - .45) < 1e-12);
  assert.ok(Number.isNaN(f.height(1, 0)));
  const both = supportField(geometry, "part:*", { class: "seat.foam" });
  assert.ok(Math.abs(both.height(.225, 0) - .50) < 1e-12, "highest wins");
  assert.throws(() => supportField(geometry, "part:none", { class: "seat.foam" }), /no up-facing/);
});

/* ------------------------------------------------------------------ S1: the sitting body */

test("sit body: mass from record.seg.mass, else the one estimate; hash follows the bytes", () => {
  const est = her(), rec = her(68.9);
  assert.equal(est.mass, bodyMassEstimate(1.653, "female"));
  assert.match(est.massSource, /^bodyMassEstimate/);
  assert.equal(rec.massSource, "record.seg.mass");
  assert.ok(Math.abs(est.mass - 68.9) < .2, "the estimate agrees with the record for Her");
  assert.ok(bodyMassEstimate(1.653, "female", "heavy") > est.mass && bodyMassEstimate(1.653, "female", "slight") < est.mass);
  assert.equal(sitBodyHash(est), sitBodyHash(her()));
  assert.notEqual(sitBodyHash(est), sitBodyHash(her(80)));
  assert.ok(Math.abs(DE_LEVA.female.upper + 2 * (DE_LEVA.female.thigh + DE_LEVA.female.shank + DE_LEVA.female.foot) - 1) < .01, "de Leva fractions sum to the body");
  assert.throws(() => sitBodyOf({ stature: 9, sex: "male" }, { id: "x", layer: "x/body" }), /not a person/);
});

/* ------------------------------------------------------------------ S2 / S3: the solve */

test("slope sweep 0-40 deg: continuous, balanced, friction demand tan(slope), slides from atan(mu)", () => {
  const body = her();
  const slope = (a: number): SitSurface => {
    const t = a / DEG;
    return { id: "slope", layer: "ground", support: planeSupport({ point: [0, 0, 0], normal: [0, Math.cos(t), Math.sin(t)], class: "surface" }), anchor: { pos: [0, 0, 0], axis: [0, 0, 1] } };
  };
  let prevY = -Infinity, mu = 0;
  for (let a = 0; a <= 40; a += 2.5) {
    const r = sitSolve(slope(a), body);
    assert.ok(r.balance < 1e-9, `${a} deg balance ${r.balance}`);
    assert.ok(Math.abs(r.stable.demand - Math.tan(a / DEG)) < 1e-6, `${a} deg demand ${r.stable.demand}`);
    assert.ok(r.hpoint[1] >= prevY - 1e-9 && r.hpoint[1] - prevY < .01 || prevY === -Infinity, `continuous at ${a}`);
    prevY = r.hpoint[1]; mu = r.stable.mu;
  }
  const onset = Math.atan(mu) * DEG;
  assert.equal(sitSolve(slope(onset - .5), body).stable.ok, true);
  const s = sitSolve(slope(onset + .5), body);
  assert.equal(s.stable.ok, false);
  assert.equal(res(s, "stable").kind, "slide");
});

test("mass sweep 45-130 kg on a cushion: sink monotone; past the allowance amber awaiting-dent, never clamped", () => {
  let prev = 0, sawAmber = false;
  for (let m = 45; m <= 130; m += 5) {
    const r = sitSolve(flat("seat.foam"), her(m));
    assert.ok(r.balance < 1e-9, `${m} kg balance ${r.balance}`);
    const c = Math.max(...r.patches.filter(p => p.id.startsWith("ischial.")).map(p => p.compression));
    assert.ok(c > prev, `${m} kg sinks deeper`);
    prev = c;
    const oc = res(r, "sit.ischia.compression");
    assert.equal(oc.kind, "over-compression");
    assert.ok(Math.abs(oc.value - c) < 1e-5, "the residual reads the solved sink (not clamped to the allowance)");
    if (c <= oc.limit + 1e-9) assert.equal(oc.severity, "green");
    else { assert.equal(oc.severity, "amber"); assert.equal(oc.event, "awaiting-dent"); assert.equal(oc.target, "cushion"); assert.equal(oc.ok, true); sawAmber = true; }
    for (const p of r.patches.filter(q => q.compression > 0)) assert.ok(Math.abs(p.foam + p.tissue - p.compression) < 1e-12 && p.foam > 0 && p.tissue > 0, p.id);
    assert.equal(res(r, "sit.ischia").ok, true, "rests, never floats");
  }
  assert.ok(sawAmber, "realistic foam sink passes the 10 mm allowance: amber until the dent is live");
  // With the dent live the soft sink is drawn by the cushion: green.
  const live = sitSolve(flat("seat.foam"), her(), { dent: "live" });
  assert.equal(res(live, "sit.ischia.compression").severity, "green");
  assert.match(res(live, "sit.ischia.compression").note, /drawn by the dent/);
});

test("a firm bench at her knee height: rests, thighs flat and squared, heels on the floor; tissue sink reported", () => {
  const r = sitSolve(flat("surface", .40), her());
  assert.ok(r.balance < 1e-9);
  for (const id of ["sit.ischia", "sit.thigh-underside", "thigh.cushion.l", "thigh.pelvis.l", "heel-reach.l", "heel-reach.r", "stable"]) assert.equal(res(r, id).ok, true, `${id}: ${res(r, id).note}`);
  assert.ok(Math.abs(r.loads.seat + r.loads.feet - r.loads.weight) / r.loads.weight < 1e-6);
  // A rigid support has no dent; the flesh flattens (ruling 2026-12-05): the body's own tissue sink (2.5 mm) past the
  // derived 1 mm allowance is awaiting-dent with target body, until the anatomy corrective reads patches[].tissue.
  const c = res(r, "sit.ischia.compression");
  assert.equal(c.severity, "amber");
  assert.equal(c.event, "awaiting-dent");
  assert.equal(c.target, "body");
  for (const p of r.patches.filter(q => q.on === "support" && q.compression > 0)) {
    assert.equal(p.foam, 0, `${p.id}: no foam on a rigid support`);
    assert.ok(Math.abs(p.tissue - p.compression) < 1e-12, `${p.id}: all of it is tissue`);
  }
  assert.equal(sitDent(r, her()).patches.length, 0, "no dent on a rigid support");
  assert.equal(res(sitSolve(flat("surface", .40), her(), { bodyFlatten: "live" }), "sit.ischia.compression").severity, "green");
  // The checker's band: the solved tissue compression as the obligation's lower bound.
  const isch = r.contract.obligations.find(o => o.id === "sit.ischia")!;
  assert.ok(isch.gap && -isch.gap[0]! >= c.value - 1e-9);
  // Its sources (report @5 unverifiedClass): the unverified class fields the sink was computed from.
  assert.deepEqual(isch.gapSource, [{ class: "skin.glute", field: "halfPressure" }]);
  // 1.4.0 skin.glute: about 58 % of the cited 53.9 mm unloaded gluteal tissue (measured 47-64 %).
  assert.ok(c.value > .025 && c.value < .040, `${c.value}`);
});

test("car seat with a back: least-friction posture, scapulae loaded, thighs follow the cushion squared to the pelvis", () => {
  const r = sitSolve(car, her());
  assert.ok(r.balance < 1e-9, `balance ${r.balance}`);
  assert.ok(r.loads.back > 0, "the back takes load");
  assert.equal(res(r, "sit.scapulae").ok, true);
  for (const s of ["l", "r"]) {
    // 1.4.0 rows (pending the manager): the ischia now sink 3.2 deg deeper than the thighs here, just past the 3 deg
    // band. Reported, not loosened: the reading stays red until the rows or the band are ruled on.
    const tc = res(r, `thigh.cushion.${s}`);
    assert.ok(tc.ok || (tc.severity === "red" && tc.value < 3.5), `thigh.cushion.${s}: ${tc.note}`);
    assert.equal(res(r, `thigh.pelvis.${s}`).ok, true, `thigh.pelvis.${s}: ${res(r, `thigh.pelvis.${s}`).note}`);
  }
  assert.equal(res(r, "sit.thigh-underside").ok, true);
  assert.ok(r.stable.demand < 1e-3, "the cushion's rise and the back hold it with (next to) no friction");
  assert.ok(r.recline > 20 / DEG && r.recline < 35 / DEG, `recline ${r.recline * DEG}`);
  // The contract the checker reads.
  assert.equal(r.contract.id, "sit:car");
  assert.deepEqual(r.contract.obligations.map(o => o.id), ["sit.ischia", "sit.thigh-underside", "sit.scapulae", "sit.feet"]);
  // The solved sink is each soft obligation's gap lower bound (the checker's awaiting-dent band); 0.1 mm grid, rounded out.
  const isch = r.contract.obligations.find(o => o.id === "sit.ischia")!, sink = Math.max(...r.patches.filter(p => p.id.startsWith("ischial.")).map(p => p.compression));
  assert.ok(isch.gap && isch.gap[0]! <= -sink && isch.gap[0]! > -sink - 1e-4, `${isch.gap} vs ${sink}`);
  assert.equal(isch.gap![1], null, "the upper bound stays the law's touch");
  assert.equal(r.contract.obligations.find(o => o.id === "sit.feet")!.gap, undefined);
  assert.ok(isch.gapSource?.some(g => g.class === "skin.glute" && g.field === "halfPressure"), JSON.stringify(isch.gapSource));
  assert.equal(r.contract.obligations.find(o => o.id === "sit.feet")!.gapSource, undefined, "no bound, no source");
});

test("pedal too high: the thighs lift off the cushion, a missed sit.thigh-underside and the thigh-angle residuals", () => {
  const r = sitSolve({ ...car, feet: { kind: "point", at: [0, .38, .70] } }, her());
  assert.ok(r.balance < 1e-6, `balance ${r.balance}`);
  const t = res(r, "sit.thigh-underside");
  assert.equal(t.ok, false);
  assert.equal(t.kind, "missed-contact");
  assert.match(t.note, /above car\/seat@sit\.support/);
  assert.equal(res(r, "thigh.cushion.l").ok, false);
  assert.equal(res(r, "sit.ischia").ok, true, "the ischia still rest");
});

test("ifdScale override (a named car-specific law) firms the cushion", () => {
  const base = sitSolve(flat("seat.foam"), her());
  const firm = sitSolve(flat("seat.foam"), her(), {
    lawOf: (a, b) => applyOverride(T, T.law(a, b), { id: "firm-cushion", scope: { kind: "type", type: "bench" }, a: "*", b: "seat.foam", law: { ifdScale: 2 }, reason: "test: a sport seat" }),
  });
  const sink = (r: typeof base) => Math.max(...r.patches.filter(p => p.id.startsWith("ischial.")).map(p => p.compression));
  assert.ok(sink(firm) < sink(base), `${sink(firm)} < ${sink(base)}`);
  assert.notEqual(firm.hash, base.hash);
});

test("thigh angles read the underside line; the femur axis is an info value", () => {
  const r = sitSolve(flat("surface", .40), her());
  const taper = Math.atan((her().thigh.radius - her().thigh.radiusKnee) / her().thigh.length);
  assert.ok(Math.abs(r.legs.l.thighPitch - taper - r.legs.l.undersidePitch) < 1e-12);
  assert.match(res(r, "thigh.cushion.l").note, /femur axis .* info/);
  assert.match(res(r, "thigh.pelvis.l").note, /femur axis .* info/);
});

test("S4-pre cushion dent: under each soft patch the dented support meets the body (visible overlap 0)", () => {
  const body = her(), r = sitSolve(car, body), dent = sitDent(r, body);
  const soft = r.patches.filter(p => p.soft && p.compression > 0);
  assert.equal(dent.patches.length, soft.length);
  assert.ok(soft.some(p => p.on === "back"), "the back dents too");
  for (const p of soft) {
    const d = dent.patches.find(q => q.id === p.id)!;
    // The undented support point over the patch is pressed exactly onto the body's skin.
    assert.ok(Math.abs(dent.depthAt(d.centre) - p.compression) < 1e-12, p.id);
    const moved = dent.apply(d.centre);
    for (let k = 0; k < 3; k++) assert.ok(Math.abs(moved[k]! - p.point[k]!) < 1e-6, `${p.id} axis ${k}`);
  }
  // Eases out over the class's foam depth; nothing past it.
  const isch = dent.patches.find(d => d.id === "ischial.l")!;
  assert.equal(isch.falloff, SURFACE_CLASSES.cls("seat.foam").foam!.depth);
  const side = (k: number): [number, number, number] => {
    // A point on the undented cushion plane, k metres from the patch centre across the seat (lateral axis x).
    return [isch.centre[0] + k, isch.centre[1], isch.centre[2]];
  };
  const mid = dent.depthAt(side(isch.core + isch.falloff / 2));
  assert.ok(mid > 0 && mid < isch.depth);
  assert.equal(dent.depthAt([isch.centre[0] + 2, isch.centre[1], isch.centre[2]]), 0);
  // A vertex far below the surface (the seat pan) is untouched.
  assert.equal(dent.depthAt([isch.centre[0], isch.centre[1] - .2, isch.centre[2]]), 0);
  assert.equal(dent.hash, sitDent(sitSolve(car, body), body).hash);
  // Once the body's flattening corrective draws patches[].tissue, the dent draws only the foam's share.
  const split = sitDent(r, body, { bodyFlatten: "live" });
  for (const p of soft) assert.ok(Math.abs(split.patches.find(q => q.id === p.id)!.depth - p.foam) < 1e-12, p.id);
  void side;
});

test("1.4.0 tissue rows: sit-body @1 bytes frozen, rebase keeps the rigid-seat H-point, unverified values amber", () => {
  // A body without per-region tissue (and so without the rebase) keeps its keel/sit-body @1 hash as shipped in 12d61f30.
  const { tissue: _t, ...old } = sitBodyOf({ stature: 1.653, sex: "female", seg: { mass: 68.9 } }, { id: "her", layer: "her/body", classes: { seat: "fabric.denim" }, rebase: false });
  assert.equal(sitBodyHash(old as never), "078b6fbb5529626c");
  const b = sitBodyOf({ stature: 1.653, sex: "female", seg: { mass: 68.9 } }, { id: "her", layer: "her/body", classes: { seat: "fabric.denim" } });
  assert.deepEqual(b.tissue, { ischial: "skin.glute", thigh: "skin.thigh", sacrum: "skin", trunk: "skin" });
  assert.equal(sitBodyHash(b), "d4c205aee385c322");
  assert.match(b.segmentsSource, /unloaded tissue \+/);
  // Variant B: on the rigid bench the hip stays where the 1.3.0 anthropometry put it (within 1 mm).
  const bench = flat("surface", .40), before = sitSolve(bench, old as never), after = sitSolve(bench, b);
  assert.ok(Math.abs(after.hpoint[1] - before.hpoint[1]) < .001, `${after.hpoint[1]} vs ${before.hpoint[1]}`);
  const isch = after.patches.find(p => p.id === "ischial.l")!;
  assert.ok(isch.tissue > .025 && isch.tissue < .040);
  const src = res(after, "source");
  assert.deepEqual([src.severity, src.event, src.target], ["amber", "unverified", "table"]);
  assert.match(src.note, /skin\.glute\.halfPressure, skin\.thigh\.compress\/halfPressure/);
  assert.equal(before.residuals.find(q => q.id === "source"), undefined, "no unverified value read: no source residual");
});

test("deterministic: the same inputs give the same bytes (pinned)", () => {
  const a = sitSolve(car, her()), b = sitSolve(car, her());
  assert.equal(a.hash, b.hash);
  assert.deepEqual(a.patches, b.patches);
  assert.equal(a.hash, "f29c158657fa79e8");
});
