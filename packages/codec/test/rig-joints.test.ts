// keel/rig/joints: a character recipe's joint limits come back exactly -- the shipped male and female
// range-of-motion tables for KEEL's humanoid, a recipe's overrides, and a hand's own finger joints with a rest
// and twist carriers -- and come back as limits that hold a pose the same way.
import { test } from "node:test";
import assert from "node:assert/strict";
import { entityOf } from "@keel-engine/entity";
import { ROM, humanoidJointLimits, limitFrom, limitPose } from "@keel-engine/entity/joints";
import type { JointLimitSet } from "@keel-engine/entity/joints";
import { createRegistry, decode, encode, registerEngineSchemas } from "../src/index.ts";
import { RIG_JOINTS } from "../src/schemas/rig.ts";

const clean = (x: unknown): unknown => JSON.parse(JSON.stringify(x));

test("rig joints: the humanoid ROM tables (both profiles, comfort and overrides) round-trip exactly", () => {
  for (const set of [
    humanoidJointLimits({ profile: "adult-male" }),
    humanoidJointLimits({ profile: "adult-female" }),
    humanoidJointLimits({ comfort: 0.85, overrides: { "forearm.R": { flex: [0, 120], soft: 2.5 }, "hand.L": { dev: [-15, 25] } } }),
  ]) {
    const rec = clean(set) as JointLimitSet;
    const bytes = encode(RIG_JOINTS, rec as never);
    const back = decode(RIG_JOINTS, bytes);
    assert.deepEqual(back, rec, "exact");
    assert.deepEqual(Object.keys(back.joints), Object.keys(rec.joints), "bone order kept");
    assert.ok(bytes.length < 1024, `compact: ${bytes.length} bytes`);
  }
});

test("rig joints: a hand's fingers with a rest, twist carriers and a twist ceiling; a decoded set holds a pose the same", () => {
  const ax = { twistAxis: [0, 0, 1] as [number, number, number], flexAxis: [1, 0, 0] as [number, number, number] };
  const set: JointLimitSet = {
    profile: "skyway-driver",
    joints: {
      "index1.L": { ...limitFrom(ROM["adult-female"].fingerMCP, ax), rest: [0, 0.0998, 0, 0.995] },
      "index2.L": limitFrom(ROM["adult-female"].fingerPIP, ax),
      "hand.L": { ...limitFrom(ROM["adult-female"].wrist, { twistAxis: [0, 1, 0], flexAxis: [0, 0, 1], devAxis: [1, 0, 0] }), carry: [{ bone: "forearm.L", share: 0.5 }, { bone: "forearmTwist.L", share: 0.5 }], maxTwistPerBone: 60 },
    },
  };
  const back = decode(RIG_JOINTS, encode(RIG_JOINTS, clean(set) as never));
  assert.deepEqual(back, clean(set));
  // the registry knows it by name
  const reg = createRegistry();
  registerEngineSchemas(reg);
  assert.ok(reg.has("keel/rig/joints"), "registered as an engine schema");
  // a decoded humanoid set holds a pose exactly as the original
  const rig = entityOf("7", { kind: "humanoid" }).rig;
  const lim = humanoidJointLimits({ profile: "adult-female" });
  const dec = decode(RIG_JOINTS, encode(RIG_JOINTS, clean(lim) as never)) as unknown as JointLimitSet;
  const pose = { rot: { "forearm.R": [0.7, 0, 0] as [number, number, number], "hand.R": [1.1, 0.3, 0.2] as [number, number, number], "upperArm.L": [-2.4, 0.2, -1.9] as [number, number, number] } };
  assert.deepEqual(limitPose(rig, pose, dec).pose, limitPose(rig, pose, lim).pose);
});
