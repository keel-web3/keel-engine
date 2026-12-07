import { strict as assert } from "node:assert";
import test from "node:test";
import { buildSurfaceAttachment } from "@keel-engine/entity/garment/surface-attachment";

const rest = new Float64Array([
  .03, -.097, -.067, // Subject, 7 mm outside the rear triangle.
  .03, -.097, -.087, // Subject beyond reach.
  .03, -.018, -.067, // Subject above the joint window.
  .02, -.110, -.060, .03, -.080, -.060, .045, -.110, -.060,
]);
const indices = [3, 4, 5];
const full = {
  subject: { start: 0, count: 3 },
  window: { origin: [0, 0, 0], min: [-.15, -.16, -.20], max: [.15, -.035, -.01] },
  reach: .018, fullWeightWithin: .008,
} as const;

function near(actual: number, expected: number) {
  assert.ok(Math.abs(actual - expected) < 1e-8, `${actual} differs from ${expected}`);
}

test("the bind attachment preserves signed separation under carrier rotation and release", () => {
  const fit = buildSurfaceAttachment(rest, indices, full);
  assert.equal(fit.count, 1);
  const link = fit.links[0]!;
  assert.deepEqual(link.carrier, indices);
  assert.equal(link.subject, 0);
  near(link.restOffset[2], .007);
  near(link.restOffset[0], 0);
  near(link.restOffset[1], 0);
  near(link.barycentric.reduce((sum, weight) => sum + weight, 0), 1);
  const pose = rest.slice();
  for (let i = 9; i < pose.length; i += 3) {
    pose[i] += .015;
    const y = pose[i + 1]!, z = pose[i + 2]!;
    pose[i + 1] = -z - .2; pose[i + 2] = y + .03;
  }
  const half = pose.slice(), released = pose.slice(), thigh = pose.slice(9);
  const target = new Float64Array(3);
  assert.equal(fit.sampleTarget(pose, 0, target), true);
  assert.deepEqual(pose, released);
  fit.apply(pose, 1);
  assert.deepEqual(pose.subarray(0, 3), target);
  fit.apply(half, i => i === 0 ? .5 : 0);
  fit.apply(released, 0);
  near(pose[0]!, .045); near(pose[1]!, -.133); near(pose[2]!, -.067);
  near(half[0]!, .0375);
  assert.deepEqual(released.slice(0, 9), rest.slice(0, 9));
  assert.deepEqual(pose.slice(3, 9), rest.slice(3, 9));
  assert.deepEqual(pose.slice(9), thigh);
});

test("the joint window, carrier selector and overlap mask are applied in joint coordinates", () => {
  const rotated = Float64Array.from(rest);
  for (let i = 0; i < rotated.length; i += 3) {
    const x = rotated[i]!, y = rotated[i + 1]!;
    rotated[i] = -y + 1; rotated[i + 1] = x - 2; rotated[i + 2] += 3;
  }
  const calls: number[] = [];
  const fit = buildSurfaceAttachment(rotated, [3, 4, 5, 3, 5, 4], {
    ...full,
    window: { ...full.window, origin: [1, -2, 3], axes: [[0, 1, 0], [-1, 0, 0], [0, 0, 1]] },
    mask: (q, i) => { calls.push(i); return q[0] > .02 ? .5 : 0; },
    selectCarrier: tri => tri.normal[2] < -.9,
    selectPair: (q, tri) => q[0] >= tri.min[0] && q[0] <= tri.max[0],
  });
  assert.deepEqual(calls, [0, 1]);
  assert.equal(fit.count, 1);
  assert.equal(fit.links[0]!.weight, .5);
  assert.deepEqual(fit.links[0]!.carrier, [3, 4, 5]);
});

test("links clamp to a triangle edge, distance feathers, and runtime skips a collapsed carrier", () => {
  const points = new Float64Array([
    -.004, -.1, -.011, 0, -.1, 0, .03, -.1, 0, 0, -.05, 0,
  ]);
  const fit = buildSurfaceAttachment(points, [0, 1, 2, 1, 2, 3], {
    ...full, subject: { start: 0, count: 1 }, window: { ...full.window, max: [.15, -.035, .01] },
  });
  assert.equal(fit.count, 1);
  assert.deepEqual(fit.links[0]!.barycentric, [1, 0, 0]);
  assert.ok(fit.links[0]!.weight > 0 && fit.links[0]!.weight < 1);
  near(fit.links[0]!.restOffset[0], -.004);
  near(fit.links[0]!.restOffset[2], -.011);
  const collapsed = points.slice();
  collapsed.set(collapsed.slice(3, 6), 6);
  collapsed.set(collapsed.slice(3, 6), 9);
  const before = collapsed.slice();
  const target = [1, 2, 3];
  assert.equal(fit.sampleTarget(collapsed, 0, target), false);
  assert.equal(fit.sampleTarget(points, 1, target), false);
  assert.deepEqual(target, [1, 2, 3]);
  fit.apply(collapsed, 1);
  assert.deepEqual(collapsed, before);
  assert.throws(() => fit.apply(points.subarray(0, 8), 1), /bind mesh/);
});

test("a sliding overlap corrects normal separation and preserves intentional tangent travel", () => {
  const rest = new Float64Array([.3,.3,.01, 0,0,0, 1,0,0, 0,1,0]);
  const fit = buildSurfaceAttachment(rest,[1,2,3],{
    subject:{start:0,count:1},window:{origin:[0,0,0],min:[0,0,-1],max:[1,1,1]},reach:.03,fullWeightWithin:.02,
  });
  const pose = rest.slice(); pose[0]=.55; pose[2]=.02;
  const p=new Float64Array(3), n=new Float64Array(3);
  expect(fit.sampleTarget(pose,0,p,n)).toBe(true);
  expect([...n]).toEqual([0,0,1]);
  fit.apply(pose,1,0);
  expect(pose[0]).toBeCloseTo(.55);
  expect(pose[2]).toBeCloseTo(.01);
});
