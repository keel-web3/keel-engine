// The closed-interior poke-through check: does any covered foot point come out through the shoe, in a pose?
// The shoe's closed interior is the upper's outer face and, under the foot, the bottom it is lasted onto (the footbed).
// A point is flagged when the median signed distance to its six nearest surface vertices says it is on the outside
// (through the outer face = on its normal side; through the footbed = under it). A flagged point gets a second opinion
// against the closed shoe: on the cavity side of its nearest lining = in the toe box (the six nearest saw outer faces
// across the air); on the nearest footbed face, or inside the shoe's solids by ray parity (the sole, the leather) = into
// the footbed, hidden in the sole; otherwise it is THROUGH.
import type { BuiltShoe } from "./build.ts";
import { MAT } from "./mesh.ts";

export interface PokeResult {
  /** foot points the shoe covers (inside the last standing, 5 mm under the topline above them) */
  readonly covered: number;
  /** points through the shoe, and the worst of them (m; 0 when none) */
  readonly through: number; readonly worst: number;
  /** flagged by the nearest-face test but in the toe box's air (lining side) */
  readonly cavity: number;
  /** pressed into the footbed / inside the sole, and how far (m) */
  readonly intoBed: number; readonly bedWorst: number;
}

const RAYS = [[0, -1, 0], [0.97, 0.1, 0.2], [-0.95, 0.15, -0.25], [0.1, -0.3, 0.95], [-0.2, 0.2, -0.96]].map((d) => {
  const l = Math.hypot(d[0]!, d[1]!, d[2]!); return [d[0]! / l, d[1]! / l, d[2]! / l] as const;
});

/** Ray parity against the whole shoe (its shells are closed): odd on most of five rays = inside a solid of the shoe. */
function insideSolid(P: ArrayLike<number>, I: ArrayLike<number>, o: readonly number[]): boolean {
  let votes = 0;
  for (const d of RAYS) {
    let hits = 0;
    for (let t = 0; t < I.length; t += 3) {
      const a = I[t]! * 3, b = I[t + 1]! * 3, c = I[t + 2]! * 3;
      const e1x = P[b]! - P[a]!, e1y = P[b + 1]! - P[a + 1]!, e1z = P[b + 2]! - P[a + 2]!;
      const e2x = P[c]! - P[a]!, e2y = P[c + 1]! - P[a + 1]!, e2z = P[c + 2]! - P[a + 2]!;
      const px = d[1] * e2z - d[2] * e2y, py = d[2] * e2x - d[0] * e2z, pz = d[0] * e2y - d[1] * e2x, det = e1x * px + e1y * py + e1z * pz;
      if (Math.abs(det) < 1e-14) continue;
      const inv = 1 / det, tx = o[0]! - P[a]!, ty = o[1]! - P[a + 1]!, tz = o[2]! - P[a + 2]!, u = (tx * px + ty * py + tz * pz) * inv;
      if (u < 0 || u > 1) continue;
      const qx = ty * e1z - tz * e1y, qy = tz * e1x - tx * e1z, qz = tx * e1y - ty * e1x, v = (d[0] * qx + d[1] * qy + d[2] * qz) * inv;
      if (v < 0 || u + v > 1) continue;
      if ((e2x * qx + e2y * qy + e2z * qz) * inv > 0) hits++;
    }
    if (hits & 1) votes++;
  }
  return votes >= 3;
}

/**
 * Check a posed foot against the posed shoe.
 * @param shoe     the built shoe (its mesh and last in the standing shoe frame)
 * @param skinned  the shoe in the pose (skinShoe), same vertex order as shoe.mesh
 * @param footPose the foot's points in the pose (world, xyz triples)
 * @param footStand the same points standing in the shoe frame (AnatomyFit.posed), to decide which the shoe covers
 */
export function footPokeThrough(shoe: Pick<BuiltShoe, "mesh" | "stance" | "last">, skinned: { readonly positions: ArrayLike<number>; readonly normals: ArrayLike<number> },
  footPose: ArrayLike<number>, footStand: ArrayLike<number>): PokeResult {
  const sm = shoe.mesh, st = shoe.stance, nv = sm.positions.length / 3, P = skinned.positions, N = skinned.normals;
  // the footbed: upper vertices under the foot (below the bare-foot stance height) facing up into the shoe
  const bed = new Uint8Array(nv);
  for (let i = 0; i < nv; i++) if (sm.psd[i * 8]! > -90 && sm.normals[i * 3 + 1]! > 0.5 && sm.positions[i * 3 + 1]! < st.floor + st.lift + 0.002) bed[i] = 1;
  // the surface the six-nearest test reads: the upper (its outer face and the footbed), not its lining
  const cell = 0.006, grid = new Map<string, number[]>();
  for (let i = 0; i < nv; i++) {
    if (sm.mat[i] === MAT.lining || sm.psd[i * 8]! < -90) continue;
    const k = `${Math.floor(P[i * 3]! / cell)},${Math.floor(P[i * 3 + 1]! / cell)},${Math.floor(P[i * 3 + 2]! / cell)}`;
    (grid.get(k) ?? grid.set(k, []).get(k)!).push(i);
  }
  // below the collar: under the topline point nearest in plan (the throat dips low, the heel stands high)
  const collarAt = (x: number, z: number) => { let best = Infinity, y = 0; for (const c of st.collar) { const d = (c[0] - x) ** 2 + (c[2] - z) ** 2; if (d < best) { best = d; y = c[1]; } } return y; };
  let covered = 0, through = 0, worst = 0, cavity = 0, intoBed = 0, bedWorst = 0;
  for (let f = 0; f < footStand.length / 3; f++) {
    const sx = footStand[f * 3]!, sy = footStand[f * 3 + 1]!, sz = footStand[f * 3 + 2]!;
    if (shoe.last.f(sx, sy, sz) > -0.0005 || sy > collarAt(sx, sz) - 0.005) continue;
    covered++;
    const p = [footPose[f * 3]!, footPose[f * 3 + 1]!, footPose[f * 3 + 2]!];
    const c = p.map((v) => Math.floor(v / cell));
    const cand: [number, number][] = [];
    for (let a = -1; a <= 1; a++) for (let b = -1; b <= 1; b++) for (let e = -1; e <= 1; e++) for (const i of grid.get(`${c[0]! + a},${c[1]! + b},${c[2]! + e}`) ?? []) {
      cand.push([(P[i * 3]! - p[0]!) ** 2 + (P[i * 3 + 1]! - p[1]!) ** 2 + (P[i * 3 + 2]! - p[2]!) ** 2, i]);
    }
    if (cand.length < 6) continue;
    cand.sort((u, v) => u[0] - v[0]);
    const sds = cand.slice(0, 6).map(([, i]) => {
      const d = (p[0]! - P[i * 3]!) * N[i * 3]! + (p[1]! - P[i * 3 + 1]!) * N[i * 3 + 1]! + (p[2]! - P[i * 3 + 2]!) * N[i * 3 + 2]!;
      return bed[i] ? -d : d;
    }).sort((u, v) => u - v);
    const sd = (sds[2]! + sds[3]!) / 2;
    if (sd <= 0.0005) continue;
    // the second opinion, against the closed shoe
    let nd = Infinity, nm = -1;
    for (let i = 0; i < nv; i++) { const dd = (P[i * 3]! - p[0]!) ** 2 + (P[i * 3 + 1]! - p[1]!) ** 2 + (P[i * 3 + 2]! - p[2]!) ** 2; if (dd < nd) { nd = dd; nm = i; } }
    const side = (p[0]! - P[nm * 3]!) * N[nm * 3]! + (p[1]! - P[nm * 3 + 1]!) * N[nm * 3 + 1]! + (p[2]! - P[nm * 3 + 2]!) * N[nm * 3 + 2]!;
    if (sm.mat[nm] === MAT.lining && side > 0) { cavity++; continue; }
    if (bed[nm] || insideSolid(P, sm.index, p)) { intoBed++; bedWorst = Math.max(bedWorst, sd); continue; }
    through++; worst = Math.max(worst, sd);
  }
  return { covered, through, worst, cavity, intoBed, bedWorst };
}

export interface OpenCheckResult {
  /** strap vertices tested (the upper's: straps, bands, rings; their ends tucked into the footbed are skipped) */
  readonly straps: number;
  /** strap vertices inside the visible foot (deeper than `tol`) and the deepest (m) */
  readonly inside: number; readonly worst: number;
  /** plantar foot points over the footbed, those sunk into it deeper than `tol`, the deepest (m) */
  readonly sole: number; readonly sink: number; readonly sinkWorst: number;
}

/** The open-shoe check (sandals, slides, mules): the straps against the visible foot, and the foot's sole against the
 *  footbed, in a pose. The foot is its skin (positions, normals: a strap point behind the median of its six nearest
 *  skin vertices' tangent planes is inside the foot) and a plantar mask (the points that stand on the bed). The shoe is
 *  given at rest (to tell the tucked strap ends and the bed's top) and skinned into the same pose as the foot.
 *  Distances in m; `tol` the contact allowance (a strap presses the skin that much; default 1.5 mm). */
export function openFootCheck(
  shoe: Pick<BuiltShoe, "mesh" | "last">, skinned: { positions: ArrayLike<number>; normals: ArrayLike<number> },
  foot: { positions: ArrayLike<number>; normals: ArrayLike<number>; plantar?: ArrayLike<number> }, tol = 0.0015,
  /** shoe vertices not to test against this foot (e.g. over a cleft a stand-in foot does not have) */
  skip?: (i: number) => boolean,
): OpenCheckResult {
  const { mesh, last } = shoe, fp = foot.positions, fn = foot.normals, nf = fp.length / 3, cell = 0.004;
  const grid = new Map<string, number[]>();
  const key = (x: number, y: number, z: number) => `${Math.floor(x / cell)},${Math.floor(y / cell)},${Math.floor(z / cell)}`;
  for (let i = 0; i < nf; i++) { const k = key(fp[i * 3]!, fp[i * 3 + 1]!, fp[i * 3 + 2]!); (grid.get(k) ?? grid.set(k, []).get(k)!).push(i); }
  const sdFoot = (x: number, y: number, z: number): number | null => {
    const cx = Math.floor(x / cell), cy = Math.floor(y / cell), cz = Math.floor(z / cell), near: [number, number][] = [];
    for (let a = -1; a <= 1; a++) for (let b = -1; b <= 1; b++) for (let c = -1; c <= 1; c++) for (const i of grid.get(`${cx + a},${cy + b},${cz + c}`) ?? []) {
      const dx = fp[i * 3]! - x, dy = fp[i * 3 + 1]! - y, dz = fp[i * 3 + 2]! - z; near.push([dx * dx + dy * dy + dz * dz, i]);
    }
    if (!near.length) return null;
    near.sort((p, q) => p[0] - q[0]);
    const ds = near.slice(0, 6).map(([, i]) => (x - fp[i * 3]!) * fn[i * 3]! + (y - fp[i * 3 + 1]!) * fn[i * 3 + 1]! + (z - fp[i * 3 + 2]!) * fn[i * 3 + 2]!).sort((a, b) => a - b);
    return ds[Math.floor(ds.length / 2)]!;
  };
  const sp = skinned.positions, sn = skinned.normals, n = sp.length / 3;
  let straps = 0, inside = 0, worst = 0;
  const top = new Map<string, number>();
  for (let i = 0; i < n; i++) {
    const rz = mesh.positions[i * 3 + 2]!, hb = mesh.positions[i * 3 + 1]! - (last.floor + last.bed(Math.max(last.z0, Math.min(last.z1, rz))));
    if (mesh.psd[i * 8]! > -60) {
      if (hb < 0.0015 || skip?.(i)) continue;
      straps++;
      const d = sdFoot(sp[i * 3]!, sp[i * 3 + 1]!, sp[i * 3 + 2]!);
      if (d !== null && d < -tol) { inside++; worst = Math.max(worst, -d); }
    } else if (sn[i * 3 + 1]! > 0.9 && (mesh.slot[i] === 6 || mesh.slot[i] === 3) && Math.abs(hb) < 0.004) {
      // the footbed's top (insole / foam), highest per plan cell
      const k = `${Math.floor(sp[i * 3]! / cell)},${Math.floor(sp[i * 3 + 2]! / cell)}`;
      top.set(k, Math.max(top.get(k) ?? -9, sp[i * 3 + 1]!));
    }
  }
  let sole = 0, sink = 0, sinkWorst = 0;
  for (let i = 0; i < nf; i++) {
    if (foot.plantar && !(foot.plantar[i]! > 0.5)) continue;
    const yb = top.get(`${Math.floor(fp[i * 3]! / cell)},${Math.floor(fp[i * 3 + 2]! / cell)}`);
    if (yb === undefined) continue;
    sole++;
    const d = fp[i * 3 + 1]! - yb;
    if (d < -tol) { sink++; sinkWorst = Math.max(sinkWorst, -d); }
  }
  return { straps, inside, worst, sole, sink, sinkWorst };
}

/** The upper-to-sole lap (the welt seam): per 1 cm station along the shoe and per side, where the upper's shell (the
 *  panelled leather: vertices that carry panel distances; not the tongue, laces, straps or other parts) begins against
 *  the top of the sole there (cup, outsole, edge / welt). The upper must start at least 1 mm under the sole's top; a
 *  positive `worst` (m) is a line of daylight between them in a side view. Closed shoes only (an open shoe has none). */
export function upperSoleLap(mesh: { positions: ArrayLike<number>; slot: ArrayLike<number>; psd: ArrayLike<number> }, floor: number): { worst: number; at: string; stations: number } {
  const SOLE = new Set([3, 4, 9]), UPPER = new Set([0, 1, 2]);   // design.ts SLOT: cup, outsole, edge; upper, overlay, accent
  const P = mesh.positions, n = P.length / 3;
  let z0 = Infinity, z1 = -Infinity;
  for (let i = 0; i < n; i++) { z0 = Math.min(z0, P[i * 3 + 2]!); z1 = Math.max(z1, P[i * 3 + 2]!); }
  let worst = -Infinity, at = "", stations = 0;
  for (let z = z0 + 0.015; z < z1 - 0.015; z += 0.01) for (const side of [1, -1]) {
    let up = Infinity, top = -Infinity, cx = 0, cn = 0;
    for (let i = 0; i < n; i++) if (Math.abs(P[i * 3 + 2]! - z) < 0.004) { cx += P[i * 3]!; cn++; }
    cx /= cn || 1;
    for (let i = 0; i < n; i++) {
      const x = P[i * 3]!, y = P[i * 3 + 1]!;
      if (Math.abs(P[i * 3 + 2]! - z) >= 0.004 || (x - cx) * side <= 0.005) continue;
      if (UPPER.has(mesh.slot[i]!) && mesh.psd[i * 8]! > -60) up = Math.min(up, y); else if (SOLE.has(mesh.slot[i]!)) top = Math.max(top, y);
    }
    if (up === Infinity || top === -Infinity) continue;
    stations++;
    if (up - (top - 0.001) > worst) { worst = up - (top - 0.001); at = `z ${(z * 100).toFixed(0)} cm side ${side}: upper from ${((up - floor) * 1000).toFixed(1)} mm, sole top ${((top - floor) * 1000).toFixed(1)} mm`; }
  }
  return { worst, at, stations };
}
