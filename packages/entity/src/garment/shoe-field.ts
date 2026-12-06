// Garment collider: a shoe (or a bare foot, or both) as a narrow-band signed distance grid, for cloth that drapes
// round it (garment/hem-drape, SYSTEM.md §9.z). Built ONCE per shoe recipe in the shoe's own built frame (KEEL footwear:
// a LEFT shoe, ankle frame, flat), cached by the caller under the recipe's hash, and moved rigidly with the foot each
// frame through a ShoePose (`inv` into the built frame, `fwdN` back out): the seated shaft bend and toe-up pitch are
// undone on the query side, never rebuilt.
//
// KEEL's shoe meshes are not watertight (eyelets, welts, open sandal straps; ~180 open edges a boot), so the sign does
// not come from ray parity. Distances are exact point-triangle distances inside a band round the surface; the sign is a
// flood fill from the grid's boundary through free cells (a sole or heel block the fill never reaches is solid). The
// foot cavity behind the collar opening floods as "outside": the shin collider, not this field, keeps cloth out of it.
// Each cell carries the tag of its nearest surface (0 shoe, 1 skin) so cloth slides off bare toes.
//
// Plain float64 arithmetic in a fixed order: the same meshes give the same grid, byte for byte.

import { dcos, dsin } from "@keel-engine/core/dmath";

export type V3 = [number, number, number];

/** One surface to collide with: an indexed triangle mesh in the shoe's built frame. `tag` 0 shoe, 1 skin (bare foot). */
export interface FieldSurface { readonly positions: ArrayLike<number>; readonly index: ArrayLike<number>; readonly tag?: 0 | 1 }

export interface ShoeFieldOptions {
  /** cell size (m); default 4 mm */
  readonly cell?: number;
  /** exact band half-width in cells; default 2 */
  readonly band?: number;
  /** margin round the surfaces' bounds (m); default 2 cm */
  readonly margin?: number;
  /** crop the grid above this height (built frame y): the shin, not the field, is the collider up there */
  readonly maxY?: number;
  /** cells known solid (built frame): the foot inside the shoe. KEEL footwear's last (`last.f(x, y, z) < 0`) is the
   *  foot-shaped form the upper is built over, so its inside is the cavity a closed shoe's walls enclose: solid, and a
   *  bare foot's form under a sandal's straps. Without it a thin double-walled upper floods as outside through the
   *  collar opening. */
  readonly solid?: (x: number, y: number, z: number) => boolean;
}

export interface ShoeField {
  readonly origin: V3;
  readonly cell: number;
  readonly dims: readonly [number, number, number];
  /** signed distance per cell centre (m): exact within the band, a chamfer estimate beyond it (negative inside) */
  readonly d: Float32Array;
  /** nearest surface's tag per cell */
  readonly tag: Uint8Array;
  /** the largest distance in the grid: what a point outside the grid reads */
  readonly bandWidth: number;
  /** build time (ms), for the budget report */
  readonly ms: number;
}

const now = () => (typeof performance !== "undefined" ? performance.now() : Date.now());

/** Squared distance from p to triangle abc (Ericson, Real-Time Collision Detection 5.1.5). */
function triDist2(px: number, py: number, pz: number, ax: number, ay: number, az: number, bx: number, by: number, bz: number, cx: number, cy: number, cz: number): number {
  const abx = bx - ax, aby = by - ay, abz = bz - az, acx = cx - ax, acy = cy - ay, acz = cz - az;
  const apx = px - ax, apy = py - ay, apz = pz - az;
  const d1 = abx * apx + aby * apy + abz * apz, d2 = acx * apx + acy * apy + acz * apz;
  let qx: number, qy: number, qz: number;
  if (d1 <= 0 && d2 <= 0) { qx = ax; qy = ay; qz = az; }
  else {
    const bpx = px - bx, bpy = py - by, bpz = pz - bz;
    const d3 = abx * bpx + aby * bpy + abz * bpz, d4 = acx * bpx + acy * bpy + acz * bpz;
    if (d3 >= 0 && d4 <= d3) { qx = bx; qy = by; qz = bz; }
    else {
      const vc = d1 * d4 - d3 * d2;
      if (vc <= 0 && d1 >= 0 && d3 <= 0) { const v = d1 / (d1 - d3); qx = ax + abx * v; qy = ay + aby * v; qz = az + abz * v; }
      else {
        const cpx = px - cx, cpy = py - cy, cpz = pz - cz;
        const d5 = abx * cpx + aby * cpy + abz * cpz, d6 = acx * cpx + acy * cpy + acz * cpz;
        if (d6 >= 0 && d5 <= d6) { qx = cx; qy = cy; qz = cz; }
        else {
          const vb = d5 * d2 - d1 * d6;
          if (vb <= 0 && d2 >= 0 && d6 <= 0) { const w = d2 / (d2 - d6); qx = ax + acx * w; qy = ay + acy * w; qz = az + acz * w; }
          else {
            const va = d3 * d6 - d5 * d4;
            if (va <= 0 && d4 - d3 >= 0 && d5 - d6 >= 0) { const w = (d4 - d3) / ((d4 - d3) + (d5 - d6)); qx = bx + (cx - bx) * w; qy = by + (cy - by) * w; qz = bz + (cz - bz) * w; }
            else { const den = 1 / (va + vb + vc), v = vb * den, w = vc * den; qx = ax + abx * v + acx * w; qy = ay + aby * v + acy * w; qz = az + abz * v + acz * w; }
          }
        }
      }
    }
  }
  const dx = px - qx, dy = py - qy, dz = pz - qz;
  return dx * dx + dy * dy + dz * dz;
}

/** Build the field for these surfaces (built frame). */
export function buildShoeField(surfaces: readonly FieldSurface[], o: ShoeFieldOptions = {}): ShoeField {
  const t0 = now();
  const cell = o.cell ?? 0.004, band = o.band ?? 2, margin = o.margin ?? 0.02;
  const mn: V3 = [Infinity, Infinity, Infinity], mx: V3 = [-Infinity, -Infinity, -Infinity];
  for (const s of surfaces) for (let i = 0; i < s.positions.length; i += 3) for (let k = 0; k < 3; k++) {
    const v = s.positions[i + k]!; if (v < mn[k]!) mn[k] = v; if (v > mx[k]!) mx[k] = v;
  }
  if (o.maxY !== undefined && mx[1] > o.maxY) mx[1] = o.maxY;
  const origin: V3 = [mn[0] - margin, mn[1] - margin, mn[2] - margin];
  const nx = Math.ceil((mx[0] - mn[0] + 2 * margin) / cell) + 1, ny = Math.ceil((mx[1] - mn[1] + 2 * margin) / cell) + 1, nz = Math.ceil((mx[2] - mn[2] + 2 * margin) / cell) + 1;
  const N = nx * ny * nz, far = (band + 1) * cell;
  const d2 = new Float64Array(N).fill(far * far), tag = new Uint8Array(N);
  const at = (i: number, j: number, k: number) => (k * ny + j) * nx + i;
  // exact distances in the band round every triangle (fixed order: surface, triangle, cell)
  for (const s of surfaces) {
    const P = s.positions, I = s.index, tg = s.tag ?? 0;
    for (let t = 0; t < I.length; t += 3) {
      const a = I[t]! * 3, b = I[t + 1]! * 3, c = I[t + 2]! * 3;
      const ax = P[a]!, ay = P[a + 1]!, az = P[a + 2]!, bx = P[b]!, by = P[b + 1]!, bz = P[b + 2]!, cx = P[c]!, cy = P[c + 1]!, cz = P[c + 2]!;
      if (o.maxY !== undefined && ay > o.maxY + far && by > o.maxY + far && cy > o.maxY + far) continue;
      const i0 = Math.max(0, Math.floor((Math.min(ax, bx, cx) - origin[0]) / cell) - band), i1 = Math.min(nx - 1, Math.ceil((Math.max(ax, bx, cx) - origin[0]) / cell) + band);
      const j0 = Math.max(0, Math.floor((Math.min(ay, by, cy) - origin[1]) / cell) - band), j1 = Math.min(ny - 1, Math.ceil((Math.max(ay, by, cy) - origin[1]) / cell) + band);
      const k0 = Math.max(0, Math.floor((Math.min(az, bz, cz) - origin[2]) / cell) - band), k1 = Math.min(nz - 1, Math.ceil((Math.max(az, bz, cz) - origin[2]) / cell) + band);
      for (let k = k0; k <= k1; k++) for (let j = j0; j <= j1; j++) for (let i = i0; i <= i1; i++) {
        const q = triDist2(origin[0] + i * cell, origin[1] + j * cell, origin[2] + k * cell, ax, ay, az, bx, by, bz, cx, cy, cz);
        const n = at(i, j, k);
        if (q < d2[n]!) { d2[n] = q; tag[n] = tg; }
      }
    }
  }
  // sign: flood from the boundary through free cells (farther than ~0.87 cell from any surface: a wall between two
  // cell centres blocks the fill even when thinner than a cell); known-solid cells block it too
  const free = 0.87 * cell, free2 = free * free;
  const out = new Uint8Array(N), stack = new Int32Array(N), solid = new Uint8Array(N);
  if (o.solid) for (let k = 0; k < nz; k++) for (let j = 0; j < ny; j++) for (let i = 0; i < nx; i++)
    if (o.solid(origin[0] + i * cell, origin[1] + j * cell, origin[2] + k * cell)) solid[at(i, j, k)] = 1;
  let sp = 0;
  const push = (n: number) => { if (!out[n] && !solid[n] && d2[n]! > free2) { out[n] = 1; stack[sp++] = n; } };
  for (let k = 0; k < nz; k++) for (let j = 0; j < ny; j++) for (let i = 0; i < nx; i++)
    if (i === 0 || j === 0 || k === 0 || i === nx - 1 || j === ny - 1 || k === nz - 1) push(at(i, j, k));
  while (sp > 0) {
    const n = stack[--sp]!, i = n % nx, j = ((n - i) / nx) % ny, k = (n - i - j * nx) / (nx * ny);
    if (i > 0) push(n - 1); if (i < nx - 1) push(n + 1);
    if (j > 0) push(n - nx); if (j < ny - 1) push(n + nx);
    if (k > 0) push(n - nx * ny); if (k < nz - 1) push(n + nx * ny);
  }
  // near-surface cells the fill did not enter but that touch a filled cell are outside too (the fill stops short of the
  // surface by design); everything else unreached is solid
  // which side each cell is on: the flood's cells, and the near-surface cells next to them (the fill stops short of the
  // surface by design); everything else (unreached, or known solid) is inside
  const side = new Uint8Array(N);
  for (let k = 0; k < nz; k++) for (let j = 0; j < ny; j++) for (let i = 0; i < nx; i++) {
    const n = at(i, j, k);
    let o2 = out[n] === 1;
    if (!o2 && !solid[n]) o2 = (i > 0 && out[n - 1] === 1) || (i < nx - 1 && out[n + 1] === 1) || (j > 0 && out[n - nx] === 1) || (j < ny - 1 && out[n + nx] === 1) || (k > 0 && out[n - nx * ny] === 1) || (k < nz - 1 && out[n + nx * ny] === 1);
    side[n] = o2 ? 1 : 0;
  }
  // distances, each side swept on its own (a 3D chamfer, forward then backward, 26 neighbours):
  //   outside: from the exact band values (the distance to the nearest surface);
  //   inside:  from the inside cells that touch the outside (their exact distance: to the outer face), so a mesh face
  //            buried in the solid (an upper's inner lining, the last) is not a false zero
  const u = new Float64Array(N);
  for (let k = 0; k < nz; k++) for (let j = 0; j < ny; j++) for (let i = 0; i < nx; i++) {
    const n = at(i, j, k);
    if (side[n]) { u[n] = d2[n]! < far * far ? Math.sqrt(d2[n]!) : Infinity; continue; }
    const edge = (i > 0 && side[n - 1] === 1) || (i < nx - 1 && side[n + 1] === 1) || (j > 0 && side[n - nx] === 1) || (j < ny - 1 && side[n + nx] === 1) || (k > 0 && side[n - nx * ny] === 1) || (k < nz - 1 && side[n + nx * ny] === 1);
    u[n] = edge ? Math.min(Math.sqrt(d2[n]!), cell) : Infinity;
  }
  const w1 = cell, w2 = cell * Math.SQRT2, w3 = cell * Math.sqrt(3);
  const sweep = (dir: 1 | -1) => {
    const k0 = dir > 0 ? 0 : nz - 1, j0 = dir > 0 ? 0 : ny - 1, i0 = dir > 0 ? 0 : nx - 1;
    for (let k = k0; k >= 0 && k < nz; k += dir) for (let j = j0; j >= 0 && j < ny; j += dir) for (let i = i0; i >= 0 && i < nx; i += dir) {
      const n = at(i, j, k), sd = side[n]; let v = u[n]!;
      for (let dk = 0; dk <= 1; dk++) for (let dj = -1; dj <= 1; dj++) for (let di = -1; di <= 1; di++) {
        if (dk === 0 && (dj > 0 || (dj === 0 && di >= 0))) continue;
        const ii = i - dir * di, jj = j - dir * dj, kk = k - dir * dk;
        if (ii < 0 || jj < 0 || kk < 0 || ii >= nx || jj >= ny || kk >= nz) continue;
        const m2 = at(ii, jj, kk); if (side[m2] !== sd) continue;
        const m = Math.abs(di) + Math.abs(dj) + dk, c = u[m2]! + (m === 1 ? w1 : m === 2 ? w2 : w3);
        if (c < v) { v = c; tag[n] = tag[m2]!; }
      }
      u[n] = v;
    }
  };
  sweep(1); sweep(-1);
  const d = new Float32Array(N);
  let maxU = 0;
  for (let n = 0; n < N; n++) { const v = u[n]! === Infinity ? far : u[n]!; d[n] = side[n] ? v : -v; if (v > maxU) maxU = v; }
  return { origin, cell, dims: [nx, ny, nz], d, tag, bandWidth: Math.max(far, maxU), ms: now() - t0 };
}

/** Trilinear distance at p (built frame) and its analytic gradient into `g`; the nearest tag into `tagOut[0]`.
 *  Outside the grid: +bandWidth, zero gradient. */
export function sampleField(f: ShoeField, px: number, py: number, pz: number, g: Float64Array, tagOut?: Uint8Array): number {
  const c = f.cell, nx = f.dims[0], ny = f.dims[1], nz = f.dims[2];
  const x = (px - f.origin[0]) / c, y = (py - f.origin[1]) / c, z = (pz - f.origin[2]) / c;
  if (!(x >= 0 && y >= 0 && z >= 0 && x < nx - 1 && y < ny - 1 && z < nz - 1)) { g[0] = 0; g[1] = 0; g[2] = 0; return f.bandWidth; }
  const i = Math.floor(x), j = Math.floor(y), k = Math.floor(z), u = x - i, v = y - j, w = z - k;
  const n = (k * ny + j) * nx + i, D = f.d, sx = 1, sy = nx, sz = nx * ny;
  const c000 = D[n]!, c100 = D[n + sx]!, c010 = D[n + sy]!, c110 = D[n + sx + sy]!;
  const c001 = D[n + sz]!, c101 = D[n + sx + sz]!, c011 = D[n + sy + sz]!, c111 = D[n + sx + sy + sz]!;
  const x00 = c000 + (c100 - c000) * u, x10 = c010 + (c110 - c010) * u, x01 = c001 + (c101 - c001) * u, x11 = c011 + (c111 - c011) * u;
  const y0 = x00 + (x10 - x00) * v, y1 = x01 + (x11 - x01) * v;
  g[0] = (((c100 - c000) * (1 - v) + (c110 - c010) * v) * (1 - w) + ((c101 - c001) * (1 - v) + (c111 - c011) * v) * w) / c;
  g[1] = ((x10 - x00) * (1 - w) + (x11 - x01) * w) / c;
  g[2] = (y1 - y0) / c;
  if (tagOut) tagOut[0] = f.tag[n + (u > .5 ? sx : 0) + (v > .5 ? sy : 0) + (w > .5 ? sz : 0)]!;
  return y0 + (y1 - y0) * w;
}

// ---------------------------------------------------------------------------------------------------------------------
// Where the shoe is this frame. KEEL footwear's placement (SKYWAY footwear.ts shoePose) has the same shape: `inv` maps a
// point of the solve space into the built frame, `fwdN` a built-frame direction back out. Any pose with those two works.
export interface ShoePose {
  inv(p: V3, out: V3): V3;
  fwdN(n: V3, out: V3): V3;
  fwd(p: V3, out: V3): V3;
}

/** Rodrigues rotation of v by angle a about the unit axis k, into out (safe in place). */
export function rotAxis(v: V3, k: V3, a: number, out: V3): V3 {
  const c = dcos(a), s = dsin(a), d = (k[0] * v[0] + k[1] * v[1] + k[2] * v[2]) * (1 - c);
  const x = v[0] * c + (k[1] * v[2] - k[2] * v[1]) * s + k[0] * d, y = v[1] * c + (k[2] * v[0] - k[0] * v[2]) * s + k[1] * d, z = v[2] * c + (k[0] * v[1] - k[1] * v[0]) * s + k[2] * d;
  out[0] = x; out[1] = y; out[2] = z; return out;
}

export interface PlacedShoeSpec {
  /** 1 the left shoe as built, -1 the right (mirrored in x) */
  readonly side: 1 | -1;
  /** rotation (3x3 column-major) and translation of the shoe's ankle frame in the solve space */
  readonly R?: ArrayLike<number>;
  readonly t: V3;
  /** the shaft blended onto the shin: axis (unit, built frame after mirroring), angle (rad), blend heights (built y) */
  readonly bend?: { readonly axis: V3; readonly angle: number; readonly y0: number; readonly y1: number };
  /** toe-up pitch about the heel contact `pivot` (rad; about -x as footwear's keelShoeGeometry) */
  readonly pitch?: number; readonly pivot?: V3;
}

/** The placement footwear's keelShoeGeometry applies (mirror, shaft bend by height, pitch about the heel, then the
 *  rigid frame), with its inverse. The bend's inverse is a root of the unbent height (secant: under 1e-9 m
 *  on the seated rakes in a few steps; below the blend, one). */
export function placedShoe(s: PlacedShoeSpec): ShoePose {
  const R = s.R ?? [1, 0, 0, 0, 1, 0, 0, 0, 1], t = s.t, side = s.side;
  const pitch = s.pitch ?? 0, H = s.pivot ?? [0, 0, 0], bend = s.bend && s.bend.angle > 0 ? s.bend : undefined;
  const wOf = (y: number) => { if (!bend) return 0; const u = Math.max(0, Math.min(1, (y - bend.y0) / (bend.y1 - bend.y0))); return u * u * (3 - 2 * u); };
  // (the trig is paid once a placement: the pitch's cos/sin, and the bend's cos/sin over its weight 0..1 tabulated at
  // BEND_STEPS and read linearly, about 1e-7 rad off over a 1 rad bend; fwd and inv read the same table, so they stay
  // each other's inverse; dmath underneath, so the table is the same on every machine)
  const cp = pitch ? dcos(pitch) : 1, sp = pitch ? dsin(pitch) : 0;
  let tab: Float64Array | undefined;
  if (bend) { tab = new Float64Array((BEND_STEPS + 1) * 2); for (let i = 0; i <= BEND_STEPS; i++) { const a = bend.angle * i / BEND_STEPS; tab[i * 2] = dcos(a); tab[i * 2 + 1] = dsin(a); } }
  // rotate v about the bend axis by (sign x the bend's angle at weight w), into out
  const rotBend = (v: V3, w: number, sign: number, out: V3) => {
    const f = w * BEND_STEPS, i = Math.min(BEND_STEPS - 1, Math.floor(f)), u = f - i, T = tab!;
    const c = T[i * 2]! + (T[i * 2 + 2]! - T[i * 2]!) * u, sn = sign * (T[i * 2 + 1]! + (T[i * 2 + 3]! - T[i * 2 + 1]!) * u);
    rotCS(v, bend!.axis, c, sn, out);
  };
  // the pitch about -x (sign -1 forward, +1 inverse), about H
  const rotPitch = (out: V3, sign: number) => {
    const y = out[1] - H[1], z = out[2] - H[2], sn = sign * sp;
    out[1] = y * cp - z * sn + H[1]; out[2] = y * sn + z * cp + H[2];
  };
  const rotPitchN = (out: V3, sign: number) => { const y = out[1], z = out[2], sn = sign * sp; out[1] = y * cp - z * sn; out[2] = y * sn + z * cp; };
  const tmp: V3 = [0, 0, 0];
  // the unbent-height table (built on the first inverse above the blend): heights c from y0 over 0.4 m and offsets b
  // across the axis over +-0.25 m, 5 mm apart, each node the secant's exact root from the bent height
  let table: { ok: boolean; mx: number; mz: number; b0: number; c0: number; db: number; dc: number; nb: number; nc: number; y: Float64Array } | undefined;
  const seedTable = () => {
    if (table) return table;
    const k = bend!.axis, kl = Math.hypot(k[0], k[2]), mx = kl > 1e-9 ? -k[2] / kl : 1, mz = kl > 1e-9 ? k[0] / kl : 0;
    // (the axis lies level, footwear's shin blend: then a point's own height and its offset across the axis decide the
    // root; a tilted axis keeps the bent-height seed)
    const ok = Math.abs(k[1]) < 1e-9, db = 0.005, dc = 0.005, nb = 101, nc = 81, b0 = -0.25, c0 = bend!.y0, y = new Float64Array(nb * nc), o: V3 = [0, 0, 0];
    if (ok) for (let ic = 0; ic < nc; ic++) for (let ib = 0; ib < nb; ib++) {
      const bb = b0 + ib * db, cc = c0 + ic * dc, qx = bb * mx, qz = bb * mz;
      let y0 = cc, g0 = unbend(qx, cc, qz, y0, o) - y0, y1 = y0 + g0;
      for (let it = 0; it < 32 && Math.abs(y1 - y0) > 1e-12; it++) {
        const g1 = unbend(qx, cc, qz, y1, o) - y1, dg = g1 - g0;
        const y2 = Math.abs(dg) > 1e-14 ? y1 - g1 * (y1 - y0) / dg : y1 + g1;
        y0 = y1; g0 = g1; y1 = y2;
      }
      y[ic * nb + ib] = y1;
    }
    return (table = { ok, mx, mz, b0, c0, db, dc, nb, nc, y });
  };
  // (the built point q unbent by the weight at height y, into out; returns its height)
  const unbend = (qx: number, qy: number, qz: number, y: number, out: V3) => { tmp[0] = qx; tmp[1] = qy; tmp[2] = qz; rotBend(tmp, wOf(y), -1, out); return out[1]; };
  const pose: ShoePose = {
    fwd(p, out) {
      out[0] = side * p[0]; out[1] = p[1]; out[2] = p[2];
      if (bend) { const w = wOf(out[1]); if (w > 0) rotBend(out, w, 1, out); }
      if (pitch) rotPitch(out, -1);
      const x = out[0], y = out[1], z = out[2];
      out[0] = R[0]! * x + R[3]! * y + R[6]! * z + t[0]; out[1] = R[1]! * x + R[4]! * y + R[7]! * z + t[1]; out[2] = R[2]! * x + R[5]! * y + R[8]! * z + t[2];
      return out;
    },
    inv(p, out) {
      const x = p[0] - t[0], y = p[1] - t[1], z = p[2] - t[2];
      out[0] = R[0]! * x + R[1]! * y + R[2]! * z; out[1] = R[3]! * x + R[4]! * y + R[5]! * z; out[2] = R[6]! * x + R[7]! * y + R[8]! * z;
      if (pitch) rotPitch(out, 1);
      if (bend) {
        const qx = out[0], qy = out[1], qz = out[2];
        // (solve y = F(y), F the height after unbending by the weight at y: secant steps from the bent height, then
        // the unbend at the root; under 1e-9 m in a few steps where the plain fixed point needed dozens; below the
        // blend the weight is 0 and the first step lands)
        if (qy <= bend.y0) { out[0] *= side; return out; }
        // (seeded from the root table: the unbent height depends only on the point's height and its offset across the
        // bend's axis, so a table over those two, solved once a placement, starts the secant at the root to ~1e-5 m)
        let y0 = qy;
        if (PLACED_STATS.seed) {
          const T = seedTable(), b = qx * T.mx + qz * T.mz;
          if (T.ok) {
            const fb = (b - T.b0) / T.db, fc = (qy - T.c0) / T.dc;
            if (fb >= 0 && fc >= 0 && fb < T.nb - 1 && fc < T.nc - 1) {
              const ib = Math.floor(fb), ic = Math.floor(fc), u = fb - ib, v = fc - ic, Y = T.y, o = ic * T.nb + ib;
              y0 = (Y[o]! * (1 - u) + Y[o + 1]! * u) * (1 - v) + (Y[o + T.nb]! * (1 - u) + Y[o + T.nb + 1]! * u) * v;
            }
          }
        }
        let g0 = unbend(qx, qy, qz, y0, out) - y0, y1 = y0 + g0;
        PLACED_STATS.inverses++;
        for (let it = 0; it < 16 && Math.abs(y1 - y0) > 1e-10; it++) {
          PLACED_STATS.secantSteps++;
          const g1 = unbend(qx, qy, qz, y1, out) - y1, dg = g1 - g0;
          const y2 = Math.abs(dg) > 1e-14 ? y1 - g1 * (y1 - y0) / dg : y1 + g1;
          y0 = y1; g0 = g1; y1 = y2;
        }
        unbend(qx, qy, qz, y1, out);
      }
      out[0] *= side;
      return out;
    },
    fwdN(n, out) {
      // (the bend's weight read at the shaft's middle: a direction has no height; the field's gradient is used only
      // near the surface, where the local rotation is what matters, so the caller passes the built point's weight
      // through fwdNAt when it has it)
      out[0] = side * n[0]; out[1] = n[1]; out[2] = n[2];
      if (pitch) rotPitchN(out, -1);
      const x = out[0], y = out[1], z = out[2];
      out[0] = R[0]! * x + R[3]! * y + R[6]! * z; out[1] = R[1]! * x + R[4]! * y + R[7]! * z; out[2] = R[2]! * x + R[5]! * y + R[8]! * z;
      return out;
    },
  };
  if (bend) {
    // the gradient at a built point q: rotate by that height's bend before the pitch and frame
    (pose as ShoePose & { fwdNAt(n: V3, q: V3, out: V3): V3 }).fwdNAt = (n, q, out) => {
      out[0] = side * n[0]; out[1] = n[1]; out[2] = n[2];
      const w = wOf(q[1]); if (w > 0) rotBend(out, w, 1, out);
      if (pitch) rotPitchN(out, -1);
      const x = out[0], y = out[1], z = out[2];
      out[0] = R[0]! * x + R[3]! * y + R[6]! * z; out[1] = R[1]! * x + R[4]! * y + R[7]! * z; out[2] = R[2]! * x + R[5]! * y + R[8]! * z;
      return out;
    };
  }
  return pose;
}
const BEND_STEPS = 1024;
/** The bend inverse's seed (on: the root table; off: the bent height) and counters for the budget probe: inverses
 *  solved and the secant steps they took past the seed's first. */
export const PLACED_STATS = { seed: true, inverses: 0, secantSteps: 0 };
/** Rotate v by the angle whose cos/sin are c/s about the unit axis k (Rodrigues), into out. */
function rotCS(v: V3, k: V3, c: number, s: number, out: V3): V3 {
  const d = (k[0] * v[0] + k[1] * v[1] + k[2] * v[2]) * (1 - c);
  const x = v[0] * c + (k[1] * v[2] - k[2] * v[1]) * s + k[0] * d, y = v[1] * c + (k[2] * v[0] - k[0] * v[2]) * s + k[1] * d, z = v[2] * c + (k[0] * v[1] - k[1] * v[0]) * s + k[2] * d;
  out[0] = x; out[1] = y; out[2] = z; return out;
}

/** A field and where it is this frame. */
export interface PlacedField { readonly field: ShoeField; pose: ShoePose }

const _q: V3 = [0, 0, 0], _g = new Float64Array(3), _gv: V3 = [0, 0, 0];
/** Signed distance from a solve-space point to the placed surfaces, value only (no gradient, no normal): the same number
 *  placedDistance returns, for a check that pushes only when it must. */
export function placedValue(pf: PlacedField, p: V3): number {
  pf.pose.inv(p, _q);
  const f = pf.field, c = f.cell, nx = f.dims[0], ny = f.dims[1], nz = f.dims[2];
  const x = (_q[0] - f.origin[0]) / c, y = (_q[1] - f.origin[1]) / c, z = (_q[2] - f.origin[2]) / c;
  if (!(x >= 0 && y >= 0 && z >= 0 && x < nx - 1 && y < ny - 1 && z < nz - 1)) return f.bandWidth;
  const i = Math.floor(x), j = Math.floor(y), k = Math.floor(z), u = x - i, v = y - j, w = z - k;
  const n = (k * ny + j) * nx + i, D = f.d, sy = nx, sz = nx * ny;
  const c000 = D[n]!, c100 = D[n + 1]!, c010 = D[n + sy]!, c110 = D[n + 1 + sy]!;
  const c001 = D[n + sz]!, c101 = D[n + 1 + sz]!, c011 = D[n + sy + sz]!, c111 = D[n + 1 + sy + sz]!;
  const x00 = c000 + (c100 - c000) * u, x10 = c010 + (c110 - c010) * u, x01 = c001 + (c101 - c001) * u, x11 = c011 + (c111 - c011) * u;
  const y0 = x00 + (x10 - x00) * v, y1 = x01 + (x11 - x01) * v;
  return y0 + (y1 - y0) * w;
}

/** Signed distance from a solve-space point to the placed surfaces, and the outward normal (solve space) into `n`. */
export function placedDistance(pf: PlacedField, p: V3, n: V3, tagOut?: Uint8Array): number {
  pf.pose.inv(p, _q);
  const d = sampleField(pf.field, _q[0], _q[1], _q[2], _g, tagOut);
  _gv[0] = _g[0]!; _gv[1] = _g[1]!; _gv[2] = _g[2]!;
  const at = (pf.pose as ShoePose & { fwdNAt?: (n: V3, q: V3, out: V3) => V3 }).fwdNAt;
  if (at) at(_gv, _q, n); else pf.pose.fwdN(_gv, n);
  return d;
}

/** The field for a KEEL footwear build (footwear/build.ts BuiltShoe, or its mesh + stance + last): the drawn shoe's
 *  mesh, its last's inside solid up to the collar (the foot), cropped 2 cm over the collar; `extra`: more surfaces in
 *  the same frame (a sandal's bare foot, tag 1). Cache it under the shoe recipe's hash: one field a shoe, moved rigidly. */
export function shoeField(
  shoe: { readonly mesh: { readonly positions: ArrayLike<number>; readonly index: ArrayLike<number> }; readonly stance: { readonly collar: readonly (readonly number[])[] }; readonly last?: { f(x: number, y: number, z: number): number } },
  extra: readonly FieldSurface[] = [], o: ShoeFieldOptions = {},
): ShoeField {
  let top = -Infinity; for (const c of shoe.stance.collar) if (c[1]! > top) top = c[1]!;
  const last = shoe.last;
  return buildShoeField([{ positions: shoe.mesh.positions, index: shoe.mesh.index, tag: 0 }, ...extra], {
    maxY: top + 0.02, ...o,
    ...(last && !o.solid ? { solid: (x: number, y: number, z: number) => y < top - 0.004 && last.f(x, y, z) < 0 } : {}),
  });
}
