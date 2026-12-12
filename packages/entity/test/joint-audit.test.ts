import { expect, test } from "bun:test";
import { auditJointLimits, auditJointSurface, type JointLimitDeclaration } from "../src/joint-audit.ts";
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

const square = [0, 0, 0, 1, 0, 0, 0, 1, 0, 1, 1, 0];
const surface = {
  bind: square, posed: square, indices: [0, 1, 2, 2, 1, 3],
  center: [.5, .5, 0] as const, radius: 1,
  limits: { addedBendDeg: 30, minLengthRatio: .7, maxLengthRatio: 1.3 },
};

test("posed surface audit separates authored creases from new folds", () => {
  const folded = [...square.slice(0, 9), .5, .5, Math.SQRT1_2];
  expect(auditJointSurface({ ...surface, bind: folded, posed: folded }).status).toBe("ok");
  const result = auditJointSurface({ ...surface, posed: folded });
  expect(result.status).toBe("outside-limit");
  expect(result.worstBend?.edge).toEqual([1, 2]);
  expect(result.worstBend?.addedDeg).toBeCloseTo(90);
  expect(result.bentEdges).toBe(1);
});

test("posed surface audit measures edge strain and collapsed faces", () => {
  const stretched = square.map(value => value * 2);
  expect(auditJointSurface({ ...surface, posed: stretched }).stretchedEdges).toBe(1);
  const compressed = square.map(value => value * .5);
  expect(auditJointSurface({ ...surface, posed: compressed }).compressedEdges).toBe(1);
  const collapsed = [...square.slice(0, 9), 1, 0, 0];
  expect(auditJointSurface({ ...surface, posed: collapsed }).degenerateFaces).toBe(1);
  expect(auditJointSurface({ ...surface, radius: .1 }).status).toBe("insufficient-surface");
});


test("posed surface audit is invariant to rigid placement", () => {
  const posed = [5, -3, 0, 5, -2, 0, 4, -3, 0, 4, -2, 0];
  const report = auditJointSurface({ ...surface, posed });
  expect(report.status).toBe("ok");
  expect(report.minLengthRatio).toBe(1);
  expect(report.worstBend?.addedDeg).toBe(0);
});
