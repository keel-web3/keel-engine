// The swept collision checker (SYSTEM.md §9; pairing/recipes/COLLISION-CONTRACT.md): a take in, a deterministic event
// list out. It reads the ONE compiled contact world (contact/collision.ts compileContactWorld: pairs, limits, tiers,
// pins, obligations, report bytes) and adds only what the offline gate needs on top: posing, the narrow phase and the
// sweep. The runtime resolver reads the same world, so the two can never disagree about a limit.
//
//   const world = compileContactWorld({ table: SURFACE_CLASSES, objects: [{ object: "her", type: "her", hash, collision }, ...] });
//   const report = checkTake(world, { take: "her-redline/board", frames, actions });   // same take -> same bytes
//
// Per tick (120 Hz) and tier, for every compiled pair whose bounds overlap (sweep-and-prune on x, then AABB):
//   penetration       depth past the pair's tier tolerance (held laws: past the allowance by more than red.depth)
//   over-compression  soft pairs: past the allowance, within the tolerance (held laws: only when longer than `hold`)
//   awaiting-dent     past the allowance but within a binding obligation's solved sink (sitSolve writes it as the gap's
//                     lower bound: the foam's on soft pairs, the tissue's on rigid ones): amber until the dent / the
//                     flattening corrective draws it; value = the signed gap, limit = the bound. Deeper: one red event,
//                     rule = the obligation, also = the pair's table / override rule (layout @3)
// Between ticks, for every pair whose SWEPT bounds overlap and that is within the tolerance at both ends: conservative
// advancement to the first contact (s += d / motion bound), then a march at <= 2 mm of relative motion per step; deeper
// than the tolerance anywhere in between is a `tunnel` (the hand through the torso in one tick no frame shows).
// Obligations come from the contract's tracker (begin / end hooks driven by the take's action timeline): the gap
// outside obligationGap (longer than `settle` above max) is a `missed-contact`.
//
// Narrow phase: segment-segment closed form for capsules and spheres; otherwise samples of one side through the other's
// distance field. A shell layer (contact-layers ShellBound) is measured against its REAL surface (partOverlap,
// keel-contact edb7aa27), not its skin. Joints (two proxies of one object sharing a bone) never reach the checker:
// compileContactWorld drops them (5ffe33b8), so the resolver and the checker read one rule.
//
// Tiers: with per-frame LOD samples a pair runs at the tier world.tier resolves (pins included, the pin named in the
// event); without (inspect takes) every requested tier runs every pair, exhaustively.
// Arithmetic: plain IEEE + core dmath (dhypot), fixed orders everywhere; collisionReport puts numbers on the codec grid.

import { dhypot, sdBox } from "@keel-engine/core";
import { boundBox, boundDistance, invertAffine, partOverlap, type ContactBound, type Mat4, type ShellBound } from "../contact-layers.ts";
import {
  TICK_HZ, TIERS, collisionReport, createObligationTracker, obligationGap, obligationTiers, resolveTier,
  type ActionContract, type ActiveObligation, type CollisionEvent, type CollisionProxy, type CollisionReport, type CollisionRule, type ClassFieldRef, type CompiledPair,
  type ContactWorld, type EventKind, type EventSide, type LodSample, type PairBehaviour, type ProxySelector, type Tier, type TierPin, type V3,
} from "./collision.ts";
import type { LawField, ResolvedLaw } from "./classes.ts";

/* ================================================================== posing */

/** One tick of a take: per object, posed bones (world, column-major), sdf regions (world vertices), layer placements. */
export interface ObjectPose {
  readonly bones?: Readonly<Record<string, Mat4>>;
  readonly regions?: Readonly<Record<string, ArrayLike<number>>>;
  /** Layer proxies: the bound in its own space and its world matrix this tick (identity when absent). */
  readonly layers?: Readonly<Record<string, { readonly bound: ContactBound; readonly matrix?: Mat4 }>>;
}
export interface CollisionFrame {
  /** 120 Hz tick. */
  readonly tick: number;
  readonly phases?: readonly string[];
  readonly objects: Readonly<Record<string, ObjectPose>>;
  readonly lod?: readonly LodSample[];
}

export type Posed =
  | { k: "seg"; a: number[]; b: number[]; r: number }
  | { k: "box"; c: number[]; ax: number[][]; h: V3; round: number }
  | { k: "cloud"; p: Float64Array }
  | { k: "bound"; bound: ContactBound; m: Float64Array; inv: Float64Array; scale: number };
const IDENT = Float64Array.from([1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]);
const xf = (m: ArrayLike<number>, p: V3): number[] => [m[0]! * p[0] + m[4]! * p[1] + m[8]! * p[2] + m[12]!, m[1]! * p[0] + m[5]! * p[1] + m[9]! * p[2] + m[13]!, m[2]! * p[0] + m[6]! * p[1] + m[10]! * p[2] + m[14]!];
const xd = (m: ArrayLike<number>, d: V3): number[] => [m[0]! * d[0] + m[4]! * d[1] + m[8]! * d[2], m[1]! * d[0] + m[5]! * d[1] + m[9]! * d[2], m[2]! * d[0] + m[6]! * d[1] + m[10]! * d[2]];
const scaleOf = (m: ArrayLike<number>) => dhypot(m[0]!, m[1]!, m[2]!);

function pose(p: CollisionProxy, o: ObjectPose | undefined): Posed | undefined {
  if (!o) return undefined;
  const s = p.shape, bone = (n: string) => o.bones?.[n];
  switch (s.kind) {
    case "sphere": { const m = bone(s.bone); if (!m) return undefined; const c = xf(m, s.center); return { k: "seg", a: c, b: c, r: s.radius * scaleOf(m) }; }
    case "capsule": { const ma = bone(s.a.bone), mb = bone(s.b.bone); if (!ma || !mb) return undefined; return { k: "seg", a: xf(ma, s.a.at), b: xf(mb, s.b.at), r: s.radius * scaleOf(ma) }; }
    case "box": { const m = bone(s.bone); if (!m) return undefined; const sc = scaleOf(m); return { k: "box", c: xf(m, s.center), ax: [xd(m, [1, 0, 0]).map(v => v / sc), xd(m, [0, 1, 0]).map(v => v / sc), xd(m, [0, 0, 1]).map(v => v / sc)], h: [s.half[0] * sc, s.half[1] * sc, s.half[2] * sc], round: (s.round ?? 0) * sc }; }
    case "sdf": { const r = o.regions?.[s.region]; return r && r.length ? { k: "cloud", p: Float64Array.from(r) } : undefined; }
    case "footprint": {
      const m = bone(s.bone); if (!m) return undefined;
      const pts: number[] = [];
      for (let i = 0; i < s.polygon.length; i++) {
        const [x0, z0] = s.polygon[i]!, [x1, z1] = s.polygon[(i + 1) % s.polygon.length]!, n = Math.max(1, Math.ceil(dhypot(x1 - x0, z1 - z0) / .01));
        for (let k = 0; k < n; k++) pts.push(...xf(m, [x0 + (x1 - x0) * k / n, 0, z0 + (z1 - z0) * k / n]));
      }
      return { k: "cloud", p: Float64Array.from(pts) };
    }
    case "layer": { const l = o.layers?.[s.layer]; if (!l) return undefined; const m = l.matrix ? Float64Array.from(l.matrix as ArrayLike<number>) : IDENT; return { k: "bound", bound: l.bound, m, inv: l.matrix ? invertAffine(m) : IDENT, scale: scaleOf(m) }; }
  }
}
function lerpPosed(A: Posed, B: Posed, s: number): Posed {
  const L = (x: number, y: number) => x + (y - x) * s;
  const Lv = (x: number[], y: number[]) => x.map((v, i) => L(v, y[i]!));
  if (A.k === "seg" && B.k === "seg") return { k: "seg", a: Lv(A.a, B.a), b: Lv(A.b, B.b), r: L(A.r, B.r) };
  if (A.k === "box" && B.k === "box") return { k: "box", c: Lv(A.c, B.c), ax: A.ax.map((x, i) => Lv(x, B.ax[i]!)), h: A.h, round: A.round };
  if (A.k === "cloud" && B.k === "cloud" && A.p.length === B.p.length) { const p = new Float64Array(A.p.length); for (let i = 0; i < p.length; i++) p[i] = L(A.p[i]!, B.p[i]!); return { k: "cloud", p }; }
  if (A.k === "bound" && B.k === "bound") { if (A.m === B.m || s === 0) return A; const m = new Float64Array(16); for (let i = 0; i < 16; i++) m[i] = L(A.m[i]!, B.m[i]!); return { k: "bound", bound: A.bound, m, inv: invertAffine(m), scale: L(A.scale, B.scale) }; }
  return s < .5 ? A : B;
}
function aabb(P: Posed): [number, number, number, number, number, number] {
  const b: [number, number, number, number, number, number] = [Infinity, Infinity, Infinity, -Infinity, -Infinity, -Infinity];
  const add = (x: number, y: number, z: number, r = 0) => { b[0] = Math.min(b[0], x - r); b[1] = Math.min(b[1], y - r); b[2] = Math.min(b[2], z - r); b[3] = Math.max(b[3], x + r); b[4] = Math.max(b[4], y + r); b[5] = Math.max(b[5], z + r); };
  if (P.k === "seg") { add(P.a[0]!, P.a[1]!, P.a[2]!, P.r); add(P.b[0]!, P.b[1]!, P.b[2]!, P.r); }
  else if (P.k === "box") { const e = [0, 1, 2].map(i => Math.abs(P.ax[0]![i]!) * P.h[0] + Math.abs(P.ax[1]![i]!) * P.h[1] + Math.abs(P.ax[2]![i]!) * P.h[2] + P.round); add(P.c[0]! - e[0]!, P.c[1]! - e[1]!, P.c[2]! - e[2]!); add(P.c[0]! + e[0]!, P.c[1]! + e[1]!, P.c[2]! + e[2]!); }
  else if (P.k === "cloud") for (let i = 0; i < P.p.length; i += 3) add(P.p[i]!, P.p[i + 1]!, P.p[i + 2]!);
  else { const bb = boundBox(P.bound); for (let i = 0; i < 8; i++) { const q = xf(P.m, [bb[i & 1 ? 3 : 0]!, bb[i & 2 ? 4 : 1]!, bb[i & 4 ? 5 : 2]!]); add(q[0]!, q[1]!, q[2]!); } }
  return b;
}

/* ================================================================== narrow phase */

/** Closest points of segments p1q1, p2q2 (Ericson 5.1.9): [distance, point on 1, point on 2]. */
function segSeg(p1: number[], q1: number[], p2: number[], q2: number[]): [number, number[], number[]] {
  const d1 = [q1[0]! - p1[0]!, q1[1]! - p1[1]!, q1[2]! - p1[2]!], d2 = [q2[0]! - p2[0]!, q2[1]! - p2[1]!, q2[2]! - p2[2]!], r = [p1[0]! - p2[0]!, p1[1]! - p2[1]!, p1[2]! - p2[2]!];
  const dot = (u: number[], v: number[]) => u[0]! * v[0]! + u[1]! * v[1]! + u[2]! * v[2]!;
  const a = dot(d1, d1), e = dot(d2, d2), f = dot(d2, r), EPS = 1e-12;
  let s = 0, t = 0;
  if (a <= EPS && e <= EPS) { s = 0; t = 0; }
  else if (a <= EPS) { s = 0; t = Math.min(1, Math.max(0, f / e)); }
  else {
    const c = dot(d1, r);
    if (e <= EPS) { t = 0; s = Math.min(1, Math.max(0, -c / a)); }
    else {
      const b = dot(d1, d2), den = a * e - b * b;
      s = den !== 0 ? Math.min(1, Math.max(0, (b * f - c * e) / den)) : 0;
      t = (b * s + f) / e;
      if (t < 0) { t = 0; s = Math.min(1, Math.max(0, -c / a)); } else if (t > 1) { t = 1; s = Math.min(1, Math.max(0, (b - c) / a)); }
    }
  }
  const c1 = [p1[0]! + d1[0]! * s, p1[1]! + d1[1]! * s, p1[2]! + d1[2]! * s], c2 = [p2[0]! + d2[0]! * t, p2[1]! + d2[1]! * t, p2[2]! + d2[2]! * t];
  return [dhypot(c1[0]! - c2[0]!, c1[1]! - c2[1]!, c1[2]! - c2[2]!), c1, c2];
}
/** Signed distance of a point to a posed field (seg / box / bound). */
function field(P: Posed, x: number, y: number, z: number): number {
  if (P.k === "seg") { const [d] = segSeg([x, y, z], [x, y, z], P.a, P.b); return d - P.r; }
  if (P.k === "box") { const dx = x - P.c[0]!, dy = y - P.c[1]!, dz = z - P.c[2]!; const q = P.ax.map(a => dx * a[0]! + dy * a[1]! + dz * a[2]!); return sdBox(q[0]!, q[1]!, q[2]!, P.h[0], P.h[1], P.h[2], P.round); }
  if (P.k === "bound") { const q = xf(P.inv, [x, y, z]); return boundDistance(P.bound, q[0]!, q[1]!, q[2]!) * P.scale; }
  return Infinity;
}
/** Sample points of a side with their radius: capsule axis every <= 5 mm, box faces every <= 1 cm, cloud as is. */
function samples(P: Posed): { p: number[]; r: number } {
  if (P.k === "seg") {
    const L = dhypot(P.b[0]! - P.a[0]!, P.b[1]! - P.a[1]!, P.b[2]! - P.a[2]!), n = Math.max(1, Math.ceil(L / .005)), p: number[] = [];
    for (let i = 0; i <= n; i++) p.push(P.a[0]! + (P.b[0]! - P.a[0]!) * i / n, P.a[1]! + (P.b[1]! - P.a[1]!) * i / n, P.a[2]! + (P.b[2]! - P.a[2]!) * i / n);
    return { p, r: P.r };
  }
  if (P.k === "box") {
    const p: number[] = [], n = P.h.map(h => Math.max(1, Math.ceil(2 * h / .01)));
    for (let i = 0; i <= n[0]!; i++) for (let j = 0; j <= n[1]!; j++) for (let k = 0; k <= n[2]!; k++) {
      if (!(i === 0 || j === 0 || k === 0 || i === n[0] || j === n[1] || k === n[2])) continue;
      const u = -P.h[0] + 2 * P.h[0] * i / n[0]!, v = -P.h[1] + 2 * P.h[1] * j / n[1]!, w = -P.h[2] + 2 * P.h[2] * k / n[2]!;
      p.push(P.c[0]! + P.ax[0]![0]! * u + P.ax[1]![0]! * v + P.ax[2]![0]! * w, P.c[1]! + P.ax[0]![1]! * u + P.ax[1]![1]! * v + P.ax[2]![1]! * w, P.c[2]! + P.ax[0]![2]! * u + P.ax[1]![2]! * v + P.ax[2]![2]! * w);
    }
    return { p, r: P.round };
  }
  if (P.k === "cloud") return { p: Array.from(P.p), r: 0 };
  return { p: [], r: 0 };
}
/** A capsule's surface as points (1 cm rings x 12): for partOverlap against a shell's real surface. */
function capsuleSurface(P: Extract<Posed, { k: "seg" }>): number[] {
  const ax = [P.b[0]! - P.a[0]!, P.b[1]! - P.a[1]!, P.b[2]! - P.a[2]!], L = dhypot(ax[0]!, ax[1]!, ax[2]!);
  const u = L > 1e-9 ? ax.map(v => v / L) : [0, 1, 0];
  const t = Math.abs(u[1]!) < .9 ? [0, 1, 0] : [1, 0, 0];
  let e1 = [u[1]! * t[2]! - u[2]! * t[1]!, u[2]! * t[0]! - u[0]! * t[2]!, u[0]! * t[1]! - u[1]! * t[0]!]; const l1 = dhypot(e1[0]!, e1[1]!, e1[2]!); e1 = e1.map(v => v / l1);
  const e2 = [u[1]! * e1[2]! - u[2]! * e1[1]!, u[2]! * e1[0]! - u[0]! * e1[2]!, u[0]! * e1[1]! - u[1]! * e1[0]!];
  const out: number[] = [], rings = Math.max(1, Math.ceil((L + 2 * P.r) / .01));
  // cos/sin of 30 deg steps, exact constants (no platform trig)
  const C = [1, .8660254037844387, .5, 0, -.5, -.8660254037844387, -1, -.8660254037844387, -.5, 0, .5, .8660254037844387];
  const S = [0, .5, .8660254037844387, 1, .8660254037844387, .5, 0, -.5, -.8660254037844387, -1, -.8660254037844387, -.5];
  for (let i = 0; i <= rings; i++) {
    const s = -P.r + (L + 2 * P.r) * i / rings, cl = Math.min(L, Math.max(0, s)), over = s - cl, rr = Math.sqrt(Math.max(0, P.r * P.r - over * over));
    const c = [P.a[0]! + u[0]! * s, P.a[1]! + u[1]! * s, P.a[2]! + u[2]! * s];
    for (let k = 0; k < 12; k++) out.push(c[0]! + (e1[0]! * C[k]! + e2[0]! * S[k]!) * rr, c[1]! + (e1[1]! * C[k]! + e2[1]! * S[k]!) * rr, c[2]! + (e1[2]! * C[k]! + e2[2]! * S[k]!) * rr);
  }
  return out;
}
/**
 * Signed separation of two posed proxies (m; negative = penetration depth) and the deepest point. Capsules and spheres:
 * closed form. A shell layer: the deeper of its field reading and its REAL surface inside the other side (partOverlap).
 */
export function separation(A: Posed, B: Posed): { d: number; point: number[] } {
  if (A.k === "seg" && B.k === "seg") { const [d, c1, c2] = segSeg(A.a, A.b, B.a, B.b); return { d: d - A.r - B.r, point: [(c1[0]! + c2[0]!) / 2, (c1[1]! + c2[1]!) / 2, (c1[2]! + c2[2]!) / 2] }; }
  // the field side: bound > box > seg; the sampled side: the other
  const rank = (P: Posed) => P.k === "bound" ? 3 : P.k === "box" ? 2 : P.k === "seg" ? 1 : 0;
  const [F, S] = rank(A) >= rank(B) ? [A, B] : [B, A];
  if (rank(F) === 0) return { d: Infinity, point: [NaN, NaN, NaN] };
  const { p, r } = samples(S);
  let best = Infinity, bi = 0;
  for (let i = 0; i < p.length; i += 3) { const d = field(F, p[i]!, p[i + 1]!, p[i + 2]!) - r; if (d < best) { best = d; bi = i; } }
  let point = [p[bi]!, p[bi + 1]!, p[bi + 2]!];
  if (F.k === "bound" && F.bound.kind === "shell" && (S.k === "seg" || S.k === "cloud") && best < (F.bound as ShellBound).reach * F.scale) {
    // the shell's real surface inside the other side (a rim through a shin, a sill through a calf)
    const pts = S.k === "seg" ? capsuleSurface(S) : Array.from(S.p);
    const local = new Float64Array(pts.length);
    for (let i = 0; i < pts.length; i += 3) { const q = xf(F.inv, [pts[i]!, pts[i + 1]!, pts[i + 2]!]); local[i] = q[0]!; local[i + 1] = q[1]!; local[i + 2] = q[2]!; }
    const real = partOverlap(F.bound as ShellBound, local) * F.scale;
    if (real > -best) best = -real;
  }
  return { d: best, point };
}
/* ================================================================== the checker */

export interface TakeAction { readonly contract: ActionContract; readonly begin: number; readonly end: number }
export interface CheckInput {
  readonly take: string;
  /** Frames at 120 Hz, in tick order (a gap between ticks is swept as one interval). */
  readonly frames: Iterable<CollisionFrame>;
  /** The take's action timeline (120 Hz ticks): begin / end drive the contract's obligation hooks. */
  readonly actions?: readonly TakeAction[];
  /** Tiers to run (default: all three; hero always runs). */
  readonly tiers?: readonly Tier[];
  /** The objects in the take (default: the world's cast). */
  readonly objects?: readonly string[];
  /** Sweep between ticks (default true). */
  readonly swept?: boolean;
  /** The shot, for shot pins. */
  readonly shot?: string;
  /** Per-stage wall time (ms), accumulated when given: pose, broad, narrow, sweep, obligations. Not part of the report. */
  readonly timings?: Record<string, number>;
}

interface Run { kind: EventKind; tier: Tier; pin?: string; a: EventSide; b: EventSide; t0: number; t1: number; worst: { tick: number; value: number; point: number[] }; limit: number; behaviour: PairBehaviour; rule: CollisionRule; action: { id: string; at: string } | null; sweep?: { from: number; to: number; toi: number }; holdTicks?: number; also?: CollisionRule; signed?: boolean; unverified?: readonly LawField[]; unverifiedClass?: readonly ClassFieldRef[] }

const globRe = (g: string) => new RegExp("^" + g.split("*").map(s => s.replace(/[.+?^${}()|[\]\\]/g, "\\$&")).join(".*") + "$");
/** An obligation selector against a proxy: "<layer>:<proxy glob>" (id or any id it covers) or "<layer>@<anchor>" (the proxy of that id). */
export function selects(sel: ProxySelector, p: CollisionProxy): boolean {
  const i = sel.search(/[:@]/);
  if (i < 0 || !globRe(sel.slice(0, i)).test(p.layer)) return false;
  const rest = sel.slice(i + 1);
  if (sel[i] === "@") return p.id === rest;
  const g = globRe(rest);
  return g.test(p.id) || (p.covers ?? []).some(c => g.test(c));
}
const now = () => performance.now();

/** Offline: the exhaustive check of a take (every compiled pair, every tick, every tier asked). Deterministic bytes. */
export function checkTake(world: ContactWorld, input: CheckInput): CollisionReport {
  const objects = [...new Set(input.objects ?? world.objects.map(w => w.object))].sort();
  const tiers = TIERS.filter(t => t === "hero" || (input.tiers ?? TIERS).includes(t));
  const swept = input.swept !== false;
  const frames = [...input.frames].sort((a, b) => a.tick - b.tick);
  const actions = [...(input.actions ?? [])].sort((a, b) => a.begin - b.begin || (a.contract.id < b.contract.id ? -1 : a.contract.id > b.contract.id ? 1 : 0));
  const T = input.timings, lap = (k: string, t0: number) => { if (T) T[k] = (T[k] ?? 0) + now() - t0; };
  const finished: Run[] = [];
  // red depth of a held law per pair (the compiled pair carries the limits; the law carries red)
  // the pair's resolved law (cached per pair, tier, phase): red depth for held laws, and which fields are unverified
  const lawCache = new Map<string, ResolvedLaw>();
  const lawOf = (cp: CompiledPair, tier: Tier, phase?: string): ResolvedLaw => {
    const k = `${tier}|${cp.a.object}:${cp.a.proxy}|${cp.b.object}:${cp.b.proxy}|${phase ?? ""}`;
    let v = lawCache.get(k);
    if (!v) { const pa = world.proxies(cp.a.object, tier)[cp.a.proxy]!, pb = world.proxies(cp.b.object, tier)[cp.b.proxy]!; v = world.law({ object: cp.a.object, proxy: pa.id }, { object: cp.b.object, proxy: pb.id }, tier, phase).law; lawCache.set(k, v); }
    return v;
  };
  /** The fields a verdict read that the law marks unverified (1.5.0 rows): an event carrying them is amber (layout @4). */
  const unv = (law: Pick<ResolvedLaw, "unverified">, fields: readonly LawField[]) => { const u = fields.filter(f => law.unverified.includes(f)); return u.length ? { unverified: [...new Set(u)] } : {}; };
  const redOf = new Map<string, number>();
  const red = (cp: CompiledPair, tier: Tier, phase?: string) => {
    const k = `${tier}|${cp.a.object}:${cp.a.proxy}|${cp.b.object}:${cp.b.proxy}|${phase ?? ""}`;
    let v = redOf.get(k);
    if (v === undefined) { const pa = world.proxies(cp.a.object, tier)[cp.a.proxy]!, pb = world.proxies(cp.b.object, tier)[cp.b.proxy]!; v = world.law({ object: cp.a.object, proxy: pa.id }, { object: cp.b.object, proxy: pb.id }, tier, phase).law.red.depth; redOf.set(k, v); }
    return v;
  };
  // tier resolvers per pin set (world pins + the active actions' pins), built once per distinct set
  const resolvers = new Map<string, ReturnType<typeof resolveTier>>();
  const resolverFor = (pins: readonly TierPin[]) => { const k = pins.map(p => p.id).join("|"); let r = resolvers.get(k); if (!r) { r = pins.length === world.pins.length ? world.tier : resolveTier([...pins], world.policy); resolvers.set(k, r); } return r; };

  for (const tier of tiers) {
    const tracker = createObligationTracker();
    const open = new Map<string, Run>();
    const close = (key: string) => { const r = open.get(key); if (r) { open.delete(key); finished.push(r); } };
    const extend = (key: string, mk: () => Omit<Run, "t0" | "t1" | "worst">, tick: number, value: number, point: number[]) => {
      let r = open.get(key);
      if (r && r.t1 < tick - 1) { close(key); r = undefined; }
      if (!r) { r = { ...mk(), t0: tick, t1: tick, worst: { tick, value, point } }; open.set(key, r); }
      r.t1 = tick;
      if (value > r.worst.value) r.worst = { tick, value, point };
      return r;
    };
    const above = new Map<string, number>();
    const begun = new Set<TakeAction>(), ended = new Set<TakeAction>();
    const pairs = world.pairs(objects, tier);
    let prev: { tick: number; posed: Map<string, Posed | undefined> } | undefined;

    for (const frame of frames) {
      const tick = frame.tick, phases = frame.phases ?? [];
      // the action timeline: a take that starts (or skips) past a begin / end tick still fires it, at its own tick
      for (const a of actions) if (!begun.has(a) && a.begin <= tick) { tracker.begin(a.contract, a.begin); begun.add(a); }
      for (const a of actions) if (begun.has(a) && !ended.has(a) && a.end <= tick) { tracker.end(a.contract.id, a.end); ended.add(a); }
      const owner = tracker.owner(tick);
      let t0 = now();
      const posed = new Map<string, Posed | undefined>();
      const get = (o: string, i: number) => { const k = `${o}|${i}`; if (!posed.has(k)) posed.set(k, pose(world.proxies(o, tier)[i]!, frame.objects[o])); return posed.get(k); };
      for (const o of objects) for (let i = 0; i < world.proxies(o, tier).length; i++) get(o, i);
      lap("pose", t0);

      // broadphase: this tick's bounds (swept: unioned with last tick's), sweep-and-prune on x, then AABB
      t0 = now();
      const margin = .05, boxes = new Map<string, number[]>();
      for (const [k, P] of posed) {
        let b: number[] = P ? aabb(P) : [Infinity, Infinity, Infinity, -Infinity, -Infinity, -Infinity];
        const Q = swept ? prev?.posed.get(k) : undefined;
        if (Q) { const c = aabb(Q); b = [Math.min(b[0]!, c[0]), Math.min(b[1]!, c[1]), Math.min(b[2]!, c[2]), Math.max(b[3]!, c[3]), Math.max(b[4]!, c[4]), Math.max(b[5]!, c[5])]; }
        boxes.set(k, b);
      }
      const lod = frame.lod ? new Map(frame.lod.map(s => [s.object, s])) : undefined;
      const resolve = lod ? resolverFor([...world.pins, ...tracker.pins(tick)]) : undefined;
      const live: { cp: CompiledPair; pin?: string }[] = [];
      for (const cp of pairs) {
        const a = boxes.get(`${cp.a.object}|${cp.a.proxy}`)!, b = boxes.get(`${cp.b.object}|${cp.b.proxy}`)!;
        if (!(a[0]! - margin <= b[3]! && b[0]! - margin <= a[3]! && a[1]! - margin <= b[4]! && b[1]! - margin <= a[4]! && a[2]! - margin <= b[5]! && b[2]! - margin <= a[5]!)) continue;
        let pin: string | undefined;
        if (resolve) {
          const pa = world.proxies(cp.a.object, tier)[cp.a.proxy]!, pb = world.proxies(cp.b.object, tier)[cp.b.proxy]!;
          const la = lod!.get(cp.a.object), lb = lod!.get(cp.b.object);
          if (la && lb) {
            const r = resolve(la, lb, { ...(owner ? { action: owner.id } : {}), ...(input.shot ? { shot: input.shot } : {}), ...(phases[0] ? { phase: phases[0] } : {}), pairA: `${pa.layer}:${pa.id}`, pairB: `${pb.layer}:${pb.id}` });
            if (r.tier !== tier) continue;
            pin = r.pin;
          }
        }
        live.push(pin !== undefined ? { cp, pin } : { cp });
      }
      lap("broad", t0);
      const liveKeys = new Set<string>(), sunk = new Set<string>();
      // what binds this tick (any of the frame's phases): the missed-contact checks below, and the solved-sink bands
      const seen = new Set<string>();
      const binding = [...(phases.length ? phases : [undefined])].flatMap(p => tracker.active(tick, p)).filter(x => { const k = `${x.action.id}|${x.obligation.id}`; if (seen.has(k)) return false; seen.add(k); return true; });

      for (const { cp, pin } of live) {
        const key = `${cp.a.object}:${cp.a.proxy}|${cp.b.object}:${cp.b.proxy}`;
        liveKeys.add(key);
        const A = get(cp.a.object, cp.a.proxy), B = get(cp.b.object, cp.b.proxy);
        if (!A || !B) continue;
        t0 = now();
        const ph = phases.find(p => cp.phased?.[p]);
        const lim = ph ? cp.phased![ph]! : cp;
        const { d, point } = separation(A, B);
        const depth = -d;
        const base = (kind: EventKind, limit: number) => ({ kind, tier, ...(pin !== undefined ? { pin } : {}), a: world.side(cp.a.object, tier, cp.a.proxy), b: world.side(cp.b.object, tier, cp.b.proxy), limit, behaviour: cp.behaviour as PairBehaviour, rule: cp.rule, action: owner });
        const held = lim.hold > 0, rd = held ? red(cp, tier, ph) : 0;
        const law = lawOf(cp, tier, ph), tolF: LawField = tier === "hero" ? "tolerance" : "tierTolerance";
        // the solved sink (sitSolve's gap lower bound on a binding obligation over this pair; soft: the foam's, solid: the
        // tissue's): past the allowance but within it is amber `awaiting-dent` (behaviour says who draws it: the cushion
        // dent / the body's seated flattening). Deeper is ONE red event (one event per cause): the obligation's (it names
        // the action), the pair's table / override rule as `also`, value and limit as signed gaps.
        let band: { lo: number; action: ActionContract; ob: ActiveObligation["obligation"] } | undefined;
        // an obligation over this pair with no solved sink (its lower bound is the law's allowance): a red the law
        // raises is still ONE event, the obligation's, with the law's rule as also (no second lower-side miss)
        let bound: { lo: number; action: ActionContract; ob: ActiveObligation["obligation"] } | undefined;
        if (depth > lim.allowance && binding.length) {
          const pa = world.proxies(cp.a.object, tier)[cp.a.proxy]!, pb = world.proxies(cp.b.object, tier)[cp.b.proxy]!;
          for (const { action, obligation: ob } of binding) {
            if (!obligationTiers(ob).includes(tier)) continue;
            if (!((selects(ob.a, pa) && selects(ob.b, pb)) || (selects(ob.a, pb) && selects(ob.b, pa)))) continue;
            const lo = ob.gap?.[0];
            if (lo != null && -lo > lim.allowance) { if (!band || lo < band.lo) band = { lo, action, ob }; }
            else if (lo == null) bound ??= { lo: -lim.allowance, action, ob };
          }
        }
        const dent = band !== undefined && depth <= -band.lo;
        // the limit is the obligation's solved sink: its unverified class inputs (gapSource) come with it
        const owned = (bd: NonNullable<typeof band>) => ({ rule: { kind: "obligation" as const, id: bd.ob.id, at: bd.ob.at ?? bd.action.at }, action: { id: bd.action.id, at: bd.action.at }, ...(bd.ob.gapSource?.length ? { unverifiedClass: bd.ob.gapSource } : {}) });
        if (band) { sunk.add(`${cp.a.object}:${cp.a.proxy}|${cp.b.object}:${cp.b.proxy}`); sunk.add(`${cp.b.object}:${cp.b.proxy}|${cp.a.object}:${cp.a.proxy}`); }
        if (dent) { const bd = band!; extend(`${key}|awaiting-dent`, () => ({ ...base("awaiting-dent", bd.lo), ...owned(bd), signed: true, ...unv(law, ["allowance", "behaviour"]) }), tick, depth, point); }
        else close(`${key}|awaiting-dent`);
        const lawPen = held ? depth - lim.allowance > rd : depth > lim.tolerance;
        // past the solved sink: red whatever the law's own tolerance (the solve said this deep and no deeper)
        const pen = !dent && (lawPen || (band !== undefined && cp.behaviour !== "soft"));
        const over = cp.behaviour === "soft" && !dent && !pen && depth > lim.allowance;
        const past = !dent && band !== undefined ? band : undefined;
        // never a silent pass: a solid pair past its allowance but inside an UNVERIFIED tolerance is the penetration it
        // would be at the verified neighbour (the allowance), amber with the field named
        const silent = !pen && !dent && !past && cp.behaviour !== "soft" && !held && depth > lim.allowance && law.unverified.includes(tolF);
        const penFields: LawField[] = past ? ["allowance", "behaviour"] : silent ? [tolF, "behaviour"] : held ? ["allowance", "hold", "red", "behaviour"] : [tolF, "behaviour"];
        const kindOf = (k: EventKind, limit: number, fields: readonly LawField[]) => ({ ...(past ? { ...base(k, past.lo), ...owned(past), also: cp.rule, signed: true } : bound ? { ...base(k, limit), ...owned(bound), also: cp.rule } : base(k, limit)), ...unv(law, fields) });
        if (bound && !band && (pen || silent || over)) { sunk.add(`${cp.a.object}:${cp.a.proxy}|${cp.b.object}:${cp.b.proxy}`); sunk.add(`${cp.b.object}:${cp.b.proxy}|${cp.a.object}:${cp.a.proxy}`); }
        if (pen || silent) extend(`${key}|penetration`, () => kindOf("penetration", silent ? lim.allowance : held ? lim.allowance + rd : lim.tolerance, penFields), tick, depth, point); else close(`${key}|penetration`);
        if (over) extend(`${key}|over-compression`, () => ({ ...kindOf("over-compression", lim.allowance, past ? ["allowance", "behaviour"] : ["allowance", "hold", tolF, "behaviour"]), holdTicks: held && !past ? Math.round(lim.hold * TICK_HZ) : 0 }), tick, depth, point); else close(`${key}|over-compression`);
        lap("narrow", t0);

        // swept: within the tolerance at both ends, a crossing deeper than it in between
        if (swept && prev && prev.tick < tick && depth <= lim.tolerance) {
          t0 = now();
          const A0 = prev.posed.get(`${cp.a.object}|${cp.a.proxy}`), B0 = prev.posed.get(`${cp.b.object}|${cp.b.proxy}`);
          if (A0 && B0 && -separation(A0, B0).d <= lim.tolerance) {
            const hit = sweepPair(A0, A, B0, B, lim.tolerance);
            if (hit) finished.push({ ...base("tunnel", lim.tolerance), ...unv(law, [tolF, "behaviour"]), t0: prev.tick, t1: tick, worst: { tick: hit.s < .5 ? prev.tick : tick, value: hit.depth, point: hit.point }, sweep: { from: prev.tick, to: tick, toi: hit.toi } });
          }
          lap("sweep", t0);
        }
      }
      for (const k of [...open.keys()]) { const [pk, kind] = [k.slice(0, k.lastIndexOf("|")), k.slice(k.lastIndexOf("|") + 1)]; if ((kind === "penetration" || kind === "over-compression" || kind === "awaiting-dent") && !liveKeys.has(pk)) close(k); }

      // obligations: what the tracker says binds this tick (any of the frame's phases)
      t0 = now();
      const boundNow = new Set<string>();
      for (const { action, obligation: ob } of binding.sort((x, y) => `${x.action.id}|${x.obligation.id}` < `${y.action.id}|${y.obligation.id}` ? -1 : 1)) {
        if (!obligationTiers(ob).includes(tier)) continue;
        const key = `obl|${action.id}|${ob.id}`;
        boundNow.add(key);
        let best: { d: number; point: number[]; oa: string; ia: number; ob: string; ib: number } | undefined;
        for (const oa of objects) world.proxies(oa, tier).forEach((pa, ia) => {
          if (!selects(ob.a, pa)) return;
          for (const obj of objects) world.proxies(obj, tier).forEach((pb, ib) => {
            if (!selects(ob.b, pb)) return;
            const A = get(oa, ia), B = get(obj, ib);
            if (!A || !B) return;
            const s = separation(A, B);
            if (!best || s.d < best.d) best = { ...s, oa, ia, ob: obj, ib };
          });
        });
        if (!best) { close(key); continue; }
        const b = best as { d: number; point: number[]; oa: string; ia: number; ob: string; ib: number };
        const pa = world.proxies(b.oa, tier)[b.ia]!, pb = world.proxies(b.ob, tier)[b.ib]!;
        const { law } = world.law({ object: b.oa, proxy: pa.id }, { object: b.ob, proxy: pb.id }, tier, phases.find(p => p) );
        const [gmin, gmax] = obligationGap(ob, law);
        // too deep is reported once, by the pair check above, when it carries this sink (one event per cause)
        const up = b.d > gmax, down = b.d < gmin && !sunk.has(`${b.oa}:${b.ia}|${b.ob}:${b.ib}`);
        const n = up ? (above.get(key) ?? 0) + 1 : 0;
        above.set(key, n);
        const settle = Math.round(Math.min(.25, ob.settle ?? 0) * TICK_HZ);
        if ((up && n > settle) || down) {
          extend(key, () => ({ kind: "missed-contact", tier, a: world.side(b.oa, tier, b.ia), b: world.side(b.ob, tier, b.ib), limit: up ? gmax : gmin, behaviour: law.behaviour === "ignore" ? "soft" : law.behaviour, rule: { kind: "obligation", id: ob.id, at: ob.at ?? action.at }, action: { id: action.id, at: action.at }, ...unv(law, up ? (ob.gap?.[1] == null ? ["touch"] : []) : (ob.gap?.[0] == null ? ["allowance"] : [])), ...(!up && ob.gap?.[0] != null && ob.gapSource?.length ? { unverifiedClass: ob.gapSource } : {}) }), tick, up ? b.d : gmin - b.d, b.point);
        } else close(key);
      }
      for (const k of [...open.keys()]) if (k.startsWith("obl|") && !boundNow.has(k)) { close(k); above.delete(k); }
      lap("obligations", t0);
      prev = { tick, posed };
    }
    for (const k of [...open.keys()]) close(k);
  }

  // held soft laws: an over-compression no longer than the hold is allowed
  const events: CollisionEvent[] = finished.filter(r => !(r.kind === "over-compression" && r.holdTicks && r.t1 - r.t0 + 1 <= r.holdTicks)).map(r => ({
    kind: r.kind, tier: r.tier, ...(r.pin !== undefined ? { pin: r.pin } : {}), a: r.a, b: r.b, ticks: [r.t0, r.t1] as const,
    // awaiting-dent reads as the obligation does: a signed gap (negative = into the foam) against the gap's lower bound
    worst: { tick: r.worst.tick, value: r.signed ? -r.worst.value : r.worst.value, point: [r.worst.point[0]!, r.worst.point[1]!, r.worst.point[2]!] as const },
    limit: r.limit, behaviour: r.behaviour, rule: r.rule, ...(r.also ? { also: r.also } : {}), ...(r.unverified ? { unverified: r.unverified } : {}), ...(r.unverifiedClass ? { unverifiedClass: r.unverifiedClass } : {}), action: r.action, ...(r.sweep ? { sweep: r.sweep } : {}),
  }));
  return collisionReport({ contactHash: world.contactHash, take: input.take, tiersRun: tiers, events });
}

/**
 * Between two ticks: conservative advancement to the first contact (s += d / motion bound; d is a lower bound on the
 * separation, mu bounds how fast any point of either side moves), then a march at <= 2 mm of relative motion per step to
 * the deepest overlap. A crossing deeper than `tolerance` is a tunnel.
 */
export function sweepPair(A0: Posed, A1: Posed, B0: Posed, B1: Posed, tolerance: number): { toi: number; s: number; depth: number; point: number[] } | undefined {
  const mot = (P0: Posed, P1: Posed) => {
    const s0 = samples(P0).p, s1 = samples(P1).p;
    let m = 0;
    if (s0.length === s1.length) for (let i = 0; i < s0.length; i += 3) m = Math.max(m, dhypot(s1[i]! - s0[i]!, s1[i + 1]! - s0[i + 1]!, s1[i + 2]! - s0[i + 2]!));
    if (P0.k === "bound" && P1.k === "bound" && P0.m !== P1.m) { const b = boundBox(P0.bound); for (let i = 0; i < 8; i++) { const c: V3 = [b[i & 1 ? 3 : 0]!, b[i & 2 ? 4 : 1]!, b[i & 4 ? 5 : 2]!]; const p = xf(P0.m, c), q = xf(P1.m, c); m = Math.max(m, dhypot(q[0]! - p[0]!, q[1]! - p[1]!, q[2]! - p[2]!)); } }
    if (P0.k === "seg" && P1.k === "seg") m += Math.abs(P1.r - P0.r);
    return m;
  };
  const mu = mot(A0, A1) + mot(B0, B1);
  if (!(mu > 1e-6)) return undefined;
  const at = (s: number) => separation(lerpPosed(A0, A1, s), lerpPosed(B0, B1, s));
  let s = 0, d = at(0).d, guard = 0;
  while (d > 0 && s < 1 && guard++ < 4096) { s += Math.max(d, 1e-4) / mu; if (s >= 1) return undefined; d = at(s).d; }
  if (s >= 1 || d > 0) return undefined;
  const toi = s, h = Math.max(.002, Math.min(tolerance, .005)) / mu;
  let worst = -d, ws = s, wp = at(s).point;
  for (let x = s + h; x < 1; x += h) { const r = at(x); if (-r.d > worst) { worst = -r.d; ws = x; wp = r.point; } if (r.d > 0) break; }
  return worst > tolerance ? { toi, s: ws, depth: worst, point: wp } : undefined;
}
