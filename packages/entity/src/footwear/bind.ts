// Footwear: binding a built shoe to a skinned body's foot, ball and calf bones (the parametric body's single skin path).
//
// The shoe is built in its ankle frame around the foot as the anatomy adapter posed it (anatomy.ts: the foot bone
// plantarflexed by the heel height, the toes flat). That posed foot IS the shoe's bind pose. The binding gives:
//   - the shoe in world space at that bind pose (positions, normals; the right shoe is the left mirrored, winding
//     flipped);
//   - per-vertex weights on three bones: the ball bone past the ball crease (mesh.bend, so the forefoot flexes at the
//     crease), the calf bone up a boot's shaft (so a Chelsea shaft follows the shin when the ankle flexes), the foot
//     bone for the rest;
//   - each bone's bind DELTA: the world rigid transform from the bone's rest global to its global in the shoe's bind
//     pose. Skinning a shoe vertex for a bone with current global G and rest global G0 is then
//         v = G * inverse(G0) * inverse(delta) * v_bind
//     (the calf's delta is the identity: the shoe's pose does not move the leg).
import { dcos, dsin } from "@keel-engine/core/dmath";
import { footbed, smooth, type V3 } from "./last.ts";
import type { AnatomyFit } from "./anatomy.ts";
import type { ShoeStance } from "./build.ts";
import { PANELS, type ShoeMesh } from "./mesh.ts";
import { POST_TAG } from "./open.ts";
import { OPEN_PROGRAMS, type ShoeGeometry } from "./recipe.ts";

/** A rigid world transform: p -> R p + t (R row-major 3x3). */
export interface Rigid { readonly R: readonly number[]; readonly t: V3 }
export const BONES = ["foot", "ball", "calf"] as const;
export type ShoeBone = (typeof BONES)[number];

export interface ShoeBind {
  readonly side: "l" | "r";
  readonly positions: Float32Array;
  readonly normals: Float32Array;
  readonly index: Uint32Array;
  /** per vertex, BONES order: [foot, ball, calf] weights (sum 1) */
  readonly weights: Float32Array;
  /** rest global -> shoe bind global, per bone */
  readonly delta: Readonly<Record<ShoeBone, Rigid>>;
}

export const rigidApply = (m: Rigid, p: V3): V3 => [
  m.R[0]! * p[0] + m.R[1]! * p[1] + m.R[2]! * p[2] + m.t[0],
  m.R[3]! * p[0] + m.R[4]! * p[1] + m.R[5]! * p[2] + m.t[1],
  m.R[6]! * p[0] + m.R[7]! * p[1] + m.R[8]! * p[2] + m.t[2],
];
export const rigidMul = (a: Rigid, b: Rigid): Rigid => {
  const R: number[] = [];
  for (let i = 0; i < 3; i++) for (let j = 0; j < 3; j++) R.push(a.R[i * 3]! * b.R[j]! + a.R[i * 3 + 1]! * b.R[3 + j]! + a.R[i * 3 + 2]! * b.R[6 + j]!);
  return { R, t: rigidApply(a, b.t) };
};
export const rigidInv = (m: Rigid): Rigid => {
  const R = [m.R[0]!, m.R[3]!, m.R[6]!, m.R[1]!, m.R[4]!, m.R[7]!, m.R[2]!, m.R[5]!, m.R[8]!];
  const t = m.t;
  return { R, t: [-(R[0]! * t[0] + R[1]! * t[1] + R[2]! * t[2]), -(R[3]! * t[0] + R[4]! * t[1] + R[5]! * t[2]), -(R[6]! * t[0] + R[7]! * t[1] + R[8]! * t[2])] };
};
export const IDENTITY: Rigid = { R: [1, 0, 0, 0, 1, 0, 0, 0, 1], t: [0, 0, 0] };
/** Rotation by `ang` about the unit axis `a` through the point `c` (Rodrigues). */
export function rotateAbout(a: V3, ang: number, c: V3): Rigid {
  const co = dcos(ang), s = dsin(ang), k = 1 - co, [x, y, z] = a;
  const R = [
    co + x * x * k, x * y * k - z * s, x * z * k + y * s,
    y * x * k + z * s, co + y * y * k, y * z * k - x * s,
    z * x * k - y * s, z * y * k + x * s, co + z * z * k,
  ];
  const rc = rigidApply({ R, t: [0, 0, 0] }, c);
  return { R, t: [c[0] - rc[0], c[1] - rc[1], c[2] - rc[2]] };
}

/** The ball-bone weight the foot's own skin carries near p (shoe frame): inverse-distance over the posed foot's
 *  vertices within `r` (a smooth falloff, so a rigid skin's step at the joint becomes a blend), or -1 when none is that
 *  close. */
function skinWeightField(posed: Float64Array, w: ArrayLike<number>, r: number): (x: number, y: number, z: number) => number {
  const cell = r, key = (i: number, j: number, k: number) => (i * 73856093) ^ (j * 19349663) ^ (k * 83492791);
  const grid = new Map<number, number[]>();
  const n = posed.length / 3;
  for (let v = 0; v < n; v++) {
    const k = key(Math.floor(posed[v * 3]! / cell), Math.floor(posed[v * 3 + 1]! / cell), Math.floor(posed[v * 3 + 2]! / cell));
    let l = grid.get(k); if (!l) grid.set(k, l = []); l.push(v);
  }
  return (x, y, z) => {
    const ci = Math.floor(x / cell), cj = Math.floor(y / cell), ck = Math.floor(z / cell);
    let a = 0, ws = 0;
    for (let di = -1; di <= 1; di++) for (let dj = -1; dj <= 1; dj++) for (let dk = -1; dk <= 1; dk++) {
      const l = grid.get(key(ci + di, cj + dj, ck + dk)); if (!l) continue;
      for (const v of l) {
        const dx = posed[v * 3]! - x, dy = posed[v * 3 + 1]! - y, dz = posed[v * 3 + 2]! - z, d2 = dx * dx + dy * dy + dz * dz;
        if (d2 > r * r) continue;
        const q = 1 - Math.sqrt(d2) / r, wt = q * q; a += wt * w[v]!; ws += wt;
      }
    }
    return ws > 0 ? a / ws : -1;
  };
}

/** Bind a shoe built or morphed for `fit.spec` (buildShoe or FootwearStage.shoe) to the body the fit came from. `ball` is the ball joint's rest world
 *  position (body.foot(side).ball). `skinBall` (optional, per foot vertex in the order the fit was given) is the ball
 *  bone's weight in the body's own skin: the upper then takes the weight of the skin under it, so the leather moves
 *  with the foot it covers (no foot through the vamp when the toes flex); the sole keeps the crease rule (mesh.bend),
 *  blended in under the footbed, so the forefoot's tread stays flat on the floor through toe-off. */
export function bindShoe(shoe: { readonly mesh: ShoeMesh; readonly stance: ShoeStance }, fit: AnatomyFit, g: ShoeGeometry, side: "l" | "r", ball: V3, skinBall?: ArrayLike<number>, skinRadius = 0.026): ShoeBind {
  const { bed } = footbed(fit.spec, g);
  const near = skinBall ? skinWeightField(fit.posed, skinBall, skinRadius) : null;
  // (an open shoe's bed takes the sole skin right over it: a tight neighbourhood, the joint's own blend)
  const nearBed = skinBall && OPEN_PROGRAMS.has(g.program) ? skinWeightField(fit.posed, skinBall, Math.min(skinRadius, 0.014)) : null;
  const { origin: o, x: X, y: Y, z: Z } = fit.frame;
  const m = shoe.mesh, n = m.positions.length / 3;
  const P = new Float32Array(n * 3), N = new Float32Array(n * 3), W = new Float32Array(n * 3);
  // the shaft above the ankle rides the calf; below the malleoli and ahead of the leg it rides the foot
  const legFront = (fit.spec.leg.z ?? 0) + fit.spec.leg.rz;
  // an open shoe's footbed flexes where the FOOT flexes (its MTP joints, the skin's own ball weights): the bed's top
  // takes the weight of the sole skin standing on it, easing back to the crease rule toward the tread, so the plantar
  // skin and the bed it stands on move together through toe-off (a closed shoe's insole is hidden: the crease rule)
  const open = OPEN_PROGRAMS.has(g.program);
  for (let i = 0; i < n; i++) {
    const x = m.positions[i * 3]!, y = m.positions[i * 3 + 1]!, z = m.positions[i * 3 + 2]!;
    P[i * 3] = o[0] + x * X[0] + y * Y[0] + z * Z[0];
    P[i * 3 + 1] = o[1] + x * X[1] + y * Y[1] + z * Z[1];
    P[i * 3 + 2] = o[2] + x * X[2] + y * Y[2] + z * Z[2];
    const nx = m.normals[i * 3]!, ny = m.normals[i * 3 + 1]!, nz = m.normals[i * 3 + 2]!;
    N[i * 3] = nx * X[0] + ny * Y[0] + nz * Z[0];
    N[i * 3 + 1] = nx * X[1] + ny * Y[1] + nz * Z[1];
    N[i * 3 + 2] = nx * X[2] + ny * Y[2] + nz * Z[2];
    let ball = m.bend[i]!;
    if (near) {
      const ws = near(x, y, z);
      const h = y - (shoe.stance.floor + bed(z));
      // (a thong's post rides the toes' cleft it stands in: the skin right round it, not the forefoot's average)
      const post = g.program === "flipflop" && m.psd[i * 8 + PANELS - 1] === POST_TAG;
      const wb = nearBed ? nearBed(x, y, z) : -1;
      if (post && wb >= 0) ball = wb;
      else if (ws >= 0) ball = ball + (ws - ball) * smooth((h - 0.002) / 0.012);
      if (open && wb >= 0) ball = ball + (wb - ball) * smooth((h + 0.009) / 0.008) * (1 - smooth((h - 0.001) / 0.004));
    }
    const calf = (1 - ball) * smooth((y + 0.004) / 0.045) * (1 - smooth((z - legFront) / 0.02));
    W[i * 3] = 1 - ball - calf; W[i * 3 + 1] = ball; W[i * 3 + 2] = calf;
  }
  // mirrored (right): the frame's x is negated, so the winding flips
  const I = Uint32Array.from(m.index);
  if (side === "r") for (let t = 0; t < I.length; t += 3) { const a = I[t + 1]!; I[t + 1] = I[t + 2]!; I[t + 2] = a; }
  // the bind deltas: the foot plantarflexed by the pitch about the ankle; the toes turned back about the posed ball
  const A = fit.pose.axis;
  const foot = rotateAbout(A, fit.pose.pitch, o);
  const b1 = rigidApply(foot, ball);
  const ballD = rigidMul(rotateAbout(A, -(fit.pose.pitch + fit.pose.toes), b1), foot);
  return { side, positions: P, normals: N, index: I, weights: W, delta: { foot, ball: ballD, calf: IDENTITY } };
}

/** Linear-blend skin the bound shoe with each bone's world motion relative to the shoe's bind pose
 *  (motion[bone] = G * inverse(G0) * inverse(delta[bone])). */
export function skinShoe(b: ShoeBind, motion: Readonly<Record<ShoeBone, Rigid>>): { positions: Float32Array; normals: Float32Array } {
  const n = b.positions.length / 3, P = new Float32Array(n * 3), N = new Float32Array(n * 3);
  const Ms = BONES.map((k) => motion[k]);
  for (let i = 0; i < n; i++) {
    const p: V3 = [b.positions[i * 3]!, b.positions[i * 3 + 1]!, b.positions[i * 3 + 2]!];
    const q: V3 = [b.normals[i * 3]!, b.normals[i * 3 + 1]!, b.normals[i * 3 + 2]!];
    let px = 0, py = 0, pz = 0, nx = 0, ny = 0, nz = 0;
    for (let k = 0; k < 3; k++) {
      const w = b.weights[i * 3 + k]!; if (w === 0) continue;
      const M = Ms[k]!, r = rigidApply(M, p);
      px += w * r[0]; py += w * r[1]; pz += w * r[2];
      nx += w * (M.R[0]! * q[0] + M.R[1]! * q[1] + M.R[2]! * q[2]);
      ny += w * (M.R[3]! * q[0] + M.R[4]! * q[1] + M.R[5]! * q[2]);
      nz += w * (M.R[6]! * q[0] + M.R[7]! * q[1] + M.R[8]! * q[2]);
    }
    const l = Math.sqrt(nx * nx + ny * ny + nz * nz) || 1;
    P[i * 3] = px; P[i * 3 + 1] = py; P[i * 3 + 2] = pz; N[i * 3] = nx / l; N[i * 3 + 1] = ny / l; N[i * 3 + 2] = nz / l;
  }
  return { positions: P, normals: N };
}
