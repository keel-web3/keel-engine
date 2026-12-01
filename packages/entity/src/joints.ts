// Joint limits: how far, and which way, each joint of a rig may turn -- declared
// as data on the character recipe (codec schema keel/rig/joints) and enforced
// here, so nothing KEEL drives can bend an elbow backward, flick a wrist past
// its stop or wring a forearm like a candy wrapper.
//
// A joint limits one bone's rotation relative to its parent (its LOCAL
// rotation, the one a pose's rot[bone] makes). That rotation is split by the
// swing-twist decomposition about the bone's long axis:
//   local = swing * twist        twist: about the long axis (pronation, humeral rotation)
//                                swing: the long axis tipped, as a rotation vector
//                                       flex * flexAxis + dev * devAxis (exponential map)
// so every joint reads as three anatomical angles, in degrees:
//   flex   about flexAxis   (flexion +, extension / hyperextension -)
//   dev    about devAxis    (abduction, ulnar deviation, inversion, lateral bend +)
//   twist  about twistAxis  (internal rotation, pronation +)
// and each joint type holds them differently:
//   hinge        flex in its range; dev and twist held to theirs (0 when absent): elbows, knees, finger IP joints
//   saddle       flex and dev each in their range (a box), twist held: wrists, ankles, thumb CMC, finger MCP
//   swing-twist  (flex, dev) inside an elliptical cone, one semi-axis per quadrant (flexion 170 but extension
//                60, abduction 170 but adduction 45), plus a twist range: shoulders, hips, the spine, the neck
//   fixed        nothing moves
// `soft` (degrees) is the limit's stiffness: inside the range a joint eases into its stop over the last
// `soft` degrees (C1, no kink when a joint reaches it) instead of hitting a wall; 0 is a hard stop.
//
// Axes are in the PARENT bone's frame at rest, and `rest` (a quaternion, default none) is the joint's
// anatomical zero for rigs whose bones don't rest in their anatomical zero: the limits act on
// local * rest^-1. KEEL's own rigs rest every bone in the entity frame (rig.ts), so their rest is the
// identity and the humanoid tables below need none.
//
// Twist carry (the candy wrapper): a wrist can't twist; a forearm can, spread along its length. A joint
// with `carry: [{ bone, share }]` hands that share of its measured twist up to those ancestor bones (the
// forearm, its twist bones), keeping the joint's own world orientation, before anything is clamped. Then
// each carrier's own twist range applies, and `maxTwistPerBone` flags any one bone wrung past it.

import { dacos, dasin, datan2, dcos, dsin } from "@keel-engine/core";
import type { Vec3, Vec3Like } from "@keel-engine/core";
import type { Mat3, Mat3Like } from "@keel-engine/scene";
import { euler, mul, poseSkeleton, transpose } from "./rig.ts";
import type { Pose, PosedBone, Rig, Skeleton } from "./rig.ts";

// ---------------------------------------------------------------- types (the recipe's data: schema keel/rig/joints)

export type JointType = "hinge" | "saddle" | "swing-twist" | "fixed";
/** [min, max] in degrees. */
export type Range = readonly [number, number];
/** A quaternion [x, y, z, w]. */
export type Quat = [number, number, number, number];
export type QuatLike = readonly [number, number, number, number];

/** One joint's limits: what kind of joint, about which axes, how far (degrees). */
export interface JointLimit {
  readonly type: JointType;
  /** The bone's long axis (parent frame, at rest): the twist turns about it. */
  readonly twistAxis: Vec3Like;
  /** Positive flexion turns about this axis (right-handed). Must be perpendicular to twistAxis. */
  readonly flexAxis: Vec3Like;
  /** Positive deviation / abduction turns about this axis (default flexAxis x twistAxis). */
  readonly devAxis?: Vec3Like;
  readonly flex: Range;
  /** Deviation / abduction range (default [0, 0]: none). For swing-twist, the cone's other semi-axes. */
  readonly dev?: Range;
  /** Twist range (default [0, 0]: none). */
  readonly twist?: Range;
  /** Soft-limit width (degrees, default 0: a hard stop): how far inside a stop the joint starts easing into it. */
  readonly soft?: number;
  /** The joint's anatomical zero, when the bone doesn't rest in it (default: its rest). */
  readonly rest?: QuatLike;
  /** Ancestors that carry shares of this joint's twist (the forearm for a wrist). */
  readonly carry?: readonly { readonly bone: string; readonly share: number }[];
  /** The most twist any one bone may carry (degrees): more is a candy wrapper (a validator check, not a clamp). */
  readonly maxTwistPerBone?: number;
}

/** A rig's joint limits, by bone name (the recipe's rig/joints block). */
export interface JointLimitSet {
  /** The range-of-motion table the defaults came from ("adult-male", "adult-female", or a recipe's own). */
  readonly profile?: string;
  readonly joints: Readonly<Record<string, JointLimit>>;
}

/** A joint's anatomical angles (degrees). */
export interface JointAngles {
  flex: number;
  dev: number;
  twist: number;
}

export type Channel = "flex" | "dev" | "twist" | "cone" | "twist-per-bone";

/** A joint outside its range: which, by how much (degrees). */
export interface JointViolation {
  readonly bone: string;
  readonly type: JointType;
  readonly channel: Channel;
  /** The measured value (for "cone": the normalised radius x 100, 100 on the cone). */
  readonly value: number;
  readonly range: Range;
  /** How far past the range (degrees; for "cone", degrees past the cone along the swing). */
  readonly excess: number;
}

// ---------------------------------------------------------------- small math

const D2R = Math.PI / 180;
const R2D = 180 / Math.PI;
const dot = (a: Vec3Like, b: Vec3Like): number => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
const cross = (a: Vec3Like, b: Vec3Like): Vec3 => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]];
const scl = (a: Vec3Like, s: number): Vec3 => [a[0] * s, a[1] * s, a[2] * s];
const add = (a: Vec3Like, b: Vec3Like): Vec3 => [a[0] + b[0], a[1] + b[1], a[2] + b[2]];
const sub = (a: Vec3Like, b: Vec3Like): Vec3 => [a[0] - b[0], a[1] - b[1], a[2] - b[2]];
const len = (a: Vec3Like): number => Math.sqrt(dot(a, a));
const unit = (a: Vec3Like): Vec3 => { const l = len(a); return l > 1e-12 ? scl(a, 1 / l) : [0, 0, 0]; };
const app = (m: Mat3Like, v: Vec3Like): Vec3 => [m[0] * v[0] + m[1] * v[1] + m[2] * v[2], m[3] * v[0] + m[4] * v[1] + m[5] * v[2], m[6] * v[0] + m[7] * v[1] + m[8] * v[2]];
const wrap = (a: number): number => datan2(dsin(a), dcos(a));

export const qIdentity = (): Quat => [0, 0, 0, 1];
export const qConj = (q: QuatLike): Quat => [-q[0], -q[1], -q[2], q[3]];
export function qMul(a: QuatLike, b: QuatLike): Quat {
  return [
    a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1],
    a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0],
    a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3],
    a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2],
  ];
}
const qNorm = (q: QuatLike): Quat => { const l = Math.sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]) || 1; return [q[0] / l, q[1] / l, q[2] / l, q[3] / l]; };
/** A turn of `angle` radians about unit `axis`. */
export const qAxisAngle = (axis: Vec3Like, angle: number): Quat => { const s = dsin(angle / 2); return [axis[0] * s, axis[1] * s, axis[2] * s, dcos(angle / 2)]; };
/** A rotation vector (axis x angle, radians) as a quaternion. */
export function qFromRotvec(v: Vec3Like): Quat {
  const a = len(v);
  return a < 1e-12 ? [v[0] / 2, v[1] / 2, v[2] / 2, 1] : qAxisAngle(scl(v, 1 / a), a);
}
/** A quaternion as a rotation vector (the shortest way round). */
export function qToRotvec(q: QuatLike): Vec3 {
  const c = q[3] < 0 ? -1 : 1;
  const x = q[0] * c, y = q[1] * c, z = q[2] * c, w = q[3] * c;
  const s = Math.sqrt(x * x + y * y + z * z);
  if (s < 1e-12) return [2 * x, 2 * y, 2 * z];
  const a = 2 * datan2(s, w);
  return [(x / s) * a, (y / s) * a, (z / s) * a];
}
/** A rotation matrix (row-major, local -> parent) as a quaternion. */
export function qFromMat3(m: Mat3Like): Quat {
  const tr = m[0] + m[4] + m[8];
  let q: Quat;
  if (tr > 0) { const s = Math.sqrt(tr + 1) * 2; q = [(m[7] - m[5]) / s, (m[2] - m[6]) / s, (m[3] - m[1]) / s, s / 4]; }
  else if (m[0] > m[4] && m[0] > m[8]) { const s = Math.sqrt(1 + m[0] - m[4] - m[8]) * 2; q = [s / 4, (m[1] + m[3]) / s, (m[2] + m[6]) / s, (m[7] - m[5]) / s]; }
  else if (m[4] > m[8]) { const s = Math.sqrt(1 + m[4] - m[0] - m[8]) * 2; q = [(m[1] + m[3]) / s, s / 4, (m[5] + m[7]) / s, (m[2] - m[6]) / s]; }
  else { const s = Math.sqrt(1 + m[8] - m[0] - m[4]) * 2; q = [(m[2] + m[6]) / s, (m[5] + m[7]) / s, s / 4, (m[3] - m[1]) / s]; }
  return qNorm(q);
}
export function mat3FromQuat(q: QuatLike): Mat3 {
  const [x, y, z, w] = q;
  return [
    1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w),
    2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w),
    2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y),
  ];
}
/** The rotation whose columns are x, y, z (an orthonormal basis): local -> parent. */
export const mat3FromBasis = (x: Vec3Like, y: Vec3Like, z: Vec3Like): Mat3 => [x[0], y[0], z[0], x[1], y[1], z[1], x[2], y[2], z[2]];
/** A joint's rest from the basis its bone has at its anatomical zero (columns, in the parent's frame). */
export const restFromBasis = (x: Vec3Like, y: Vec3Like, z: Vec3Like): Quat => qFromMat3(mat3FromBasis(x, y, z));
/** Euler angles [rx, ry, rz] of a rotation, in rig.ts's order (Ry * Rx * Rz): euler(...eulerOf(m)) == m. */
export function eulerOf(m: Mat3Like): Vec3 {
  const sx = Math.max(-1, Math.min(1, -m[5]));
  const rx = dasin(sx);
  if (Math.sqrt(m[3] * m[3] + m[4] * m[4]) < 1e-9) return [rx, datan2(-m[6], m[0]), 0];
  return [rx, datan2(m[2], m[8]), datan2(m[3], m[4])];
}

/**
 * A smooth (C1) clamp: unchanged inside [lo + k, hi - k], easing exponentially into the bound over the last k
 * (never past it). k = 0 is a hard clamp. (SKYWAY's driver softClamp, shared.)
 */
export function softClamp(x: number, lo: number, hi: number, k = 0): number {
  if (hi < lo) return (lo + hi) / 2;
  const kk = Math.min(Math.max(0, k), (hi - lo) / 4);
  if (kk <= 0) return Math.min(hi, Math.max(lo, x));
  if (x > hi - kk) return hi - kk * Math.exp(-(x - (hi - kk)) / kk);
  if (x < lo + kk) return lo + kk * Math.exp((x - (lo + kk)) / kk);
  return x;
}

/**
 * The joint clamp: softClamp with a knee per side that never reaches the joint's zero, so a rest pose (or any
 * angle between the zero and the knee) is kept exactly -- a straight elbow stays straight.
 */
function holdRange(x: number, lo: number, hi: number, k: number): number {
  if (hi < lo) return (lo + hi) / 2;
  const kk = Math.min(Math.max(0, k), (hi - lo) / 4);
  const klo = lo <= 0 && hi >= 0 ? Math.min(kk, -lo) : kk;
  const khi = lo <= 0 && hi >= 0 ? Math.min(kk, hi) : kk;
  if (x > hi - khi) return khi > 0 ? hi - khi * Math.exp(-(x - (hi - khi)) / khi) : hi;
  if (x < lo + klo) return klo > 0 ? lo + klo * Math.exp((x - (lo + klo)) / klo) : lo;
  return x;
}

// ---------------------------------------------------------------- one joint

/** A joint's axes, orthonormalised (radians-ready). */
interface Axes { t: Vec3; f: Vec3; d: Vec3 }
const axesCache = new WeakMap<JointLimit, Axes>();
function axesOf(L: JointLimit): Axes {
  const hit = axesCache.get(L);
  if (hit) return hit;
  const t = unit(L.twistAxis);
  const f = unit(sub(L.flexAxis, scl(t, dot(L.flexAxis, t))));
  if (len(f) < 0.5) throw new Error("joint limit: flexAxis must not lie along twistAxis");
  let d = L.devAxis ? unit(L.devAxis) : cross(f, t);
  d = unit(sub(sub(d, scl(t, dot(d, t))), scl(f, dot(d, f))));
  if (len(d) < 0.5) throw new Error("joint limit: devAxis must be perpendicular to flexAxis and twistAxis");
  const out = { t, f, d };
  axesCache.set(L, out);
  return out;
}

/** A joint's local rotation (quaternion) as its anatomical angles (degrees). */
export function jointAngles(L: JointLimit, q: QuatLike): JointAngles {
  const { t, f, d } = axesOf(L);
  let r = L.rest ? qMul(q, qConj(L.rest)) : [...q] as Quat;
  if (r[3] < 0) r = [-r[0], -r[1], -r[2], -r[3]];
  const p = r[0] * t[0] + r[1] * t[1] + r[2] * t[2];
  const tw = Math.abs(p) < 1e-12 && Math.abs(r[3]) < 1e-12 ? 0 : 2 * datan2(p, r[3]);
  const twist = wrap(tw);
  const tq = qAxisAngle(t, twist);
  const swing = qMul(r, qConj(tq));
  const v = qToRotvec(swing);
  return { flex: dot(v, f) * R2D, dev: dot(v, d) * R2D, twist: twist * R2D };
}

/** A joint's local rotation (quaternion) from its anatomical angles (degrees): swing * twist, then its rest. */
export function jointRotation(L: JointLimit, a: JointAngles): Quat {
  const { t, f, d } = axesOf(L);
  const swing = qFromRotvec(add(scl(f, a.flex * D2R), scl(d, a.dev * D2R)));
  const r = qMul(swing, qAxisAngle(t, a.twist * D2R));
  return L.rest ? qMul(r, L.rest) : r;
}

const range0: Range = [0, 0];
const over = (v: number, r: Range): number => (v > r[1] ? v - r[1] : v < r[0] ? r[0] - v : 0);

/**
 * Hold anatomical angles (degrees) inside a joint's limits. Returns the held angles and what was outside
 * (bone name "" -- limitPose fills it in).
 */
export function limitAngles(L: JointLimit, a: JointAngles, bone = ""): { angles: JointAngles; violations: JointViolation[] } {
  const k = L.soft ?? 0;
  const vio: JointViolation[] = [];
  const note = (channel: Channel, value: number, range: Range, excess: number): void => {
    if (excess > 1e-6) vio.push({ bone, type: L.type, channel, value, range, excess });
  };
  const dr = L.dev ?? range0, tr = L.twist ?? range0;
  if (L.type === "fixed") {
    note("flex", a.flex, range0, Math.abs(a.flex)); note("dev", a.dev, range0, Math.abs(a.dev)); note("twist", a.twist, range0, Math.abs(a.twist));
    return { angles: { flex: 0, dev: 0, twist: 0 }, violations: vio };
  }
  const twist = holdRange(a.twist, tr[0], tr[1], k);
  note("twist", a.twist, tr, over(a.twist, tr));
  if (L.type === "hinge" || L.type === "saddle") {
    note("flex", a.flex, L.flex, over(a.flex, L.flex));
    note("dev", a.dev, dr, over(a.dev, dr));
    return { angles: { flex: holdRange(a.flex, L.flex[0], L.flex[1], k), dev: holdRange(a.dev, dr[0], dr[1], k), twist }, violations: vio };
  }
  // swing-twist: an elliptical cone in (flex, dev), one semi-axis per quadrant
  const F = a.flex >= 0 ? L.flex[1] : -L.flex[0];
  const Dv = a.dev >= 0 ? dr[1] : -dr[0];
  const fn = F > 1e-9 ? a.flex / F : a.flex === 0 ? 0 : Infinity;
  const dn = Dv > 1e-9 ? a.dev / Dv : a.dev === 0 ? 0 : Infinity;
  let flex = a.flex, dev = a.dev;
  if (!Number.isFinite(fn) || !Number.isFinite(dn)) {
    // (a direction the cone doesn't open in at all: that component is held at 0, the other within its semi-axis)
    if (!Number.isFinite(fn)) { note("flex", a.flex, L.flex, Math.abs(a.flex)); flex = 0; }
    if (!Number.isFinite(dn)) { note("dev", a.dev, dr, Math.abs(a.dev)); dev = 0; }
    flex = holdRange(flex, L.flex[0], L.flex[1], k);
    dev = holdRange(dev, dr[0], dr[1], k);
    return { angles: { flex, dev, twist }, violations: vio };
  }
  const r = Math.sqrt(fn * fn + dn * dn);
  if (r > 1e-12) {
    // the knee in normalised units: `soft` degrees along the swing's direction
    const sw = Math.sqrt(a.flex * a.flex + a.dev * a.dev);
    const kn = k > 0 && sw > 1e-9 ? Math.min(0.25, (k * r) / sw) : 0;
    const r2 = r <= 1 - kn ? r : kn > 0 ? 1 - kn * Math.exp(-(r - (1 - kn)) / kn) : 1;
    if (r > 1) vio.push({ bone, type: L.type, channel: "cone", value: r * 100, range: [0, 100], excess: sw * (1 - 1 / r) });
    flex *= r2 / r; dev *= r2 / r;
  }
  return { angles: { flex, dev, twist }, violations: vio };
}

/** Hold a joint's local rotation (quaternion) inside its limits. */
export function limitRotation(L: JointLimit, q: QuatLike, bone = ""): { q: Quat; angles: JointAngles; raw: JointAngles; changed: boolean; violations: JointViolation[] } {
  const raw = jointAngles(L, q);
  const { angles, violations } = limitAngles(L, raw, bone);
  const changed = Math.abs(angles.flex - raw.flex) > 1e-9 || Math.abs(angles.dev - raw.dev) > 1e-9 || Math.abs(angles.twist - raw.twist) > 1e-9;
  return { q: changed ? jointRotation(L, angles) : qNorm(q), angles, raw, changed, violations };
}

/** Hold a joint's local rotation (row-major matrix, local -> parent) inside its limits. */
export function limitLocal(L: JointLimit, m: Mat3Like, bone = ""): { m: Mat3; angles: JointAngles; raw: JointAngles; violations: JointViolation[] } {
  const r = limitRotation(L, qFromMat3(m), bone);
  return { m: r.changed ? mat3FromQuat(r.q) : [...m] as Mat3, angles: r.angles, raw: r.raw, violations: r.violations };
}

/** Only what's outside a joint's range (no clamping): the validator's check on one joint. */
export function checkRotation(L: JointLimit, q: QuatLike, bone = ""): JointViolation[] {
  const raw = jointAngles(L, q);
  const v = limitAngles({ ...L, soft: 0 }, raw, bone).violations;
  if (L.maxTwistPerBone !== undefined && Math.abs(raw.twist) > L.maxTwistPerBone) {
    v.push({ bone, type: L.type, channel: "twist-per-bone", value: raw.twist, range: [-L.maxTwistPerBone, L.maxTwistPerBone], excess: Math.abs(raw.twist) - L.maxTwistPerBone });
  }
  return v;
}

/** Split a twist (degrees) over segments by weight (default even): the forearm's twist bones, for example. */
export function splitTwist(total: number, weights: readonly number[] | number = 2): number[] {
  const w = typeof weights === "number" ? Array.from({ length: Math.max(1, weights) }, () => 1) : weights;
  const sum = w.reduce((s, x) => s + x, 0) || 1;
  return w.map((x) => (total * x) / sum);
}

/** A joint limit mirrored to the other side of a body that is symmetric across x = 0 (axes are rotation axes). */
export function mirrorLimit(L: JointLimit, rename: (bone: string) => string = (b) => b): JointLimit {
  const m = (a: Vec3Like): Vec3 => [a[0], -a[1], -a[2]];
  const out: JointLimit = {
    ...L,
    twistAxis: m(L.twistAxis), flexAxis: m(L.flexAxis),
    ...(L.devAxis ? { devAxis: m(L.devAxis) } : {}),
    ...(L.rest ? { rest: [L.rest[0], -L.rest[1], -L.rest[2], L.rest[3]] as Quat } : {}),
    ...(L.carry ? { carry: L.carry.map((c) => ({ bone: rename(c.bone), share: c.share })) } : {}),
  };
  return out;
}

// ---------------------------------------------------------------- range-of-motion tables

/** One joint's range of motion (degrees), before it's given axes. */
export interface RomEntry {
  readonly type: JointType;
  readonly flex: Range;
  readonly dev?: Range;
  readonly twist?: Range;
  readonly soft?: number;
  readonly maxTwistPerBone?: number;
}
export type RomJoint =
  | "spine" | "chest" | "neck" | "head" | "clavicle" | "shoulder" | "elbow" | "wrist" | "hip" | "knee" | "ankle"
  | "fingerMCP" | "fingerPIP" | "fingerDIP" | "thumbCMC" | "thumbMCP" | "thumbIP";
export type RomTable = Readonly<Record<RomJoint, RomEntry>>;

/**
 * Healthy adult active range of motion (degrees), after the AAOS / Soucie et al. (2011) norms for ages
 * 20-44, rounded. Sign conventions per joint (flex / dev / twist):
 *   spine, chest, neck, head  flexion (nod forward) / lateral bend / turn             (neck + head together:
 *                             flexion 55, extension 65, lateral 45, rotation 80; spine + chest: flexion 75)
 *   clavicle                  elevation / protraction / axial
 *   shoulder                  flexion (forward) / abduction (out) / internal rotation; a cone: flexion 170,
 *                             extension 60, abduction 170, adduction (across the chest) 45
 *   elbow                     flexion (hinge, hyperextension -) / - / pronation (the forearm's twist)
 *   wrist                     flexion (palm-ward) / ulnar deviation / - (its twist is carried by the forearm)
 *   hip                       flexion / abduction / internal rotation (a cone)
 *   knee                      flexion (hinge, hyperextension -) / - / tibial rotation
 *   ankle                     dorsiflexion (toes up) / inversion / toe-in
 *   finger MCP / PIP / DIP    flexion (palm-ward; MCP hyperextension -) / spread toward the thumb / -
 *   thumb CMC / MCP / IP      flexion / abduction (out of the palm) / -
 * Women average a few degrees more almost everywhere, and more elbow and knee hyperextension.
 */
const ADULT_MALE: RomTable = {
    spine: { type: "swing-twist", flex: [-15, 40], dev: [-15, 15], twist: [-5, 5], soft: 5 },
    chest: { type: "swing-twist", flex: [-10, 35], dev: [-20, 20], twist: [-30, 30], soft: 5 },
    neck: { type: "swing-twist", flex: [-40, 35], dev: [-30, 30], twist: [-45, 45], soft: 6 },
    head: { type: "swing-twist", flex: [-25, 20], dev: [-15, 15], twist: [-35, 35], soft: 4 },
    clavicle: { type: "swing-twist", flex: [-10, 30], dev: [-15, 20], twist: [-10, 10], soft: 3 },
    shoulder: { type: "swing-twist", flex: [-60, 170], dev: [-45, 170], twist: [-90, 70], soft: 8 },
    elbow: { type: "hinge", flex: [-2, 145], twist: [-80, 75], soft: 5 },
    wrist: { type: "saddle", flex: [-70, 75], dev: [-20, 30], soft: 5 },
    hip: { type: "swing-twist", flex: [-20, 120], dev: [-30, 45], twist: [-45, 35], soft: 6 },
    knee: { type: "hinge", flex: [-2, 135], twist: [-10, 10], soft: 5 },
    ankle: { type: "saddle", flex: [-50, 20], dev: [-15, 30], twist: [-10, 10], soft: 4 },
    fingerMCP: { type: "saddle", flex: [-20, 90], dev: [-20, 20], soft: 3 },
    fingerPIP: { type: "hinge", flex: [0, 105], soft: 3 },
    fingerDIP: { type: "hinge", flex: [-5, 80], soft: 3 },
    thumbCMC: { type: "saddle", flex: [-40, 50], dev: [-10, 60], twist: [-15, 15], soft: 3 },
    thumbMCP: { type: "hinge", flex: [-10, 60], dev: [-5, 5], soft: 3 },
    thumbIP: { type: "hinge", flex: [-15, 80], soft: 3 },
};
const ADULT_FEMALE: RomTable = {
    spine: { type: "swing-twist", flex: [-20, 45], dev: [-18, 18], twist: [-5, 5], soft: 5 },
    chest: { type: "swing-twist", flex: [-12, 38], dev: [-22, 22], twist: [-32, 32], soft: 5 },
    neck: { type: "swing-twist", flex: [-45, 38], dev: [-32, 32], twist: [-48, 48], soft: 6 },
    head: { type: "swing-twist", flex: [-25, 22], dev: [-15, 15], twist: [-37, 37], soft: 4 },
    clavicle: { type: "swing-twist", flex: [-10, 32], dev: [-15, 22], twist: [-10, 10], soft: 3 },
    shoulder: { type: "swing-twist", flex: [-65, 175], dev: [-50, 175], twist: [-95, 75], soft: 8 },
    elbow: { type: "hinge", flex: [-8, 150], twist: [-85, 80], soft: 5 },
    wrist: { type: "saddle", flex: [-75, 80], dev: [-22, 35], soft: 5 },
    hip: { type: "swing-twist", flex: [-22, 125], dev: [-32, 48], twist: [-48, 40], soft: 6 },
    knee: { type: "hinge", flex: [-5, 140], twist: [-12, 12], soft: 5 },
    ankle: { type: "saddle", flex: [-55, 22], dev: [-15, 35], twist: [-10, 10], soft: 4 },
    fingerMCP: { type: "saddle", flex: [-30, 90], dev: [-22, 22], soft: 3 },
    fingerPIP: { type: "hinge", flex: [0, 110], soft: 3 },
    fingerDIP: { type: "hinge", flex: [-8, 85], soft: 3 },
    thumbCMC: { type: "saddle", flex: [-45, 50], dev: [-10, 65], twist: [-15, 15], soft: 3 },
    thumbMCP: { type: "hinge", flex: [-15, 65], dev: [-5, 5], soft: 3 },
    thumbIP: { type: "hinge", flex: [-20, 85], soft: 3 },
};
/** The shipped range-of-motion tables (see ADULT_MALE above), by profile. */
export const ROM: Readonly<Record<"adult-male" | "adult-female", RomTable>> = Object.freeze({ "adult-male": Object.freeze(ADULT_MALE), "adult-female": Object.freeze(ADULT_FEMALE) });
export type RomProfile = keyof typeof ROM;

/** A joint limit from a ROM entry and the joint's axes; `comfort` (0..1, default 1) scales every range toward 0. */
export function limitFrom(rom: RomEntry, axes: Pick<JointLimit, "twistAxis" | "flexAxis" | "devAxis" | "rest" | "carry">, comfort = 1): JointLimit {
  const s = (r: Range | undefined): Range | undefined => (r ? [r[0] * comfort, r[1] * comfort] : undefined);
  const out: Record<string, unknown> = { type: rom.type, ...axes, flex: s(rom.flex)! };
  if (rom.dev) out.dev = s(rom.dev);
  if (rom.twist) out.twist = s(rom.twist);
  if (rom.soft !== undefined) out.soft = rom.soft;
  if (rom.maxTwistPerBone !== undefined) out.maxTwistPerBone = rom.maxTwistPerBone;
  for (const k of Object.keys(out)) if (out[k] === undefined) delete out[k];
  return out as unknown as JointLimit;
}

/**
 * KEEL's humanoid rig (rig.ts humanoidRig), right side: which ROM joint each bone is and its axes in the
 * entity frame (+z front, +x the body's right, +y up; every bone rests in it). The left side is the mirror.
 */
export const HUMANOID_JOINT_AXES: Readonly<Record<string, { readonly rom: RomJoint } & Pick<JointLimit, "twistAxis" | "flexAxis" | "devAxis" | "carry">>> = Object.freeze({
  spine: { rom: "spine", twistAxis: [0, 1, 0], flexAxis: [1, 0, 0], devAxis: [0, 0, 1] },
  chest: { rom: "chest", twistAxis: [0, 1, 0], flexAxis: [1, 0, 0], devAxis: [0, 0, 1] },
  neck: { rom: "neck", twistAxis: [0, 1, 0], flexAxis: [1, 0, 0], devAxis: [0, 0, 1] },
  head: { rom: "head", twistAxis: [0, 1, 0], flexAxis: [1, 0, 0], devAxis: [0, 0, 1] },
  // (the clavicle points out along +x: elevation turns it up, protraction forward)
  "shoulder.R": { rom: "clavicle", twistAxis: [1, 0, 0], flexAxis: [0, 0, 1], devAxis: [0, -1, 0] },
  // (a hanging humerus: flexion swings it forward, abduction out to +x, internal rotation turns its front inward)
  "upperArm.R": { rom: "shoulder", twistAxis: [0, -1, 0], flexAxis: [-1, 0, 0], devAxis: [0, 0, 1] },
  // (the elbow flexes the forearm forward; the forearm's twist is pronation, from the thumb-forward midposition)
  "forearm.R": { rom: "elbow", twistAxis: [0, -1, 0], flexAxis: [-1, 0, 0], devAxis: [0, 0, 1] },
  // (palm toward the body at rest: flexion turns the hand toward -x, ulnar deviation back; its twist goes to the forearm)
  "hand.R": { rom: "wrist", twistAxis: [0, -1, 0], flexAxis: [0, 0, -1], devAxis: [1, 0, 0], carry: [{ bone: "forearm.R", share: 1 }] },
  "thigh.R": { rom: "hip", twistAxis: [0, -1, 0], flexAxis: [-1, 0, 0], devAxis: [0, 0, 1] },
  // (the knee flexes the shin back)
  "shin.R": { rom: "knee", twistAxis: [0, -1, 0], flexAxis: [1, 0, 0], devAxis: [0, 0, 1] },
  // (dorsiflexion lifts the toe; inversion turns the sole toward -x)
  "foot.R": { rom: "ankle", twistAxis: [0, -1, 0], flexAxis: [-1, 0, 0], devAxis: [0, 0, -1] },
});

const mirrorName = (b: string): string => b.replace(/\.R$/, ".L");

export interface HumanoidLimitOptions {
  profile?: RomProfile;
  /** Scale every range toward 0 (0..1): 0.85 for a relaxed, comfortable range rather than the anatomical stops. */
  comfort?: number;
  /** Per-bone overrides (merged over the defaults; a `.R` override is mirrored onto `.L` unless `.L` has its own). */
  overrides?: Readonly<Record<string, Partial<JointLimit>>>;
}

/** Joint limits for KEEL's humanoid rig from a ROM table, both sides, with any recipe overrides. */
export function humanoidJointLimits({ profile = "adult-male", comfort = 1, overrides = {} }: HumanoidLimitOptions = {}): JointLimitSet {
  const rom = ROM[profile];
  const joints: Record<string, JointLimit> = {};
  for (const [bone, ax] of Object.entries(HUMANOID_JOINT_AXES)) {
    const { rom: key, ...axes } = ax;
    const base: JointLimit = { ...limitFrom(rom[key], axes, comfort), ...(overrides[bone] ?? {}) };
    joints[bone] = base;
    if (bone.endsWith(".R")) {
      const left = mirrorName(bone);
      joints[left] = overrides[left] ? { ...mirrorLimit(limitFrom(rom[key], axes, comfort), mirrorName), ...overrides[left] } : mirrorLimit(base, mirrorName);
    }
  }
  return { profile, joints };
}

// ---------------------------------------------------------------- two-bone IK that respects the limits

export interface LimitedTwoBoneInput {
  /** The root joint (shoulder, hip) in the world. */
  readonly a: Vec3Like;
  readonly target: Vec3Like;
  readonly lengths: readonly [number, number];
  /** Which way the middle joint should bend, a world direction (the preferred solution). */
  readonly pole: Vec3Like;
  /** The world rotation of the root bone's parent (chest, hips). */
  readonly parent: Mat3Like;
  /** The upper bone's direction in its own frame, and the lower bone's in its own (both [0, -1, 0] for KEEL limbs). */
  readonly rest: { readonly upper: Vec3Like; readonly lower: Vec3Like };
  /** The middle joint (elbow, knee): its flexAxis is the hinge, its flex range bounds the reach. */
  readonly hinge: JointLimit;
  /** The root joint (shoulder, hip): the swivel round the reach line is chosen to keep it inside its limits. */
  readonly upper?: JointLimit;
  /** The lower bone's twist about its long axis (degrees, e.g. the pronation an FK pose had), default 0. */
  readonly twist?: number;
  /** Swivel search step (degrees, default 10) and range (default 180: all the way round). */
  readonly step?: number;
  readonly range?: number;
}

export interface LimitedTwoBone {
  readonly mid: Vec3;
  readonly end: Vec3;
  /** World rotations of the upper and lower bones. */
  readonly upper: Mat3;
  readonly lower: Mat3;
  /** The middle joint's flexion (degrees), always inside the hinge's range. */
  readonly flex: number;
  /** How far round the reach line from the pole the chosen solution is (degrees). */
  readonly swivel: number;
  readonly reached: boolean;
  /** What the root joint still has outside its limits at the best swivel (empty when it fits). */
  readonly violations: JointViolation[];
}

const rotAbout = (v: Vec3Like, k: Vec3Like, a: number): Vec3 => {
  const c = dcos(a), s = dsin(a);
  return add(add(scl(v, c), scl(cross(k, v), s)), scl(k, dot(k, v) * (1 - c)));
};

/**
 * Two-bone IK whose middle joint is a true hinge: it only ever bends the anatomical way (about the hinge's
 * flexAxis, positive), never past its flexion range (a target too near or too far is fallen short of), and of
 * the circle of elbow positions that reach the target, the one nearest the pole that keeps the root joint
 * (shoulder, hip) inside its limits is chosen -- the pole's own when that fits.
 */
export function solveTwoBoneLimited(input: LimitedTwoBoneInput): LimitedTwoBone {
  const { a, target, pole, parent, hinge } = input;
  const [L1, L2] = input.lengths;
  const a0 = unit(input.rest.upper), a1 = unit(input.rest.lower);
  const { f: h } = axesOf(hinge);
  const hp = unit(sub(h, scl(a0, dot(h, a0))));
  const b0 = unit(cross(a0, hp));
  // the bend the lower bone already has at rest (about the hinge)
  const beta0 = datan2(dot(cross(a0, a1), hp), dot(a0, a1));
  // reach: the bend the hinge allows bounds the distance (law of cosines)
  const thLo = Math.max(0, hinge.flex[0] * D2R + beta0), thHi = Math.min(Math.PI, hinge.flex[1] * D2R + beta0);
  const distOf = (th: number): number => Math.sqrt(Math.max(0, L1 * L1 + L2 * L2 + 2 * L1 * L2 * dcos(th)));
  const dMax = Math.min(distOf(thLo), L1 + L2), dMin = Math.max(distOf(thHi), Math.abs(L1 - L2));
  const dv = sub(target, a);
  const raw = len(dv);
  const dn: Vec3 = raw > 1e-9 ? scl(dv, 1 / raw) : unit(pole);
  const dist = Math.min(dMax, Math.max(dMin, raw));
  const reached = raw <= dMax + 1e-9 && raw >= dMin - 1e-9;
  const cosA = Math.max(-1, Math.min(1, (L1 * L1 + dist * dist - L2 * L2) / (2 * L1 * Math.max(dist, 1e-9))));
  const sinA = Math.sqrt(1 - cosA * cosA);
  const cosT = Math.max(-1, Math.min(1, (dist * dist - L1 * L1 - L2 * L2) / (2 * L1 * L2)));
  const theta = dacos(cosT);
  const flexDeg = (theta - beta0) * R2D;
  let q0 = sub(pole, scl(dn, dot(pole, dn)));
  if (len(q0) < 1e-9) q0 = Math.abs(dn[1]) < 0.9 ? cross(dn, [0, 1, 0]) : cross(dn, [1, 0, 0]);
  q0 = unit(q0);
  const lower = mat3FromQuat(qMul(qAxisAngle(hp, theta - beta0), qAxisAngle(a1, (input.twist ?? 0) * D2R)));
  const pT = transpose(parent);
  const build = (psi: number): { M0: Mat3; cost: number; vio: JointViolation[]; u: Vec3 } => {
    const q = rotAbout(q0, dn, psi);
    const u = unit(add(scl(dn, cosA), scl(q, sinA)));
    const n = unit(cross(q, dn));
    const M0 = mul(mat3FromBasis(u, n, cross(u, n)), transpose(mat3FromBasis(a0, hp, b0)));
    if (!input.upper) return { M0, cost: 0, vio: [], u };
    // (the cost is how far the root joint's hold, soft knee and all, would move it: zero when it's left alone)
    const ql = qFromMat3(mul(pT, M0));
    const h = limitRotation(input.upper, ql);
    const cost = Math.abs(h.angles.flex - h.raw.flex) + Math.abs(h.angles.dev - h.raw.dev) + Math.abs(h.angles.twist - h.raw.twist);
    return { M0, cost, vio: checkRotation(input.upper, ql), u };
  };
  const step = (input.step ?? 10) * D2R, span = (input.range ?? 180) * D2R;
  let best = { psi: 0, ...build(0) };
  const better = (c: typeof best): boolean => c.cost < best.cost - 1e-9 || (Math.abs(c.cost - best.cost) <= 1e-9 && Math.abs(c.psi) < Math.abs(best.psi));
  if (best.cost > 0) {
    for (let s = step; s <= span + 1e-9; s += step) for (const psi of [s, -s]) { const c = { psi, ...build(psi) }; if (better(c)) best = c; }
    // refine round the best (halving the step)
    for (let h2 = step / 2; h2 > 0.1 * D2R; h2 /= 2) {
      for (const psi of [best.psi + h2, best.psi - h2]) { const c = { psi, ...build(psi) }; if (better(c)) best = c; }
    }
  }
  const M1 = mul(best.M0, lower);
  const mid = add(a, scl(best.u, L1));
  const end = add(mid, scl(app(M1, a1), L2));
  return { mid, end, upper: best.M0, lower: M1, flex: flexDeg, swivel: wrap(best.psi) * R2D, reached, violations: best.vio };
}

// ---------------------------------------------------------------- whole poses

export interface LimitPoseResult {
  /** The held pose: every bone's local rotation as rot (IK solved and baked in, so it poses by FK alone). */
  readonly pose: Pose;
  /** Everything that was outside its limits (in the pose as given, IK solved with the limits). */
  readonly violations: JointViolation[];
  /** The held local rotation of every limited bone, as anatomical angles (degrees): the debug view. */
  readonly angles: Readonly<Record<string, JointAngles>>;
}

const localOf = (rig: Rig, w: Record<string, Mat3>, name: string): Mat3 => {
  const p = rig.bones[rig.index[name]!]!.parent;
  return p ? mul(transpose(w[p]!), w[name]!) : w[name]!;
};

/**
 * Hold a pose inside a rig's joint limits. Its IK chains are solved with solveTwoBoneLimited (the hinge bends
 * only the anatomical way, the swivel keeps the root joint in range), every joint's twist is handed to its
 * carriers, then every limited bone's local rotation is clamped (softly, by each joint's `soft`). The pose that
 * comes back has its IK baked into rot, so poseSkeleton(rig, result.pose, place) draws it.
 */
export function limitPose(rig: Rig, pose: Pose, limits: JointLimitSet): LimitPoseResult {
  const J = limits.joints;
  // FK in the root's frame (the place doesn't change any local rotation)
  const { ik: _ik, ...fkPose } = pose;
  const skel = poseSkeleton(rig, fkPose);
  const world: Record<string, Mat3> = {};
  for (const bn of rig.bones) world[bn.name] = [...skel.bones[bn.name]!.m] as Mat3;
  const local: Record<string, Mat3> = {};
  for (const bn of rig.bones) local[bn.name] = bn.parent ? localOf(rig, world, bn.name) : mul(transpose(skel.root.m), world[bn.name]!);
  const violations: JointViolation[] = [];
  // (chains with no hinge limit are solved as poseSkeleton solves them)
  const plainIk = Object.entries(pose.ik ?? {}).some(([n]) => rig.chains[n] && !J[rig.chains[n]!.bones[1]]);
  const plain = plainIk ? poseSkeleton(rig, pose) : null;

  // IK, limited (the root frame: pos is root.shift, as poseSkeleton has it with no place)
  for (const [name, goal] of Object.entries(pose.ik ?? {})) {
    const chain = rig.chains[name];
    const w = goal?.w ?? 1;
    if (!chain || !(w > 0) || !goal.at) continue;
    const [b0, b1, b2] = chain.bones;
    const hinge = J[b1];
    const A = skel.bones[b0]!.p;
    const wanted = add(skel.root.pos, app(skel.root.m, goal.at));
    const endFK = skel.bones[b2]!.p;
    const target = w >= 1 ? wanted : add(endFK, scl(sub(wanted, endFK), w));
    const poleW = unit(app(world[chain.poleIn]!, goal.pole ?? chain.pole));
    const parentName = rig.bones[rig.index[b0]!]!.parent;
    const parentW = parentName ? world[parentName]! : skel.root.m;
    const r1 = rig.bones[rig.index[b1]!]!.off, r2 = rig.bones[rig.index[b2]!]!.off;
    if (!hinge) {
      for (const b of chain.bones) {
        const pb = rig.bones[rig.index[b]!]!.parent;
        local[b] = mul(transpose(pb ? plain!.bones[pb]!.m : plain!.root.m), plain!.bones[b]!.m);
      }
      continue;
    }
    const fkTwist = jointAngles(hinge, qFromMat3(local[b1]!)).twist;
    const s = solveTwoBoneLimited({
      a: A, target, lengths: chain.lengths, pole: poleW, parent: parentW, rest: { upper: r1, lower: r2 },
      hinge, ...(J[b0] ? { upper: J[b0] } : {}), twist: fkTwist,
    });
    for (const v of s.violations) violations.push({ ...v, bone: b0 });
    const flat = goal.flat ?? w >= 1;
    const M2 = flat ? mul(skel.root.m, euler(goal.pitch ?? 0, goal.yaw ?? 0, 0)) : mul(s.lower, local[b2]!);
    local[b0] = mul(transpose(parentW), s.upper);
    local[b1] = mul(transpose(s.upper), s.lower);
    local[b2] = mul(transpose(s.lower), M2);
  }

  const refk = (): void => {
    for (const bn of rig.bones) world[bn.name] = bn.parent ? mul(world[bn.parent]!, local[bn.name]!) : mul(skel.root.m, local[bn.name]!);
  };
  refk();

  // twist carry (before any clamp): the joint keeps its world orientation, its carriers take the twist
  for (const bn of rig.bones) {
    const L = J[bn.name];
    if (!L?.carry?.length || !bn.parent) continue;
    const keep = world[bn.name]!;
    const tw = jointAngles(L, qFromMat3(local[bn.name]!)).twist;
    if (Math.abs(tw) < 1e-9) continue;
    const ax = axesOf(L).t;
    for (const c of L.carry) {
      if (local[c.bone] === undefined) continue;
      local[c.bone] = mul(local[c.bone]!, mat3FromQuat(qAxisAngle(ax, tw * c.share * D2R)));
    }
    refk();
    local[bn.name] = mul(transpose(world[bn.parent]!), keep);
    world[bn.name] = keep;
  }

  // clamp every limited bone, parents first
  const angles: Record<string, JointAngles> = {};
  for (const bn of rig.bones) {
    const L = J[bn.name];
    if (!L || !bn.parent) continue;
    const r = limitLocal(L, local[bn.name]!, bn.name);
    for (const v of r.violations) violations.push(v);
    const tpb = L.maxTwistPerBone;
    if (tpb !== undefined && Math.abs(r.raw.twist) > tpb) violations.push({ bone: bn.name, type: L.type, channel: "twist-per-bone", value: r.raw.twist, range: [-tpb, tpb], excess: Math.abs(r.raw.twist) - tpb });
    local[bn.name] = r.m;
    angles[bn.name] = r.angles;
  }

  const rot: Record<string, Vec3> = {};
  for (const bn of rig.bones) {
    const e = eulerOf(local[bn.name]!);
    if (Math.abs(e[0]) + Math.abs(e[1]) + Math.abs(e[2]) < 1e-12 && !pose.rot?.[bn.name]) continue;
    rot[bn.name] = e;
  }
  const out: Pose = { ...pose, rot };
  delete (out as { ik?: unknown }).ik;
  return { pose: out, violations, angles };
}

// ---------------------------------------------------------------- the validator (guard scripts call this)

/** Every limited bone of a posed skeleton outside its limits (nothing is changed). */
export function jointViolations(rig: Rig, skel: Skeleton, limits: JointLimitSet): JointViolation[] {
  const out: JointViolation[] = [];
  for (const bn of rig.bones) {
    const L = limits.joints[bn.name];
    if (!L || !bn.parent) continue;
    const p = skel.bones[bn.parent] as PosedBone | undefined, b = skel.bones[bn.name] as PosedBone | undefined;
    if (!p || !b) continue;
    out.push(...checkRotation(L, qFromMat3(mul(transpose(p.m), b.m)), bn.name));
  }
  return out;
}

/** Every limited bone of a posed skeleton, as anatomical angles (degrees): what a debug overlay prints. */
export function skeletonAngles(rig: Rig, skel: Skeleton, limits: JointLimitSet): Record<string, JointAngles> {
  const out: Record<string, JointAngles> = {};
  for (const bn of rig.bones) {
    const L = limits.joints[bn.name];
    if (!L || !bn.parent) continue;
    out[bn.name] = jointAngles(L, qFromMat3(mul(transpose(skel.bones[bn.parent]!.m), skel.bones[bn.name]!.m)));
  }
  return out;
}

export interface JointReport {
  /** Samples checked, and how many had any violation. */
  readonly samples: number;
  readonly failing: number;
  /** The worst violation of each bone and channel, with the time it happened. */
  readonly worst: readonly (JointViolation & { readonly at: number })[];
  /** Every violation, with its time (capped by `keep`). */
  readonly all: readonly (JointViolation & { readonly at: number })[];
  readonly ok: boolean;
}

/**
 * Sample a motion and report every joint outside its limits: `at(t)` poses a skeleton at time t (or returns
 * violations itself, for joint-space rigs that measure their own angles). The shared guard-script core.
 */
export function sampleJointLimits(
  times: Iterable<number>,
  at: (t: number) => Skeleton | readonly JointViolation[],
  rig?: Rig,
  limits?: JointLimitSet,
  { keep = 10000, tolerance = 0 }: { keep?: number; tolerance?: number } = {},
): JointReport {
  let samples = 0, failing = 0;
  const worst = new Map<string, JointViolation & { at: number }>();
  const all: (JointViolation & { at: number })[] = [];
  for (const t of times) {
    samples += 1;
    const r = at(t);
    const v = (Array.isArray(r) ? r : jointViolations(rig!, r as Skeleton, limits!)).filter((x) => x.excess > tolerance);
    if (v.length) failing += 1;
    for (const x of v) {
      const key = `${x.bone}/${x.channel}`;
      const prev = worst.get(key);
      if (!prev || x.excess > prev.excess) worst.set(key, { ...x, at: t });
      if (all.length < keep) all.push({ ...x, at: t });
    }
  }
  const w = [...worst.values()].sort((a, b) => b.excess - a.excess);
  return { samples, failing, worst: w, all, ok: failing === 0 };
}

/** One line per violation: "3.433s  forearm.R flex -12.4 outside [-2, 145] by 10.4". */
export function describeViolations(v: readonly (JointViolation & { at?: number })[]): string[] {
  const f = (x: number): string => (Math.round(x * 10) / 10).toString();
  return v.map((x) => `${x.at !== undefined ? `${x.at.toFixed(3)}s  ` : ""}${x.bone || "(joint)"} ${x.channel} ${f(x.value)} outside [${f(x.range[0])}, ${f(x.range[1])}] by ${f(x.excess)}`);
}

