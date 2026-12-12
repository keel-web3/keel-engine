// Skin weights generated from the body itself (pipeline stage B3): bone heat diffusion over the mesh graph
// (Baran & Popovic 2007, "Pinocchio"), no painted weights.
//
// For each bone b solve  (L + H) w_b = H p_b  on the surface graph, where p_b(i) = 1 if b is vertex i's nearest bone,
// H_ii = c / d_i^2 (d_i: distance to that nearest bone) and L the graph Laplacian with 1 / |edge|^2 weights. Near a
// bone the heat pins the weight to 1; between bones it diffuses with a falloff that scales with the local limb radius
// (d_i). A bone is a union of segments (several skeleton bones can bind as one). Priors are code: `allow(b, p)` can
// forbid a bone for a vertex (e.g. no thigh above the iliac crest, nothing across the midline for a side's bones).
// Deterministic: fixed Gauss-Seidel sweeps in vertex order, float64; top `maxInfluences` kept and renormalised.
import type { Vec3 } from "@keel-engine/core";

export interface HeatBone {
  name: string;
  segments: readonly (readonly [Vec3, Vec3])[];
}
export interface HeatOptions {
  /** heat constant (Pinocchio's c); larger: sharper joints */
  c?: number;
  sweeps?: number;
  maxInfluences?: number;
  /** a prior: may bone b influence point p at all */
  allow?: (b: number, p: Vec3) => boolean;
}
export interface HeatWeights { idx: Uint8Array; w: Float32Array; ms: number }

function segDist2(p: Vec3, a: Vec3, b: Vec3): number {
  const abx = b[0] - a[0], aby = b[1] - a[1], abz = b[2] - a[2];
  const apx = p[0] - a[0], apy = p[1] - a[1], apz = p[2] - a[2];
  const l2 = abx * abx + aby * aby + abz * abz;
  const t = l2 > 0 ? Math.max(0, Math.min(1, (apx * abx + apy * aby + apz * abz) / l2)) : 0;
  const dx = apx - abx * t, dy = apy - aby * t, dz = apz - abz * t;
  return dx * dx + dy * dy + dz * dz;
}

/** positions: nv x 3; adj: neighbour lists (the surface graph) */
export function heatWeights(positions: ArrayLike<number>, adj: readonly (readonly number[])[], bones: readonly HeatBone[], opts: HeatOptions = {}): HeatWeights {
  const t0 = typeof performance !== "undefined" ? performance.now() : Date.now();
  const nv = adj.length, nb = bones.length, c = opts.c ?? 6, sweeps = opts.sweeps ?? 300, K = opts.maxInfluences ?? 4;
  const P = (i: number): Vec3 => [positions[i * 3]!, positions[i * 3 + 1]!, positions[i * 3 + 2]!];
  // nearest (allowed) bone and its distance
  const near = new Int32Array(nv).fill(-1), H = new Float64Array(nv);
  const allowed: Uint8Array = new Uint8Array(nv * nb);
  for (let i = 0; i < nv; i++) {
    const p = P(i);
    let best = Infinity, bb = -1;
    for (let b = 0; b < nb; b++) {
      const ok = opts.allow ? opts.allow(b, p) : true;
      allowed[i * nb + b] = ok ? 1 : 0;
      if (!ok) continue;
      for (const [a, e] of bones[b]!.segments) { const d = segDist2(p, a, e); if (d < best) { best = d; bb = b; } }
    }
    near[i] = bb;
    H[i] = bb < 0 ? 0 : c / Math.max(best, 1e-6);
  }
  // Laplacian weights 1 / |e|^2
  const off = new Uint32Array(nv + 1);
  for (let i = 0; i < nv; i++) off[i + 1] = off[i]! + adj[i]!.length;
  const nbr = new Uint32Array(off[nv]!), lw = new Float64Array(off[nv]!), lsum = new Float64Array(nv);
  for (let i = 0; i < nv; i++) {
    let o = off[i]!;
    for (const j of adj[i]!) {
      const dx = positions[i * 3]! - positions[j * 3]!, dy = positions[i * 3 + 1]! - positions[j * 3 + 1]!, dz = positions[i * 3 + 2]! - positions[j * 3 + 2]!;
      const w = 1 / Math.max(dx * dx + dy * dy + dz * dz, 1e-8);
      nbr[o] = j; lw[o++] = w; lsum[i]! += w;
    }
  }
  // per bone Gauss-Seidel
  const W = new Float64Array(nv * nb);
  const w = new Float64Array(nv);
  for (let b = 0; b < nb; b++) {
    for (let i = 0; i < nv; i++) w[i] = near[i] === b ? 1 : 0;
    for (let s = 0; s < sweeps; s++) {
      for (let i = 0; i < nv; i++) {
        if (!allowed[i * nb + b]) { w[i] = 0; continue; }
        let acc = near[i] === b ? H[i]! : 0;
        for (let o = off[i]!; o < off[i + 1]!; o++) acc += lw[o]! * w[nbr[o]!]!;
        w[i] = acc / (lsum[i]! + H[i]!);
      }
    }
    for (let i = 0; i < nv; i++) W[i * nb + b] = w[i]!;
  }
  // top K, normalised
  const idx = new Uint8Array(nv * 4), out = new Float32Array(nv * 4);
  const order: number[] = [];
  for (let i = 0; i < nv; i++) {
    order.length = 0;
    for (let b = 0; b < nb; b++) order.push(b);
    order.sort((a, b2) => W[i * nb + b2]! - W[i * nb + a]! || a - b2);
    let s = 0;
    for (let k = 0; k < Math.min(K, 4); k++) s += Math.max(0, W[i * nb + order[k]!]!);
    if (s <= 1e-12) { idx[i * 4] = Math.max(0, near[i]!); out[i * 4] = 1; continue; }
    for (let k = 0; k < Math.min(K, 4); k++) { idx[i * 4 + k] = order[k]!; out[i * 4 + k] = Math.max(0, W[i * nb + order[k]!]!) / s; }
  }
  return { idx, w: out, ms: (typeof performance !== "undefined" ? performance.now() : Date.now()) - t0 };
}
