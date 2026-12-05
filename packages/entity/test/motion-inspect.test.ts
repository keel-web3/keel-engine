import assert from "node:assert/strict";
import test from "node:test";
import {
  createCheckLog, createRaster, firstTick, fixedTicks, formatCheck, kneeLead, lookAtCamera, plantTracker, rasterize,
  ringWidths, segmentClock, selectRing, skinLinearBlend, surfaceHeight, tickWindow, type V3,
} from "../src/motion-inspect.ts";
import { rasterPng } from "../src/motion-inspect-png.ts";

// A vertical tube of radius r from y=0 to y=-1 (a calf), rings every 0.1 m.
function tube(r = .05, rings = 11, around = 24) {
  const out: number[] = [];
  for (let j = 0; j < rings; j++) for (let k = 0; k < around; k++) {
    const t = k / around * Math.PI * 2;
    out.push(Math.cos(t) * r, -j / (rings - 1), Math.sin(t) * r);
  }
  return new Float32Array(out);
}

test("fixed ticks address time as tick/fps and windows clamp to the take", () => {
  assert.deepEqual(fixedTicks(60, .5, .55), [30, 31, 32, 33]);
  assert.equal(firstTick(60, 0, 2, (_, s) => s >= 1.25), 75);
  assert.deepEqual(tickWindow(10, 60, 1, 5, 100), [0, 10, 40, 70]);
  const clock = segmentClock([{ name: "open", duration: 1 }, { name: "transfer", duration: 2 }]);
  assert.equal(clock.seconds("transfer", .25), 1.5);
  assert.deepEqual(clock.locate(2), { name: "transfer", fraction: .5 });
  assert.throws(() => clock.seconds("sit", 0), /Unknown segment sit/);
});

test("a flattened calf fails the caliper even when one view still sees full width", () => {
  const rest = tube();
  const ring = selectRing(rest, [0, 0, 0], [0, -1, 0], .5, .02);
  assert.equal(ring.length, 24);
  const before = ringWidths(rest, ring, [0, 0, 0], [0, -1, 0]);
  assert.ok(Math.abs(before.min - .1) < .002 && before.aspect > .98);
  const flat = rest.map((v, i) => i % 3 === 2 ? v * .3 : v);
  const after = ringWidths(flat, ring, [0, 0, 0], [0, -1, 0]);
  assert.ok(Math.abs(after.max - .1) < .002, "the side view still sees the full width");
  assert.ok(after.min < .031 && after.aspect < .31);
});

test("knee lead is signed along the body's forward", () => {
  assert.ok(Math.abs(kneeLead([0, 1, 0], [0, .5, .1], [0, 0, 0], [0, 0, 1]) - .1) < 1e-9);
  assert.ok(kneeLead([0, 1, 0], [0, .5, -.1], [0, 0, 0], [0, 0, 1]) < 0);
});

test("surface height reads the top of a pitched slab, and off-footprint is undefined", () => {
  // Two triangles of a 1x1 quad at y = .3 + .1 z.
  const quad = new Float32Array([0, .3, 0, 1, .3, 0, 1, .4, 1, 0, .4, 1]);
  const top = surfaceHeight(quad, [0, 1, 2, 0, 2, 3]);
  assert.ok(Math.abs(top(.5, .5)! - .35) < 1e-6);
  assert.equal(top(2, .5), undefined);
});

test("plant drift accumulates from landing and resets on lift", () => {
  const drift = plantTracker();
  assert.equal(drift(true, [0, 0, 0]), 0);
  assert.ok(Math.abs(drift(true, [.03, 0, .04]) - .05) < 1e-12);
  assert.equal(drift(false, [1, 0, 0]), 0);
  assert.equal(drift(true, [1, 0, 0]), 0);
});

test("CPU skin readback matches a single translated bone", () => {
  const bones = new Float32Array(16); bones[0] = bones[5] = bones[10] = bones[15] = 1; bones[13] = 2;
  const out = skinLinearBlend([1, 0, 0], bones, [0, 0, 0, 0], [1, 0, 0, 0]);
  assert.deepEqual([...out], [1, 2, 0]);
});

test("check log keeps the worst tick and names part, clip and first failing tick", () => {
  const log = createCheckLog();
  for (let tick = 0; tick < 10; tick++) {
    log.add({ check: "calf-width", part: "calf.left", clip: "transfer", tick, seconds: tick / 60, value: tick === 6 ? .5 : tick === 7 ? .6 : .95, min: .8, unit: "ratio" });
  }
  const [fail] = log.failures();
  assert.equal(fail!.tick, 6);
  assert.equal(fail!.firstFailTick, 6);
  assert.equal(fail!.failures, 2);
  assert.match(formatCheck(fail!), /^FAIL  calf-width +calf.left +0.5000 ratio >= 0.8 +worst tick 6/);
});

test("rasterizer is deterministic and depth tested", () => {
  const cam = lookAtCamera({ eye: [0, 0, 3], target: [0, 0, 0], width: 32, height: 32 });
  const near = { position: [-1, -1, .5, 1, -1, .5, 0, 1, .5], color: [255, 0, 0] as const };
  const far = { position: [-1, -1, -.5, 1, -1, -.5, 0, 1, -.5], color: [0, 0, 255] as const };
  const a = rasterize(createRaster(32, 32), cam, [near, far]);
  const b = rasterize(createRaster(32, 32), cam, [far, near]);
  assert.deepEqual(a.rgba, b.rgba);
  const centre = (16 * 32 + 16) * 4;
  assert.ok(a.rgba[centre]! > 100 && a.rgba[centre + 2]! < 30);
  const png = rasterPng(a);
  assert.deepEqual([...png.subarray(1, 4)], [80, 78, 71]);
  const unused: V3 = [0, 0, 0];
  assert.ok(unused);
});
