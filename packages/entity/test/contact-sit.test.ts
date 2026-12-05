// P4 sit (pairing/recipes/P4-SIT.md, approved 2026-12-05): S1 load curves, support field and the sitting body;
// S2 / S3 the statics solve, its residuals (never clamped) and the sit contract.
import assert from "node:assert/strict";
import test from "node:test";
import { SURFACE_CLASSES } from "../src/contact/table.ts";
import { applyOverride } from "../src/contact/collision.ts";
import {
  DE_LEVA, bodyMassEstimate, foamCompression, foamStrain, planeSupport, pressureFor, seriesCompression, sitBodyHash, sitBodyOf, sitSolve, supportField,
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

test("mass sweep 45-130 kg on a cushion: sink monotone, over-compression red past the allowance (never clamped)", () => {
  let prev = 0, sawRed = false, sawGreen = false;
  for (let m = 45; m <= 130; m += 5) {
    const r = sitSolve(flat("seat.foam"), her(m));
    assert.ok(r.balance < 1e-9, `${m} kg balance ${r.balance}`);
    const c = Math.max(...r.patches.filter(p => p.id.startsWith("ischial.")).map(p => p.compression));
    assert.ok(c > prev, `${m} kg sinks deeper`);
    prev = c;
    const red = res(r, "sit.ischia.compression");
    assert.equal(red.ok, c <= red.limit + 1e-9);
    assert.equal(red.kind, "over-compression");
    (red.ok ? (sawGreen = true) : (sawRed = true));
    assert.equal(res(r, "sit.ischia").ok, true, "rests, never floats");
  }
  assert.ok(sawRed, "realistic foam sink passes the 10 mm allowance (reported, not clamped)");
  void sawGreen;
});

test("a firm bench at her knee height: rests, thighs flat and squared, heels on the floor; tissue sink reported", () => {
  const r = sitSolve(flat("surface", .40), her());
  assert.ok(r.balance < 1e-9);
  for (const id of ["sit.ischia", "sit.thigh-underside", "thigh.cushion.l", "thigh.pelvis.l", "heel-reach.l", "heel-reach.r", "stable"]) assert.equal(res(r, id).ok, true, `${id}: ${res(r, id).note}`);
  assert.ok(Math.abs(r.loads.seat + r.loads.feet - r.loads.weight) / r.loads.weight < 1e-6);
  // Open question to the manager (NOTES): the derived allowance on a rigid support (1 mm) is below the body's own
  // tissue sink (2.5 mm here); it stays a red residual until the allowance-vs-sink ruling, never clamped.
  const c = res(r, "sit.ischia.compression");
  assert.equal(c.ok, false);
  assert.ok(c.value > .002 && c.value < .003, `${c.value}`);
});

test("car seat with a back: least-friction posture, scapulae loaded, thighs follow the cushion squared to the pelvis", () => {
  const r = sitSolve(car, her());
  assert.ok(r.balance < 1e-9, `balance ${r.balance}`);
  assert.ok(r.loads.back > 0, "the back takes load");
  assert.equal(res(r, "sit.scapulae").ok, true);
  for (const s of ["l", "r"]) {
    assert.equal(res(r, `thigh.cushion.${s}`).ok, true, `thigh.cushion.${s}: ${res(r, `thigh.cushion.${s}`).note}`);
    assert.equal(res(r, `thigh.pelvis.${s}`).ok, true, `thigh.pelvis.${s}: ${res(r, `thigh.pelvis.${s}`).note}`);
  }
  assert.equal(res(r, "sit.thigh-underside").ok, true);
  assert.ok(r.stable.demand < 1e-6, "the cushion's rise and the back hold it without friction");
  assert.ok(r.recline > 20 / DEG && r.recline < 35 / DEG, `recline ${r.recline * DEG}`);
  // The contract the checker reads.
  assert.equal(r.contract.id, "sit:car");
  assert.deepEqual(r.contract.obligations.map(o => o.id), ["sit.ischia", "sit.thigh-underside", "sit.scapulae", "sit.feet"]);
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

test("deterministic: the same inputs give the same bytes (pinned)", () => {
  const a = sitSolve(car, her()), b = sitSolve(car, her());
  assert.equal(a.hash, b.hash);
  assert.deepEqual(a.patches, b.patches);
  assert.equal(a.hash, "a1b613b40075d85a");
});
