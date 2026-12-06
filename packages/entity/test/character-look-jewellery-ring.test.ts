// Finger rings: seeded by sex, age and style; fitted to the finger's own radius between the knuckles; diagnose rules.
import { test } from "bun:test";
import assert from "node:assert/strict";
import { diagnoseRings, failed, fitRings, ringParts, ringWidth, seedRings, type FingerData, type HandData, type HandPose, type RingSpec } from "../src/character-look/jewellery/index.ts";

const fd = (lens: [number, number, number], r: number): FingerData => ({ lens, r });
const hand = (side: "L" | "R"): HandData => ({ side, fingers: { index: fd([0.04, 0.025, 0.02], 0.0086), middle: fd([0.044, 0.028, 0.022], 0.0089), ring: fd([0.04, 0.026, 0.02], 0.0084), little: fd([0.032, 0.02, 0.018], 0.0074), thumb: fd([0.045, 0.032, 0.026], 0.0098) } });
const hands = { L: hand("L"), R: hand("R") };
const band = (o: Partial<RingSpec> = {}): RingSpec => ({ kind: "band", side: "L", finger: "ring", station: "base", metal: "gold", width: 0.004, bands: 1, thick: 0.0016, profile: "flat", ease: 0.5, face: null, stone: null, ...o });

test("seedRings is deterministic and each ring stays inside its ranges", () => {
  let any = 0;
  for (let s = 1; s <= 60; s++) for (const frame of ["f", "m"] as const) for (const cluster of ["none", "minimal", "traditional", "alt-punk", "maximalist"] as const) {
    const a = seedRings(s, { frame, age: 35, cluster }), b = seedRings(s, { frame, age: 35, cluster });
    assert.deepEqual(a, b);
    any += a.length;
    const fits = fitRings(a, hands);
    assert.equal(failed(diagnoseRings(fits, hands).filter((f) => f.rule.startsWith("ring.") && f.rule !== "ring.between-knuckles")).length, 0);
  }
  assert.ok(any > 100);
});
test("a wedding ring lands on the left ring finger most of the time for a married woman", () => {
  let l = 0, n = 0;
  for (let s = 1; s <= 300; s++) { const w = seedRings(s, { frame: "f", age: 50, cluster: "traditional" }).find((r) => r.kind === "wedding"); if (w) { n++; if (w.side === "L" && w.finger === "ring") l++; } }
  assert.ok(n > 120 && l / n > 0.8, `${l}/${n}`);
});
test("fit: inner radius is the finger's with an ease, ring between the knuckles, stacks side by side", () => {
  const fits = fitRings([band(), band({ bands: 3, width: 0.002 }), band({ finger: "index" })], hands);
  assert.ok(fits[0]!.rIn / fits[0]!.fingerR >= 1.012 && fits[0]!.rIn / fits[0]!.fingerR <= 1.072);
  assert.ok(fits.every((f) => f.fits));
  const a = fits[0]!, b = fits[1]!;
  assert.ok(Math.abs((a.s + ringWidth(a.spec) / 2 + 0.0003) - (b.s - ringWidth(b.spec) / 2)) < 1e-9, "stacked rings on one finger do not overlap");
});
test("an over-wide row is clamped to the bone; parts build with finite vertices", () => {
  const wide = fitRings([band({ width: 0.016, bands: 3 })], hands);
  assert.ok(wide[0]!.fits && failed(diagnoseRings(wide, hands)).length === 0, "an over-wide row is clamped to the bone, so it fits");
  for (const kind of ["band", "signet", "stone", "eternity"] as const) {
    const sp = band({ kind, face: kind === "signet" ? { along: 0.012, across: 0.01, raised: 0.0015, oval: true } : null, stone: kind === "stone" || kind === "eternity" ? { kind: "round", colour: "diamond", size: kind === "stone" ? 0.005 : 0.0016, setting: "prong" } : null });
    const parts = ringParts(fitRings([sp], hands)[0]!);
    assert.ok(parts.length >= 1);
    for (const p of parts) { assert.ok(p.pos.length > 0 && p.pos.every(Number.isFinite)); assert.ok(p.ix.every((i) => i < p.pos.length / 3)); }
  }
});
test("neighbour clearance and grip shell are measured per pose", () => {
  const fits = fitRings([band({ finger: "index" })], hands);
  const mk = (gap: number): HandPose => {
    const fr = (y: number, l: number) => ({ o: [0, y, 0] as const, x: [1, 0, 0] as const, y: [0, 1, 0] as const, z: [0, 0, 1] as const, l });
    const f = (y: number) => [fr(y, 0), fr(y, 0), fr(y, 0)].map(({ l: _l, ...r }) => r) as unknown as HandPose["frames"]["index"];
    return { side: "L", frames: { index: f(0), middle: f(gap), ring: f(gap * 2), little: f(gap * 3), thumb: f(-gap) } };
  };
  const ok = diagnoseRings(fits, hands, { poses: [mk(0.03)] }).find((f) => f.rule === "ring.clear-of-neighbour-finger")!;
  const bad = diagnoseRings(fits, hands, { poses: [mk(0.012)] }).find((f) => f.rule === "ring.clear-of-neighbour-finger")!;
  assert.ok(ok.ok && !bad.ok);
  const shell = diagnoseRings(fits, hands, { poses: [mk(0.03)], shells: [{ name: "wheel", sd: () => -0.0005 }] }).find((f) => f.rule === "ring.clear-of-grip")!;
  assert.ok(shell.ok);
});

test("a base ring sits at 60% of its bone from the joint, bands and faces are capped to the bone and the finger", () => {
  const fits = fitRings([band({ width: 0.03 }), band({ finger: "index", kind: "signet", face: { along: 0.03, across: 0.03, raised: 0.0015, oval: false } })], hands);
  const f = fits[0]!;
  assert.ok(Math.abs(f.s - 0.6 * f.segLen) < 1e-6, `${f.s} vs ${0.6 * f.segLen}`);
  assert.ok(ringWidth(f.spec) <= 0.6 * f.segLen + 1e-9);
  const sg = fits[1]!.spec;
  assert.ok(sg.face!.across <= 1.8 * hands.L.fingers.index.r + 1e-9 && sg.face!.along <= 0.6 * fits[1]!.segLen + 1e-9);
});

test("absolute widths: women's bands 2-4 mm (stack), a heavy band to 6, a signet shank to 5; men 1.3x", () => {
  const w = (o: Partial<RingSpec>, frame: "f" | "m") => fitRings([band(o)], hands, undefined, frame)[0]!.spec.width;
  assert.ok(Math.abs(w({ width: 0.02, bands: 3 }, "f") - 0.004) < 1e-9);
  assert.ok(Math.abs(w({ width: 0.02 }, "f") - 0.006) < 1e-9);
  assert.ok(Math.abs(w({ kind: "signet", width: 0.02, face: { along: 0.012, across: 0.01, raised: 0.0015, oval: true } }, "f") - 0.005) < 1e-9);
  assert.ok(Math.abs(w({ kind: "signet", width: 0.02, face: { along: 0.012, across: 0.01, raised: 0.0015, oval: true } }, "m") - 0.0065) < 1e-9);
});
