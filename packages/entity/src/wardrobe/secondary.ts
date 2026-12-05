// Secondary cloth motion for a skinned garment shell: the hems, cuffs and collar lag and swing as the body moves.
// Each free-edge vertex hangs as a gravity pendulum from its skinned spot (horizontal stiffness g / L, the cloth all
// but inextensible vertically), driven by the acceleration of that spot, with air drag from the walk. Fixed step,
// Float64, a fixed order and sqrt only: the same clock gives the same bytes on every engine.
import type { Shell } from "./index.ts";
import type { M3, V3 } from "./body.ts";

export interface Secondary {
  readonly idx: Int32Array; readonly wt: Float64Array; readonly len: Float64Array;
  readonly o: Float64Array; readonly v: Float64Array;
  readonly T: Float64Array; readonly Tp: Float64Array; readonly Tpp: Float64Array; readonly N: Float64Array;
  steps: number;
}
export interface SecondaryOptions {
  /** Free-edge distance (cm) inside which cloth moves (default 12). */
  reach?: number;
  /** Damping ratio (default 0.22). */
  zeta?: number;
  /** Rib bands (cuffs, hem band, collar) hold their shape on the body: they do not swing (default true). */
  ribHolds?: boolean;
  /** Air drag acceleration (m/s^2) on a fully free vertex, in the bind frame (e.g. walking forward: [0, 0, -0.8]). */
  wind?: V3;
}

export function secondaryFor(shell: Shell, o: SecondaryOptions = {}): Secondary {
  const reach = o.reach ?? 12;
  const ids: number[] = [], wts: number[] = [], lens: number[] = [];
  for (let i = 0; i < shell.vertices; i++) {
    const fd = shell.cloth[i * 4 + 1]!;
    if (fd >= reach) continue;
    // a rib cuff or band is knitted to grip: it stays snug on the wrist / waist / neck instead of flaring
    if ((o.ribHolds ?? true) && shell.cloth[i * 4 + 2]! === 1) continue;
    const u = (reach - fd) / (reach - 1.5);
    const w = u >= 1 ? 1 : u * u * (3 - 2 * u);
    ids.push(i); wts.push(w);
    // the pendulum hangs from the cloth that is held (reach away from the edge): longer near the edge
    lens.push(0.03 + (reach - fd) / 100 * 0.9);
  }
  const n = ids.length;
  return {
    idx: Int32Array.from(ids), wt: Float64Array.from(wts), len: Float64Array.from(lens),
    o: new Float64Array(n * 3), v: new Float64Array(n * 3),
    T: new Float64Array(n * 3), Tp: new Float64Array(n * 3), Tpp: new Float64Array(n * 3), N: new Float64Array(n * 3), steps: 0,
  };
}

export function secondaryReset(s: Secondary): void { s.o.fill(0); s.v.fill(0); s.steps = 0; }

/** One fixed step (h seconds) with the garment's skinning matrices (bind -> pose) for the new time. */
export function secondaryStep(s: Secondary, shell: Shell, m: { R: M3[]; t: V3[] }, h: number, opt: SecondaryOptions = {}): void {
  const n = s.idx.length, P = shell.position, Nn = shell.normal, B = shell.bones, Wt = shell.weights;
  const zeta = opt.zeta ?? 0.22, wind = opt.wind ?? [0, 0, 0], g = 9.81;
  for (let k = 0; k < n; k++) {
    const i = s.idx[k]!;
    const x = P[i * 3]!, y = P[i * 3 + 1]!, z = P[i * 3 + 2]!, nx = Nn[i * 3]!, ny = Nn[i * 3 + 1]!, nz = Nn[i * 3 + 2]!;
    let ox = 0, oy = 0, oz = 0, qx = 0, qy = 0, qz = 0;
    for (let q = 0; q < 4; q++) {
      const w = Wt[i * 4 + q]!;
      if (w === 0) continue;
      const R = m.R[B[i * 4 + q]!]!, t = m.t[B[i * 4 + q]!]!;
      ox += w * (R[0] * x + R[1] * y + R[2] * z + t[0]); oy += w * (R[3] * x + R[4] * y + R[5] * z + t[1]); oz += w * (R[6] * x + R[7] * y + R[8] * z + t[2]);
      qx += w * (R[0] * nx + R[1] * ny + R[2] * nz); qy += w * (R[3] * nx + R[4] * ny + R[5] * nz); qz += w * (R[6] * nx + R[7] * ny + R[8] * nz);
    }
    const ql = Math.sqrt(qx * qx + qy * qy + qz * qz) || 1;
    s.T[k * 3] = ox; s.T[k * 3 + 1] = oy; s.T[k * 3 + 2] = oz;
    s.N[k * 3] = qx / ql; s.N[k * 3 + 1] = qy / ql; s.N[k * 3 + 2] = qz / ql;
  }
  if (s.steps < 2) { s.Tpp.set(s.steps === 0 ? s.T : s.Tp); s.Tp.set(s.T); s.steps++; return; }
  const ih2 = 1 / (h * h);
  for (let k = 0; k < n; k++) {
    const j = k * 3, w = s.wt[k]!;
    const kH = g / s.len[k]!, kV = kH * 6;
    const cH = 2 * zeta * Math.sqrt(kH), cV = 2 * zeta * Math.sqrt(kV);
    // the attachment's acceleration (central difference over the last two steps)
    const ax = (s.T[j]! - 2 * s.Tp[j]! + s.Tpp[j]!) * ih2, ay = (s.T[j + 1]! - 2 * s.Tp[j + 1]! + s.Tpp[j + 1]!) * ih2, az = (s.T[j + 2]! - 2 * s.Tp[j + 2]! + s.Tpp[j + 2]!) * ih2;
    let vx = s.v[j]! + (-ax - kH * s.o[j]! - cH * s.v[j]! + wind[0] * w) * h;
    let vy = s.v[j + 1]! + (-ay - kV * s.o[j + 1]! - cV * s.v[j + 1]! + wind[1] * w) * h;
    let vz = s.v[j + 2]! + (-az - kH * s.o[j + 2]! - cH * s.v[j + 2]! + wind[2] * w) * h;
    let px = s.o[j]! + vx * h, py = s.o[j + 1]! + vy * h, pz = s.o[j + 2]! + vz * h;
    // never into the body (or the layer under): no travel against the cloth's outward normal
    const nx = s.N[j]!, ny = s.N[j + 1]!, nz = s.N[j + 2]!;
    const d = px * nx + py * ny + pz * nz;
    if (d < 0) { px -= d * nx; py -= d * ny; pz -= d * nz; const vn = vx * nx + vy * ny + vz * nz; if (vn < 0) { vx -= vn * nx; vy -= vn * ny; vz -= vn * nz; } }
    const lim = 0.012 + 0.05 * w, l = Math.sqrt(px * px + py * py + pz * pz);
    if (l > lim) { const f = lim / l; px *= f; py *= f; pz *= f; }
    s.o[j] = px; s.o[j + 1] = py; s.o[j + 2] = pz; s.v[j] = vx; s.v[j + 1] = vy; s.v[j + 2] = vz;
  }
  s.Tpp.set(s.Tp); s.Tp.set(s.T); s.steps++;
}

/** Add the weighted offsets to a skinned position buffer (the same shell's vertex order). */
export function secondaryApply(s: Secondary, out: Float32Array | Float64Array): void {
  for (let k = 0; k < s.idx.length; k++) {
    const i = s.idx[k]! * 3, w = s.wt[k]!;
    out[i] = out[i]! + s.o[k * 3]! * w; out[i + 1] = out[i + 1]! + s.o[k * 3 + 1]! * w; out[i + 2] = out[i + 2]! + s.o[k * 3 + 2]! * w;
  }
}

/** A determinism fingerprint of the motion state. */
export function secondaryState(s: Secondary): Float64Array { const a = new Float64Array(s.o.length * 2); a.set(s.o); a.set(s.v, s.o.length); return a; }
