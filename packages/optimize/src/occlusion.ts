// Covered-layer culling: which triangles of an inner layer (skin under a tee, a tee under a jacket, a foot in a
// shoe, an under-layer inside a car shell) can never be seen from outside the outer layers.
//
// The test is exact and conservative. A triangle survives if ANY ray escapes past every outer layer. The rays start
// at sample points over the triangle: its centroid and its corners, pushed out past its own edges by `margin` so a
// little relative motion can't open a hole at a cut edge. They go out along a fixed spread of view directions: the
// front hemisphere for a one-sided surface, the whole sphere for a two-sided one. Anything that pokes through or out
// from under a layer (a collar, a cuff, a hem, a shirt tail, a strap) has escaping rays and stays. One ring of
// neighbours round every surviving triangle stays too, so a cut edge never lands right at the opening.
// Over a pose range the union is kept: a triangle visible in any sampled pose survives.
//
// Only the outer layers occlude. The body itself (an arm in front of the chest) is never counted, so nothing is
// culled for being merely hidden in one view.
//
// Backends share one interface (RayKernel): WASM (C++ via Emscripten, SIMD) when the page can instantiate it, and
// this file's JS kernel otherwise. Both give the same answer (test/optimize.test.ts).

export interface TriMesh {
  /** xyz per vertex */
  readonly pos: ArrayLike<number>;
  /** three vertex indices per triangle */
  readonly index: ArrayLike<number>;
}

/** A uniform grid over the occluding triangles (flat, so a WASM kernel can take it by copy). */
export interface OccluderGrid {
  readonly tris: Float32Array;        // 9 floats per triangle
  readonly lo: [number, number, number];
  readonly cell: number;
  readonly dims: [number, number, number];
  readonly cellStart: Int32Array;     // ncells + 1
  readonly cellTris: Int32Array;
}

export interface ClassifyOptions {
  /** m: how far past its own edges a triangle is sampled (motion safety). Default 4 mm. */
  margin?: number;
  /** view directions over the sphere (Fibonacci). Default 64. */
  directions?: number;
  /** the inner surface is drawn one-sided (front faces only): only its front hemisphere can see out. Default true. */
  oneSided?: boolean;
}

export interface RayKernel {
  readonly name: "wasm" | "js";
  /** Per inner triangle: 1 if any sample ray escapes the grid's triangles, else 0. */
  classify(grid: OccluderGrid, inner: Float32Array, dirs: Float32Array, margin: number, oneSided: boolean): Uint8Array;
}

/** Flat triangle soup (9 floats per triangle) from indexed meshes. */
export function soupOf(meshes: readonly TriMesh[]): Float32Array {
  let n = 0;
  for (const m of meshes) n += Math.floor(m.index.length / 3);
  const out = new Float32Array(n * 9);
  let o = 0;
  for (const m of meshes) {
    const P = m.pos, I = m.index;
    for (let t = 0; t + 2 < I.length; t += 3) for (let k = 0; k < 3; k++) {
      const v = I[t + k]! * 3;
      out[o++] = P[v]!; out[o++] = P[v + 1]!; out[o++] = P[v + 2]!;
    }
  }
  return out;
}

export function buildGrid(tris: Float32Array, targetPerCell = 6): OccluderGrid {
  const nT = tris.length / 9;
  const lo: [number, number, number] = [Infinity, Infinity, Infinity], hi: [number, number, number] = [-Infinity, -Infinity, -Infinity];
  for (let i = 0; i < tris.length; i += 3) for (let c = 0; c < 3; c++) { const v = tris[i + c]!; if (v < lo[c]!) lo[c] = v; if (v > hi[c]!) hi[c] = v; }
  if (!nT) return { tris, lo: [0, 0, 0], cell: 1, dims: [1, 1, 1], cellStart: new Int32Array(2), cellTris: new Int32Array(0) };
  const ext = [hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2]].map((e) => Math.max(e, 1e-4));
  // cells ~ triangles / targetPerCell, cubic, at most 128 a side
  const vol = ext[0]! * ext[1]! * ext[2]!;
  let cell = Math.cbrt(vol / Math.max(1, nT / targetPerCell));
  cell = Math.max(cell, Math.max(...ext) / 128);
  const pad = cell * 1e-3;
  for (let c = 0; c < 3; c++) lo[c]! -= pad;
  const dims: [number, number, number] = [0, 1, 2].map((c) => Math.max(1, Math.ceil((ext[c]! + 2 * pad) / cell))) as [number, number, number];
  const [nx, ny, nz] = dims;
  const counts = new Int32Array(nx * ny * nz + 1);
  const range = (t: number, f: (i: number) => void) => {
    const o = t * 9;
    let x0 = Infinity, y0 = Infinity, z0 = Infinity, x1 = -Infinity, y1 = -Infinity, z1 = -Infinity;
    for (let k = 0; k < 3; k++) { const x = tris[o + k * 3]!, y = tris[o + k * 3 + 1]!, z = tris[o + k * 3 + 2]!; x0 = Math.min(x0, x); y0 = Math.min(y0, y); z0 = Math.min(z0, z); x1 = Math.max(x1, x); y1 = Math.max(y1, y); z1 = Math.max(z1, z); }
    const cl = (v: number, c: number, n: number) => Math.min(n - 1, Math.max(0, Math.floor((v - lo[c]!) / cell)));
    for (let x = cl(x0, 0, nx); x <= cl(x1, 0, nx); x++) for (let y = cl(y0, 1, ny); y <= cl(y1, 1, ny); y++) for (let z = cl(z0, 2, nz); z <= cl(z1, 2, nz); z++) f((x * ny + y) * nz + z);
  };
  for (let t = 0; t < nT; t++) range(t, (i) => { counts[i + 1]!++; });
  for (let i = 1; i < counts.length; i++) counts[i]! += counts[i - 1]!;
  const cellStart = counts.slice();
  const fill = counts.slice();
  const cellTris = new Int32Array(cellStart[cellStart.length - 1]!);
  for (let t = 0; t < nT; t++) range(t, (i) => { cellTris[fill[i]!++] = t; });
  return { tris, lo, cell, dims, cellStart, cellTris };
}

/** Fibonacci directions over the unit sphere. */
export function sphereDirections(n: number): Float32Array {
  const out = new Float32Array(n * 3), ga = Math.PI * (3 - Math.sqrt(5));
  for (let i = 0; i < n; i++) {
    const y = 1 - (2 * (i + 0.5)) / n, r = Math.sqrt(Math.max(0, 1 - y * y)), a = i * ga;
    out[i * 3] = Math.cos(a) * r; out[i * 3 + 1] = y; out[i * 3 + 2] = Math.sin(a) * r;
  }
  return out;
}

/** Does the ray o + t d (0 < t) hit any triangle of the grid? 3D DDA through the cells, Moller-Trumbore per triangle. */
export function rayOccluded(g: OccluderGrid, ox: number, oy: number, oz: number, dx: number, dy: number, dz: number): boolean {
  const [nx, ny, nz] = g.dims, cell = g.cell, T = g.tris;
  // clip to the grid box
  let t0 = 0, t1 = Infinity;
  const o = [ox, oy, oz], d = [dx, dy, dz], dimsA = [nx, ny, nz];
  for (let c = 0; c < 3; c++) {
    const lo = g.lo[c]!, hi = lo + dimsA[c]! * cell;
    if (Math.abs(d[c]!) < 1e-12) { if (o[c]! < lo || o[c]! > hi) return false; continue; }
    let a = (lo - o[c]!) / d[c]!, b = (hi - o[c]!) / d[c]!;
    if (a > b) { const s = a; a = b; b = s; }
    if (a > t0) t0 = a; if (b < t1) t1 = b;
    if (t0 > t1) return false;
  }
  const px = ox + dx * t0, py = oy + dy * t0, pz = oz + dz * t0;
  let ix = Math.min(nx - 1, Math.max(0, Math.floor((px - g.lo[0]) / cell)));
  let iy = Math.min(ny - 1, Math.max(0, Math.floor((py - g.lo[1]) / cell)));
  let iz = Math.min(nz - 1, Math.max(0, Math.floor((pz - g.lo[2]) / cell)));
  const sx = dx > 0 ? 1 : -1, sy = dy > 0 ? 1 : -1, sz = dz > 0 ? 1 : -1;
  const nextB = (i: number, s: number, c: number) => g.lo[c]! + (i + (s > 0 ? 1 : 0)) * cell;
  let tmx = Math.abs(dx) < 1e-12 ? Infinity : (nextB(ix, sx, 0) - ox) / dx;
  let tmy = Math.abs(dy) < 1e-12 ? Infinity : (nextB(iy, sy, 1) - oy) / dy;
  let tmz = Math.abs(dz) < 1e-12 ? Infinity : (nextB(iz, sz, 2) - oz) / dz;
  const tdx = Math.abs(dx) < 1e-12 ? Infinity : cell / Math.abs(dx), tdy = Math.abs(dy) < 1e-12 ? Infinity : cell / Math.abs(dy), tdz = Math.abs(dz) < 1e-12 ? Infinity : cell / Math.abs(dz);
  for (;;) {
    const ci = (ix * ny + iy) * nz + iz;
    for (let k = g.cellStart[ci]!, e = g.cellStart[ci + 1]!; k < e; k++) {
      const b = g.cellTris[k]! * 9;
      const ax = T[b]!, ay = T[b + 1]!, az = T[b + 2]!;
      const e1x = T[b + 3]! - ax, e1y = T[b + 4]! - ay, e1z = T[b + 5]! - az;
      const e2x = T[b + 6]! - ax, e2y = T[b + 7]! - ay, e2z = T[b + 8]! - az;
      const qx = dy * e2z - dz * e2y, qy = dz * e2x - dx * e2z, qz = dx * e2y - dy * e2x;
      const det = e1x * qx + e1y * qy + e1z * qz;
      if (det > -1e-12 && det < 1e-12) continue;
      const inv = 1 / det, sx0 = ox - ax, sy0 = oy - ay, sz0 = oz - az;
      const u = (sx0 * qx + sy0 * qy + sz0 * qz) * inv;
      if (u < 0 || u > 1) continue;
      const rx = sy0 * e1z - sz0 * e1y, ry = sz0 * e1x - sx0 * e1z, rz = sx0 * e1y - sy0 * e1x;
      const v = (dx * rx + dy * ry + dz * rz) * inv;
      if (v < 0 || u + v > 1) continue;
      const t = (e2x * rx + e2y * ry + e2z * rz) * inv;
      if (t > 1e-6) return true;
    }
    if (tmx < tmy && tmx < tmz) { ix += sx; if (ix < 0 || ix >= nx) return false; tmx += tdx; }
    else if (tmy < tmz) { iy += sy; if (iy < 0 || iy >= ny) return false; tmy += tdy; }
    else { iz += sz; if (iz < 0 || iz >= nz) return false; tmz += tdz; }
  }
}

/** The sample points of a triangle: centroid, then each corner pushed `margin` past it away from the centroid. */
function samplesOf(inner: Float32Array, t: number, margin: number, out: Float64Array): number {
  const b = t * 9;
  const cx = (inner[b]! + inner[b + 3]! + inner[b + 6]!) / 3, cy = (inner[b + 1]! + inner[b + 4]! + inner[b + 7]!) / 3, cz = (inner[b + 2]! + inner[b + 5]! + inner[b + 8]!) / 3;
  out[0] = cx; out[1] = cy; out[2] = cz;
  for (let k = 0; k < 3; k++) {
    const x = inner[b + k * 3]! - cx, y = inner[b + k * 3 + 1]! - cy, z = inner[b + k * 3 + 2]! - cz, l = Math.hypot(x, y, z) || 1, s = (l + margin) / l;
    out[3 + k * 3] = cx + x * s; out[4 + k * 3] = cy + y * s; out[5 + k * 3] = cz + z * s;
  }
  return 4;
}

export const jsKernel: RayKernel = {
  name: "js",
  classify(grid, inner, dirs, margin, oneSided) {
    const nT = inner.length / 9, nd = dirs.length / 3, out = new Uint8Array(nT), S = new Float64Array(12);
    for (let t = 0; t < nT; t++) {
      const b = t * 9;
      const e1x = inner[b + 3]! - inner[b]!, e1y = inner[b + 4]! - inner[b + 1]!, e1z = inner[b + 5]! - inner[b + 2]!;
      const e2x = inner[b + 6]! - inner[b]!, e2y = inner[b + 7]! - inner[b + 1]!, e2z = inner[b + 8]! - inner[b + 2]!;
      let nx = e1y * e2z - e1z * e2y, ny = e1z * e2x - e1x * e2z, nz = e1x * e2y - e1y * e2x;
      const nl = Math.hypot(nx, ny, nz);
      if (nl < 1e-14) { out[t] = 1; continue; }   // (degenerate: keep)
      nx /= nl; ny /= nl; nz /= nl;
      const ns = samplesOf(inner, t, margin, S);
      let vis = 0;
      for (let di = 0; di < nd && !vis; di++) {
        const dx = dirs[di * 3]!, dy = dirs[di * 3 + 1]!, dz = dirs[di * 3 + 2]!;
        if (oneSided && dx * nx + dy * ny + dz * nz <= 0.02) continue;
        for (let s = 0; s < ns; s++) {
          // (lifted off its own surface by 0.2 mm along the ray: never its own coplanar outer twin)
          const ox = S[s * 3]! + dx * 2e-4, oy = S[s * 3 + 1]! + dy * 2e-4, oz = S[s * 3 + 2]! + dz * 2e-4;
          if (!rayOccluded(grid, ox, oy, oz, dx, dy, dz)) { vis = 1; break; }
        }
      }
      out[t] = vis;
    }
    return out;
  },
};

/** One ring of neighbours round every visible triangle (sharing a vertex) is kept too. */
export function dilate(visible: Uint8Array, index: ArrayLike<number>, vertexCount: number): Uint8Array {
  const vv = new Uint8Array(vertexCount);
  for (let t = 0; t < visible.length; t++) if (visible[t]) for (let k = 0; k < 3; k++) vv[index[t * 3 + k]!] = 1;
  const out = new Uint8Array(visible.length);
  for (let t = 0; t < visible.length; t++) out[t] = visible[t] || vv[index[t * 3]!] || vv[index[t * 3 + 1]!] || vv[index[t * 3 + 2]!] ? 1 : 0;
  return out;
}

export interface CoveredResult {
  /** 1 = keep (seen from some direction in some pose), 0 = covered in every sampled pose */
  readonly keep: Uint8Array;
  readonly kept: number;
  readonly culled: number;
  readonly kernel: string;
  readonly ms: number;
}

/**
 * Covered triangles of `inner` under `outers`, over the sampled poses (the first pose is the meshes as given; each
 * extra pose gives the inner and outer positions for the same topology).
 */
export function coveredTriangles(inner: TriMesh, outers: readonly TriMesh[], opts: ClassifyOptions & { poses?: readonly { inner: ArrayLike<number>; outers: readonly ArrayLike<number>[] }[]; kernel?: RayKernel } = {}): CoveredResult {
  const t0 = typeof performance !== "undefined" ? performance.now() : Date.now();
  const kernel = opts.kernel ?? jsKernel;
  const margin = opts.margin ?? 0.004, dirs = sphereDirections(opts.directions ?? 64), oneSided = opts.oneSided ?? true;
  const nT = Math.floor(inner.index.length / 3);
  let vis: Uint8Array = new Uint8Array(nT);
  const poses = [{ inner: inner.pos, outers: outers.map((o) => o.pos) }, ...(opts.poses ?? [])];
  for (const p of poses) {
    const grid = buildGrid(soupOf(outers.map((o, i) => ({ pos: p.outers[i]!, index: o.index }))));
    const v = kernel.classify(grid, soupOf([{ pos: p.inner, index: inner.index }]), dirs, margin, oneSided);
    for (let t = 0; t < nT; t++) vis[t] = vis[t]! | v[t]!;
  }
  vis = dilate(vis, inner.index, inner.pos.length / 3);
  let kept = 0;
  for (let t = 0; t < nT; t++) kept += vis[t]!;
  const t1 = typeof performance !== "undefined" ? performance.now() : Date.now();
  return { keep: vis, kept, culled: nT - kept, kernel: kernel.name, ms: t1 - t0 };
}

/** The index buffer with only the kept triangles. */
export function compactIndex(index: ArrayLike<number>, keep: Uint8Array): Uint32Array {
  let n = 0;
  for (let t = 0; t < keep.length; t++) n += keep[t]!;
  const out = new Uint32Array(n * 3);
  let o = 0;
  for (let t = 0; t < keep.length; t++) if (keep[t]) { out[o++] = index[t * 3]!; out[o++] = index[t * 3 + 1]!; out[o++] = index[t * 3 + 2]!; }
  return out;
}
