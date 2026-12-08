import { deepStrictEqual, equal, throws } from "node:assert/strict";
import { test } from "node:test";
import {
  auditAttachments, type AttachmentDeclaration, type AttachmentFrame, type PosedAttachmentAnchor,
} from "../src/attachment-audit.ts";

const boot = { id: "boot-left", child: "boot.L.ankle-seat", parent: "bone.foot.L", toleranceM: .003 } as const;
const parent = { p: [0, 0, 0] } as const;
const frame = (tick: number, bootX: number): AttachmentFrame => ({
  tick, seconds: tick / 60,
  anchors: { [boot.parent]: parent, [boot.child]: { p: [bootX, 0, 0] } },
});

test("reports the first failing frame and worst actual rendered anchor, in metres", () => {
  const report = auditAttachments([boot], [frame(40, 0), frame(41, .02), frame(42, .13), frame(43, .001)]);
  equal(report.status, "red");
  equal(report.ok, false);
  equal(report.frames, 4);
  equal(report.errors.length, 1);
  const error = report.errors[0]!;
  equal(error.code, "attachment-gap");
  equal(error.count, 2);
  deepStrictEqual(error.first.measurement, {
    tick: 41, seconds: 41 / 60, actual: [.02, 0, 0], expected: [0, 0, 0], gapM: .02,
  });
  equal(error.worst?.tick, 42);
  equal(report.attachments[0]?.maxGapM, .13);
  equal(report.attachments[0]?.samples, 4);
  equal(report.attachments[0]?.failed, 2);
  equal(report.attachments[0]?.firstErrorTick, 41);
  deepStrictEqual(JSON.parse(JSON.stringify(report)), report);
});

test("transforms the expected offset with the posed parent axes including authored scale", () => {
  const cuff = { id: "cuff-left", child: "cuff.L.inner", parent: "bone.shin.L", offset: [.031, .07, .01], toleranceM: .001 } as const;
  const source = { p: [1, 2, 3], axes: [[0, 0, -2], [0, 1, 0], [1, 0, 0]] } as const;
  const report = auditAttachments([cuff], [{
    tick: 0, anchors: { [cuff.parent]: source, [cuff.child]: { p: [1.01, 2.07, 2.938] } },
  }]);
  equal(report.status, "ok");
  deepStrictEqual(report.attachments[0]?.worst?.expected, [1.01, 2.07, 2.938]);
  equal(report.attachments[0]?.maxGapM, 0);
  equal(report.attachments[0]?.firstErrorTick, null);
});

test("missing required anchors and invalid samples are red, optional missing anchors are skipped", () => {
  const cuff = { id: "cuff", child: "cuff.L.inner", parent: boot.parent, offset: [0, .07, 0],
    toleranceM: .002, required: false } as const;
  const report = auditAttachments([boot, cuff], [
    { tick: 13, anchors: {} },
    { tick: 15, anchors: { [boot.parent]: parent, [boot.child]: { p: [NaN, 0, 0] } } },
    { tick: 16, anchors: { [boot.parent]: parent, [boot.child]: parent, [cuff.child]: parent } },
    { tick: 17, anchors: { [boot.parent]: { p: [0, 0, 0], axes: [[0, 0, 0], [0, 1, 0], [0, 0, 1]] },
      [boot.child]: parent, [cuff.child]: parent } },
  ]);
  const [missing, badBoot, badCuff] = report.errors;
  equal(missing?.code, "missing-anchor");
  deepStrictEqual(missing?.first.anchors, [boot.child, boot.parent]);
  equal(badBoot?.code, "bad-anchor");
  deepStrictEqual(badBoot?.first.anchors, [boot.child]);
  equal(badCuff?.code, "bad-anchor");
  equal(badCuff?.count, 2);
  deepStrictEqual(badCuff?.first.anchors, [cuff.parent]);
  deepStrictEqual(report.attachments.map(({ samples, skipped, failed }) => [samples, skipped, failed]),
    [[2, 0, 2], [0, 2, 2]]);
  equal(report.attachments[1]?.worst, null);
});

test("does not inherit misleading anchor names from a sample object's prototype", () => {
  const badFrame = Object.create({ [boot.child]: parent, [boot.parent]: parent }) as AttachmentFrame["anchors"];
  equal(auditAttachments([boot], [{ tick: 4, anchors: badFrame }]).errors[0]?.code, "missing-anchor");
});

test("supports streamed anchors and keeps the earliest tick on equal worst gaps", () => {
  const p: [number, number, number] = [0, 0, 0];
  function* samples(): Iterable<AttachmentFrame> {
    for (const [tick, x] of [[51, .07], [52, .07], [53, .01]] as const) {
      p[0] = x;
      yield { tick, anchors: { [boot.parent]: parent, [boot.child]: { p } } };
    }
  }
  const result = auditAttachments([boot], samples());
  equal(result.attachments[0]?.worst?.tick, 51);
  equal(result.attachments[0]?.worst?.actual[0], .07);
  equal(result.errors[0]?.worst?.tick, 51);
});

test("rejects empty or malformed declarations and invalid timelines", () => {
  const valid = [frame(0, 0)];
  const badDeclarations: AttachmentDeclaration[] = [
    { ...boot, id: "" }, { ...boot, parent: boot.child }, { ...boot, toleranceM: -1 }, { ...boot, offset: [Infinity, 0, 0] },
  ];
  for (const declaration of badDeclarations) throws(() => auditAttachments([declaration], valid), RangeError);
  throws(() => auditAttachments([], valid), RangeError);
  throws(() => auditAttachments([boot, boot], valid), RangeError);
  throws(() => auditAttachments([boot], []), RangeError);
  throws(() => auditAttachments([boot], [frame(-1, 0)]), RangeError);
  throws(() => auditAttachments([boot], [frame(3, 0), frame(3, 0)]), RangeError);
  throws(() => auditAttachments([boot], [frame(3, 0), { ...frame(4, 0), seconds: 0 }]), RangeError);

  const malformed = { p: null } as unknown as PosedAttachmentAnchor;
  equal(auditAttachments([boot], [{
    tick: 0, anchors: { [boot.child]: malformed, [boot.parent]: parent },
  }]).errors[0]?.code, "bad-anchor");
});

test("a shoe with a correct ankle seat still fails if it does not follow ankle rotation", () => {
  const declaration = {...boot,rotationToleranceDeg:.5};
  const axes = [[1,0,0],[0,1,0],[0,0,1]] as const;
  const turned = [[0,0,-1],[0,1,0],[1,0,0]] as const;
  const take = [
    {tick:0,anchors:{[boot.child]:{p:parent.p,axes},[boot.parent]:{p:parent.p,axes}}},
    {tick:1,anchors:{[boot.child]:{p:parent.p,axes},[boot.parent]:{p:parent.p,axes:turned}}},
    {tick:2,anchors:{[boot.child]:{p:[.02,0,0] as const,axes},[boot.parent]:{p:parent.p,axes:turned}}},
  ];
  const report = auditAttachments([declaration],take);
  equal(report.errors[0]?.code,"attachment-rotation");
  equal(report.errors[0]?.worst?.rotationDeg,90);
  equal(report.errors[1]?.code,"attachment-gap");
  equal(report.attachments[0]?.failed,2);
  equal(report.attachments[0]?.maxRotationDeg,90);
});

test("rotation audit respects a deliberate bind rotation and rejects reflected axes", () => {
  const axes = [[2,0,0],[0,2,0],[0,0,2]] as const;
  const offset = [[0,0,-1],[0,1,0],[1,0,0]] as const;
  const reflected = [[0,0,1],[0,1,0],[1,0,0]] as const;
  const declaration = {...boot,rotationToleranceDeg:.1,rotationOffset:offset};
  const matching = {tick:0,anchors:{[boot.child]:{p:parent.p,axes:offset},[boot.parent]:{p:parent.p,axes}}};
  const mirrored = {tick:1,anchors:{...matching.anchors,[boot.child]:{p:parent.p,axes:reflected}}};
  equal(auditAttachments([declaration],[matching]).ok,true);
  equal(auditAttachments([declaration],[matching,mirrored]).errors[0]?.code,"bad-anchor");
});

test("the up axis reveals roll even when the forward axes match", () => {
  const axes = [[1,0,0],[0,1,0],[0,0,1]] as const;
  const rolled = [[0,1,0],[-1,0,0],[0,0,1]] as const;
  const declaration = { ...boot, rotationToleranceDeg: 0 };
  const take = [
    { tick: 0, anchors: { [boot.child]: { p: parent.p, axes: rolled }, [boot.parent]: { p: parent.p, axes: rolled } } },
    { tick: 1, anchors: { [boot.child]: { p: parent.p, axes: rolled }, [boot.parent]: { p: parent.p, axes } } },
  ];
  const { attachments, errors } = auditAttachments([declaration], take);
  equal(attachments[0]?.firstErrorTick, 1);
  equal(attachments[0]?.maxRotationDeg, 90);
  const worst = errors[0]?.worst;
  deepStrictEqual(worst?.actualForward, worst?.expectedForward);
  deepStrictEqual(worst?.actualUp, [-1,0,0]);
  deepStrictEqual(worst?.expectedUp, [0,1,0]);
});
