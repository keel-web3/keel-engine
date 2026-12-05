// Wardrobe spike (P1): the body the garments are cut for and draped on.
//
// A measurement-driven analytic body: a lofted torso (elliptical rings whose girths are the tape measurements) plus
// round cones for the limbs, smooth-unioned. Every part rides one bone of a 17-bone skeleton, so the same parts give:
//   - the signed distance the drape collides with (rest or any pose: each part is evaluated in its bone's frame);
//   - skin weights (a soft-min over the parts' distances), which the garments inherit;
//   - the render mesh (meshed by the host from `sdf`).
// Deterministic: + - * / and sqrt, plus @keel-engine/core/dmath for the trig. No Math.sin/cos/hypot/exp.
import { dcos, dexp, dsin } from "@keel-engine/core/dmath";
import type { BodyMeasurements } from "./measure.ts";

export type V3 = [number, number, number];
/** Row-major 3x3. */
export type M3 = [number, number, number, number, number, number, number, number, number];

export const BONES = [
  "pelvis", "spine", "chest", "neck", "head",
  "upperarm.L", "forearm.L", "hand.L", "upperarm.R", "forearm.R", "hand.R",
  "thigh.L", "shin.L", "foot.L", "thigh.R", "shin.R", "foot.R",
] as const;
export const PARENT = [-1, 0, 1, 2, 3, 2, 5, 6, 2, 8, 9, 0, 11, 12, 0, 14, 15];
export const NB = BONES.length;
export const B = Object.fromEntries(BONES.map((n, i) => [n, i])) as Record<(typeof BONES)[number], number>;

// ---------------------------------------------------------------- small deterministic linear algebra
export const I3 = (): M3 => [1, 0, 0, 0, 1, 0, 0, 0, 1];
export function axisAngle(ax: number, ay: number, az: number, a: number): M3 {
  const l = Math.sqrt(ax * ax + ay * ay + az * az); ax /= l; ay /= l; az /= l;
  const c = dcos(a), s = dsin(a), t = 1 - c;
  return [t * ax * ax + c, t * ax * ay - s * az, t * ax * az + s * ay,
    t * ax * ay + s * az, t * ay * ay + c, t * ay * az - s * ax,
    t * ax * az - s * ay, t * ay * az + s * ax, t * az * az + c];
}
export function mmul(a: M3, b: M3): M3 {
  const r = new Array(9) as M3;
  for (let i = 0; i < 3; i++) for (let j = 0; j < 3; j++) r[i * 3 + j] = a[i * 3]! * b[j]! + a[i * 3 + 1]! * b[3 + j]! + a[i * 3 + 2]! * b[6 + j]!;
  return r;
}
export const mv = (m: M3, x: number, y: number, z: number): V3 => [m[0] * x + m[1] * y + m[2] * z, m[3] * x + m[4] * y + m[5] * z, m[6] * x + m[7] * y + m[8] * z];
export const mtv = (m: M3, x: number, y: number, z: number): V3 => [m[0] * x + m[3] * y + m[6] * z, m[1] * x + m[4] * y + m[7] * z, m[2] * x + m[5] * y + m[8] * z];
const DEG = 3.141592653589793 / 180;

// ---------------------------------------------------------------- parts
interface Cone { kind: 0; a: V3; b: V3; ra: number; rb: number; bone: number; k: number }
interface Ell { kind: 1; c: V3; r: V3; bone: number; k: number }
interface Ring { y: number; a: number; b: number; c: number }

/** A pose: per bone, its rotation (rest -> posed, world axes) and its joint's posed position. */
export interface Pose { readonly R: M3[]; readonly P: V3[] }

export interface Body {
  readonly m: BodyMeasurements;
  /** Rest (A-pose) joint positions per bone. */
  readonly joints: V3[];
  /** Signed distance at rest. */
  sdf(x: number, y: number, z: number): number;
  /** Signed distance in a pose (each part evaluated in its bone's frame). */
  sdfPosed(pose: Pose, x: number, y: number, z: number): number;
  /** Skin weights at a rest-space point: up to 4 (bone, weight) pairs, weights summing to 1. */
  weights(x: number, y: number, z: number, outB: Uint8Array | number[], outW: Float64Array | number[], o: number): void;
  /** Bounding box of the rest body. */
  readonly min: V3; readonly max: V3;
  /** The torso rings (rest, y absolute), for placing panels. */
  readonly rings: readonly Ring[];
  /** The bust point (rest): height and distance from the centre line (m). */
  readonly bust: { y: number; x: number };
}

const girthAxes = (gcm: number, r: number): [number, number] => {
  const a = gcm / 100 / (2 * 3.141592653589793 * Math.sqrt((1 + r * r) / 2));
  return [a, a * r];
};

/** Rest pose: arms in an A-pose (abducted ARM_A from vertical, a little forward), elbows soft, legs straight. */
export const ARM_A = 40 * DEG;

export function buildBody(m: BodyMeasurements): Body {
  const H = m.hipY, S = m.shoulderY, N = m.neckBaseY;
  const ring = (dy: number, g: number, r: number, c: number): Ring => { const [a, b] = girthAxes(g, r); return { y: H + dy, a, b, c }; };
  const rings: Ring[] = [
    ring(-0.105, m.hip * 0.78, 0.66, -0.004),
    ring(-0.03, m.hip * 0.9, 0.66, -0.01),
    ring(0.05, (m.hip + m.waist) / 2 * 0.98, 0.68, -0.006),
    ring(0.15, m.waist, 0.7, 0),
    ring(0.23, m.underbust * 0.98, 0.72, 0),
    ring(0.28, m.underbust, 0.72, -0.002),
    ring(0.33, m.bust * 0.9, 0.64, -0.008),
    { y: S - 0.01, a: m.shoulderHalf - 0.02, b: 0.074, c: -0.016 },
    { y: S + 0.03, a: 0.105, b: 0.066, c: -0.02 },
    { y: N + 0.012, a: 0.06, b: 0.055, c: -0.022 },
  ];
  // joints at rest
  const J: V3[] = new Array(NB);
  J[B.pelvis] = [0, H, 0];
  J[B.spine] = [0, H + 0.15, -0.005];
  J[B.chest] = [0, H + 0.27, -0.01];
  J[B.neck] = [0, N, -0.022];
  J[B.head] = [0, N + 0.085, -0.005];
  const ca = dcos(ARM_A), sa = dsin(ARM_A);
  for (const s of [1, -1] as const) {
    const sh: V3 = [s * m.shoulderHalf, S, -0.012];
    const dUp: V3 = [s * sa, -ca, 0.06];
    const lu = Math.sqrt(dUp[0] * dUp[0] + dUp[1] * dUp[1] + dUp[2] * dUp[2]);
    const el: V3 = [sh[0] + dUp[0] / lu * m.upperArm, sh[1] + dUp[1] / lu * m.upperArm, sh[2] + dUp[2] / lu * m.upperArm];
    const dFo: V3 = [s * sa * 0.92, -ca, 0.2];
    const lf = Math.sqrt(dFo[0] * dFo[0] + dFo[1] * dFo[1] + dFo[2] * dFo[2]);
    const wr: V3 = [el[0] + dFo[0] / lf * m.forearm, el[1] + dFo[1] / lf * m.forearm, el[2] + dFo[2] / lf * m.forearm];
    const side = s === 1 ? "L" : "R";
    J[B[`upperarm.${side}`]] = sh; J[B[`forearm.${side}`]] = el; J[B[`hand.${side}`]] = wr;
    const hip: V3 = [s * m.hipHalf, H, 0];
    const knee: V3 = [s * (m.hipHalf + 0.005), H - m.thigh, 0.012];
    const ank: V3 = [s * (m.hipHalf + 0.01), H - m.thigh - m.shin, -0.01];
    J[B[`thigh.${side}`]] = hip; J[B[`shin.${side}`]] = knee; J[B[`foot.${side}`]] = ank;
  }
  const cones: Cone[] = [];
  const ells: Ell[] = [];
  const cone = (a: V3, b: V3, ra: number, rb: number, bone: number, k: number) => cones.push({ kind: 0, a, b, ra, rb, bone, k });
  const ell = (c: V3, r: V3, bone: number, k: number) => ells.push({ kind: 1, c, r, bone, k });
  const add = (a: V3, b: V3): V3 => [a[0] + b[0], a[1] + b[1], a[2] + b[2]];
  const bi = rings[5]!;
  for (const s of [1, -1] as const) {
    const side = s === 1 ? "L" : "R";
    const sh = J[B[`upperarm.${side}`]]!, el = J[B[`forearm.${side}`]]!, wr = J[B[`hand.${side}`]]!;
    // bust
    ell([s * 0.083, H + 0.272, bi.c + bi.b * 0.42], [0.072, 0.066, 0.062], B.chest, 0.035);
    // clavicle / trapezius line, neck to the shoulder's top
    cone([s * 0.035, N - 0.02, -0.03], [s * (m.shoulderHalf - 0.01), S - 0.015, -0.016], 0.035, 0.03, B.chest, 0.03);
    // deltoid
    ell(add(sh, [s * 0.004, -0.028, 0.0]), [0.04, 0.045, 0.046], B[`upperarm.${side}`], 0.022);
    const ub = (m.bicep / 100) / (2 * 3.141592653589793);
    cone(sh, el, ub * 1.08, ub * 0.84, B[`upperarm.${side}`], 0.012);
    const wb = (m.wrist / 100) / (2 * 3.141592653589793);
    cone(el, wr, ub * 0.86, wb * 1.05, B[`forearm.${side}`], 0.012);
    const hd: V3 = [wr[0] + (wr[0] - el[0]) * 0.28, wr[1] + (wr[1] - el[1]) * 0.28, wr[2] + (wr[2] - el[2]) * 0.28];
    cone(wr, hd, wb * 1.1, wb * 0.9, B[`hand.${side}`], 0.01);
    // glute
    ell([s * 0.062, H - 0.035, -0.055], [0.08, 0.085, 0.065], B.pelvis, 0.03);
    const hip = J[B[`thigh.${side}`]]!, knee = J[B[`shin.${side}`]]!, ank = J[B[`foot.${side}`]]!;
    cone(add(hip, [s * 0.005, 0.02, -0.01]), knee, 0.083, 0.05, B[`thigh.${side}`], 0.03);
    cone(knee, ank, 0.052, 0.032, B[`shin.${side}`], 0.012);
    cone(add(ank, [0, -0.025, -0.03]), add(ank, [s * 0.01, -0.045, 0.16]), 0.034, 0.03, B[`foot.${side}`], 0.015);
  }
  cone([0, N - 0.04, -0.028], [0, N + 0.075, -0.008], 0.054, 0.048, B.neck, 0.02);
  ell([0, m.stature - 0.108, 0.008], [0.073, 0.108, 0.092], B.head, 0.02);
  ell([0, m.stature - 0.17, 0.045], [0.052, 0.05, 0.05], B.head, 0.02); // jaw

  const yLo = rings[0]!.y, yHi = rings[rings.length - 1]!.y;
  // torso: the loft (Catmull-Rom across the rings), its distance to the ring's ellipse, capped top and bottom
  const R0 = rings.length;
  const lerpRing = (y: number, out: number[]) => {
    let i = 0;
    while (i < R0 - 2 && y > rings[i + 1]!.y) i++;
    const r0 = rings[i > 0 ? i - 1 : 0]!, r1 = rings[i]!, r2 = rings[i + 1]!, r3 = rings[i + 2 < R0 ? i + 2 : R0 - 1]!;
    let t = (y - r1.y) / (r2.y - r1.y);
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    const t2 = t * t, t3 = t2 * t;
    const cr = (p0: number, p1: number, p2: number, p3: number) => 0.5 * (2 * p1 + (-p0 + p2) * t + (2 * p0 - 5 * p1 + 4 * p2 - p3) * t2 + (-p0 + 3 * p1 - 3 * p2 + p3) * t3);
    out[0] = cr(r0.a, r1.a, r2.a, r3.a); out[1] = cr(r0.b, r1.b, r2.b, r3.b); out[2] = cr(r0.c, r1.c, r2.c, r3.c);
  };
  const tmp = [0, 0, 0];
  const torso = (x: number, y: number, z: number): number => {
    const yc = y < yLo ? yLo : y > yHi ? yHi : y;
    lerpRing(yc, tmp);
    const a = tmp[0]!, b = tmp[1]!, zz = z - tmp[2]!;
    const k0 = Math.sqrt((x / a) * (x / a) + (zz / b) * (zz / b));
    const k1 = Math.sqrt((x / (a * a)) * (x / (a * a)) + (zz / (b * b)) * (zz / (b * b)));
    let d = k1 > 1e-12 ? k0 * (k0 - 1) / k1 : -(a < b ? a : b);
    const dy = y < yLo ? yLo - y : y > yHi ? y - yHi : 0;
    if (dy > 0) d = d > 0 ? Math.sqrt(d * d + dy * dy) : dy;
    return d;
  };
  const sdCone = (c: Cone, x: number, y: number, z: number): number => {
    // iq's round cone
    const bax = c.b[0] - c.a[0], bay = c.b[1] - c.a[1], baz = c.b[2] - c.a[2];
    const l2 = bax * bax + bay * bay + baz * baz, rr = c.ra - c.rb, a2 = l2 - rr * rr, il2 = 1 / l2;
    const pax = x - c.a[0], pay = y - c.a[1], paz = z - c.a[2];
    const yy = pax * bax + pay * bay + paz * baz, zz = yy - l2;
    const qx = pax * l2 - bax * yy, qy = pay * l2 - bay * yy, qz = paz * l2 - baz * yy;
    const x2 = qx * qx + qy * qy + qz * qz, y2 = yy * yy * l2, z2 = zz * zz * l2;
    const k = (rr < 0 ? -1 : rr > 0 ? 1 : 0) * rr * rr * x2;
    if ((zz < 0 ? -1 : zz > 0 ? 1 : 0) * a2 * z2 > k) return Math.sqrt(x2 + z2) * il2 - c.rb;
    if ((yy < 0 ? -1 : yy > 0 ? 1 : 0) * a2 * y2 < k) return Math.sqrt(x2 + y2) * il2 - c.ra;
    return (Math.sqrt(x2 * a2 * il2) + yy * rr) * il2 - c.ra;
  };
  const sdEll = (e: Ell, x: number, y: number, z: number): number => {
    const px = (x - e.c[0]) / e.r[0], py = (y - e.c[1]) / e.r[1], pz = (z - e.c[2]) / e.r[2];
    const k0 = Math.sqrt(px * px + py * py + pz * pz);
    const qx = px / e.r[0], qy = py / e.r[1], qz = pz / e.r[2];
    const k1 = Math.sqrt(qx * qx + qy * qy + qz * qz);
    return k1 > 1e-12 ? k0 * (k0 - 1) / k1 : -Math.min(e.r[0], e.r[1], e.r[2]);
  };
  const smin = (a: number, b: number, k: number) => {
    const d = a - b, h = k - (d < 0 ? -d : d);
    if (h <= 0) return a < b ? a : b;
    const hh = h / k;
    return (a < b ? a : b) - hh * hh * k * 0.25;
  };
  // bounding radius per part, for the posed early-out
  const NC = cones.length, NE = ells.length;
  const evalRest = (x: number, y: number, z: number): number => {
    let d = torso(x, y, z);
    for (let i = 0; i < NE; i++) { const e = ells[i]!; d = smin(d, sdEll(e, x, y, z), e.k); }
    for (let i = 0; i < NC; i++) { const c = cones[i]!; d = smin(d, sdCone(c, x, y, z), c.k); }
    return d;
  };
  /** Torso bone split by height: pelvis / spine / chest. */
  const torsoBones = (y: number, out: number[]) => {
    const r = y - H;
    const w = (lo: number, hi: number) => (r <= lo ? 0 : r >= hi ? 1 : (r - lo) / (hi - lo));
    const s1 = w(0.0, 0.1), s2 = w(0.17, 0.27);
    out[0] = 1 - s1; out[1] = s1 - s2; out[2] = s2;
  };
  const toRest = (pose: Pose, bone: number, x: number, y: number, z: number): V3 => {
    const R = pose.R[bone]!, P = pose.P[bone]!, j = J[bone]!;
    const q = mtv(R, x - P[0], y - P[1], z - P[2]);
    return [q[0] + j[0], q[1] + j[1], q[2] + j[2]];
  };
  const sdfPosed = (pose: Pose, x: number, y: number, z: number): number => {
    let q = toRest(pose, B.spine, x, y, z);
    let d = torso(q[0], q[1], q[2]);
    for (let i = 0; i < NE; i++) { const e = ells[i]!; q = toRest(pose, e.bone, x, y, z); d = smin(d, sdEll(e, q[0], q[1], q[2]), e.k); }
    for (let i = 0; i < NC; i++) { const c = cones[i]!; q = toRest(pose, c.bone, x, y, z); d = smin(d, sdCone(c, q[0], q[1], q[2]), c.k); }
    return d;
  };
  const SIG = 0.012;
  const wAcc = new Float64Array(NB);
  const tb = [0, 0, 0];
  const weights = (x: number, y: number, z: number, outB: Uint8Array | number[], outW: Float64Array | number[], o: number) => {
    wAcc.fill(0);
    const dT = torso(x, y, z);
    let dmin = dT;
    const dE = new Float64Array(NE), dC = new Float64Array(NC);
    for (let i = 0; i < NE; i++) { dE[i] = sdEll(ells[i]!, x, y, z); if (dE[i]! < dmin) dmin = dE[i]!; }
    for (let i = 0; i < NC; i++) { dC[i] = sdCone(cones[i]!, x, y, z); if (dC[i]! < dmin) dmin = dC[i]!; }
    const f = (d: number) => { const u = (d - dmin) / SIG; return u > 6 ? 0 : dexp(-u * u * 0.5); };
    const wt = f(dT);
    if (wt > 0) { torsoBones(y, tb); wAcc[B.pelvis] = wAcc[B.pelvis]! + wt * tb[0]!; wAcc[B.spine] = wAcc[B.spine]! + wt * tb[1]!; wAcc[B.chest] = wAcc[B.chest]! + wt * tb[2]!; }
    for (let i = 0; i < NE; i++) { const w = f(dE[i]!); if (w > 0) wAcc[ells[i]!.bone] = wAcc[ells[i]!.bone]! + w; }
    for (let i = 0; i < NC; i++) { const w = f(dC[i]!); if (w > 0) wAcc[cones[i]!.bone] = wAcc[cones[i]!.bone]! + w; }
    // the top four, in bone order on ties (deterministic)
    const pick = [-1, -1, -1, -1];
    for (let b = 0; b < NB; b++) {
      const w = wAcc[b]!;
      if (w <= 0) continue;
      for (let s = 0; s < 4; s++) {
        if (pick[s]! < 0 || w > wAcc[pick[s]!]!) { for (let t = 3; t > s; t--) pick[t] = pick[t - 1]!; pick[s] = b; break; }
      }
    }
    let sum = 0;
    for (let s = 0; s < 4; s++) if (pick[s]! >= 0) sum += wAcc[pick[s]!]!;
    for (let s = 0; s < 4; s++) {
      const b = pick[s]!;
      outB[o + s] = b < 0 ? 0 : b;
      outW[o + s] = b < 0 ? 0 : wAcc[b]! / sum;
    }
  };
  return {
    m, joints: J, sdf: evalRest, sdfPosed, weights, rings, bust: { y: H + 0.272, x: 0.083 },
    min: [-0.75, 0, -0.3], max: [0.75, m.stature + 0.02, 0.32],
  };
}

// ---------------------------------------------------------------- poses
/** Local rotations per bone (rest -> posed, world axes at rest), composed down the chain. */
export function fk(body: Body, local: (M3 | null)[], rootOffset: V3 = [0, 0, 0]): Pose {
  const J = body.joints;
  const R: M3[] = new Array(NB), P: V3[] = new Array(NB);
  for (let b = 0; b < NB; b++) {
    const L = local[b] ?? I3();
    const p = PARENT[b]!;
    if (p < 0) { R[b] = L; P[b] = [J[b]![0] + rootOffset[0], J[b]![1] + rootOffset[1], J[b]![2] + rootOffset[2]]; continue; }
    R[b] = mmul(R[p]!, L);
    const d = mv(R[p]!, J[b]![0] - J[p]![0], J[b]![1] - J[p]![1], J[b]![2] - J[p]![2]);
    P[b] = [P[p]![0] + d[0], P[p]![1] + d[1], P[p]![2] + d[2]];
  }
  return { R, P };
}

export const restPose = (body: Body): Pose => fk(body, []);

/** Arms down by the sides (relaxed standing). `adduct` brings the arms from the A-pose toward the body (rad). */
export function standingPose(body: Body, adduct = ARM_A - 9 * DEG): Pose {
  const L: (M3 | null)[] = [];
  L[B["upperarm.L"]] = axisAngle(0, 0, 1, -adduct);
  L[B["upperarm.R"]] = axisAngle(0, 0, 1, adduct);
  L[B["forearm.L"]] = axisAngle(1, 0, 0, -8 * DEG);
  L[B["forearm.R"]] = axisAngle(1, 0, 0, -8 * DEG);
  return fk(body, L);
}

/** The walk: phase 0..1 (0 = left heel strike). Hips flex, knees fold in swing, arms counter-swing, pelvis bobs. */
export function walkPose(body: Body, phase: number): Pose {
  const TAU = 6.283185307179586;
  const ph = phase * TAU;
  const s = dsin(ph), c = dcos(ph);
  const L: (M3 | null)[] = [];
  const hipL = 24 * DEG * c, hipR = -24 * DEG * c;
  // knee: folds while the leg swings forward (sin > 0 for the left's swing half)
  const kneeOf = (sw: number) => (sw > 0 ? 58 * DEG * sw * sw : 6 * DEG);
  L[B["thigh.L"]] = axisAngle(1, 0, 0, -hipL);
  L[B["thigh.R"]] = axisAngle(1, 0, 0, -hipR);
  L[B["shin.L"]] = axisAngle(1, 0, 0, kneeOf(-s));
  L[B["shin.R"]] = axisAngle(1, 0, 0, kneeOf(s));
  L[B["foot.L"]] = axisAngle(1, 0, 0, 10 * DEG * s);
  L[B["foot.R"]] = axisAngle(1, 0, 0, -10 * DEG * s);
  const ad = ARM_A - 11 * DEG;
  L[B["upperarm.L"]] = mmul(axisAngle(1, 0, 0, 20 * DEG * c), axisAngle(0, 0, 1, -ad));
  L[B["upperarm.R"]] = mmul(axisAngle(1, 0, 0, -20 * DEG * c), axisAngle(0, 0, 1, ad));
  L[B["forearm.L"]] = axisAngle(1, 0, 0, -(16 + 12 * (c > 0 ? c : 0)) * DEG);
  L[B["forearm.R"]] = axisAngle(1, 0, 0, -(16 + 12 * (c < 0 ? -c : 0)) * DEG);
  L[B.pelvis] = axisAngle(0, 1, 0, 6 * DEG * c);
  L[B.chest] = axisAngle(0, 1, 0, -9 * DEG * c);
  const bob = -0.018 * (c * c);
  return fk(body, L, [0, bob, 0]);
}

/** Seated on a chair-height seat: hips flexed ~88 deg, knees ~85 deg, forearms forward onto the thighs. */
export function seatedPose(body: Body): Pose {
  const L: (M3 | null)[] = [];
  const hip = 86 * DEG, knee = 84 * DEG;
  L[B["thigh.L"]] = mmul(axisAngle(0, 0, 1, -4 * DEG), axisAngle(1, 0, 0, -hip));
  L[B["thigh.R"]] = mmul(axisAngle(0, 0, 1, 4 * DEG), axisAngle(1, 0, 0, -hip));
  L[B["shin.L"]] = axisAngle(1, 0, 0, knee);
  L[B["shin.R"]] = axisAngle(1, 0, 0, knee);
  L[B.spine] = axisAngle(1, 0, 0, -3 * DEG);
  L[B["upperarm.L"]] = mmul(axisAngle(1, 0, 0, -28 * DEG), axisAngle(0, 0, 1, -(ARM_A - 12 * DEG)));
  L[B["upperarm.R"]] = mmul(axisAngle(1, 0, 0, -28 * DEG), axisAngle(0, 0, 1, ARM_A - 12 * DEG));
  L[B["forearm.L"]] = axisAngle(1, 0, 0, -38 * DEG);
  L[B["forearm.R"]] = axisAngle(1, 0, 0, -38 * DEG);
  // the hips drop to the seat: the pelvis sinks by the thigh's horizontal reach (seat top ~ knee height)
  const drop = body.m.hipY - (body.m.shin + 0.078);
  return fk(body, L, [0, -drop, -0.06]);
}

/** The seat the seated pose settles against (rest of world space): a cushion box and a back plane. */
export function seatProxy(body: Body, pose: Pose): { top: number; front: number; back: number; half: number } {
  const pel = pose.P[B.pelvis]!;
  return { top: pel[1] - 0.085, front: pel[2] + body.m.thigh * 0.85, back: pel[2] - 0.17, half: 0.26 };
}
