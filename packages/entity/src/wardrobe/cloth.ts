// Wardrobe spike (P1): panels -> a sewn cloth mesh, and the XPBD drape.
//
// Each panel is meshed as a Coons patch over its sides (pattern.ts); the cloth keeps every vertex's flat-pattern
// position, so rest lengths, UVs and the grainline all come from the pattern. Seams are vertex pairs with a closing
// schedule. The solver is XPBD with small steps (one Gauss-Seidel pass per substep, Macklin & Mueller), collision
// against a signed distance (the body, or the body in a pose), friction, and an optional seat proxy.
//
// Deterministic: Float64Array state, fixed constraint order, + - * / sqrt only (the body's SDF is the same), no Map
// iteration over runtime keys. Same inputs, same bytes, on every engine.
import { FABRICS, resample, type FabricId, type GarmentSpec, type PanelSpec, type Side, type EdgeFinish } from "./pattern.ts";
import { dexp } from "@keel-engine/core/dmath";

export const FAB_INDEX: Record<FabricId, number> = { jersey: 0, rib: 1, satin: 2 };

export interface PanelGrid { name: string; base: number; nu: number; nv: number; spec: PanelSpec; segIdx: Record<string, number[]> }
export interface Cloth {
  readonly name: string;
  readonly n: number;
  /** Flat pattern position (m). */
  readonly flat: Float64Array;
  /** Current position (m). */
  readonly x: Float64Array;
  readonly invMass: Float64Array;
  readonly panelOf: Int32Array;
  readonly fab: Uint8Array;
  readonly squish: Float64Array;
  readonly panels: PanelGrid[];
  readonly tris: Uint32Array;
  /** stretch, then bend: (i, j, rest, compliance) */
  readonly cI: Int32Array; readonly cJ: Int32Array; readonly cRest: Float64Array; readonly cComp: Float64Array;
  readonly nStretch: number;
  /** seam pairs (i, j, gap) */
  readonly sI: Int32Array; readonly sJ: Int32Array; readonly sGap: Float64Array;
  /** Free (unsewn) boundary chains: vertex indices along the edge, the finish, the panel. */
  readonly free: { verts: number[]; finish: EdgeFinish; panel: number }[];
  /** Pattern distance (cm) to the nearest sewn seam and the nearest free edge. */
  readonly seamDist: Float64Array; readonly freeDist: Float64Array;
  /** Zip-closed pairs (for the teeth). */
  readonly zip: [number, number][];
}

const sideRange = (side: Side, nu: number, nv: number, base: number, k: number): number =>
  side === "bottom" ? base + k : side === "top" ? base + nv * (nu + 1) + k : side === "left" ? base + k * (nu + 1) : base + k * (nu + 1) + nu;

export function buildCloth(g: GarmentSpec): Cloth {
  const panels: PanelGrid[] = [];
  let n = 0;
  for (const p of g.panels) {
    const nu = p.sides.bottom.reduce((s, q) => s + q.n, 0), nu2 = p.sides.top.reduce((s, q) => s + q.n, 0);
    const nv = p.sides.left.reduce((s, q) => s + q.n, 0), nv2 = p.sides.right.reduce((s, q) => s + q.n, 0);
    if (nu !== nu2 || nv !== nv2) throw new Error(`${g.name}.${p.name}: opposite sides differ (${nu}/${nu2}, ${nv}/${nv2})`);
    panels.push({ name: p.name, base: n, nu, nv, spec: p, segIdx: {} });
    n += (nu + 1) * (nv + 1);
  }
  const flat = new Float64Array(n * 2), x = new Float64Array(n * 3), invMass = new Float64Array(n), panelOf = new Int32Array(n);
  const fab = new Uint8Array(n), squish = new Float64Array(n), mass = new Float64Array(n);
  const tris: number[] = [];
  const ci: number[] = [], cj: number[] = [], crest: number[] = [], ccomp: number[] = [];
  const bi: number[] = [], bj: number[] = [], brest: number[] = [], bcomp: number[] = [];
  const freeChains: Cloth["free"] = [];
  const boundary: { pi: number; verts: number[]; sewn: boolean; finish: EdgeFinish; key: string }[] = [];
  const sewnKeys = new Set<string>();
  for (const s of g.seams) { sewnKeys.add(`${s.a.panel}/${s.a.side}/${s.a.seg}`); sewnKeys.add(`${s.b.panel}/${s.b.side}/${s.b.seg}`); }

  panels.forEach((P, pi) => {
    const { nu, nv, base, spec } = P;
    const sample = (side: Side): number[][] => {
      const out: number[][] = [];
      for (const s of spec.sides[side]) {
        const r = resample(s.pts, s.n);
        for (let k = out.length ? 1 : 0; k < r.length; k++) out.push(r[k]!);
      }
      return out;
    };
    const Bt = sample("bottom"), Tp = sample("top"), Lf = sample("left"), Rt = sample("right");
    const c00 = Bt[0]!, c10 = Bt[nu]!, c01 = Tp[0]!, c11 = Tp[nu]!;
    for (let j = 0; j <= nv; j++) for (let i = 0; i <= nu; i++) {
      const u = i / nu, v = j / nv, idx = base + j * (nu + 1) + i;
      let px: number, py: number;
      if (j === 0) { px = Bt[i]![0]!; py = Bt[i]![1]!; }
      else if (j === nv) { px = Tp[i]![0]!; py = Tp[i]![1]!; }
      else if (i === 0) { px = Lf[j]![0]!; py = Lf[j]![1]!; }
      else if (i === nu) { px = Rt[j]![0]!; py = Rt[j]![1]!; }
      else {
        px = (1 - v) * Bt[i]![0]! + v * Tp[i]![0]! + (1 - u) * Lf[j]![0]! + u * Rt[j]![0]!
          - ((1 - u) * (1 - v) * c00[0]! + u * (1 - v) * c10[0]! + (1 - u) * v * c01[0]! + u * v * c11[0]!);
        py = (1 - v) * Bt[i]![1]! + v * Tp[i]![1]! + (1 - u) * Lf[j]![1]! + u * Rt[j]![1]!
          - ((1 - u) * (1 - v) * c00[1]! + u * (1 - v) * c10[1]! + (1 - u) * v * c01[1]! + u * v * c11[1]!);
      }
      flat[idx * 2] = px / 100; flat[idx * 2 + 1] = py / 100;
      panelOf[idx] = pi; fab[idx] = FAB_INDEX[spec.fabric]; squish[idx] = spec.squish;
    }
    for (let j = 0; j <= nv; j++) for (let i = 0; i <= nu; i++) {
      const idx = base + j * (nu + 1) + i;
      const w = spec.place(flat[idx * 2]! * 100, flat[idx * 2 + 1]! * 100);
      x[idx * 3] = w[0]; x[idx * 3 + 1] = w[1]; x[idx * 3 + 2] = w[2];
    }
    // segment index lists
    for (const side of ["bottom", "top", "left", "right"] as Side[]) {
      let k = 0;
      for (const s of spec.sides[side]) {
        const ids: number[] = [];
        for (let t = 0; t <= s.n; t++) ids.push(sideRange(side, nu, nv, base, k + t));
        P.segIdx[`${side}/${s.name}`] = ids;
        const key = `${spec.name}/${side}/${s.name}`;
        boundary.push({ pi, verts: ids, sewn: sewnKeys.has(key), finish: s.finish ?? "raw", key });
        k += s.n;
      }
    }
    const fabSpec = FABRICS[spec.fabric];
    const F = (a: number) => [flat[a * 2]!, flat[a * 2 + 1]!];
    // a dart closed: across the wedge the intake collapses smoothly (t' = t - hw tanh(t / hw)), so the rest metric is
    // the sewn one; beyond the wedge it is a plain shift, inside it the folded intake
    const darts = (spec.darts ?? []).map((d) => {
      const ax = d.apex[0] / 100, ay = d.apex[1] / 100, mx = d.mouth[0] / 100 - ax, my = d.mouth[1] / 100 - ay;
      const L = Math.sqrt(mx * mx + my * my);
      return { ax, ay, ux: mx / L, uy: my / L, L, hw: d.width / 200 };
    });
    const M = (a: number): number[] => {
      let x = flat[a * 2]!, y = flat[a * 2 + 1]!;
      for (const d of darts) {
        const rx = x - d.ax, ry = y - d.ay;
        const s = rx * d.ux + ry * d.uy, t = -rx * d.uy + ry * d.ux;
        if (s <= 0) continue;
        const hw = d.hw * (s < d.L ? s / d.L : 1);
        if (hw < 1e-7) continue;
        const at = t < 0 ? -t : t, e2 = at / hw > 30 ? 0 : dexp(-2 * at / hw), th = (t < 0 ? -1 : 1) * (1 - e2) / (1 + e2);
        const t2 = t - hw * th;
        x = d.ax + s * d.ux - t2 * d.uy; y = d.ay + s * d.uy + t2 * d.ux;
      }
      return [x, y];
    };
    const dist = (a: number, b: number) => {
      const p = darts.length ? M(a) : F(a), q = darts.length ? M(b) : F(b);
      const dx = p[0]! - q[0]!, dy = p[1]! - q[1]!;
      const l = Math.sqrt(dx * dx + dy * dy);
      if (!darts.length) return l;
      const p0 = F(a), q0 = F(b), l0 = Math.sqrt((p0[0]! - q0[0]!) ** 2 + (p0[1]! - q0[1]!) ** 2);
      return l > l0 * 0.2 ? l : l0 * 0.2;
    };
    const id = (i: number, j: number) => base + j * (nu + 1) + i;
    for (let j = 0; j < nv; j++) for (let i = 0; i < nu; i++) {
      const a = id(i, j), b = id(i + 1, j), c = id(i + 1, j + 1), d = id(i, j + 1);
      const t = ((i + j) & 1) === 0 ? [a, b, c, a, c, d] : [a, b, d, b, c, d];
      for (let q = 0; q < 6; q += 3) {
        tris.push(t[q]!, t[q + 1]!, t[q + 2]!);
        const p0 = F(t[q]!), p1 = F(t[q + 1]!), p2 = F(t[q + 2]!);
        const area = Math.abs((p1[0]! - p0[0]!) * (p2[1]! - p0[1]!) - (p2[0]! - p0[0]!) * (p1[1]! - p0[1]!)) / 2;
        for (let r = 0; r < 3; r++) mass[t[q + r]!] = mass[t[q + r]!]! + area * fabSpec.density / 3;
      }
    }
    // stretch: grid edges + the quad's split diagonal
    for (let j = 0; j <= nv; j++) for (let i = 0; i <= nu; i++) {
      const a = id(i, j);
      const push = (b: number) => { ci.push(a); cj.push(b); crest.push(dist(a, b)); ccomp.push(fabSpec.stretch); };
      if (i < nu) push(id(i + 1, j));
      if (j < nv) push(id(i, j + 1));
      if (i < nu && j < nv) { if (((i + j) & 1) === 0) push(id(i + 1, j + 1)); else { ci.push(id(i + 1, j)); cj.push(id(i, j + 1)); crest.push(dist(id(i + 1, j), id(i, j + 1))); ccomp.push(fabSpec.stretch * 2); } }
      const pb = (b: number) => { bi.push(a); bj.push(b); brest.push(dist(a, b)); bcomp.push(fabSpec.bend); };
      if (i + 2 <= nu) pb(id(i + 2, j));
      if (j + 2 <= nv) pb(id(i, j + 2));
    }
  });
  // uniform mass per panel (its area over its vertices): no tiny-mass corners for the solver to fling
  for (const P of panels) {
    const end = P.base + (P.nu + 1) * (P.nv + 1);
    let tot = 0;
    for (let v = P.base; v < end; v++) tot += mass[v]!;
    const each = tot / (end - P.base);
    for (let v = P.base; v < end; v++) invMass[v] = each > 0 ? 1 / each : 0;
  }

  // seams
  const si: number[] = [], sj: number[] = [], sg: number[] = [];
  const zip: [number, number][] = [];
  const idsOf = (r: { panel: string; side: Side; seg: string; reverse?: boolean }) => {
    const P = panels.find((p) => p.name === r.panel);
    const ids = P?.segIdx[`${r.side}/${r.seg}`];
    if (!ids) throw new Error(`${g.name}: no segment ${r.panel}.${r.side}.${r.seg}`);
    return r.reverse ? ids.slice().reverse() : ids;
  };
  for (const s of g.seams) {
    const A = idsOf(s.a), Bv = idsOf(s.b);
    if (A.length !== Bv.length) throw new Error(`${g.name}: seam ${s.a.panel}.${s.a.seg} (${A.length}) vs ${s.b.panel}.${s.b.seg} (${Bv.length})`);
    const m = s.upTo !== undefined ? Math.round((A.length - 1) * s.upTo) + 1 : A.length;
    for (let k = 0; k < m; k++) {
      if (A[k] === Bv[k]) continue;
      si.push(A[k]!); sj.push(Bv[k]!); sg.push(s.gap ?? 0);
      if (s.gap) zip.push([A[k]!, Bv[k]!]);
    }
    // a zip's open part: a free edge on both sides
    if (s.upTo !== undefined && m < A.length) {
      freeChains.push({ verts: A.slice(m - 1), finish: "zip", panel: panelOf[A[0]!]! });
      freeChains.push({ verts: Bv.slice(m - 1), finish: "zip", panel: panelOf[Bv[0]!]! });
    }
  }
  for (const b of boundary) if (!b.sewn) freeChains.push({ verts: b.verts, finish: b.finish, panel: b.pi });

  // pattern distances to sewn / free edges (cm), per panel
  const seamDist = new Float64Array(n).fill(99), freeDist = new Float64Array(n).fill(99);
  panels.forEach((P, pi) => {
    const sewnPts: number[] = [], freePts: number[] = [];
    for (const b of boundary) {
      if (b.pi !== pi) continue;
      for (const v of b.verts) (b.sewn ? sewnPts : freePts).push(flat[v * 2]!, flat[v * 2 + 1]!);
    }
    for (const f of freeChains) if (f.panel === pi && f.finish === "zip") for (const v of f.verts) freePts.push(flat[v * 2]!, flat[v * 2 + 1]!);
    for (const d of P.spec.darts ?? []) for (let k = 0; k <= 24; k++) {
      const t = k / 24; sewnPts.push((d.apex[0] + (d.mouth[0] - d.apex[0]) * t) / 100, (d.apex[1] + (d.mouth[1] - d.apex[1]) * t) / 100);
    }
    const end = P.base + (P.nu + 1) * (P.nv + 1);
    for (let v = P.base; v < end; v++) {
      const px = flat[v * 2]!, py = flat[v * 2 + 1]!;
      let ds = 1e9, df = 1e9;
      for (let k = 0; k < sewnPts.length; k += 2) { const dx = px - sewnPts[k]!, dy = py - sewnPts[k + 1]!; const d = dx * dx + dy * dy; if (d < ds) ds = d; }
      for (let k = 0; k < freePts.length; k += 2) { const dx = px - freePts[k]!, dy = py - freePts[k + 1]!; const d = dx * dx + dy * dy; if (d < df) df = d; }
      seamDist[v] = Math.sqrt(ds) * 100; freeDist[v] = Math.sqrt(df) * 100;
    }
  });
  return {
    name: g.name, n, flat, x, invMass, panelOf, fab, squish, panels, tris: Uint32Array.from(tris),
    cI: Int32Array.from([...ci, ...bi]), cJ: Int32Array.from([...cj, ...bj]), cRest: Float64Array.from([...crest, ...brest]), cComp: Float64Array.from([...ccomp, ...bcomp]),
    nStretch: ci.length, sI: Int32Array.from(si), sJ: Int32Array.from(sj), sGap: Float64Array.from(sg), free: freeChains, seamDist, freeDist, zip,
  };
}

// ---------------------------------------------------------------- solver
export type SDF3 = (x: number, y: number, z: number) => number;
export interface Seat { top: number; front: number; back: number; half: number }
export interface DrapeOptions {
  frames: number; substeps: number;
  /** Frames over which the seams pull closed (0: they start closed). */
  closeFrames: number;
  sdf: SDF3;
  /** Per-vertex collision margin (m) from the body surface. */
  margin: Float64Array | number;
  friction: number;
  /** Velocity kept per substep (1: none lost). */
  damping: number;
  gravity?: number;
  seat?: Seat | null;
  /** Velocity cap (m/s): draping is quasi-static, so a large correction must not become a large velocity. */
  vmax?: number;
  /** Per-substep velocity damping once the seams have closed (default: damping). Heavy damping sews without
   *  overshoot; lighter damping afterwards lets the cloth hang under gravity. */
  dampingAfter?: number;
  /** Soft tether to target positions (pose settles): max distance (m) from the target. */
  tether?: { target: Float64Array; max: number } | null;
}
export interface DrapeStats { ms: number; substeps: number; constraints: number; sdfEvals: number }

export function drape(c: Cloth, o: DrapeOptions): DrapeStats {
  const t0 = performance.now();
  const N = c.n, X = c.x, W = c.invMass;
  const P = new Float64Array(N * 3), V = new Float64Array(N * 3);
  const dt = 1 / 60 / o.substeps, dt2 = dt * dt;
  const g = o.gravity ?? 9.81;
  const margin = typeof o.margin === "number" ? null : o.margin, m0 = typeof o.margin === "number" ? o.margin : 0;
  const NS = c.sI.length;
  const seam0 = new Float64Array(NS);
  for (let k = 0; k < NS; k++) {
    const a = c.sI[k]! * 3, b = c.sJ[k]! * 3;
    const dx = X[a]! - X[b]!, dy = X[a + 1]! - X[b + 1]!, dz = X[a + 2]! - X[b + 2]!;
    seam0[k] = o.closeFrames > 0 ? Math.sqrt(dx * dx + dy * dy + dz * dz) : c.sGap[k]!;
  }
  let evals = 0;
  const sdf = o.sdf;
  const H = 0.0008;
  const collide = (i: number, prevX: number, prevY: number, prevZ: number) => {
    const k = i * 3;
    const px = P[k]!, py = P[k + 1]!, pz = P[k + 2]!;
    const mg = margin ? margin[i]! : m0;
    const d = sdf(px, py, pz); evals++;
    if (d < mg) {
      const gx = sdf(px + H, py, pz) - d, gy = sdf(px, py + H, pz) - d, gz = sdf(px, py, pz + H) - d; evals += 3;
      const gl = Math.sqrt(gx * gx + gy * gy + gz * gz);
      if (gl > 1e-12) {
        const nx = gx / gl, ny = gy / gl, nz = gz / gl, pen = mg - d;
        let qx = px + nx * pen, qy = py + ny * pen, qz = pz + nz * pen;
        // friction: remove a share of the tangential travel this substep
        const tx = qx - prevX, ty = qy - prevY, tz = qz - prevZ;
        const tn = tx * nx + ty * ny + tz * nz;
        const ux = tx - tn * nx, uy = ty - tn * ny, uz = tz - tn * nz;
        const ul = Math.sqrt(ux * ux + uy * uy + uz * uz);
        if (ul > 0) {
          const f = o.friction * pen / ul;
          const s = f >= 1 ? 1 : f;
          qx -= ux * s; qy -= uy * s; qz -= uz * s;
        }
        P[k] = qx; P[k + 1] = qy; P[k + 2] = qz;
      }
    }
    if (o.seat) {
      const s = o.seat;
      // cushion top (a slab) and back (a wall), both with the margin
      if (P[k + 2]! < s.front && P[k + 2]! > s.back && P[k]! > -s.half && P[k]! < s.half && P[k + 1]! < s.top + mg && P[k + 1]! > s.top - 0.12) {
        P[k + 1] = s.top + mg;
        P[k] = P[k]! - (P[k]! - prevX) * o.friction; P[k + 2] = P[k + 2]! - (P[k + 2]! - prevZ) * o.friction;
      }
      if (P[k + 2]! < s.back + mg && P[k + 1]! > s.top && P[k + 1]! < s.top + 0.55 && P[k]! > -s.half && P[k]! < s.half) P[k + 2] = s.back + mg;
    }
  };
  const total = o.frames * o.substeps;
  const NC = c.cI.length;
  const close = o.closeFrames * o.substeps;
  for (let step = 0; step < total; step++) {
    const damp = step < close ? o.damping * 0.985 : (o.dampingAfter ?? o.damping);
    for (let i = 0; i < N; i++) {
      const k = i * 3;
      if (W[i] === 0) { P[k] = X[k]!; P[k + 1] = X[k + 1]!; P[k + 2] = X[k + 2]!; continue; }
      V[k] = V[k]! * damp; V[k + 1] = (V[k + 1]! - g * dt) * damp; V[k + 2] = V[k + 2]! * damp;
      P[k] = X[k]! + V[k]! * dt; P[k + 1] = X[k + 1]! + V[k + 1]! * dt; P[k + 2] = X[k + 2]! + V[k + 2]! * dt;
    }
    // stretch + bend
    for (let q = 0; q < NC; q++) {
      const a = c.cI[q]!, b = c.cJ[q]!, wa = W[a]!, wb = W[b]!;
      const ka = a * 3, kb = b * 3;
      const dx = P[ka]! - P[kb]!, dy = P[ka + 1]! - P[kb + 1]!, dz = P[ka + 2]! - P[kb + 2]!;
      const l = Math.sqrt(dx * dx + dy * dy + dz * dz);
      if (l < 1e-12) continue;
      const C = l - c.cRest[q]!;
      // bending only resists compression across two edges (cloth buckles freely, resists folding sharply)
      const at = c.cComp[q]! / dt2;
      const s = -C / (wa + wb + at) / l;
      P[ka] = P[ka]! + dx * s * wa; P[ka + 1] = P[ka + 1]! + dy * s * wa; P[ka + 2] = P[ka + 2]! + dz * s * wa;
      P[kb] = P[kb]! - dx * s * wb; P[kb + 1] = P[kb + 1]! - dy * s * wb; P[kb + 2] = P[kb + 2]! - dz * s * wb;
    }
    // seams
    const frac = close > 0 && step < close ? 1 - (step + 1) / close : 0;
    for (let q = 0; q < NS; q++) {
      const a = c.sI[q]!, b = c.sJ[q]!, wa = W[a]!, wb = W[b]!;
      const ka = a * 3, kb = b * 3;
      const dx = P[ka]! - P[kb]!, dy = P[ka + 1]! - P[kb + 1]!, dz = P[ka + 2]! - P[kb + 2]!;
      const l = Math.sqrt(dx * dx + dy * dy + dz * dz);
      const gap = c.sGap[q]!, r0 = seam0[q]! * frac;
      const rest = r0 > gap ? r0 : gap;
      if (l <= rest || l < 1e-12) continue;
      const s = -(l - rest) / (wa + wb + 1e-9 / dt2) / l;
      P[ka] = P[ka]! + dx * s * wa; P[ka + 1] = P[ka + 1]! + dy * s * wa; P[ka + 2] = P[ka + 2]! + dz * s * wa;
      P[kb] = P[kb]! - dx * s * wb; P[kb + 1] = P[kb + 1]! - dy * s * wb; P[kb + 2] = P[kb + 2]! - dz * s * wb;
    }
    if (o.tether) {
      const T = o.tether.target, mx = o.tether.max;
      for (let i = 0; i < N; i++) {
        const k = i * 3;
        const dx = P[k]! - T[k]!, dy = P[k + 1]! - T[k + 1]!, dz = P[k + 2]! - T[k + 2]!;
        const l = Math.sqrt(dx * dx + dy * dy + dz * dz);
        if (l > mx) { const s = mx / l; P[k] = T[k]! + dx * s; P[k + 1] = T[k + 1]! + dy * s; P[k + 2] = T[k + 2]! + dz * s; }
      }
    }
    for (let i = 0; i < N; i++) { if (W[i] !== 0) collide(i, X[i * 3]!, X[i * 3 + 1]!, X[i * 3 + 2]!); }
    const VMAX = o.vmax ?? 0.6;
    for (let i = 0; i < N; i++) {
      const k = i * 3;
      let vx = (P[k]! - X[k]!) / dt, vy = (P[k + 1]! - X[k + 1]!) / dt, vz = (P[k + 2]! - X[k + 2]!) / dt;
      const vv = vx * vx + vy * vy + vz * vz;
      if (vv > VMAX * VMAX) { const f = VMAX / Math.sqrt(vv); vx *= f; vy *= f; vz *= f; }
      V[k] = vx; V[k + 1] = vy; V[k + 2] = vz;
      X[k] = P[k]!; X[k + 1] = P[k + 1]!; X[k + 2] = P[k + 2]!;
    }
  }
  return { ms: performance.now() - t0, substeps: total, constraints: NC + NS, sdfEvals: evals };
}

/** Push every vertex out of the body before the first step (placement can start inside a limb). */
export function projectOut(c: Cloth, sdf: SDF3, margin: number, iters = 4): void {
  const X = c.x, H = 0.0008;
  for (let i = 0; i < c.n; i++) {
    for (let it = 0; it < iters; it++) {
      const k = i * 3, px = X[k]!, py = X[k + 1]!, pz = X[k + 2]!;
      const d = sdf(px, py, pz);
      if (d >= margin) break;
      const gx = sdf(px + H, py, pz) - d, gy = sdf(px, py + H, pz) - d, gz = sdf(px, py, pz + H) - d;
      const gl = Math.sqrt(gx * gx + gy * gy + gz * gz);
      if (gl < 1e-12) break;
      const s = (margin - d) / gl;
      X[k] = px + gx * s; X[k + 1] = py + gy * s; X[k + 2] = pz + gz * s;
    }
  }
}

/** Close the seams exactly (both sides to the midpoint), so the shell has no cracks. */
/** Union-find over the closed seam pairs: corners where three or four panels meet (shoulder, armhole and sleeve cap;
 *  the underarm) become one cluster, so welding and normals treat them as one point. */
export function seamRoots(c: Cloth): Int32Array {
  const P = new Int32Array(c.n);
  for (let i = 0; i < c.n; i++) P[i] = i;
  const find = (i: number): number => { while (P[i] !== i) { P[i] = P[P[i]!]!; i = P[i]!; } return i; };
  for (let q = 0; q < c.sI.length; q++) {
    if (c.sGap[q]! > 0) continue;
    const a = find(c.sI[q]!), b = find(c.sJ[q]!);
    if (a !== b) { if (a < b) P[b] = a; else P[a] = b; }
  }
  for (let i = 0; i < c.n; i++) P[i] = find(i);
  return P;
}
export function weldSeams(c: Cloth, X: Float64Array = c.x): void {
  const R = seamRoots(c);
  const S = new Float64Array(c.n * 3), K = new Int32Array(c.n);
  for (let i = 0; i < c.n; i++) { const r = R[i]!; K[r] = K[r]! + 1; for (let d = 0; d < 3; d++) S[r * 3 + d] = S[r * 3 + d]! + X[i * 3 + d]!; }
  for (let i = 0; i < c.n; i++) { const r = R[i]!; if (K[r]! > 1) for (let d = 0; d < 3; d++) X[i * 3 + d] = S[r * 3 + d]! / K[r]!; }
}

export function vertexNormals(c: Cloth, X: Float64Array = c.x): Float64Array {
  const Nn = new Float64Array(c.n * 3), T = c.tris;
  for (let t = 0; t < T.length; t += 3) {
    const a = T[t]! * 3, b = T[t + 1]! * 3, d = T[t + 2]! * 3;
    const ux = X[b]! - X[a]!, uy = X[b + 1]! - X[a + 1]!, uz = X[b + 2]! - X[a + 2]!;
    const vx = X[d]! - X[a]!, vy = X[d + 1]! - X[a + 1]!, vz = X[d + 2]! - X[a + 2]!;
    const nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
    for (const k of [a, b, d]) { Nn[k] = Nn[k]! + nx; Nn[k + 1] = Nn[k + 1]! + ny; Nn[k + 2] = Nn[k + 2]! + nz; }
  }
  // share across seams: one normal per welded cluster, so the shell's offset surfaces stay closed at seam corners
  const R = seamRoots(c), S = new Float64Array(c.n * 3);
  for (let i = 0; i < c.n; i++) { const r = R[i]!; for (let d = 0; d < 3; d++) S[r * 3 + d] = S[r * 3 + d]! + Nn[i * 3 + d]!; }
  for (let i = 0; i < c.n; i++) { const r = R[i]!; for (let d = 0; d < 3; d++) Nn[i * 3 + d] = S[r * 3 + d]!; }
  for (let i = 0; i < c.n; i++) {
    const k = i * 3, l = Math.sqrt(Nn[k]! * Nn[k]! + Nn[k + 1]! * Nn[k + 1]! + Nn[k + 2]! * Nn[k + 2]!);
    if (l > 0) { Nn[k] = Nn[k]! / l; Nn[k + 1] = Nn[k + 1]! / l; Nn[k + 2] = Nn[k + 2]! / l; }
  }
  return Nn;
}

/** Make each panel's triangles face away from the body (outward normals): flip a panel whose mean normal points in. */
export function orientOutward(c: Cloth, sdf: SDF3): void {
  const N = vertexNormals(c);
  const T = c.tris as unknown as Uint32Array;
  for (const P of c.panels) {
    let s = 0;
    const end = P.base + (P.nu + 1) * (P.nv + 1);
    for (let v = P.base; v < end; v += 3) {
      const k = v * 3, px = c.x[k]!, py = c.x[k + 1]!, pz = c.x[k + 2]!;
      const d0 = sdf(px, py, pz), d1 = sdf(px + N[k]! * 0.004, py + N[k + 1]! * 0.004, pz + N[k + 2]! * 0.004);
      s += d1 > d0 ? 1 : -1;
    }
    if (s >= 0) continue;
    for (let t = 0; t < T.length; t += 3) {
      if (c.panelOf[T[t]!] !== c.panels.indexOf(P)) continue;
      const a = T[t + 1]!; T[t + 1] = T[t + 2]!; T[t + 2] = a;
    }
  }
}

// ---------------------------------------------------------------- layering: the outer layer compresses the inner
/** Squish the inner cloth under the outer (Cyberpunk-style garment support): where the outer covers it, the inner is
 *  pulled in to sit under the outer's inside by its own thickness, by up to its squish weight, never into the body. */
export function squishUnder(inner: Cloth, outer: Cloth, outerX: Float64Array, outerN: Float64Array, gap: number, sdf: SDF3, bodyMargin: number): { moved: number; maxMove: number } {
  const CELL = 0.025;
  const grid = new Map<number, number[]>();
  const key = (x: number, y: number, z: number) => ((Math.floor(x / CELL) + 512) * 1024 + (Math.floor(y / CELL) + 512)) * 1024 + (Math.floor(z / CELL) + 512);
  for (let v = 0; v < outer.n; v++) {
    const k = key(outerX[v * 3]!, outerX[v * 3 + 1]!, outerX[v * 3 + 2]!);
    let a = grid.get(k); if (!a) { a = []; grid.set(k, a); } a.push(v);
  }
  const X = inner.x;
  let moved = 0, maxMove = 0;
  for (let i = 0; i < inner.n; i++) {
    const w = inner.squish[i]!;
    if (w <= 0) continue;
    const px = X[i * 3]!, py = X[i * 3 + 1]!, pz = X[i * 3 + 2]!;
    const cx = Math.floor(px / CELL), cy = Math.floor(py / CELL), cz = Math.floor(pz / CELL);
    let best = -1, bd = 1e9;
    for (let dx = -1; dx <= 1; dx++) for (let dy = -1; dy <= 1; dy++) for (let dz = -1; dz <= 1; dz++) {
      const a = grid.get(((cx + dx + 512) * 1024 + (cy + dy + 512)) * 1024 + (cz + dz + 512));
      if (!a) continue;
      for (const v of a) {
        const ex = outerX[v * 3]! - px, ey = outerX[v * 3 + 1]! - py, ez = outerX[v * 3 + 2]! - pz;
        const d = ex * ex + ey * ey + ez * ez;
        if (d < bd || (d === bd && v < best)) { bd = d; best = v; }
      }
    }
    if (best < 0) continue;
    const nx = outerN[best * 3]!, ny = outerN[best * 3 + 1]!, nz = outerN[best * 3 + 2]!;
    const qx = outerX[best * 3]!, qy = outerX[best * 3 + 1]!, qz = outerX[best * 3 + 2]!;
    const s = (px - qx) * nx + (py - qy) * ny + (pz - qz) * nz;
    // tangential distance: only where the outer actually covers this point
    const tx = px - qx - s * nx, ty = py - qy - s * ny, tz = pz - qz - s * nz;
    if (tx * tx + ty * ty + tz * tz > 0.018 * 0.018) continue;
    if (s < -0.03) continue;
    const allowed = -gap;
    if (s <= allowed) continue;
    const mv = (s - allowed) * w;
    let rx = px - nx * mv, ry = py - ny * mv, rz = pz - nz * mv;
    // never into the body
    const d = sdf(rx, ry, rz);
    if (d < bodyMargin) {
      const H = 0.0008;
      const gx = sdf(rx + H, ry, rz) - d, gy = sdf(rx, ry + H, rz) - d, gz = sdf(rx, ry, rz + H) - d;
      const gl = Math.sqrt(gx * gx + gy * gy + gz * gz);
      if (gl > 1e-12) { const f = (bodyMargin - d) / gl; rx += gx * f; ry += gy * f; rz += gz * f; }
    }
    X[i * 3] = rx; X[i * 3 + 1] = ry; X[i * 3 + 2] = rz;
    moved++;
    if (mv > maxMove) maxMove = mv;
  }
  return { moved, maxMove };
}
