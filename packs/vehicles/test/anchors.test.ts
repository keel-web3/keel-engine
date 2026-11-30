import { test } from "node:test";
import assert from "node:assert/strict";
import { ANCHOR_TAGS, BODY_SLOT, BODY_STYLES, WHEEL_SLOT, archClear, attachAt, deriveAnchors, generateCar, linerOf, paramsOf, scaled, sweptOutline, wellReport, wheelEnvelope } from "../src/index.ts";
import type { Car, CarParams } from "../src/index.ts";

const cars: Car[] = [];
for (const s of BODY_STYLES) for (let i = 0; i < 2; i += 1) cars.push(generateCar(`anchors-${s.name}-${i}`, { style: s.name }));

// a hand-made body's parameter set (a soft truck: big wheels, a high ride, trapezoid arches, a flight retract)
const TRUCK: CarParams = {
  length: 4.24, wheelbase: 2.66, axleF: 1.36, front: { r: 0.37, w: 0.29 }, rear: { r: 0.37, w: 0.29 },
  flush: 0.01, width: 0.951, ride: 0.24, roof: 1.43, steerLock: 0.5, travel: { bump: 0.05, droop: 0.06 }, retract: 0.05, gap: 0.025, angular: 1, sink: 0.01,
};

test("tags: BODY_SLOT's and WHEEL_SLOT's names first, no duplicates", () => {
  const names = [...Object.keys(BODY_SLOT), ...Object.keys(WHEEL_SLOT)];
  for (const n of names) assert.ok(ANCHOR_TAGS.includes(n), n);
  assert.equal(new Set(ANCHOR_TAGS).size, ANCHOR_TAGS.length);
});

test("a generated car read as params derives its own track and axles", () => {
  for (const car of cars) {
    const A = deriveAnchors(paramsOf(car));
    assert.ok(Math.abs(A.trackF - car.body.track[0]) < 0.0011, `${car.style} front track ${A.trackF} vs ${car.body.track[0]}`);
    assert.ok(Math.abs(A.trackR - car.body.track[1]) < 0.0011, `${car.style} rear track ${A.trackR} vs ${car.body.track[1]}`);
    assert.equal(A.axleF, car.body.frontAxle);
    assert.ok(Math.abs(A.axleR - car.body.rearAxle) < 1e-9);
    assert.equal(A.wheels.length, 4);
  }
});

test("every derived arch keeps the gap to the wheel's whole swept envelope (steer, bump, droop, retract)", () => {
  for (const P of [TRUCK, { ...TRUCK, angular: 0 }, ...cars.slice(0, 20).map((c) => paramsOf(c))]) {
    const A = deriveAnchors(P), g = A.P.gap + (A.P.lipInto ?? 0.006);
    for (const w of A.wheels) {
      for (const [dz, dy] of sweptOutline(w.size, w.steers ? A.P.steerLock : 0, A.P.travel, A.P.retract, w.steers)) {
        assert.ok(archClear(w.arch, w.centre[2] + dz, w.size.r + dy) >= g - 1e-9, `${w.key} at ${dz.toFixed(3)},${dy.toFixed(3)}`);
      }
      // ... and is the smallest that does, to the millimetre
      const tighter = { ...w.arch, A: w.arch.A - 0.002 };
      const swept = sweptOutline(w.size, w.steers ? A.P.steerLock : 0, A.P.travel, A.P.retract, w.steers);
      assert.ok(swept.some(([dz, dy]) => archClear(tighter, w.centre[2] + dz, w.size.r + dy) < g), `${w.key} arch not minimal`);
    }
  }
});

test("steering lock widens the front arch; travel raises both", () => {
  // (a round arch with no travel: its length is what the steer sweep sets)
  const flat: CarParams = { ...TRUCK, angular: 0, travel: { bump: 0, droop: 0 }, retract: 0 };
  const still = deriveAnchors({ ...flat, steerLock: 0 }), lock = deriveAnchors(flat);
  assert.ok(lock.arches.F.A > still.arches.F.A);
  assert.equal(lock.arches.R.A, still.arches.R.A);
  const tall = deriveAnchors({ ...flat, travel: { bump: 0.12, droop: 0.06 } });
  assert.ok(tall.arches.F.top > lock.arches.F.top && tall.arches.R.top > lock.arches.R.top);
});

test("scale: per-axis and global scales move every anchor with the body; hardpoints follow by rule", () => {
  const rules = (a: Parameters<NonNullable<Parameters<typeof deriveAnchors>[2]>>[0]) => ({
    "wing.root": { pos: [0.72, a.P.ride + 0.5, a.arches.R.z + a.arches.R.A + 0.22] as const, tags: ["wing"] as const },
  });
  const A = deriveAnchors(TRUCK, undefined, rules);
  const L = deriveAnchors({ ...TRUCK, scale: { z: 1.1 } }, undefined, rules);
  assert.ok(Math.abs(L.axleF - 1.1 * A.axleF) < 1e-9 && Math.abs(L.zF - 1.1 * A.zF) < 1e-9);
  assert.ok(L.hard["wing.root"]!.pos[2] > A.hard["wing.root"]!.pos[2] - 1e-9 || L.axleR < A.axleR);
  const big = scaled({ ...TRUCK, scale: { all: 1.2 } });
  assert.ok(Math.abs(big.front.r - 1.2 * TRUCK.front.r) < 1e-12 && Math.abs(big.roof - 1.2 * TRUCK.roof) < 1e-12);
  assert.deepEqual(attachAt(A, "wing.root", { mirror: true }), [-0.72, TRUCK.ride + 0.5, A.hard["wing.root"]!.pos[2]]);
  assert.throws(() => attachAt(A, "nope"));
});

test("the liner sits inboard of the steered wheel's inner corner by the gap", () => {
  const A = deriveAnchors(TRUCK), e = wheelEnvelope(TRUCK.front, TRUCK.steerLock, TRUCK.travel, TRUCK.retract);
  assert.ok(Math.abs(linerOf(A) - (A.trackF - e.inn - TRUCK.gap)) < 1e-9);
  assert.ok(e.inn > TRUCK.front.w / 2);
});

test("wellReport measures the generator's wells against the swept tyre", () => {
  for (const car of cars) {
    const r = wellReport(car);
    for (const ax of [r.front, r.rear]) for (const v of [ax.fore, ax.aft, ax.over]) assert.ok(Number.isFinite(v));
  }
});
