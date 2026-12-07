import { test } from "node:test";
import assert from "node:assert/strict";
import { fitGripDigit, layerGripDigits } from "../src/hand-grip.ts";

test("the same fit wraps a different length chain around its surface inside the joint stops", () => {
  const fit = (length: number) => fitGripDigit(
    { lengths: [length, length / 2], angles: [.1, .3], limits: [[0, .9], [.3, .3]] },
    { steps: [.4, .2, .1, .05, .01, .002], passes: 6 },
    ([a, b], [f, t]) => ((Math.sin(a!) * f! + Math.sin(a! + b!) * t!) - .025) ** 2,
  );
  const short = fit(.025), long = fit(.04);
  assert.ok(short.score < 1e-8 && long.score < 1e-8);
  assert.ok(short.angles[0]! > long.angles[0]!);
  assert.deepEqual(long, fit(.04));
  assert.equal(long.angles[1], .3);
});
test("a button thumb can act while supporting fingers keep their held pose", () => {
  assert.deepEqual(layerGripDigits([[.8, .4], [.2, .3]], [[.1, .2], [.7, .9]], [0, 1]), [[.8, .4], [.7, .9000000000000001]]);
});
