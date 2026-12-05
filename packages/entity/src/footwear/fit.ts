// Footwear: the fit stage (SYSTEM.md section 6). Each program's last and mesh are built ONCE per geometry on the
// canonical foot; a person's shoe is that canonical shoe MORPHED by the foot-measurement delta (length and back, the
// plan's widths along the foot, the ankle's height over the footbed, the leg's section up the shaft), checked against
// the person's own posed foot, and rebuilt in full only when the check fails (logged). Results are cached as their
// own stage, keyed by sha256(geometry fields | foot measurements | engine lock). Colour and material are not in the
// key: a colourway is a uniform change and never reaches this stage.
import { sha256 } from "../wardrobe/sha256.ts";
import { lastPlan, smooth, type V3 } from "./last.ts";
import { buildShoe, type BuiltShoe, type ShoeStance } from "./build.ts";
import { FOOT_MEAN, footKey, profileAt, type FootSpec } from "./foot.ts";
import { geometryKey, type ShoeGeometry } from "./recipe.ts";
import type { ShoeMesh } from "./mesh.ts";

export interface FittedShoe {
  readonly key: string;
  readonly mesh: ShoeMesh;
  readonly stance: ShoeStance;
  /** "morph": the canonical shoe warped to this foot; "build": a full build (the canonical foot itself, or a fallback) */
  readonly source: "morph" | "build";
  /** the person's posed foot against the shoe's inner surface (m, + outside), when a posed foot was given */
  readonly residual: { readonly worst: number; readonly p95: number } | null;
  readonly ms: number;
}

export interface FootwearStageOptions {
  /** the engine lock (part of every key) */
  readonly lock: string;
  /** the canonical foot the programs are built on (default FOOT_MEAN). A host with a measured cast passes its mean,
   *  per geometry when its feet are posed per heel height (anatomy.ts): meanFoot of the cast's fits for that geometry */
  readonly canonical?: FootSpec | ((g: ShoeGeometry) => FootSpec);
  /** the largest foot-outside-last the morph may leave before a full rebuild (m) */
  readonly tolerance?: number;
  /** cache bound (entries; oldest evicted first) */
  readonly maxEntries?: number;
  readonly log?: (line: string) => void;
}

export interface FootwearStageStats {
  hits: number; morphs: number; builds: number; fallbacks: number; canonicalBuilds: number;
  msMorph: number; msBuild: number; msCanonical: number;
}

const enc = new TextEncoder();
const DBG: ((s: string) => void) | null = (globalThis as { process?: { env?: Record<string, string> } }).process?.env?.FW_DBG ? (s) => console.log(s) : null;
const now = () => (typeof performance !== "undefined" ? performance.now() : Date.now());

type Plan = ReturnType<typeof lastPlan>;

/** The warp from the canonical last's space to a person's (and back), from the two plans and legs. */
function warpOf(C: Plan, Cf: FootSpec, P: Plan, Pf: FootSpec) {
  const zs = (P.z1 - P.z0) / (C.z1 - C.z0);
  const clampZ = (pl: Plan, z: number) => Math.min(pl.z1 - 0.002, Math.max(pl.z0 + 0.002, z));
  const across = (pl: Plan, z: number): [number, number] => { const [l, m] = pl.edges(clampZ(pl, z)); return [(l + m) / 2, l - m + 0.01]; };
  const bedY = (pl: Plan, z: number) => pl.floor + pl.bed(clampZ(pl, z));
  const lc = Cf.leg, lp = Pf.leg;
  // the dorsum's height over the footbed (the last's dome: the profile's top + its ease, or the instep figure)
  const topH = (pl: Plan, f: FootSpec, z: number) => {
    const pr = f.profile;
    return Math.max(0.012, (pr ? profileAt(pr, pr.top, clampZ(pl, z)) : f.instep * 0.9) + 0.004);
  };
  const topW = (z: number) => (Cf.profile && Pf.profile ? smooth((z - C.legFront0 + 0.005) / 0.03) : 0);
  const legW = (y: number) => smooth((y + 0.035) / 0.04);
  const fwd = (p: V3): { p: V3; s: V3 } => {
    const [x, y, z] = p;
    const z2 = P.z0 + (z - C.z0) * zs;
    const [cc, wc] = across(C, z), [cp, wp] = across(P, z2);
    const r = wp / wc;
    let x2 = cp + (x - cc) * r;
    const bc = bedY(C, z), bp = bedY(P, z2), h = y - bc;
    let y2: number, sy = 1;
    if (h <= 0) y2 = bp + h;
    else if (y < 0) {
      // over the footbed: the dorsum's own height ahead of the leg (the instep, the toes), the ankle's behind it
      const ank = -bp / -bc, wt = topW(z);
      sy = wt > 0 ? ank + (topH(P, Pf, z2) / topH(C, Cf, z) - ank) * wt : ank;
      y2 = bp + h * sy;
      // continuous into the shaft: the scaled height meets y at the ankle
      if (y2 > 0) y2 = y;
    } else y2 = y;
    // up the shaft: the leg's own section
    const w = legW(y);
    let z3 = z2;
    if (w > 0) {
      const xl = (lp.x ?? 0) + (x - (lc.x ?? 0)) * (lp.rx / lc.rx), zl = (lp.z ?? 0) + (z - (lc.z ?? 0)) * (lp.rz / lc.rz);
      x2 += (xl - x2) * w; z3 += (zl - z2) * w;
    }
    const sx = r + (lp.rx / lc.rx - r) * w, sz = zs + (lp.rz / lc.rz - zs) * w;
    return { p: [x2, y2, z3], s: [sx, sy, sz] };
  };
  // the inverse (for the residual check): fixed-point on the forward map (it is near the identity)
  const inv = (q: V3): V3 => {
    let p: V3 = [q[0], q[1], q[2]];
    for (let k = 0; k < 6; k++) {
      const { p: f, s } = fwd(p);
      p = [p[0] + (q[0] - f[0]) / s[0], p[1] + (q[1] - f[1]) / s[1], p[2] + (q[2] - f[2]) / s[2]];
    }
    return p;
  };
  return { fwd, inv, zs };
}

function morphShoe(canon: BuiltShoe, Cf: FootSpec, Pf: FootSpec, g: ShoeGeometry) {
  const C = lastPlan(Cf, g), P = lastPlan(Pf, g);
  const W = warpOf(C, Cf, P, Pf);
  const m = canon.mesh, n = m.positions.length / 3;
  const pos = new Float32Array(n * 3), nor = new Float32Array(n * 3);
  for (let i = 0; i < n; i++) {
    const { p, s } = W.fwd([m.positions[i * 3]!, m.positions[i * 3 + 1]!, m.positions[i * 3 + 2]!]);
    pos[i * 3] = p[0]; pos[i * 3 + 1] = p[1]; pos[i * 3 + 2] = p[2];
    // normals by the inverse transpose of the local scale
    const nx = m.normals[i * 3]! / s[0], ny = m.normals[i * 3 + 1]! / s[1], nz = m.normals[i * 3 + 2]! / s[2], l = Math.sqrt(nx * nx + ny * ny + nz * nz) || 1;
    nor[i * 3] = nx / l; nor[i * 3 + 1] = ny / l; nor[i * 3 + 2] = nz / l;
  }
  const mesh: ShoeMesh = { ...m, positions: pos, normals: nor };
  const st = canon.stance, zmap = (z: number) => P.z0 + (z - C.z0) * W.zs;
  const collar = st.collar.map((c) => W.fwd(c as V3).p);
  const stance: ShoeStance = {
    ...st, floor: P.floor, lift: P.lift, crease: zmap(st.crease), heelContact: zmap(st.heelContact), toeTip: zmap(st.toeTip),
    collar, collarBack: collar[0]![1] - P.floor,
  };
  const residual = (posed: Float64Array) => {
    const d: number[] = [];
    for (let i = 0; i < posed.length / 3; i++) {
      const y = posed[i * 3 + 1]!; if (y > -0.01) continue;
      const q = W.inv([posed[i * 3]!, y, posed[i * 3 + 2]!]);
      const v = canon.last.f(q[0], q[1], q[2]);
      if (DBG && v > 0.0018) DBG(`out ${(v * 1000).toFixed(1)} at ${posed[i * 3]!.toFixed(3)},${(y - P.floor).toFixed(3)},${posed[i * 3 + 2]!.toFixed(3)} (z0 ${P.z0.toFixed(3)})`);
      d.push(v);
    }
    d.sort((a, b) => a - b);
    return { worst: d.length ? d[d.length - 1]! : 0, p95: d.length ? d[Math.floor(d.length * 0.95)]! : 0 };
  };
  return { mesh, stance, residual };
}

/** The footwear stage: canonical builds per geometry, morphs per person, a bounded cache, and its counters. */
export class FootwearStage {
  private readonly canonFoot: (g: ShoeGeometry) => FootSpec;
  private readonly tol: number;
  private readonly max: number;
  private readonly canon = new Map<string, BuiltShoe>();
  private readonly cache = new Map<string, FittedShoe>();
  readonly stats: FootwearStageStats = { hits: 0, morphs: 0, builds: 0, fallbacks: 0, canonicalBuilds: 0, msMorph: 0, msBuild: 0, msCanonical: 0 };
  private readonly o: FootwearStageOptions;
  constructor(o: FootwearStageOptions) {
    this.o = o;
    const c = o.canonical ?? FOOT_MEAN;
    this.canonFoot = typeof c === "function" ? c : () => c;
    this.tol = o.tolerance ?? 0.0018; this.max = o.maxEntries ?? 64;
  }
  /** The stage key: geometry fields | foot measurements | lock (and the canonical foot the morph starts from). */
  key(g: ShoeGeometry, foot: FootSpec): string {
    return sha256(enc.encode(`footwear@1|${geometryKey(g)}|${footKey(foot)}|${footKey(this.canonFoot(g))}|${this.o.lock}`));
  }
  private canonical(g: ShoeGeometry): BuiltShoe {
    const k = geometryKey(g);
    let c = this.canon.get(k);
    if (!c) { const t = now(); c = buildShoe(this.canonFoot(g), g); this.stats.msCanonical += now() - t; this.stats.canonicalBuilds++; this.canon.set(k, c); }
    return c;
  }
  /** The shoe for this foot. `posed` (the person's posed foot in the shoe frame, anatomy.ts) enables the morph's
   *  check; without it the morph is trusted. */
  shoe(g: ShoeGeometry, foot: FootSpec, posed?: Float64Array): FittedShoe {
    const key = this.key(g, foot);
    const hit = this.cache.get(key);
    if (hit) { this.stats.hits++; this.cache.delete(key); this.cache.set(key, hit); return hit; }
    const t0 = now();
    let out: FittedShoe;
    const cf = this.canonFoot(g);
    if (footKey(foot) === footKey(cf)) {
      const c = this.canonical(g);
      out = { key, mesh: c.mesh, stance: c.stance, source: "build", residual: null, ms: now() - t0 };
    } else {
      const c = this.canonical(g), t1 = now();
      const mo = morphShoe(c, cf, foot, g);
      const res = posed ? mo.residual(posed) : null;
      if (!res || res.worst <= this.tol) {
        out = { key, mesh: mo.mesh, stance: mo.stance, source: "morph", residual: res, ms: now() - t1 };
        this.stats.morphs++; this.stats.msMorph += out.ms;
      } else {
        this.o.log?.(`footwear: morph residual ${(res.worst * 1000).toFixed(1)} mm > ${(this.tol * 1000).toFixed(1)} mm for ${g.program}; full rebuild`);
        const t2 = now(), b = buildShoe(foot, g);
        out = { key, mesh: b.mesh, stance: b.stance, source: "build", residual: posed ? fullResidual(b, posed) : null, ms: now() - t2 };
        this.stats.fallbacks++; this.stats.builds++; this.stats.msBuild += out.ms;
      }
    }
    this.cache.set(key, out);
    while (this.cache.size > this.max) this.cache.delete(this.cache.keys().next().value!);
    return out;
  }
  /** Hit rate and per-stage timings, for the stage report. */
  report(): string {
    const s = this.stats, req = s.hits + s.morphs + s.builds;
    return `footwear stage: ${req} requests, ${s.hits} hits (${req ? ((100 * s.hits) / req).toFixed(0) : 0}%), ${s.morphs} morphs (${s.morphs ? (s.msMorph / s.morphs).toFixed(0) : 0} ms avg), ${s.builds} builds (${s.fallbacks} fallbacks, ${s.builds ? (s.msBuild / s.builds).toFixed(0) : 0} ms avg), ${s.canonicalBuilds} canonical builds (${s.msCanonical.toFixed(0)} ms)`;
  }
}

function fullResidual(b: BuiltShoe, posed: Float64Array) {
  const d: number[] = [];
  for (let i = 0; i < posed.length / 3; i++) { const y = posed[i * 3 + 1]!; if (y > -0.01) continue; d.push(b.last.f(posed[i * 3]!, y, posed[i * 3 + 2]!)); }
  d.sort((a, c) => a - c);
  return { worst: d.length ? d[d.length - 1]! : 0, p95: d.length ? d[Math.floor(d.length * 0.95)]! : 0 };
}

/** A cast's mean foot (the canonical foot for a measured cast): measurements averaged, profiles averaged station by
 *  station on the normalised length (the leg sections by height). */
export function meanFoot(feet: readonly FootSpec[]): FootSpec {
  const k = feet.length, avg = (f: (s: FootSpec) => number) => feet.reduce((a, s) => a + f(s), 0) / k;
  const base: FootSpec = {
    length: avg((s) => s.length), back: avg((s) => s.back), ankle: avg((s) => s.ankle), ballWidth: avg((s) => s.ballWidth),
    heelWidth: avg((s) => s.heelWidth), instep: avg((s) => s.instep),
    leg: { rx: avg((s) => s.leg.rx), rz: avg((s) => s.leg.rz), x: avg((s) => s.leg.x ?? 0), z: avg((s) => s.leg.z ?? 0) },
    centre: { heel: avg((s) => s.centre?.heel ?? 0), ball: avg((s) => s.centre?.ball ?? 0) },
  };
  if (!feet.every((f) => f.profile)) return base;
  const S = feet[0]!.profile!.z.length;
  const z: number[] = [], lat: number[] = [], med: number[] = [], top: number[] = [];
  for (let i = 0; i < S; i++) {
    z.push(-base.back + (i / (S - 1)) * base.length);
    const at = (col: "lat" | "med" | "top") => avg((s) => { const p = s.profile!; const zz = -s.back + (i / (S - 1)) * s.length; let j = 0; while (j < p.z.length - 2 && p.z[j + 1]! < zz) j++; const u = Math.min(1, Math.max(0, (zz - p.z[j]!) / (p.z[j + 1]! - p.z[j]!))); return p[col][j]! + (p[col][j + 1]! - p[col][j]!) * u; });
    lat.push(at("lat")); med.push(at("med")); top.push(at("top"));
  }
  const legs = feet.map((f) => f.profile!.leg).filter((l) => !!l);
  let leg: { y: number[]; x0: number[]; x1: number[]; z0: number[]; z1: number[] } | undefined;
  if (legs.length === k) {
    const y0 = Math.max(...legs.map((l) => l!.y[0]!)), y1 = Math.min(...legs.map((l) => l!.y[l!.y.length - 1]!));
    leg = { y: [], x0: [], x1: [], z0: [], z1: [] };
    for (let y = y0; y <= y1 + 1e-9; y += 0.005) {
      leg.y.push(y);
      for (const c of ["x0", "x1", "z0", "z1"] as const) leg[c].push(legs.reduce((a, l) => { const Y = l!.y; let j = 0; while (j < Y.length - 2 && Y[j + 1]! < y) j++; const u = Math.min(1, Math.max(0, (y - Y[j]!) / (Y[j + 1]! - Y[j]! || 1))); return a + l![c][j]! + (l![c][j + 1]! - l![c][j]!) * u; }, 0) / k);
    }
  }
  return { ...base, profile: { z, lat, med, top, ...(leg ? { leg } : {}) } };
}
