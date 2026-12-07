import { test } from "node:test";
import assert from "node:assert/strict";
import { fitGripDigit, layerGripContacts, layerGripDigits, scoreGripContacts } from "../src/hand-grip.ts";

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

test("whole-hand contact checks support, thumb action and case clearance with per-object overrides", () => {
  const base = [
    {id:"support",part:"middle.pad",surface:"case.back",gap:.003,penetration:.001},
    {id:"nail",part:"middle.nail",surface:"case",penetration:0},
    {id:"control",part:"thumb.pad",surface:"button.face",gap:.002,penetration:.001},
  ];
  const recipe = layerGripContacts(base, [{...base[2]!,surface:"rocker.face"}]);
  assert.deepEqual(recipe.map(({surface})=>surface), ["case.back", "case", "rocker.face"]);
  const measurements: Record<string, number[]> = {"middle.pad": [.02, .002, .014], "middle.nail": [.001], "thumb.pad": [.001]};
  assert.equal(scoreGripContacts(recipe, part => measurements[part]).ok, true);
  measurements["middle.nail"] = [.001,-.002];
  const rejected = scoreGripContacts(recipe, part => measurements[part]);
  assert.equal(rejected.ok, false);
  assert.equal(rejected.contacts[1]?.penetration, .002);
  assert.equal(scoreGripContacts(recipe, () => []).cost, Infinity);
});
