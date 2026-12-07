import { expect, test } from "bun:test";
import { auditJointLimits, type JointLimitDeclaration } from "../src/joint-audit.ts";
import type { AttachmentFrame } from "../src/attachment-audit.ts";

const limit: JointLimitDeclaration = {
  id: "hinge", parent: "a", pivot: "b", child: "c",
  minDeg: 0, maxDeg: 100, hinge: { anchor: "b", axis: 0 },
};
const sample = (tick: number, z: number): AttachmentFrame => ({
  tick, anchors: {
    a: { p: [0, 1, 0] }, b: { p: [0, 0, 0], axes: [[1, 0, 0], [0, 1, 0], [0, 0, 1]] }, c: { p: [0, 0, z] },
  },
});

test("a signed hinge distinguishes a normal bend from backward bending", () => {
  const result = auditJointLimits([limit], [sample(0, -1), sample(1, 1)]);
  expect(result.samples.map(({ deg, status }) => [deg, status])).toEqual([[90, "ok"], [-90, "outside-limit"]]);
});
test("an unsigned chain reports unsigned bend and flags collapsed segments and missing joints", () => {
  const { hinge: _hinge, ...unsigned } = limit;
  const result = auditJointLimits([unsigned], [sample(0, 1), sample(1, 0), { tick: 2, anchors: {} }]);
  expect(result.samples.map(({ deg, status }) => [deg, status])).toEqual([
    [90, "ok"], [null, "invalid-chain"], [null, "missing-anchor"],
  ]);
});
