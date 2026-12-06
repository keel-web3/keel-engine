// Footwear: closures on a closed shoe (SYSTEM.md 9.y, recipe.ts Closure). A strap is a flat leather strip laid over the
// shoe along one plane section of the last (rays from a centre inside the last, in the plane, onto its surface), lifted
// off the last by the shell under it (the upper, an overlay, the tongue's padding), so it lies ON the shoe:
//   strap     hook-and-loop: the strap is stitched to the medial side and closes onto a landing patch on the lateral side
//             (its rounded end over the patch);
//   buckle    the strap runs from the medial side through a metal frame on a short lateral tab, its tail past it;
//   maryjane  one buckled strap over the open instep, from the medial quarter's topline to the lateral one.
// On the laced programs the straps replace the laces and the eyelets (the tongue stays, under them); on the blockboot
// they cross the instep and wrap the ankle (its inside zip stays); on any other closed last they cross the instep.
import { dcos, dsin } from "@keel-engine/core/dmath";
import { add, cross, dot, len, resample, scl, smooth as smoothstep, sub, unit, type Last, type V3 } from "./last.ts";
import { SLOT, type Design } from "./design.ts";
import { MAT, type MeshBuilder } from "./mesh.ts";
import { sweep } from "./details.ts";

const PI = Math.PI;
/** the strap's thickness and its clearance over the leather shell (the upper 2.2 mm + an overlay) */
export const STRAP = { th: 0.0026, shell: 0.0036 } as const;

/** One plane: a centre inside the last and two in-plane axes (u at angle 0, v at angle pi/2). */
export interface StrapPlane { readonly c: V3; readonly u: V3; readonly v: V3 }

/** A strap's centre line on the shoe: the plane's section between angles a0 and a1, each hit lifted along the normal
 *  by `lift(point on the last)` plus half the strap's thickness. Misses (a ray past the last) are dropped. */
export function strapPath(last: Last, pl: StrapPlane, a0: number, a1: number, n: number, lift: (q: V3) => number): { path: V3[]; ups: V3[] } {
  const path: V3[] = [], ups: V3[] = [];
  for (let i = 0; i < n; i++) {
    const a = a0 + (a1 - a0) * i / (n - 1);
    const dir = unit(add(scl(pl.u, dcos(a)), scl(pl.v, dsin(a))));
    // the FIRST exit from the centre along the ray (a long ray's far end can sit inside the leg tube)
    let t = 0.002;
    while (t < 0.12 && last.f(pl.c[0] + dir[0] * t, pl.c[1] + dir[1] * t, pl.c[2] + dir[2] * t) < 0) t += 0.002;
    if (t >= 0.12) continue;
    const hit = last.rayHit(add(pl.c, scl(dir, t)), pl.c, 0);
    if (!hit) continue;
    // never below the footbed's edge: a strap ends on the upper above the sole
    const yMin = last.floor + last.bed(Math.max(last.z0, Math.min(last.z1, hit[2]))) + 0.006;
    if (hit[1] < yMin) continue;
    const nn = last.normal(hit);
    path.push(add(hit, scl(nn, lift(hit) + STRAP.th / 2))); ups.push(nn);
  }
  return { path, ups };
}

/** A flat leather strap along a centre line: its top face stitched 2 mm in from both long edges (the shader's seam
 *  rows), a lining underneath, square-cut side walls and ends. `w(k)` its width at sample k. */
export function strapMesh(mb: MeshBuilder, path: readonly V3[], ups: readonly V3[], w: (k: number) => number, th: number, slot: number, mat: number = MAT.leather): void {
  const n = path.length, J = 5;
  const top: number[][] = [], bot: number[][] = [], frames: { B: V3; N: V3; p: V3; hw: number }[] = [];
  let along = 0;
  for (let k = 0; k < n; k++) {
    const p = path[k]!;
    if (k > 0) along += len(sub(p, path[k - 1]!));
    const T = unit(sub(path[Math.min(n - 1, k + 1)]!, path[Math.max(0, k - 1)]!));
    let N = sub(ups[k]!, scl(T, dot(ups[k]!, T)));
    N = len(N) > 1e-9 ? unit(N) : unit(cross(T, [1, 0, 0]));
    const B = cross(T, N), hw = w(k) / 2;
    const rt: number[] = [], rb: number[] = [];
    for (let j = 0; j < J; j++) {
      const s = (j / (J - 1) * 2 - 1) * hw, e = (hw - Math.abs(s)) * 1000;
      // (the top face's normal rolls off at the long edges: a skived, rounded edge)
      const nn = unit(add(N, scl(B, (s / hw) * (Math.abs(s) / hw) * 0.5)));
      rt.push(mb.v(add(p, add(scl(B, s), scl(N, th / 2))), nn, mat, slot, [along, s], [e, along * 1000, 1, 1]));
    }
    for (const sg of [1, -1]) rb.push(mb.v(add(p, add(scl(B, sg * hw), scl(N, -th / 2))), scl(N, -1), MAT.lining, SLOT.lining, [along, sg * hw]));
    top.push(rt); bot.push(rb); frames.push({ B, N, p, hw });
  }
  for (let k = 0; k < n - 1; k++) {
    for (let j = 0; j < J - 1; j++) mb.quad(top[k]![j]!, top[k]![j + 1]!, top[k + 1]![j + 1]!, top[k + 1]![j]!);
    mb.quad(bot[k]![0]!, bot[k + 1]![0]!, bot[k + 1]![1]!, bot[k]![1]!);
  }
  // side walls (their own vertices, facing out of the strap's long edges)
  for (const [sg, jt, jb] of [[1, J - 1, 0], [-1, 0, 1]] as const) {
    const ring = frames.map((f, k) => [
      mb.v(mb.pos(top[k]![jt]!), scl(f.B, sg), mat, slot, [0, 0], [0.4, 0, 0, 1]),
      mb.v(mb.pos(bot[k]![jb]!), scl(f.B, sg), mat, slot, [0, 0], [0.4, 0, 0, 1]),
    ]);
    for (let k = 0; k < n - 1; k++) {
      if (sg > 0) mb.quad(ring[k]![0]!, ring[k]![1]!, ring[k + 1]![1]!, ring[k + 1]![0]!);
      else mb.quad(ring[k]![0]!, ring[k + 1]![0]!, ring[k + 1]![1]!, ring[k]![1]!);
    }
  }
  // the ends
  for (const k of [0, n - 1]) {
    const T = unit(sub(path[k === 0 ? 0 : n - 1]!, path[k === 0 ? 1 : n - 2]!));
    const ids = [...top[k]!.map((id) => mb.pos(id)), mb.pos(bot[k]![1]!), mb.pos(bot[k]![0]!)].map((q) => mb.v(q, T, mat, slot, [0, 0], [0.4, 0, 0, 1]));
    for (let j = 1; j < ids.length - 1; j++) { if (k === 0) mb.tri(ids[0]!, ids[j + 1]!, ids[j]!); else mb.tri(ids[0]!, ids[j]!, ids[j + 1]!); }
  }
}

/** A metal buckle frame (rectangular, its prong across) lying on the surface at p (normal n), the strap along `along`. */
export function buckleFrame(mb: MeshBuilder, p: V3, n: V3, along: V3, w: number): void {
  const a = unit(sub(along, scl(n, dot(along, n)))), b = cross(n, a), c = add(p, scl(n, 0.0012));
  const hw = w / 2 + 0.0017, hh = 0.0048;
  const corners = [[1, 1], [-1, 1], [-1, -1], [1, -1], [1, 1]].map(([s, t]) => add(c, add(scl(a, s! * hh), scl(b, t! * hw))));
  const path = resample(corners, 17);
  sweep(mb, path, path.map(() => n), () => 0.0021, () => 0.0018, MAT.metal, SLOT.metal, true);
  // the prong, from the frame's back bar across to its front bar, over the strap
  sweep(mb, [add(c, scl(a, -hh)), add(add(c, scl(a, hh * 0.85)), scl(n, 0.0006))], [n, n], () => 0.0012, () => 0.0012, MAT.metal, SLOT.metal, true);
}

/** Lay one closing strap along `path` (from its medial anchor to its lateral end) and close it by `kind`. */
function closeStrap(mb: MeshBuilder, P: { path: V3[]; ups: V3[] }, w: number, kind: "strap" | "buckle"): void {
  const n = P.path.length;
  if (n < 4) return;
  const N = Math.max(10, Math.round(40 * mb.res.along));
  // (resample the path and its normals together, by arc length)
  const R = resample(P.path, N), U: V3[] = R.map((p) => { let best = 0, bd = Infinity; P.path.forEach((q, k) => { const d = len(sub(p, q)); if (d < bd) { bd = d; best = k; } }); return P.ups[best]!; });
  if (kind === "buckle") {
    // the frame sits 70 % of the way round toward the lateral end; the tail past it rides one strap higher
    const kb = Math.round((N - 1) * 0.72);
    const path = R.map((p, k) => (k > kb ? add(p, scl(U[k]!, STRAP.th * 0.9)) : p));
    strapMesh(mb, path, U, (k) => (k === N - 1 ? w * 0.82 : w), STRAP.th, SLOT.accent);
    const along = unit(sub(R[Math.min(N - 1, kb + 1)]!, R[Math.max(0, kb - 1)]!));
    buckleFrame(mb, add(R[kb]!, scl(U[kb]!, STRAP.th * 0.6)), U[kb]!, along, w);
    return;
  }
  // hook-and-loop: a landing patch under the strap's last third, the strap's end rounded over it
  const k0 = Math.round((N - 1) * 0.62);
  const patch = R.slice(k0 - 1).map((p, k) => add(p, scl(U[k0 - 1 + k]!, -STRAP.th * 0.75)));
  const PU = U.slice(k0 - 1);
  sweep(mb, patch, PU, () => w + 0.003, () => 0.0009, MAT.textile, SLOT.overlay, false);
  const end = (k: number) => { const u = (k - (N - 4)) / 3; return u > 0 ? w * Math.sqrt(Math.max(0.15, 1 - u * u)) : w; };
  strapMesh(mb, R.map((p, k) => add(p, scl(U[k]!, 0.0006))), U, end, STRAP.th, SLOT.accent);
}

/** The closure's parts for a closed shoe (buildDetails calls it after the program's own details). `tongueOff`: the
 *  laced programs' tongue height over the last at a point (the straps ride over it); `eyes`: their eyelet columns
 *  (lateral, medial), throat -> top, which place the straps up the opening. */
export function buildClosure(last: Last, d: Design, mb: MeshBuilder, tongueOff?: (p: V3) => number, eyes?: { c: V3; n: V3 }[][]): void {
  const g = last.g, kind = g.closure;
  if (!kind || kind === "lace") return;
  const F = last.foot, L = F.length, zAt = (t: number) => -F.back + t * L;
  const shell = (q: V3) => Math.max(STRAP.shell, tongueOff ? tongueOff(q) + 0.0008 : 0);
  const AN = Math.max(12, Math.round(56 * mb.res.along));
  const centreAt = (z: number, h: number): V3 => { const [xl, xm] = last.edges(z); return [(xl + xm) / 2, last.floor + last.bed(z) + h, z]; };
  /** across the instep at z: a plane tilted by tau (its top leaning forward over the toes for tau > 0) */
  const across = (z: number, tau: number, h = 0.012): StrapPlane => ({ c: centreAt(z, h), u: [1, 0, 0], v: [0, dcos(tau), dsin(tau)] });
  if (kind === "maryjane") {
    // one strap over the open instep, from the medial topline (angle pi + .2) to the lateral (-.2), the buckle outside
    // (the plane stands on the instep's normal, tilted forward: a back-leaning plane runs up into the leg tube)
    const z = zAt(0.47), w = 0.0125 * (L / 0.25);
    // (over the open instep it lies on the foot; where it crosses the quarters, on the leather)
    const yTop = d.collarY(1.6);
    const P = strapPath(last, across(z, 0.5), PI + 0.18, -0.12, AN, (q) => 0.001 + (STRAP.shell - 0.001) * smoothstep((yTop + 0.002 - q[1]) / 0.004));
    // (traced medial -> lateral: the buckle on the lateral end)
    closeStrap(mb, P, w, "buckle");
    return;
  }
  if (eyes && eyes[0]!.length > 1 && tongueOff) {
    // laced lasts: straps up the opening at evenly spaced eyelet stations (2 on a low shoe, 3 up a boot's shaft)
    const boot = g.shaft > 0.02, K = boot ? 3 : 2, M = eyes[0]!.length;
    for (let k = 0; k < K; k++) {
      const t = (k + 0.5) / K * (M - 1), j = Math.min(M - 2, Math.floor(t)), f = t - j;
      const lat = add(scl(eyes[0]![j]!.c, 1 - f), scl(eyes[0]![j + 1]!.c, f)), med = add(scl(eyes[1]![j]!.c, 1 - f), scl(eyes[1]![j + 1]!.c, f));
      const nm = unit(add(eyes[0]![j]!.n, eyes[1]![j]!.n)), mid = scl(add(lat, med), 0.5);
      const u = unit(sub(lat, med)), v = unit(sub(nm, scl(u, dot(nm, u))));
      const pl: StrapPlane = { c: sub(mid, scl(v, boot ? 0.034 : 0.03)), u, v };
      const w = (boot ? 0.017 : 0.02) * (L / 0.25);
      closeStrap(mb, strapPath(last, pl, PI + 0.55, -0.5, AN, shell), w, kind);
    }
    return;
  }
  // slip-on lasts: one strap across the instep; a boot's shaft also gets one round the ankle
  const w = 0.016 * (L / 0.25);
  closeStrap(mb, strapPath(last, across(zAt(0.56), 0.5), PI + 0.5, -0.5, AN, shell), w, kind);
  if (g.shaft > 0.03) {
    const y = d.collarY(PI / 2) - 0.022, [cx, cz] = last.leg(y);
    // round the ankle from the lateral side (angle 0) through the front, the medial side and the back, to the buckle
    const pl: StrapPlane = { c: [cx, y, cz], u: [1, 0, 0], v: [0, 0, 1] };
    const P = strapPath(last, pl, 0.35, 2 * PI - 0.1, Math.max(AN, Math.round(80 * mb.res.along)), () => STRAP.shell);
    closeStrap(mb, P, w * 0.85, kind);
  }
}
