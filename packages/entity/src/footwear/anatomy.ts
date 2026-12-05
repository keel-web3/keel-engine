// Footwear: the adapter for a skinned body with foot and ball bones (the parametric body's body.foot(side) data and
// the rest vertices its foot, ball and calf bones carry). It stands the foot in a shoe the way a foot stands in one:
// the heel height is a FOOT POSE (the foot bone plantarflexed about its ankle until the heel sits on the heel seat
// and the ball on the forefoot stack, the ball bone turned back so the toes lie flat on the footbed), never a
// stretched mesh. Then it measures that posed foot into a FootSpec in the shoe's ankle frame, with the measured
// profile so the last never cuts inside the foot.
//
// The host applies the same pose to its rig: foot bone global = rotation about `pose.axis` by `pose.pitch`, ball bone
// global = its rest rotation (toes flat); the shoe's frame is `frame` (a LEFT shoe; the right foot's shoe is the left
// built for the mirrored measurements and drawn with x negated, so its winding flips).
import { footbed, smooth as smoothstep, type V3 } from "./last.ts";
import type { FootProfile, FootSpec } from "./foot.ts";
import type { ShoeGeometry } from "./recipe.ts";
import { dcos, dsin, datan2 } from "@keel-engine/core/dmath";

export interface AnatomyFootInput {
  readonly side: "l" | "r";
  /** rest landmarks, world (+y up, soles on y = 0): the ankle (foot bone head) and the ball (ball bone head) */
  readonly ankle: V3;
  readonly ball: V3;
  /** rest vertices (world, xyz) of the foot and ball bones; `toe[i]` 1 where vertex i rides the ball bone */
  readonly footVerts: ArrayLike<number>;
  readonly toe: ArrayLike<number>;
  /** rest vertices of the lower leg (the calf bone), for the collar's section above the ankle */
  readonly legVerts: ArrayLike<number>;
  /** optional: the cleft between the first and second toes at rest (world; barefoot.ts footToeGap): it rides the toes */
  readonly toeGap?: { readonly base: readonly number[]; readonly top: readonly number[] };
}

export interface ShoeFrame {
  /** world origin (the ankle) and axes of the shoe's ankle frame: x the foot's lateral side, y up, z toward the toes */
  readonly origin: V3; readonly x: V3; readonly y: V3; readonly z: V3;
}

export interface AnatomyFit {
  readonly spec: FootSpec;
  /** the foot pose for this shoe: plantarflexion (rad) about `axis` (world; cross(up, foot axis)) at the ankle */
  readonly pose: { readonly pitch: number; readonly toes: number; readonly axis: V3 };
  readonly frame: ShoeFrame;
  /** the posed foot's vertices in the shoe frame (for the fit check) */
  readonly posed: Float64Array;
  /** world -> shoe frame */
  toShoe(p: V3): V3;
}

const unit = (a: V3): V3 => { const l = Math.sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]); return [a[0] / l, a[1] / l, a[2] / l]; };

/** Stand the anatomy foot in a shoe of geometry `g` and measure it. */
export function fitAnatomyFoot(f: AnatomyFootInput, g: ShoeGeometry): AnatomyFit {
  const o = f.ankle;
  const ax = unit([f.ball[0] - o[0], 0, f.ball[2] - o[2]]);
  const A: V3 = [ax[2], 0, -ax[0]];                       // cross(up, ax): the body's left across this foot
  const sx = f.side === "l" ? 1 : -1;                      // the shoe's lateral x
  const X: V3 = [A[0] * sx, 0, A[2] * sx], Y: V3 = [0, 1, 0];
  // rest vertices in the A-frame (a across, y up, z along), the ankle at the origin
  const rest = (V: ArrayLike<number>) => {
    const n = V.length / 3, out = new Float64Array(n * 3);
    for (let i = 0; i < n; i++) {
      const px = V[i * 3]! - o[0], py = V[i * 3 + 1]! - o[1], pz = V[i * 3 + 2]! - o[2];
      out[i * 3] = px * A[0] + pz * A[2]; out[i * 3 + 1] = py; out[i * 3 + 2] = px * ax[0] + pz * ax[2];
    }
    return out;
  };
  const F = rest(f.footVerts), Lg = rest(f.legVerts), nF = F.length / 3;
  const bA: V3 = [(f.ball[0] - o[0]) * A[0] + (f.ball[2] - o[2]) * A[2], f.ball[1] - o[1], (f.ball[0] - o[0]) * ax[0] + (f.ball[2] - o[2]) * ax[2]];
  // the pose: rotate about the across axis by th (toes down), the toes back by -th about the posed ball joint
  let tu = 0;
  const pose = (th: number): Float64Array => {
    const c = dcos(th), s = dsin(th), out = new Float64Array(nF * 3);
    // the toes come back by the pitch and up by the footbed's toe spring (tu)
    const ct = dcos(th + tu), st = dsin(th + tu);
    const by = bA[1] * c - bA[2] * s, bz = bA[1] * s + bA[2] * c;
    for (let i = 0; i < nF; i++) {
      const a = F[i * 3]!, y = F[i * 3 + 1]!, z = F[i * 3 + 2]!;
      let py = y * c - z * s, pz = y * s + z * c;
      if (f.toe[i]! > 0.5) {
        // toes: undo the pitch about the posed ball joint (they stay flat on the footbed)
        const ry = py - by, rz = pz - bz;
        py = by + ry * ct + rz * st; pz = bz - ry * st + rz * ct;
      }
      out[i * 3] = a * sx; out[i * 3 + 1] = py; out[i * 3 + 2] = pz;
    }
    return out;
  };
  /** one rest point riding the toes (world) -> the final stance (shoe frame), as pose() moves the toe vertices */
  const poseRest = (q: readonly number[]): V3 => {
    const px = q[0]! - o[0], py0 = q[1]! - o[1], pz0 = q[2]! - o[2];
    const a = px * A[0] + pz0 * A[2], y = py0, z = px * ax[0] + pz0 * ax[2];
    const c = dcos(th), s = dsin(th), ct = dcos(th + tu), st = dsin(th + tu);
    const by = bA[1] * c - bA[2] * s, bz = bA[1] * s + bA[2] * c;
    const py = y * c - z * s, pz = y * s + z * c, ry = py - by, rz = pz - bz;
    return [a * sx, by + ry * ct + rz * st, bz - ry * st + rz * ct];
  };
  const ballZ = (th: number) => bA[1] * dsin(th) + bA[2] * dcos(th);
  // plantar heights under the heel and the ball, and the foot's z range
  const measure = (P: Float64Array, th: number) => {
    let zmin = Infinity, zmax = -Infinity;
    for (let i = 0; i < nF; i++) { const z = P[i * 3 + 2]!; if (z < zmin) zmin = z; if (z > zmax) zmax = z; }
    const zb = ballZ(th);
    let yh = Infinity, yb = Infinity, zh = zmin;
    for (let i = 0; i < nF; i++) {
      const y = P[i * 3 + 1]!, z = P[i * 3 + 2]!;
      if (z < zmin + 0.05 && y < yh) { yh = y; zh = z; }
      if (Math.abs(z - zb) < 0.012 && y < yb) yb = y;
    }
    return { zmin, zmax, zb, yh, zh, yb };
  };
  // the stance: iterate pitch <-> footbed (the footbed's heel seat and ball depend on the posed foot's own length)
  const stack = Math.max(g.heel, g.sole) - g.sole;
  let th = 0, P = pose(0), m = measure(P, 0);
  for (let round = 0; round < 3; round++) {
    const L = m.zmax - m.zmin, back = -m.zmin;
    const { bed } = footbed({ length: L, back, ankle: 0, ballWidth: 0, heelWidth: 0, instep: 0, leg: { rx: 0, rz: 0 } }, g);
    const want = bed(m.zh) - bed(m.zb);
    // bisection on the heel's rise over the ball (monotonic in th for a plantarflexing foot)
    let lo = -0.05, hi = 0.7;
    for (let k = 0; k < 40; k++) {
      const mid = (lo + hi) / 2, mm = measure(pose(mid), mid);
      if (mm.yh - mm.yb < want) lo = mid; else hi = mid;
    }
    th = (lo + hi) / 2;
    // the toes follow the footbed's spring from the ball to the tip
    tu = datan2(bed(m.zmax) - bed(m.zb), Math.max(0.02, m.zmax - m.zb)) * 0.9;
    P = pose(th); m = measure(P, th);
    void stack;
  }
  // the shoe frame's floor: the ball on the forefoot stack
  const L = m.zmax - m.zmin, back = -m.zmin;
  const fb0 = footbed({ length: L, back, ankle: 0, ballWidth: 0, heelWidth: 0, instep: 0, leg: { rx: 0, rz: 0 } }, g);
  const floor = m.yb - fb0.bed(m.zb);
  // widths and centres (below the malleoli), the profile, the leg section
  const band = (z0: number, z1: number) => {
    let lo = Infinity, hi = -Infinity;
    for (let i = 0; i < nF; i++) { const y = P[i * 3 + 1]!, z = P[i * 3 + 2]!; if (z >= z0 && z <= z1 && y < -0.015) { const x = P[i * 3]!; if (x < lo) lo = x; if (x > hi) hi = x; } }
    return [lo, hi] as const;
  };
  const [bl, bh] = band(m.zb - 0.012, m.zb + 0.012), [hl, hh] = band(m.zmin + 0.01, m.zmin + 0.04);
  // the leg a little above the ankle: its section's half-axes and centre (the shoe's x, z)
  let lx0 = Infinity, lx1 = -Infinity, lz0 = Infinity, lz1 = -Infinity;
  for (let i = 0; i < Lg.length / 3; i++) {
    const y = Lg[i * 3 + 1]!; if (y < 0.012 || y > 0.03) continue;
    const x = Lg[i * 3]! * sx, z = Lg[i * 3 + 2]!;
    if (x < lx0) lx0 = x; if (x > lx1) lx1 = x; if (z < lz0) lz0 = z; if (z > lz1) lz1 = z;
  }
  const legFrontZ = Number.isFinite(lz1) ? lz1 : 0.03;
  const S = 30, prof = { z: [] as number[], lat: [] as number[], med: [] as number[], top: [] as number[] };
  for (let k = 0; k <= S; k++) {
    const z = m.zmin + (m.zmax - m.zmin) * k / S, w = (m.zmax - m.zmin) / S;
    let lat = -Infinity, med = -Infinity, top = -Infinity;
    // the top is measured below the ankle behind the leg's front and up to it ahead (the instep), blended
    const cap = -0.03 + 0.024 * smoothstep((z - (legFrontZ - 0.015)) / 0.035);
    for (let i = 0; i < nF; i++) {
      const y = P[i * 3 + 1]!, zz = P[i * 3 + 2]!;
      if (Math.abs(zz - z) > w || y > cap) continue;
      const x = P[i * 3]!;
      if (x > lat) lat = x; if (-x > med) med = -x; if (y > top) top = y;
    }
    prof.z.push(z);
    prof.lat.push(Number.isFinite(lat) ? lat : 0); prof.med.push(Number.isFinite(med) ? med : 0);
    prof.top.push(Number.isFinite(top) ? Math.max(0, top - (floor + fb0.bed(z))) : 0);
  }
  // the cage is coarse: smooth the profile over neighbouring stations (3 taps, keeping the larger of raw and smooth)
  for (const col of [prof.lat, prof.med, prof.top]) {
    const src = [...col];
    for (let i = 1; i < src.length - 1; i++) col[i] = Math.max(src[i]!, (src[i - 1]! + 2 * src[i]! + src[i + 1]!) / 4);
    const s2 = [...col];
    for (let i = 1; i < s2.length - 1; i++) col[i] = (s2[i - 1]! + 2 * s2[i]! + s2[i + 1]!) / 4 + 0.0004;
  }
  const leg = Number.isFinite(lx0) ? { rx: (lx1 - lx0) / 2, rz: (lz1 - lz0) / 2, x: (lx0 + lx1) / 2, z: (lz0 + lz1) / 2 } : { rx: 0.034, rz: 0.043 };
  // sections of the ankle and leg by height (the foot's rear part and the calf together): the last's leg tube
  const zCut = (Number.isFinite(lz1) ? lz1 : 0.04) + 0.025;
  const legS = { y: [] as number[], x0: [] as number[], x1: [] as number[], z0: [] as number[], z1: [] as number[], bx0: [] as number[], bx1: [] as number[] };
  for (let y = -0.052; y <= 0.12; y += 0.005) {
    const zc = zCut - 0.019 + 0.03 * smoothstep((y + 0.06) / 0.035);
    let a0 = Infinity, a1 = -Infinity, c0 = Infinity, c1 = -Infinity;
    const take = (x: number, yy: number, z: number) => { if (Math.abs(yy - y) > (y > 0.03 ? 0.01 : 0.005) || z > zc) return; if (x < a0) a0 = x; if (x > a1) a1 = x; if (z < c0) c0 = z; if (z > c1) c1 = z; };
    for (let i = 0; i < nF; i++) take(P[i * 3]!, P[i * 3 + 1]!, P[i * 3 + 2]!);
    for (let i = 0; i < Lg.length / 3; i++) take(Lg[i * 3]! * sx, Lg[i * 3 + 1]!, Lg[i * 3 + 2]!);
    if (!Number.isFinite(a0)) continue;
    // the rear half's lateral extents
    const zm = (c0 + c1) / 2;
    let r0 = Infinity, r1 = -Infinity;
    const takeR = (x: number, yy: number, z: number) => { if (Math.abs(yy - y) > (y > 0.03 ? 0.01 : 0.005) || z > zm) return; if (x < r0) r0 = x; if (x > r1) r1 = x; };
    for (let i = 0; i < nF; i++) takeR(P[i * 3]!, P[i * 3 + 1]!, P[i * 3 + 2]!);
    for (let i = 0; i < Lg.length / 3; i++) takeR(Lg[i * 3]! * sx, Lg[i * 3 + 1]!, Lg[i * 3 + 2]!);
    legS.y.push(y); legS.x0.push(a0); legS.x1.push(a1); legS.z0.push(c0); legS.z1.push(c1);
    legS.bx0.push(Number.isFinite(r0) ? r0 : a0); legS.bx1.push(Number.isFinite(r1) ? r1 : a1);
  }
  // the cage rings are sparse up the shin: smooth the extents over neighbouring heights (5 taps)
  for (const col of [legS.x0, legS.x1, legS.z0, legS.z1, legS.bx0, legS.bx1]) {
    const src = [...col];
    for (let i = 0; i < src.length; i++) { let a = 0, w = 0; for (let k = -2; k <= 2; k++) { const j = i + k; if (j < 0 || j >= src.length) continue; const wk = 3 - Math.abs(k); a += src[j]! * wk; w += wk; } col[i] = a / w; }
  }
  // the instep figure (dorsum over the bed at ~a third of the last) for the design rules that read it
  const tI = m.zmin + 0.36 * L;
  let instep = 0; for (let k = 0; k <= S; k++) if (Math.abs(prof.z[k]! - tI) <= L / S) instep = Math.max(instep, prof.top[k]!);
  const ankle = -floor - fb0.lift;
  const spec: FootSpec = {
    length: L, back, ankle, ballWidth: bh - bl, heelWidth: hh - hl, instep: Math.max(0.04, instep / 0.97 - 0.002), leg,
    centre: { heel: (hl + hh) / 2, ball: (bl + bh) / 2 },
    profile: { ...prof, ...(legS.y.length > 2 ? { leg: legS } : {}) } as FootProfile,
    hull: P,
    ...(f.toeGap ? { toeGap: { base: poseRest(f.toeGap.base), top: poseRest(f.toeGap.top) } } : {}),
  };
  const frame: ShoeFrame = { origin: [o[0], o[1], o[2]], x: X, y: Y, z: ax };
  const toShoe = (p: V3): V3 => { const d: V3 = [p[0] - o[0], p[1] - o[1], p[2] - o[2]]; return [d[0] * X[0] + d[2] * X[2], d[1], d[0] * ax[0] + d[2] * ax[2]]; };
  return { spec, pose: { pitch: th, toes: tu, axis: A }, frame, posed: P, toShoe };
}

/** How the posed foot sits in the last: the foot's points outside the last's surface (m). */
export function footClearance(last: { f(x: number, y: number, z: number): number; floor: number }, posed: Float64Array, belowY = 0.02): { outside: number; worst: number; p95: number; n: number } {
  const d: number[] = [];
  for (let i = 0; i < posed.length / 3; i++) {
    const x = posed[i * 3]!, y = posed[i * 3 + 1]!, z = posed[i * 3 + 2]!;
    if (y > belowY) continue;
    d.push(last.f(x, y, z));
  }
  d.sort((a, b) => a - b);
  const out = d.filter((v) => v > 0).length;
  return { outside: out, worst: d.length ? d[d.length - 1]! : 0, p95: d.length ? d[Math.floor(d.length * 0.95)]! : 0, n: d.length };
}
