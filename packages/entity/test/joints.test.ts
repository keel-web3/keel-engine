// Joint limits: elbows and knees only bend the anatomical way, wrists and fingers stop at their ranges, the
// shoulder swings inside its elliptical cone, a wrist's twist is carried up the forearm (no candy wrapper), and
// the limited two-bone IK picks the elbow that keeps the shoulder in range.
import { test } from "node:test";
import assert from "node:assert/strict";
import { entityOf, poseSkeleton } from "../src/index.ts";
import type { Bone, Pose, Rig } from "../src/index.ts";
import {
  ROM, describeViolations, eulerOf, humanoidJointLimits, jointAngles, jointRotation, jointViolations, limitAngles, limitFrom, limitPose, mat3FromQuat,
  qFromMat3, sampleJointLimits, solveTwoBoneLimited, splitTwist,
} from "../src/joints.ts";
import type { JointLimit, JointLimitSet } from "../src/joints.ts";

const D = Math.PI / 180;
const near = (a: number, b: number, tol: number, what: string): void => assert.ok(Math.abs(a - b) <= tol, `${what}: ${a} vs ${b}`);
const human = () => {
  const spec = entityOf("7", { kind: "humanoid" });
  assert.equal(spec.plan, "humanoid");
  return spec.rig as unknown as Rig;
};
const LIM = humanoidJointLimits({ profile: "adult-male" });
/** The rig rot that gives a bone these anatomical angles under its limit. */
const rotFor = (L: JointLimit, a: { flex?: number; dev?: number; twist?: number }) => eulerOf(mat3FromQuat(jointRotation(L, { flex: a.flex ?? 0, dev: a.dev ?? 0, twist: a.twist ?? 0 })));
/** A small rig from bones (parents first). */
function rigOf(bones: Bone[], chains: Rig["chains"] = {}): Rig {
  const index: Record<string, number> = {};
  bones.forEach((b, i) => { index[b.name] = i; });
  const children: Record<string, string[]> = Object.fromEntries(bones.map((b) => [b.name, []]));
  for (const b of bones) if (b.parent) children[b.parent]!.push(b.name);
  return { plan: "humanoid", bones, index, children, chains, body: {} as never, top: bones[0]!.name } as Rig;
}

test("angles: a joint's rotation and its anatomical angles round-trip, and the sides mirror", () => {
  for (const bone of ["upperArm.R", "forearm.R", "hand.R", "thigh.R", "foot.R", "neck"]) {
    const L = LIM.joints[bone]!;
    const a = { flex: 37, dev: -12, twist: 21 };
    const back = jointAngles(L, jointRotation(L, a));
    near(back.flex, a.flex, 1e-9, `${bone} flex`); near(back.dev, a.dev, 1e-9, `${bone} dev`); near(back.twist, a.twist, 1e-9, `${bone} twist`);
  }
  // the same anatomical pose on both sides is a mirror image: flexion forward on both, abduction outward on both
  const rig = human();
  const pose: Pose = { rot: { "upperArm.R": rotFor(LIM.joints["upperArm.R"]!, { flex: 60, dev: 30 }), "upperArm.L": rotFor(LIM.joints["upperArm.L"]!, { flex: 60, dev: 30 }) } };
  const sk = poseSkeleton(rig, pose);
  const elbowR = sk.bones["forearm.R"]!.p, elbowL = sk.bones["forearm.L"]!.p;
  near(elbowR[0], -elbowL[0], 1e-9, "mirrored x"); near(elbowR[1], elbowL[1], 1e-9, "same y"); near(elbowR[2], elbowL[2], 1e-9, "same z");
  assert.ok(elbowR[2] > sk.bones["upperArm.R"]!.p[2], "flexion carries the elbow forward");
  assert.ok(elbowR[0] > sk.bones["upperArm.R"]!.p[0], "abduction carries the right elbow out to +x");
});

test("elbow can't hyperextend: an FK elbow bent backward is held at its stop, both sides", () => {
  const rig = human();
  for (const side of ["R", "L"]) {
    const L = LIM.joints[`forearm.${side}`]!;
    const pose: Pose = { rot: { [`forearm.${side}`]: rotFor(L, { flex: -40 }) } };
    const raw = jointViolations(rig, poseSkeleton(rig, pose), LIM);
    assert.ok(raw.some((v) => v.bone === `forearm.${side}` && v.channel === "flex" && v.excess > 37), describeViolations(raw).join("\n"));
    const r = limitPose(rig, pose, LIM);
    const a = r.angles[`forearm.${side}`]!;
    assert.ok(a.flex >= ROM["adult-male"].elbow.flex[0] - 1e-9, `held flex ${a.flex}`);
    assert.equal(jointViolations(rig, poseSkeleton(rig, r.pose), LIM).length, 0, "the held pose is clean");
    // (a bend inside the range, clear of the soft knee, is untouched)
    const ok = limitPose(rig, { rot: { [`forearm.${side}`]: rotFor(L, { flex: 90 }) } }, LIM);
    near(ok.angles[`forearm.${side}`]!.flex, 90, 1e-9, "inside the range");
    assert.equal(ok.violations.length, 0);
  }
});

test("elbow can't hyperextend under IK: a pole that folds the elbow backward gets the anatomical bend", () => {
  const rig = human();
  const plain = poseSkeleton(rig, {});
  const S = plain.bones["upperArm.R"]!.p;
  const [L1, L2] = rig.chains["arm.R"]!.lengths;
  // the hand forward and down, the pole asking for the elbow forward (the plain solver folds it backward)
  const at: [number, number, number] = [S[0], S[1] - 0.55 * (L1 + L2), S[2] + 0.45 * (L1 + L2)];
  const pose: Pose = { ik: { "arm.R": { at, pole: [0, -0.2, 1], flat: false } } };
  const before = jointViolations(rig, poseSkeleton(rig, pose), LIM).filter((v) => v.bone === "forearm.R");
  assert.ok(before.some((v) => v.channel === "flex" && v.value < -2), `the plain IK hyperextends: ${describeViolations(before).join("; ")}`);
  const r = limitPose(rig, pose, LIM);
  const sk = poseSkeleton(rig, r.pose);
  assert.ok(r.angles["forearm.R"]!.flex > 0, `flexes: ${r.angles["forearm.R"]!.flex}`);
  near(Math.hypot(...[0, 1, 2].map((i) => sk.bones["hand.R"]!.p[i]! - at[i]!)), 0, 1e-6, "the hand still reaches the target");
  assert.equal(jointViolations(rig, sk, LIM).filter((v) => v.bone.endsWith(".R")).length, 0, describeViolations(jointViolations(rig, sk, LIM)).join("\n"));
});

test("wrist deviation is clamped: ulnar and radial past their stops are held, flexion within range kept", () => {
  const rig = human();
  const L = LIM.joints["hand.R"]!;
  const r = limitPose(rig, { rot: { "hand.R": rotFor(L, { dev: 60, flex: 20 }) } }, LIM);
  const a = r.angles["hand.R"]!;
  assert.ok(a.dev <= 30 + 1e-9 && a.dev > 25, `ulnar held at ~30: ${a.dev}`);
  near(a.flex, 20, 1e-6, "flexion untouched");
  assert.ok(r.violations.some((v) => v.bone === "hand.R" && v.channel === "dev" && Math.abs(v.excess - 30) < 1e-6));
  const rr = limitPose(rig, { rot: { "hand.L": rotFor(LIM.joints["hand.L"]!, { dev: -45 }) } }, LIM);
  assert.ok(rr.angles["hand.L"]!.dev >= -20 - 1e-9, `radial held at -20: ${rr.angles["hand.L"]!.dev}`);
  // joint-space callers (SKYWAY's arm keys) use the same clamp on bare angles
  const j = limitAngles(L, { flex: -90, dev: 0, twist: 0 });
  assert.ok(j.angles.flex >= -70 - 1e-9 && j.violations[0]!.channel === "flex");
});

test("finger joints can't bend backward: PIP and DIP stop at straight (DIP's few degrees), MCP at its hyperextension", () => {
  // a finger along +z, the palm facing -y: flexion curls it toward the palm
  const ax = { twistAxis: [0, 0, 1] as const, flexAxis: [1, 0, 0] as const, devAxis: [0, 1, 0] as const };
  const rom = ROM["adult-male"];
  const limits: JointLimitSet = { joints: { index1: limitFrom(rom.fingerMCP, ax), index2: limitFrom(rom.fingerPIP, ax), index3: limitFrom(rom.fingerDIP, ax) } };
  const rig = rigOf([
    { name: "hand", parent: null, off: [0, 1, 0] },
    { name: "index1", parent: "hand", off: [0, 0, 0.09] },
    { name: "index2", parent: "index1", off: [0, 0, 0.04] },
    { name: "index3", parent: "index2", off: [0, 0, 0.025], tip: [0, 0, 0.02] },
  ]);
  const back: Pose = { rot: { index1: [-60 * D, 0, 0], index2: [-30 * D, 0, 0], index3: [-30 * D, 0, 0] } };
  const r = limitPose(rig, back, limits);
  assert.ok(r.angles.index1!.flex >= -20 - 1e-9, `MCP ${r.angles.index1!.flex}`);
  assert.ok(r.angles.index2!.flex >= 0, `PIP never backward: ${r.angles.index2!.flex}`);
  assert.ok(r.angles.index3!.flex >= -5 - 1e-9, `DIP ${r.angles.index3!.flex}`);
  assert.deepEqual(new Set(r.violations.map((v) => v.bone)), new Set(["index1", "index2", "index3"]));
  // the fingertip ends up on the palm side of the knuckle line (y below), never flicked up
  const sk = poseSkeleton(rig, r.pose);
  assert.ok(sk.bones.index3!.p[1] <= 1 + 0.09 * Math.sin(20 * D) + 1e-6);
  // a PIP bent sideways (off its hinge) is put back on it
  const side = limitPose(rig, { rot: { index2: [40 * D, 0, 25 * D] } }, limits);
  near(side.angles.index2!.dev, 0, 1e-9, "hinge has no sideways bend");
  // curling the right way is untouched
  const curl = limitPose(rig, { rot: { index1: [50 * D, 0, 0], index2: [70 * D, 0, 0], index3: [40 * D, 0, 0] } }, limits);
  assert.equal(curl.violations.length, 0);
  near(curl.angles.index2!.flex, 70, 1e-9, "PIP curl kept");
});

test("shoulder swing cone: flexion and abduction together stay inside the ellipse; the asymmetric quadrants hold", () => {
  const rig = human();
  const L = LIM.joints["upperArm.R"]!;
  const R = ROM["adult-male"].shoulder;
  const inCone = (f: number, d: number) => (f / (f >= 0 ? R.flex[1] : -R.flex[0])) ** 2 + (d / (d >= 0 ? R.dev![1] : -R.dev![0])) ** 2;
  // 150 + 150 is outside the 170 x 170 quadrant
  const r = limitPose(rig, { rot: { "upperArm.R": rotFor(L, { flex: 150, dev: 150 }) } }, LIM);
  const a = r.angles["upperArm.R"]!;
  assert.ok(inCone(a.flex, a.dev) <= 1 + 1e-9, `inside: ${inCone(a.flex, a.dev)}`);
  near(a.flex / a.dev, 1, 1e-9, "the swing keeps its direction, only its size is held");
  assert.ok(r.violations.some((v) => v.bone === "upperArm.R" && v.channel === "cone"));
  // extension (behind the body) stops at 60, adduction across the chest at 45
  const ext = limitPose(rig, { rot: { "upperArm.R": rotFor(L, { flex: -90 }) } }, LIM).angles["upperArm.R"]!;
  assert.ok(ext.flex >= -60 - 1e-9 && ext.flex < -50, `extension ${ext.flex}`);
  const add = limitPose(rig, { rot: { "upperArm.R": rotFor(L, { dev: -80 }) } }, LIM).angles["upperArm.R"]!;
  assert.ok(add.dev >= -45 - 1e-9 && add.dev < -38, `adduction ${add.dev}`);
  // a swing well inside is untouched; the same on the left
  const ok = limitPose(rig, { rot: { "upperArm.L": rotFor(LIM.joints["upperArm.L"]!, { flex: 80, dev: 20, twist: 10 }) } }, LIM);
  assert.equal(ok.violations.length, 0);
  near(ok.angles["upperArm.L"]!.flex, 80, 1e-9, "flex"); near(ok.angles["upperArm.L"]!.dev, 20, 1e-9, "dev"); near(ok.angles["upperArm.L"]!.twist, 10, 1e-9, "twist");
  // humeral rotation past its range is held
  const tw = limitPose(rig, { rot: { "upperArm.R": rotFor(L, { flex: 30, twist: 120 }) } }, LIM).angles["upperArm.R"]!;
  assert.ok(tw.twist <= 70 + 1e-9, `internal rotation ${tw.twist}`);
});

test("twist is split between the forearm segments: a wrist's twist moves up the forearm, the hand stays put", () => {
  const ax = { twistAxis: [0, -1, 0] as const, flexAxis: [-1, 0, 0] as const, devAxis: [0, 0, 1] as const };
  const rom = ROM["adult-male"];
  const limits: JointLimitSet = {
    joints: {
      forearm: { ...limitFrom(rom.elbow, ax), twist: [-45, 45], maxTwistPerBone: 60 },
      forearmTwist: { type: "hinge", ...ax, flex: [0, 0], twist: [-45, 45], maxTwistPerBone: 60 },
      hand: { ...limitFrom(rom.wrist, { twistAxis: [0, -1, 0], flexAxis: [0, 0, -1], devAxis: [1, 0, 0] }), carry: [{ bone: "forearm", share: 0.5 }, { bone: "forearmTwist", share: 0.5 }], maxTwistPerBone: 60 },
    },
  };
  const rig = rigOf([
    { name: "chest", parent: null, off: [0, 1.4, 0] },
    { name: "upperArm", parent: "chest", off: [0.2, 0, 0] },
    { name: "forearm", parent: "upperArm", off: [0, -0.3, 0] },
    { name: "forearmTwist", parent: "forearm", off: [0, -0.13, 0] },
    { name: "hand", parent: "forearmTwist", off: [0, -0.13, 0], tip: [0, -0.18, 0] },
  ]);
  const handL = limits.joints.hand!;
  const pose: Pose = { rot: { forearm: rotFor(limits.joints.forearm!, { flex: 70 }), hand: rotFor(handL, { twist: 80, flex: 15 }) } };
  const before = poseSkeleton(rig, pose);
  const raw = jointViolations(rig, before, limits);
  assert.ok(raw.some((v) => v.bone === "hand" && v.channel === "twist-per-bone"), "an 80 degree wrist twist is a candy wrapper");
  const r = limitPose(rig, pose, limits);
  near(r.angles.forearm!.twist, 40, 1e-6, "the forearm carries half");
  near(r.angles.forearmTwist!.twist, 40, 1e-6, "its twist bone the other half");
  near(r.angles.hand!.twist, 0, 1e-6, "the wrist itself doesn't twist");
  near(r.angles.forearm!.flex, 70, 1e-6, "the elbow's bend is kept");
  const after = poseSkeleton(rig, r.pose);
  for (let i = 0; i < 9; i += 1) near(after.bones.hand!.m[i]!, before.bones.hand!.m[i]!, 1e-9, `the hand's orientation [${i}]`);
  assert.equal(jointViolations(rig, after, limits).length, 0, describeViolations(jointViolations(rig, after, limits)).join("\n"));
  assert.deepEqual(splitTwist(80, [1, 1]), [40, 40]);
  // KEEL's humanoid: the wrist's twist becomes the forearm's pronation
  const h = human();
  const hp: Pose = { rot: { "hand.R": rotFor(LIM.joints["hand.R"]!, { twist: 50 }) } };
  const hb = poseSkeleton(h, hp);
  const hr = limitPose(h, hp, LIM);
  near(hr.angles["forearm.R"]!.twist, 50, 1e-6, "pronation");
  near(hr.angles["hand.R"]!.twist, 0, 1e-6, "no wrist twist");
  const ha = poseSkeleton(h, hr.pose);
  for (let i = 0; i < 9; i += 1) near(ha.bones["hand.R"]!.m[i]!, hb.bones["hand.R"]!.m[i]!, 1e-9, `hand.R [${i}]`);
});

test("limited two-bone IK: of the elbows that reach, the nearest the pole with the shoulder in range", () => {
  const rig = human();
  const sk = poseSkeleton(rig, {});
  const S = sk.bones["upperArm.R"]!.p;
  const [L1, L2] = rig.chains["arm.R"]!.lengths;
  const target: [number, number, number] = [S[0] - 0.1, S[1] - 0.1, S[2] + 0.75 * (L1 + L2)];
  const base = { a: S, target, lengths: [L1, L2] as const, parent: sk.bones["shoulder.R"]!.m, rest: { upper: [0, -1, 0] as const, lower: [0, -1, 0] as const }, hinge: LIM.joints["forearm.R"]! };
  // the elbow pointed straight up: the humerus rolled far past its internal rotation
  const wild = solveTwoBoneLimited({ ...base, pole: [0, 1, 0] });
  assert.ok(wild.violations.length === 0 || wild.swivel === 0);
  const bad = solveTwoBoneLimited({ ...base, pole: [0, 1, 0], range: 0, upper: LIM.joints["upperArm.R"]! });
  assert.ok(bad.violations.length > 0, "the pole's own solution breaks the shoulder");
  const good = solveTwoBoneLimited({ ...base, pole: [0, 1, 0], upper: LIM.joints["upperArm.R"]! });
  assert.equal(good.violations.length, 0, describeViolations(good.violations).join("; "));
  assert.ok(Math.abs(good.swivel) > 0);
  near(Math.hypot(good.end[0] - target[0], good.end[1] - target[1], good.end[2] - target[2]), 0, 1e-9, "reaches");
  assert.ok(good.flex > 0 && good.flex <= 145);
  // with a comfortable pole nothing moves off it
  const easy = solveTwoBoneLimited({ ...base, pole: [0.35, -0.3, -1], upper: LIM.joints["upperArm.R"]! });
  assert.equal(easy.swivel, 0);
  // too far: fallen short of along the line, the elbow at its straightest allowed
  const far = solveTwoBoneLimited({ ...base, target: [S[0], S[1] - 2, S[2]], pole: [0, 0, -1] });
  assert.equal(far.reached, false);
  assert.ok(far.flex >= 0 && far.flex < 1e-3, `straight: ${far.flex}`);
});

test("the validator samples a motion and reports the worst of each joint", () => {
  const rig = human();
  const L = LIM.joints["forearm.R"]!;
  const report = sampleJointLimits([0, 0.5, 1, 1.5, 2], (t) => poseSkeleton(rig, { rot: { "forearm.R": rotFor(L, { flex: 60 - 50 * t }) } }), rig, LIM);
  assert.equal(report.samples, 5);
  assert.equal(report.failing, 2);
  assert.equal(report.worst[0]!.bone, "forearm.R");
  near(report.worst[0]!.at, 2, 0, "worst at t = 2");
  near(report.worst[0]!.excess, 38, 1e-6, "40 back, 2 allowed");
  assert.match(describeViolations(report.worst)[0]!, /^2\.000s {2}forearm\.R flex -40 outside \[-2, 145\] by 38$/);
  // joint-space rigs report their own violations through the same sampler
  const js = sampleJointLimits([0, 1], (t) => limitAngles(L, { flex: -10 * t, dev: 0, twist: 0 }, "elbow").violations);
  assert.equal(js.failing, 1);
});

test("profiles and overrides: the female table is wider, comfort narrows it, a recipe overrides a joint and its mirror", () => {
  const f = humanoidJointLimits({ profile: "adult-female" });
  assert.ok(f.joints["forearm.R"]!.flex[0] < LIM.joints["forearm.R"]!.flex[0], "more elbow hyperextension");
  const c = humanoidJointLimits({ comfort: 0.8 });
  near(c.joints["hand.R"]!.dev![1], 24, 1e-9, "comfort scales");
  const o = humanoidJointLimits({ overrides: { "forearm.R": { flex: [0, 120] } } });
  assert.deepEqual(o.joints["forearm.L"]!.flex, [0, 120]);
  assert.deepEqual(o.joints["forearm.L"]!.flexAxis, [-1, -0, -0]);
  // a rotation built from angles reads back through the matrix path too
  const q = jointRotation(LIM.joints["thigh.L"]!, { flex: 40, dev: 10, twist: -15 });
  const a = jointAngles(LIM.joints["thigh.L"]!, qFromMat3(mat3FromQuat(q)));
  near(a.flex, 40, 1e-9, "flex"); near(a.twist, -15, 1e-9, "twist");
});
