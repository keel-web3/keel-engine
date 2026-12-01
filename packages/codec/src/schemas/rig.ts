// A character recipe's joint limits (keel/rig/joints): for each bone, what kind of joint it hangs from, about
// which axes it bends and twists, and how far -- the data @keel-engine/entity/joints enforces (limitPose, the
// limited two-bone IK, the validator). Degrees throughout, axes in the parent bone's frame at rest. A recipe
// usually starts from a range-of-motion profile (adult-male, adult-female) and overrides a few joints.

import { array, enumOf, fixed, map, named, optional, ref, struct, tuple } from "../schema.ts";
import type { Infer } from "../schema.ts";
import { dir3 } from "./common.ts";

/** An angle in degrees, to a tenth (authored values like 37.5 exactly, any other value kept as it is). */
const deg = fixed(-360, 360, 0.1, { off: "exact" });
/** [min, max] in degrees. */
const range = tuple([deg, deg]);
/** A rotation axis (unit; the codec keeps it to the thousandth, runtime renormalises). */
const axis = dir3;

export const JOINT_TYPES = ["hinge", "saddle", "swing-twist", "fixed"] as const;

/** One joint: its type, axes and ranges (entity's JointLimit). */
export const JOINT_LIMIT = struct({
  type: enumOf(JOINT_TYPES, { capacity: 8 }),
  twistAxis: axis,
  flexAxis: axis,
  devAxis: optional(axis),
  flex: range,
  dev: optional(range),
  twist: optional(range),
  /** The soft-limit width (degrees): how far inside a stop the joint starts easing into it. 0 or absent: a hard stop. */
  soft: optional(fixed(0, 90, 0.1, { off: "exact" })),
  /** The anatomical zero as a quaternion [x, y, z, w], when the bone doesn't rest in it. */
  rest: optional(tuple([fixed(-1, 1, 0.0001, { off: "exact" }), fixed(-1, 1, 0.0001, { off: "exact" }), fixed(-1, 1, 0.0001, { off: "exact" }), fixed(-1, 1, 0.0001, { off: "exact" })])),
  /** Ancestors that carry shares of this joint's twist (a wrist's goes to the forearm and its twist bones). */
  carry: optional(array(struct({ bone: ref("bones"), share: fixed(0, 1, 0.001, { off: "exact" }) }), { max: 8 })),
  /** The most twist one bone may carry (degrees): a validator check for the candy wrapper. */
  maxTwistPerBone: optional(fixed(0, 360, 0.1, { off: "exact" })),
});

/** A rig's joint limits: the range-of-motion profile they came from, and each bone's joint. */
export const RIG_JOINTS = named("keel/rig/joints", struct({
  profile: optional(enumOf(["adult-male", "adult-female"], { other: true })),
  joints: map(ref("bones"), JOINT_LIMIT, { order: "kept" }),
}), { doc: "A character rig's joint limits: per bone, the joint type (hinge, saddle, swing-twist, fixed), its twist/flex/deviation axes in the parent's rest frame, flex/dev/twist ranges in degrees, soft-limit width, optional anatomical rest, twist carriers and a per-bone twist ceiling." });
export type RigJointsRecord = Infer<typeof RIG_JOINTS>;
export type JointLimitRecord = Infer<typeof JOINT_LIMIT>;
