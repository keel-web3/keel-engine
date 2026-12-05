// Seat fit on a synthetic sedan seat: a height sweep fits, each limit fails with its own name when it is made too
// tight, and the solved H-point is where the seat moved to.
import assert from "node:assert/strict";
import test from "node:test";
import { bodyFromStature, fitSeat, kneeOf, seatOffset, wheelAt, type SeatAffordance } from "../src/seat-fit.ts";

const SEDAN: SeatAffordance = {
  name: "sedan.driver",
  hpoint: [0.36, 0.33, 0],
  track: [0, 0.06, 1],
  fore: { min: -0.12, max: 0.12 },
  height: { min: -0.03, max: 0.04 },
  recline: { min: 0.3, max: 0.5, preferred: 0.4 },
  heel: [0.3, 0.23, 0.78],
  wheel: {
    centre: [0.36, 0.72, 0.5], axisX: [1, 0, 0], axisY: [0, Math.cos(-0.42), Math.sin(-0.42)], normal: [0, -Math.sin(-0.42), Math.cos(-0.42)],
    radius: 0.18, tilt: { min: -0.1, max: 0.1 }, reach: { min: -0.03, max: 0.03 },
  },
  roof: 1.33,
};

test("a 150-195 cm sweep all fits the sedan seat, and taller people sit further back", () => {
  let lastFore = Infinity;
  for (let h = 1.5; h <= 1.951; h += 0.05) {
    const fit = fitSeat(SEDAN, bodyFromStature(h, { sole: 0.02 }));
    assert.ok(fit.ok, fit.line);
    assert.ok(fit.setting.fore <= lastFore + 1e-9, `fore should not grow with height: ${fit.line}`);
    lastFore = fit.setting.fore;
  }
});

test("each limit fails by name with its shortfall", () => {
  const tall = bodyFromStature(1.95);
  const lowRoof = fitSeat({ ...SEDAN, roof: 1.12 }, tall);
  assert.equal(lowRoof.ok, false);
  assert.equal(lowRoof.residuals[0]!.check, "headroom", lowRoof.line);
  assert.match(lowRoof.line, /^NO FIT sedan\.driver 1\.95 m: headroom: crown \d+\.\d cm into/);

  const short = bodyFromStature(1.45);
  const farPedals = fitSeat({ ...SEDAN, fore: { min: -0.12, max: -0.08 } }, short);
  assert.equal(farPedals.ok, false);
  assert.equal(farPedals.residuals[0]!.check, "heel-reach", farPedals.line);

  const farWheel = fitSeat({ ...SEDAN, wheel: { ...SEDAN.wheel, centre: [0.36, 0.72, 0.9], tilt: undefined, reach: undefined } }, short);
  assert.equal(farWheel.ok, false);
  assert.ok(farWheel.residuals.some(r => r.check === "wheel-reach" && !r.ok), farWheel.line);

  const tooClose = fitSeat({ ...SEDAN, fore: { min: 0.3, max: 0.32 } }, tall);
  assert.equal(tooClose.ok, false);
  assert.ok(["knee-wheel", "wheel-crowd", "leg-cramp"].includes(tooClose.residuals[0]!.check), tooClose.line);
});

test("the solved H-point is the neutral H-point moved by the setting, and the legs reach their heels", () => {
  const body = bodyFromStature(1.7, { sole: 0.05 });
  const fit = fitSeat(SEDAN, body);
  const off = seatOffset(SEDAN, fit.setting);
  for (let k = 0; k < 3; k++) assert.ok(Math.abs(fit.hpoint[k]! - (SEDAN.hpoint[k]! + off[k]!)) < 1e-9);
  // the ankle sits over the heel point at ankle height plus the sole
  assert.ok(Math.abs(fit.legs.pedal.ankle[1] - (SEDAN.heel[1] + body.ankleHeight + 0.05)) < 1e-9);
  // thigh and shin keep their lengths
  const d = (a: readonly number[], b: readonly number[]) => Math.hypot(a[0]! - b[0]!, a[1]! - b[1]!, a[2]! - b[2]!);
  assert.ok(Math.abs(d(fit.legs.pedal.hip, fit.legs.pedal.knee) - body.thigh) < 1e-6);
  assert.ok(Math.abs(d(fit.legs.pedal.knee, fit.legs.pedal.ankle) - body.shin) < 1e-6);
});

test("a platform sole lifts the ankle and takes the reach with it", () => {
  const flat = fitSeat({ ...SEDAN, fore: { min: 0, max: 0 }, height: { min: 0, max: 0 } }, bodyFromStature(1.6));
  const platform = fitSeat({ ...SEDAN, fore: { min: 0, max: 0 }, height: { min: 0, max: 0 } }, bodyFromStature(1.6, { sole: 0.06 }));
  assert.ok(platform.legs.pedal.reach < flat.legs.pedal.reach);
});

test("wheel tilt turns the rim about its axis; reach pulls it toward the driver", () => {
  const w = wheelAt(SEDAN.wheel, 0.1, 0.02);
  assert.ok(Math.abs(Math.hypot(...w.axisY) - 1) < 1e-9);
  assert.ok(w.centre[2] < SEDAN.wheel.centre[2]);
  const k = kneeOf([0, 0, 0], [0, 0, 0.8], 0.45, 0.45, [0, 1, 0]);
  assert.ok(k[1] > 0);
});
