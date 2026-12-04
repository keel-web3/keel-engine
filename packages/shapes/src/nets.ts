// Surface nets: triangles for any signed distance over a box, one vertex per cell the surface crosses (the mean of
// its edge crossings), normals from the distance's gradient. Used for what a shape's own builder can't make: smooth
// unions, cuts and intersections.

import type { MeshData } from "./mesh.ts";
import { MeshBuilder } from "./mesh.ts";

export type Field = (x: number, y: number, z: number) => number;

const CORNERS = [[0, 0, 0], [1, 0, 0], [0, 1, 0], [1, 1, 0], [0, 0, 1], [1, 0, 1], [0, 1, 1], [1, 1, 1]] as const;
const EDGES = [[0, 1], [2, 3], [4, 5], [6, 7], [0, 2], [1, 3], [4, 6], [5, 7], [0, 4], [1, 5], [2, 6], [3, 7]] as const;

/** Meshes `field` over [min, max] with cubes of side `cell` (the box grows by a cell so a surface on it closes). */
export function surfaceNets(field: Field, min: readonly number[], max: readonly number[], cell: number): MeshData {
  for (let k = 0; k < 3; k += 1) {
    if (!Number.isFinite(min[k]) || !Number.isFinite(max[k])) throw new RangeError("non-finite surface bounds");
    if (max[k]! <= min[k]!) return new MeshBuilder().done();
  }
  if (!(cell > 0 && Number.isFinite(cell))) throw new RangeError("invalid surface cell size");
  const o = min.map((v) => v - cell), n = max.map((v, k) => Math.max(1, Math.ceil((v + cell - o[k]!) / cell)));
  const [nx, ny, nz] = [n[0]!, n[1]!, n[2]!];
  const sx = nx + 1, sxy = sx * (ny + 1);
  const values = new Float64Array(sxy * (nz + 1));
  for (let k = 0; k <= nz; k += 1) for (let j = 0; j <= ny; j += 1) for (let i = 0; i <= nx; i += 1) {
    values[i + j * sx + k * sxy] = field(o[0]! + i * cell, o[1]! + j * cell, o[2]! + k * cell);
  }
  const b = new MeshBuilder(), cellVert = new Int32Array(nx * ny * nz).fill(-1), e = cell * 0.5;
  const at = (i: number, j: number, k: number): number => values[i + j * sx + k * sxy]!;
  for (let k = 0; k < nz; k += 1) for (let j = 0; j < ny; j += 1) for (let i = 0; i < nx; i += 1) {
    const v = CORNERS.map(([a, bb, c]) => at(i + a, j + bb, k + c));
    let sum = [0, 0, 0], hits = 0;
    for (const [a, c] of EDGES) {
      if ((v[a]! < 0) === (v[c]! < 0)) continue;
      const t = v[a]! / (v[a]! - v[c]!), ca = CORNERS[a], cc = CORNERS[c];
      sum = sum.map((s, q) => s + ca[q]! + (cc[q]! - ca[q]!) * t);
      hits += 1;
    }
    if (!hits) continue;
    const px = o[0]! + (i + sum[0]! / hits) * cell, py = o[1]! + (j + sum[1]! / hits) * cell, pz = o[2]! + (k + sum[2]! / hits) * cell;
    const gx = field(px + e, py, pz) - field(px - e, py, pz), gy = field(px, py + e, pz) - field(px, py - e, pz), gz = field(px, py, pz + e) - field(px, py, pz - e);
    cellVert[i + j * nx + k * nx * ny] = b.vert(px, py, pz, gx, gy, gz);
  }
  const cv = (i: number, j: number, k: number): number => cellVert[i + j * nx + k * nx * ny]!;
  // (Each grid edge the surface crosses joins the four cells round it; the sign along the edge picks the winding.)
  for (let k = 1; k < nz; k += 1) for (let j = 1; j < ny; j += 1) for (let i = 0; i < nx; i += 1) {
    const a = at(i, j, k) < 0, c = at(i + 1, j, k) < 0;
    if (a === c) continue;
    const q = [cv(i, j - 1, k - 1), cv(i, j, k - 1), cv(i, j, k), cv(i, j - 1, k)];
    face(b, q, a);
  }
  for (let k = 1; k < nz; k += 1) for (let j = 0; j < ny; j += 1) for (let i = 1; i < nx; i += 1) {
    const a = at(i, j, k) < 0, c = at(i, j + 1, k) < 0;
    if (a === c) continue;
    const q = [cv(i - 1, j, k - 1), cv(i - 1, j, k), cv(i, j, k), cv(i, j, k - 1)];
    face(b, q, a);
  }
  for (let k = 0; k < nz; k += 1) for (let j = 1; j < ny; j += 1) for (let i = 1; i < nx; i += 1) {
    const a = at(i, j, k) < 0, c = at(i, j, k + 1) < 0;
    if (a === c) continue;
    const q = [cv(i - 1, j - 1, k), cv(i, j - 1, k), cv(i, j, k), cv(i - 1, j, k)];
    face(b, q, a);
  }
  return b.done();
}

function face(b: MeshBuilder, q: readonly number[], inside: boolean): void {
  if (q.some((v) => v < 0)) return;
  if (inside) b.quad(q[0]!, q[1]!, q[2]!, q[3]!);
  else b.quad(q[0]!, q[3]!, q[2]!, q[1]!);
}
