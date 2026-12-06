import assert from "node:assert/strict";
import test from "node:test";
import { jointFlexionDegrees, measureSpanRatios, measureContactTrack } from "../src/motion-review.ts";

const rest = new Float32Array([-1,0,0, 1,0,0, 0,0,-1, 0,0,1, 0,0,0, 0,4,0]);
const landmarks = [[0,1], [2,3], [4,5]] as const;
test("rigidly carrying a cross section through space preserves width, depth and length", () => {
  const turned = rest.map((_, i) => {
    const p = i - i % 3;
    return [3 - rest[p+2]!, 8 + rest[p+1]!, 9 + rest[p]!][i%3]!;
  });
  assert.deepEqual(measureSpanRatios(rest, turned, landmarks), {min:1, max:1, minPair:0, maxPair:0});
});
test("a flat or elongated leg is detectable even when the centerline still solves", () => {
  const deformed = rest.map((v, i) => v * [1, 1.25, 0][i%3]!);
  assert.deepEqual(measureSpanRatios(rest, deformed, landmarks), {min:0, max:1.25, minPair:1, maxPair:2});
});
test("flexion measures a straight, kneeling, or folded leg in any plane", () => {
  for (const [foot, degrees] of [[[0,-2,0],0], [[0,-1,1],90], [[1,-1,0],90], [[0,0,0],180]] as const) {
    assert.equal(jointFlexionDegrees([0,0,0], [0,-1,0], foot), degrees);
  }
});
test("invalid reference data cannot masquerade as a passing shape", () => {
  assert.throws(() => measureSpanRatios(rest, rest, []));
  assert.throws(() => measureSpanRatios(rest, rest, [[0,6]]));
  assert.throws(() => measureSpanRatios(rest, rest, [[1,1]]));
  assert.throws(() => measureSpanRatios(rest, rest.map(() => NaN), landmarks));
  assert.throws(() => jointFlexionDegrees([0,0,0],[0,0,0],[1,0,0]));
});

test("contact review identifies lift, clipping and sliding on a vertical support", () => {
  const frames=[{time:0,landmark:[1,3,2]},{time:.1,landmark:[1.5,3,2]},{time:.2,landmark:[.75,6,6]}] as const;
  assert.deepEqual(measureContactTrack(frames,[1,0,0],[2,0,0]),{
    gap:{distance:.5,frame:1},penetration:{distance:.25,frame:2},slide:{distance:5,frame:2}
  });
  assert.throws(()=>measureContactTrack([frames[0],frames[0]],[0,0,0],[1,0,0]));
  assert.throws(()=>measureContactTrack(frames,[0,0,0],[0,0,0]));
});
