// keel.character@1 NECK CHAIN: how a head's turn off the trunk is shared down the neck's skin.
//
// A skinned neck hangs between the head's frame and the neck's base (on the chest). Splitting the head-to-base rotation
// evenly along the neck (one bend point, or an even slerp) is wrong for yaw: about half of the neck's axial rotation is
// at the atlanto-axial joint (C1-C2) just under the skull, the rest tapers through C2-C7 with a little at C7-T1, while
// flexion is spread more evenly down the column (more of it low, C4-C7). The skin does not follow the bones one to one
// (it spreads a vertebra's turn over a few centimetres), so the profile the skin uses is a blend of the vertebral share
// and an even one, `follow` (0 even .. 1 the vertebrae).
//
// Segmental ranges (degrees, one side for rotation, total for flexion-extension), adult means from the cervical
// kinematics literature (White & Panjabi; Bogduk & Mercer 2000):
//   rotation   C1-C2 40, C2-C3 3, C3-C4 7, C4-C5 7, C5-C6 7, C6-C7 6, C7-T1 2
//   flex-ext   C1-C2 12, C2-C3 10, C3-C4 15, C4-C5 20, C5-C6 20, C6-C7 17, C7-T1 9
// (C0-C1, the nod at the skull, is inside the rigid head and not on the skin's chain.)
//
// The chain's parameter w runs 0 at its top (the skull's base, the head's frame) to 1 at its base (the neck's base
// frame, C7-T1); the joints sit at the vertebrae's levels, evenly spaced down C1..T1.

export type V3 = [number, number, number];
export type Quat = [number, number, number, number];   // (x, y, z, w)

/** The joints' places on the chain (w) and their shares of axial rotation and of flexion. */
export const CERVICAL_JOINTS: readonly { readonly name: string; readonly w: number; readonly twistDeg: number; readonly flexDeg: number }[] = [
  { name: "C1-C2", w: 0.07, twistDeg: 40, flexDeg: 12 },
  { name: "C2-C3", w: 0.22, twistDeg: 3, flexDeg: 10 },
  { name: "C3-C4", w: 0.37, twistDeg: 7, flexDeg: 15 },
  { name: "C4-C5", w: 0.52, twistDeg: 7, flexDeg: 20 },
  { name: "C5-C6", w: 0.67, twistDeg: 7, flexDeg: 20 },
  { name: "C6-C7", w: 0.82, twistDeg: 6, flexDeg: 17 },
  { name: "C7-T1", w: 0.95, twistDeg: 2, flexDeg: 9 },
];

export interface NeckChainOpts {
  /** How closely the skin follows the vertebrae for the twist (0 an even share .. 1 the vertebrae's). */
  readonly twistFollow?: number;
  /** The same for the swing (flexion, extension and side bend). */
  readonly swingFollow?: number;
  /** The width (in w) over which one joint's turn is spread in the skin (a smoothstep each side). */
  readonly spread?: number;
}
export const NECK_CHAIN_DEFAULTS: Required<NeckChainOpts> = { twistFollow: 0.6, swingFollow: 0, spread: 0.12 };

const sstep = (a: number, b: number, x: number) => { const t = Math.min(1, Math.max(0, (x - a) / (b - a))); return t * t * (3 - 2 * t); };

/** The share (0 at the top .. 1 at the base) of the head-to-base rotation's twist or swing done above chain point w:
 *  the part of the head's turn the skin at w has given back. Monotone, 0 at w = 0 and 1 at w = 1. */
export function cervicalShare(w: number, kind: "twist" | "swing", opts: NeckChainOpts = {}): number {
  const o = { ...NECK_CHAIN_DEFAULTS, ...opts }, k = kind === "twist" ? o.twistFollow : o.swingFollow;
  if (w <= 0) return 0;
  if (w >= 1) return 1;
  const tot = CERVICAL_JOINTS.reduce((s, j) => s + (kind === "twist" ? j.twistDeg : j.flexDeg), 0);
  // (each joint's turn a smoothstep centred on it, its spread clipped to the chain so the ends land on 0 and 1)
  let v = 0;
  for (const j of CERVICAL_JOINTS) {
    const d = (kind === "twist" ? j.twistDeg : j.flexDeg) / tot, h = Math.min(o.spread, j.w, 1 - j.w) || 1e-6;
    v += d * sstep(j.w - h, j.w + h, w);
  }
  return (1 - k) * w + k * v;
}

// ---- quaternions (x, y, z, w) ----
const qmul = (a: Quat, b: Quat): Quat => [
  a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1],
  a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0],
  a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3],
  a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2],
];
const qconj = (q: Quat): Quat => [-q[0], -q[1], -q[2], q[3]];
const qnorm = (q: Quat): Quat => { const l = Math.hypot(q[0], q[1], q[2], q[3]) || 1; return [q[0] / l, q[1] / l, q[2] / l, q[3] / l]; };
/** The fraction a of rotation q (from the identity, the short way). */
export function quatPow(q: Quat, a: number): Quat {
  const s = q[3] < 0 ? -1 : 1, x = q[0] * s, y = q[1] * s, z = q[2] * s, w = Math.min(1, q[3] * s);
  const ang = Math.acos(w), sn = Math.sin(ang);
  if (sn < 1e-9) return [x * a, y * a, z * a, 1];
  const k = Math.sin(a * ang) / sn;
  return qnorm([x * k, y * k, z * k, Math.cos(a * ang)]);
}
/** A rotation's quaternion from its matrix's columns (orthonormal). */
export function quatFromCols(c: readonly [V3, V3, V3]): Quat {
  const m00 = c[0][0], m11 = c[1][1], m22 = c[2][2], tr = m00 + m11 + m22;
  // (m[r][c] = c[c][r])
  if (tr > 0) { const s = Math.sqrt(tr + 1) * 2; return qnorm([(c[1][2] - c[2][1]) / s, (c[2][0] - c[0][2]) / s, (c[0][1] - c[1][0]) / s, s / 4]); }
  if (m00 > m11 && m00 > m22) { const s = Math.sqrt(1 + m00 - m11 - m22) * 2; return qnorm([s / 4, (c[1][0] + c[0][1]) / s, (c[2][0] + c[0][2]) / s, (c[1][2] - c[2][1]) / s]); }
  if (m11 > m22) { const s = Math.sqrt(1 + m11 - m00 - m22) * 2; return qnorm([(c[1][0] + c[0][1]) / s, s / 4, (c[2][1] + c[1][2]) / s, (c[2][0] - c[0][2]) / s]); }
  const s = Math.sqrt(1 + m22 - m00 - m11) * 2; return qnorm([(c[2][0] + c[0][2]) / s, (c[2][1] + c[1][2]) / s, s / 4, (c[0][1] - c[1][0]) / s]);
}
/** A rotation's matrix columns from its quaternion. */
export function colsFromQuat(q: Quat): [V3, V3, V3] {
  const [x, y, z, w] = q;
  return [
    [1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w)],
    [2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w)],
    [2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y)],
  ];
}
/** Split q into a swing (no turn about u) after a twist (about u): q = swing * twist. */
export function swingTwist(q: Quat, u: V3): { swing: Quat; twist: Quat } {
  const p = q[0] * u[0] + q[1] * u[1] + q[2] * u[2];
  let twist: Quat = [u[0] * p, u[1] * p, u[2] * p, q[3]];
  const l = Math.hypot(twist[0], twist[1], twist[2], twist[3]);
  twist = l < 1e-9 ? [0, 0, 0, 1] : [twist[0] / l, twist[1] / l, twist[2] / l, twist[3] / l];
  return { swing: qmul(q, qconj(twist)), twist };
}

/** The rotation the neck's skin carries at chain point w, given the whole head-to-base rotation q (in the head's
 *  frame) and the neck's axis u (head frame): the twist about u and the swing each given back by their own share. */
export function neckChainRotation(q: Quat, u: V3, w: number, opts: NeckChainOpts = {}): Quat {
  const { swing, twist } = swingTwist(q, u);
  return qnorm(qmul(quatPow(swing, cervicalShare(w, "swing", opts)), quatPow(twist, cervicalShare(w, "twist", opts))));
}
