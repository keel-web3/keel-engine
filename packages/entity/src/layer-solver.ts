// Runtime layer enforcement: the scene runs this every frame, so an under layer (seat, floor, door, the body's own
// torso) is never drawn through. contact-layers + the journey gate DETECT overlap after the fact; this module ENFORCES
// the layer graph while the scene runs, and logs every correction so a bad animation is never silently hidden.
//
//   Boundary set   one per OBJECT TYPE (a car model, a person): signed-distance primitives in object space + anchors,
//                  derived once (from the mesh or authored), frozen, versioned and hashed. Scenes only supply the
//                  object's transform; they cannot define or offset a boundary (`placeBoundarySet` takes a matrix only).
//   Layer graph    rules "proxies NOT_INSIDE layer" with a skin and a compression allowance (seat foam: 10 mm of
//                  overlap reads as touching, not a violation).
//   Proxies        capsules per bone (pelvis/spine/head, thigh/calf/foot, upper arm/forearm/hand) + point chains
//                  (hair guides, garment hems).
//   Resolve        root/spine proxies push the spine with a ramp (pelvis moves only when the pelvis itself is in);
//                  limbs push the elbow/knee and re-solve two-bone IK with the end contact kept (a planted foot stays
//                  planted, a grip stays on the grip); free ends move; hair/garment points are pushed directly.
//                  Corrections blend at a bounded speed (no pops) and relax back when the overlap ends.
//   Report         every correction is logged (frame, part, layer, raw depth, resolved depth, correction). A large
//                  (> 2 cm) or sustained correction is RED: an authoring defect for the gate, not something to hide.
//
//   const car = freezeBoundarySet({ type: "wedge", version: 1, layers: [...], anchors: { hpoint: [...] } });
//   const solver = createLayerSolver({ rules: [{ proxies: ["head", "torso.*"], layer: "seat.back", allowance: .010 }] });
//   each frame: const out = solver.step(frame, body, [placeBoundarySet(car, car.cabin.matrixWorld)]);
//               apply out.joints to the skeleton; out.corrections -> the log; solver.report() -> red spans.

import { dhypot } from "@keel-engine/core";
import type { ClassId, FrozenClassTable } from "./contact/classes.ts";
import { LEGACY_LAYER_CLASSES, LEGACY_PROXY_CLASSES, SURFACE_CLASSES, legacyClass } from "./contact/table.ts";

export type V3 = readonly [number, number, number];
type M3 = [number, number, number];

/* ------------------------------------------------------------------ signed-distance primitives */

export type Prim =
  | { kind: "plane"; normal: V3; offset: number; halfExtent?: readonly [number, number]; origin?: V3; tangent?: V3 }
  | { kind: "sphere"; center: V3; radius: number }
  | { kind: "capsule"; a: V3; b: V3; radius: number }
  /** Oriented (optionally rounded) box: center, three unit axes, half sizes along them, corner radius. */
  | { kind: "box"; center: V3; axes: readonly [V3, V3, V3]; half: V3; round?: number };

const sub = (a: V3, b: V3): M3 => [a[0] - b[0], a[1] - b[1], a[2] - b[2]];
const add = (a: V3, b: V3): M3 => [a[0] + b[0], a[1] + b[1], a[2] + b[2]];
const scale = (a: V3, s: number): M3 => [a[0] * s, a[1] * s, a[2] * s];
const dot = (a: V3, b: V3) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
const len = (a: V3) => dhypot(a[0], a[1], a[2]);
const norm = (a: V3): M3 => { const l = len(a) || 1; return [a[0] / l, a[1] / l, a[2] / l]; };
const lerp = (a: V3, b: V3, t: number): M3 => [a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t];
const cross = (a: V3, b: V3): M3 => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]];

/** Signed distance from q to the primitive's surface (negative inside). */
export function sdf(p: Prim, q: V3): number {
  switch (p.kind) {
    case "plane": return dot(p.normal, q) - p.offset;
    case "sphere": return len(sub(q, p.center)) - p.radius;
    case "capsule": {
      const ab = sub(p.b, p.a), t = Math.max(0, Math.min(1, dot(sub(q, p.a), ab) / (dot(ab, ab) || 1)));
      return len(sub(q, lerp(p.a, p.b, t))) - p.radius;
    }
    case "box": {
      const d = sub(q, p.center), r = p.round ?? 0;
      const lx = Math.abs(dot(d, p.axes[0])) - (p.half[0] - r), ly = Math.abs(dot(d, p.axes[1])) - (p.half[1] - r), lz = Math.abs(dot(d, p.axes[2])) - (p.half[2] - r);
      const out = dhypot(Math.max(lx, 0), Math.max(ly, 0), Math.max(lz, 0));
      return out + Math.min(Math.max(lx, ly, lz), 0) - r;
    }
  }
}

/** Outward unit normal at q (central differences; exact enough for pushes, ~6 sdf calls). */
export function sdfNormal(p: Prim, q: V3, eps = 1e-4): M3 {
  if (p.kind === "plane") return norm(p.normal);
  const g: M3 = [
    sdf(p, [q[0] + eps, q[1], q[2]]) - sdf(p, [q[0] - eps, q[1], q[2]]),
    sdf(p, [q[0], q[1] + eps, q[2]]) - sdf(p, [q[0], q[1] - eps, q[2]]),
    sdf(p, [q[0], q[1], q[2] + eps]) - sdf(p, [q[0], q[1], q[2] - eps]),
  ];
  return len(g) < 1e-12 ? [0, 1, 0] : norm(g);
}

/** Deepest penetration of a capsule (a-b, radius r) into a primitive: depth > 0 means overlapping by that much. */
export function capsulePenetration(p: Prim, a: V3, b: V3, r: number, samples = 9) {
  // Early out: sdf is 1-Lipschitz, so if the midpoint is farther than half the length + r + 5 cm, nothing is close.
  const mid = lerp(a, b, .5), dm = sdf(p, mid), half = len(sub(b, a)) / 2;
  if (dm > half + r + .05) return { depth: r - (dm - half), t: .5, point: mid as V3, normal: [0, 1, 0] as M3 };
  let best = { depth: -Infinity, t: 0, point: a as V3 };
  for (let i = 0; i < samples; i++) {
    const t = samples === 1 ? 0 : i / (samples - 1), q = lerp(a, b, t), d = r - sdf(p, q);
    if (d > best.depth) best = { depth: d, t, point: q };
  }
  // Refine around the best sample (golden section on the segment).
  if (samples > 2) {
    let lo = Math.max(0, best.t - 1 / (samples - 1)), hi = Math.min(1, best.t + 1 / (samples - 1));
    const f = (t: number) => r - sdf(p, lerp(a, b, t));
    for (let k = 0; k < 14; k++) { const m1 = lo + (hi - lo) * .382, m2 = lo + (hi - lo) * .618; if (f(m1) > f(m2)) hi = m2; else lo = m1; }
    const t = (lo + hi) / 2, d = f(t);
    if (d > best.depth) best = { depth: d, t, point: lerp(a, b, t) };
  }
  return { ...best, normal: sdfNormal(p, best.point) };
}

/* ------------------------------------------------------------------ boundary sets (one per object type) */

export interface BoundaryLayer {
  id: string; prim: Prim;
  /** Overlap allowed before it counts (foam compression, m). Within it the contact reads as MUST_TOUCH, not a violation. */
  allowance?: number;
  note?: string;
}
export interface BoundarySet {
  /** Object type ("wedge", "redline", "her", ...). */
  type: string; version: number;
  layers: readonly BoundaryLayer[];
  /** Named anchors in object space (H-point, heel points, grips, door handle). */
  anchors: Readonly<Record<string, V3>>;
  /** Where it came from (mesh derivation recipe or "authored"). */
  source?: string;
}
export interface FrozenBoundarySet extends BoundarySet { readonly hash: string }

const round5 = (x: unknown): unknown => typeof x === "number" ? Math.round(x * 1e5) / 1e5 : Array.isArray(x) ? x.map(round5)
  : x && typeof x === "object" ? Object.fromEntries(Object.keys(x).sort().map(k => [k, round5((x as Record<string, unknown>)[k])])) : x;

/** Stable hash of a boundary set (FNV-1a 64 over canonical JSON, numbers at 10 µm). */
export function boundaryHash(set: BoundarySet): string {
  const { type, version, layers, anchors } = set;
  const text = JSON.stringify(round5({ type, version, layers, anchors }));
  let h1 = 0x811c9dc5, h2 = 0x01000193 ^ 0x5bd1e995;
  for (let i = 0; i < text.length; i++) { const c = text.charCodeAt(i); h1 = Math.imul(h1 ^ c, 0x01000193) >>> 0; h2 = Math.imul(h2 ^ c, 0x5bd1e995) >>> 0; }
  return (h1.toString(16).padStart(8, "0") + h2.toString(16).padStart(8, "0"));
}

/** Freeze a boundary set: deep-frozen, with its hash. The one definition every scene loads. */
export function freezeBoundarySet(set: BoundarySet): FrozenBoundarySet {
  const deep = (o: unknown): unknown => { if (o && typeof o === "object") { for (const v of Object.values(o)) deep(v); Object.freeze(o); } return o; };
  const copy = JSON.parse(JSON.stringify(set)) as BoundarySet;
  return deep({ ...copy, hash: boundaryHash(copy) }) as FrozenBoundarySet;
}

/** A scene's view of a boundary set must hash to the object's set; returns the first differing path otherwise. */
export function sameBoundary(object: FrozenBoundarySet, scene: BoundarySet): { same: boolean; hash: string; diff?: string | undefined } {
  const hash = boundaryHash(scene);
  if (hash === object.hash) return { same: true, hash };
  const walk = (a: unknown, b: unknown, path: string): string | undefined => {
    if (typeof a === "number" && typeof b === "number") return Math.abs(a - b) > 5e-6 ? `${path}: ${a} != ${b}` : undefined;
    if (a && b && typeof a === "object" && typeof b === "object") {
      for (const k of new Set([...Object.keys(a), ...Object.keys(b)])) { const d = walk((a as any)[k], (b as any)[k], `${path}.${k}`); if (d) return d; }
      return undefined;
    }
    return a === b ? undefined : `${path}: ${JSON.stringify(a)} != ${JSON.stringify(b)}`;
  };
  const { hash: _h, ...o } = object;
  return { same: false, hash, diff: walk(o, scene, scene.type) };
}

/** Column-major 4x4 (three.js `matrixWorld.elements`). */
export type Mat4 = ArrayLike<number>;
const xf = (m: Mat4, p: V3): M3 => [m[0]! * p[0] + m[4]! * p[1] + m[8]! * p[2] + m[12]!, m[1]! * p[0] + m[5]! * p[1] + m[9]! * p[2] + m[13]!, m[2]! * p[0] + m[6]! * p[1] + m[10]! * p[2] + m[14]!];
const xv = (m: Mat4, v: V3): M3 => [m[0]! * v[0] + m[4]! * v[1] + m[8]! * v[2], m[1]! * v[0] + m[5]! * v[1] + m[9]! * v[2], m[2]! * v[0] + m[6]! * v[1] + m[10]! * v[2]];

export interface PlacedLayer {
  id: string; prim: Prim; allowance: number; set: string; hash: string;
  /** Surface class (a contact type's classed layer). Unset: the legacy id -> class map (contact/table.ts LEGACY_LAYER_CLASSES). */
  class?: ClassId;
}
/** The object's layers in world space. Rigid transforms only (no scale): the boundary is the object's, never the scene's. */
export function placeBoundarySet(set: FrozenBoundarySet, matrix: Mat4 = [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]): PlacedLayer[] {
  return set.layers.map(l => {
    const p = l.prim;
    const prim: Prim = p.kind === "plane"
      ? (() => { const n = norm(xv(matrix, p.normal)), o = xf(matrix, scale(p.normal, p.offset)); return { kind: "plane", normal: n, offset: dot(n, o) } as Prim; })()
      : p.kind === "sphere" ? { kind: "sphere", center: xf(matrix, p.center), radius: p.radius }
      : p.kind === "capsule" ? { kind: "capsule", a: xf(matrix, p.a), b: xf(matrix, p.b), radius: p.radius }
      : { kind: "box", center: xf(matrix, p.center), axes: [norm(xv(matrix, p.axes[0])), norm(xv(matrix, p.axes[1])), norm(xv(matrix, p.axes[2]))], half: p.half, round: p.round ?? 0 };
    return { id: l.id, prim, allowance: l.allowance ?? 0, set: set.type, hash: set.hash };
  });
}
export function anchorWorld(set: FrozenBoundarySet, name: string, matrix: Mat4): M3 | undefined {
  const a = set.anchors[name]; return a ? xf(matrix, a) : undefined;
}

/* ------------------------------------------------------------------ body */

export interface ProxySpec { id: string; from: string; to: string; radius: number }
export interface LimbChain {
  /** Joint names: root (hip/shoulder), mid (knee/elbow), end (ankle/wrist). */
  root: string; mid: string; end: string;
  /** Spine joint the chain hangs from (the pelvis for legs, the chest for arms). */
  attach: string;
  /** Joints carried with the end (toe, finger tip). */
  carry?: readonly string[];
  /** The end is held by a contact (planted foot, hand on a grip): corrections keep it where it is. */
  planted?: boolean;
}
export interface Body {
  /** World joint positions this frame (the animation's raw pose). */
  joints: Readonly<Record<string, V3>>;
  proxies: readonly ProxySpec[];
  /** Spine joints, pelvis first, head last. */
  spine: readonly string[];
  chains: Readonly<Record<string, LimbChain>>;
  /** Point chains pushed directly (hair guides, garment hems): id -> points, radius. */
  strands?: Readonly<Record<string, { points: readonly V3[]; radius: number; carry?: string }>>;
}

/* ------------------------------------------------------------------ layer graph */

export interface LayerRule {
  /** Proxy ids or globs ("thigh.*", "hair.*"). */
  proxies: readonly string[];
  /** Layer id or glob ("seat.*"), or "self:<proxy id>" for the body's own capsule (torso NOT_INSIDE arms). */
  layer: string;
  /** Overlap that is fine (overrides the layer's own allowance), m; or "law": the class-pair law's allowance from the
   *  solver's law table (proxy class x layer class). */
  allowance?: number | "law";
  /** Clearance the push leaves beyond the surface, m (default the solver's skin). */
  skin?: number;
}
const glob = (pat: string) => new RegExp("^" + pat.replace(/[.+^${}()|[\]\\]/g, "\\$&").replace(/\*/g, ".*") + "$");

/** Default layer graph for a seated/walking person and a car: the same rules in every scene. Which pairs exist is the
 *  graph; how much overlap each allows is the class-pair law (keel/surface-classes), not a number here. */
export const DEFAULT_LAYER_RULES: readonly LayerRule[] = [
  { proxies: ["pelvis", "torso", "chest", "neck", "head", "upperarm.*", "forearm.*", "thigh.*", "calf.*", "foot.*", "hand.*"], layer: "seat.*", allowance: "law" },
  { proxies: ["foot.*", "calf.*"], layer: "floor*", allowance: "law" },
  { proxies: ["*"], layer: "car.door*", allowance: "law" },
  { proxies: ["*"], layer: "car.sill*", allowance: "law" },
  { proxies: ["thigh.*", "calf.*", "hand.*", "forearm.*"], layer: "car.wheel*", allowance: "law" },
  { proxies: ["upperarm.*", "forearm.*"], layer: "self:torso", allowance: "law" },
  { proxies: ["upperarm.*", "forearm.*"], layer: "self:chest", allowance: "law" },
  { proxies: ["hand.*"], layer: "self:thigh.*", allowance: "law" },
  { proxies: ["thigh.left", "calf.left"], layer: "self:thigh.right", allowance: "law" },
  { proxies: ["hair.*"], layer: "self:torso", allowance: "law" },
  { proxies: ["hair.*"], layer: "self:chest", allowance: "law" },
  { proxies: ["hair.*"], layer: "seat.back*", allowance: "law" },
];

/* ------------------------------------------------------------------ solver */

export interface Correction {
  frame: number; part: string; layer: string;
  /** Overlap beyond the allowance in the authored pose, and after the correction (m). */
  rawDepth: number; resolvedDepth: number;
  /** Size of the applied push at the moved joint (m). */
  correction: number;
  /** How it was resolved. */
  via: "root" | "spine" | "limb-ik" | "end" | "strand";
}
export interface CorrectionSpan {
  part: string; layer: string; first: number; last: number; frames: number;
  maxRaw: number; maxResolved: number; maxCorrection: number;
  red: boolean; why: string;
}
/** Where "law" allowances come from: a class table, and how proxies and layers map to its classes. */
export interface LayerLaws {
  table?: FrozenClassTable;
  /** A proxy's (or strand's) class. Default: contact/table.ts LEGACY_PROXY_CLASSES (hair.* strand.hair, else skin). */
  proxyClass?: (id: string) => ClassId | undefined;
  /** A placed layer's class. Default: the layer's own `class`, else LEGACY_LAYER_CLASSES by id. */
  layerClass?: (layer: PlacedLayer) => ClassId | undefined;
}
export interface LayerSolverOptions {
  rules?: readonly LayerRule[];
  /** The law table "law" allowances read (default keel/surface-classes with the legacy class maps). */
  laws?: LayerLaws;
  /** Clearance left beyond the surface (m). */
  skin?: number;
  /** Fastest a correction offset may change (m per frame): no pops. 6 mm at 60 Hz = .36 m/s. A joint re-solved by IK
   *  from blended offsets can move up to ~1.25x this. */
  maxSpeed?: number;
  /** A correction above this is an authoring defect (RED). */
  redCorrection?: number;
  /** A correction held this many frames is an authoring defect (RED). */
  sustainFrames?: number;
  /** Solver passes per frame (coupled contacts). */
  iterations?: number;
}

/** Two-bone IK: mid joint for root -> end with segment lengths l1, l2, bending toward `pole`. */
export function twoBone(root: V3, end: V3, l1: number, l2: number, pole: V3): M3 {
  const d = sub(end, root), dist = Math.max(1e-6, Math.min(len(d), l1 + l2 - 1e-6)), dir = norm(d);
  const a = (l1 * l1 - l2 * l2 + dist * dist) / (2 * dist), h = Math.sqrt(Math.max(0, l1 * l1 - a * a));
  const pv = sub(pole, root), side = sub(pv, scale(dir, dot(pv, dir)));
  const bend = len(side) < 1e-9 ? norm(cross(dir, Math.abs(dir[1]) < .9 ? [0, 1, 0] : [1, 0, 0])) : norm(side);
  return add(add(root, scale(dir, a)), scale(bend, h));
}

export function createLayerSolver(o: LayerSolverOptions = {}) {
  const rules = (o.rules ?? DEFAULT_LAYER_RULES).map(r => ({ ...r, proxyRe: r.proxies.map(glob), selfLayer: r.layer.startsWith("self:") ? glob(r.layer.slice(5)) : undefined, layerRe: glob(r.layer) }));
  const table = o.laws?.table ?? SURFACE_CLASSES;
  const proxyClass = (id: string) => o.laws?.proxyClass?.(id) ?? legacyClass(LEGACY_PROXY_CLASSES, id) ?? bad(`proxy ${id} has no class`);
  const layerClass = (l: PlacedLayer) => o.laws?.layerClass?.(l) ?? l.class ?? legacyClass(LEGACY_LAYER_CLASSES, l.id) ?? bad(`layer ${l.id} (${l.set}) has no class: give the placed layer a class or map its id`);
  const bad = (why: string): never => { throw new Error(`layer solver: ${why}`); };
  /** A pair's allowance: the rule's number, or the class-pair law's (with the law's name for reports). */
  const lawOf = (a: ClassId, b: ClassId, phase?: string) => table.law(a, b, phase);
  const skin = o.skin ?? .002, maxSpeed = o.maxSpeed ?? .006, redCorrection = o.redCorrection ?? .02, sustain = o.sustainFrames ?? 30, iterations = o.iterations ?? 6;
  /** Blended offsets per joint / strand point from the previous frame. */
  let applied = new Map<string, M3>();
  const spans = new Map<string, CorrectionSpan>();
  const closed: CorrectionSpan[] = [];
  const log: Correction[] = [];

  // The pair list depends only on the body's proxy/strand ids and the placed layers' ids and allowances, not on the
  // pose or the placement: it is built once per such key and reused (no glob matching per frame). Each frame only
  // re-attaches the layers' placed primitives by index.
  type PairSpec = { proxy: string; layer: string; layerIndex: number; selfProxy?: string; allowance: number; skin: number; law?: string };
  let pairKey = "", pairSpecs: PairSpec[] = [];
  function pairSpecsFor(body: Body, layers: readonly PlacedLayer[], phase?: string): PairSpec[] {
    // Only phases the table has rows for change a law; any other phase reads (and caches) as static.
    if (phase !== undefined && !table.phases.includes(phase)) phase = undefined;
    const proxyIds = [...body.proxies.map(p => p.id), ...Object.keys(body.strands ?? {}).map(id => id)];
    const key = proxyIds.join(",") + "\n" + body.proxies.map(p => p.id).join(",") + "\n" + layers.map(l => `${l.id}@${l.allowance}:${l.class ?? ""}`).join(",") + "\n" + (phase ?? "");
    if (key === pairKey) return pairSpecs;
    const out: PairSpec[] = [];
    for (const r of rules) for (const id of proxyIds) {
      if (!r.proxyRe.some(re => re.test(id))) continue;
      if (r.selfLayer) {
        for (const p of body.proxies) if (p.id !== id && r.selfLayer.test(p.id)) {
          const law = r.allowance === "law" ? lawOf(proxyClass(id), proxyClass(p.id), phase) : undefined;
          out.push({ proxy: id, layer: `self:${p.id}`, layerIndex: -1, selfProxy: p.id, allowance: law ? law.allowance : r.allowance as number | undefined ?? 0, skin: r.skin ?? skin, ...(law ? { law: law.name } : {}) });
        }
        continue;
      }
      layers.forEach((l, i) => {
        if (!r.layerRe.test(l.id)) return;
        const law = r.allowance === "law" ? lawOf(proxyClass(id), layerClass(l), phase) : undefined;
        out.push({ proxy: id, layer: l.id, layerIndex: i, allowance: law ? law.allowance : r.allowance as number | undefined ?? l.allowance, skin: r.skin ?? skin, ...(law ? { law: law.name } : {}) });
      });
    }
    // One entry per (proxy, layer): the first rule wins.
    const seen = new Set<string>();
    pairSpecs = out.filter(p => { const k = p.proxy + "|" + p.layer; if (seen.has(k)) return false; seen.add(k); return true; });
    pairKey = key;
    return pairSpecs;
  }
  function pairsFor(body: Body, layers: readonly PlacedLayer[], phase?: string) {
    return pairSpecsFor(body, layers, phase).map(p => p.layerIndex < 0
      ? { proxy: p.proxy, layer: p.layer, selfProxy: p.selfProxy, allowance: p.allowance, skin: p.skin } as { proxy: string; layer: string; prim?: Prim; selfProxy?: string; allowance: number; skin: number }
      : { proxy: p.proxy, layer: p.layer, prim: layers[p.layerIndex]!.prim, allowance: p.allowance, skin: p.skin });
  }

  /** Overlaps of every pair on a pose (joints + strand points). */
  function measure(body: Body, joints: Record<string, M3>, strands: Record<string, M3[]>, pairs: ReturnType<typeof pairsFor>) {
    const proxy = new Map(body.proxies.map(p => [p.id, p]));
    const res: { pair: typeof pairs[number]; depth: number; normal: M3; t: number; point: M3; strandIndex?: number }[] = [];
    for (const pair of pairs) {
      const prim: Prim | undefined = pair.prim ?? (() => { const s = proxy.get(pair.selfProxy!)!; return { kind: "capsule", a: joints[s.from]!, b: joints[s.to]!, radius: s.radius } as Prim; })();
      if (!prim) continue;
      const p = proxy.get(pair.proxy);
      if (p) {
        const hit = capsulePenetration(prim, joints[p.from]!, joints[p.to]!, p.radius);
        res.push({ pair, depth: hit.depth - pair.allowance, normal: hit.normal, t: hit.t, point: hit.point as M3 });
      } else {
        const s = body.strands?.[pair.proxy]; if (!s) continue;
        const pts = strands[pair.proxy]!;
        let best = { depth: -Infinity, i: 0, normal: [0, 1, 0] as M3 };
        for (let i = 0; i < pts.length; i++) { const d = s.radius - sdf(prim, pts[i]!) - pair.allowance; if (d > best.depth) best = { depth: d, i, normal: sdfNormal(prim, pts[i]!) }; }
        res.push({ pair, depth: best.depth, normal: best.normal, t: 0, point: pts[best.i]!, strandIndex: best.i });
      }
    }
    return res;
  }

  /** Lengths of each chain in the raw pose (the IK keeps them). */
  const chainLengths = (body: Body, c: LimbChain) => [len(sub(body.joints[c.mid]!, body.joints[c.root]!)), len(sub(body.joints[c.end]!, body.joints[c.mid]!))] as const;

  /** Apply per-joint offsets to the raw pose: spine/root offsets, then each limb by IK keeping planted ends, strands pushed. */
  function compose(body: Body, off: Map<string, M3>) {
    const joints: Record<string, M3> = {};
    for (const [k, v] of Object.entries(body.joints)) joints[k] = add(v, off.get(k) ?? [0, 0, 0]);
    for (const c of Object.values(body.chains)) {
      const carry = off.get(c.attach) ?? [0, 0, 0];
      const root = add(body.joints[c.root]!, carry);
      const endOff = off.get(c.end) ?? [0, 0, 0];
      const end = add(body.joints[c.end]!, c.planted ? endOff : add(carry, endOff));
      const pole = add(add(body.joints[c.mid]!, carry), off.get(c.mid) ?? [0, 0, 0]);
      const [l1, l2] = chainLengths(body, c);
      joints[c.root] = root; joints[c.end] = end; joints[c.mid] = twoBone(root, end, l1, l2, pole);
      const endDelta = sub(end, body.joints[c.end]!);
      for (const j of c.carry ?? []) joints[j] = add(body.joints[j]!, add(endDelta, off.get(j) ?? [0, 0, 0]));
    }
    const strands: Record<string, M3[]> = {};
    for (const [id, s] of Object.entries(body.strands ?? {})) {
      const carry = s.carry ? sub(joints[s.carry]!, body.joints[s.carry]!) : [0, 0, 0] as M3;
      strands[id] = s.points.map((p, i) => add(add(p, carry), off.get(`${id}#${i}`) ?? [0, 0, 0]));
    }
    return { joints, strands };
  }

  /** Turn one overlap into joint pushes (target offsets), by the part's role. */
  function push(body: Body, hit: ReturnType<typeof measure>[number], amount: number, target: Map<string, M3>, escalate = false): Correction["via"] {
    const P = scale(hit.normal, amount);
    const bump = (j: string, v: V3) => target.set(j, add(target.get(j) ?? [0, 0, 0], v));
    const p = body.proxies.find(x => x.id === hit.pair.proxy);
    if (escalate && p) {
      // The limb cannot clear with its end held (a planted foot, a grip): move what it hangs from instead, through the
      // spine (pelvis for the legs = the whole body; chest for the arms = a spine ramp).
      const c = Object.values(body.chains).find(c => [c.root, c.mid, c.end].includes(p.from) && [c.root, c.mid, c.end].includes(p.to));
      if (c) {
        const k = Math.max(0, body.spine.indexOf(c.attach));
        body.spine.forEach((j, i) => bump(j, k === 0 ? P : scale(P, Math.min(1, i / k))));
        return k === 0 ? "root" : "spine";
      }
    }
    if (!p) { // strand point (and its neighbours, tapering)
      const s = body.strands![hit.pair.proxy]!;
      for (let i = 0; i < s.points.length; i++) { const w = Math.max(0, 1 - Math.abs(i - hit.strandIndex!) / 3); if (w > 0) bump(`${hit.pair.proxy}#${i}`, scale(P, w)); }
      return "strand";
    }
    const si = body.spine.indexOf(p.from), sj = body.spine.indexOf(p.to);
    if (si >= 0 || sj >= 0) {
      const top = Math.max(si, sj), bottom = Math.min(si < 0 ? top : si, sj < 0 ? top : sj);
      if (bottom === 0 && hit.t < .5) { for (const j of body.spine) bump(j, P); return "root"; }
      // Ramp: the pelvis stays, the spine bends; joints at and above the touching one move fully.
      const k = Math.max(1, hit.t < .5 ? bottom : top);
      body.spine.forEach((j, i) => bump(j, scale(P, Math.min(1, i / k))));
      return "spine";
    }
    for (const c of Object.values(body.chains)) {
      if (p.from === c.end || p.to === c.end && p.from !== c.mid) { bump(c.end, P); return "end"; }  // foot/hand proxy
      if ((p.from === c.root && p.to === c.mid) || (p.from === c.mid && p.to === c.end)) {
        // Push the knee/elbow; the end stays (IK keeps the lengths). A free end goes along with the lower segment.
        const lower = p.from === c.mid;
        bump(c.mid, scale(P, lower ? 1 - hit.t * .5 : .5 + hit.t * .5));
        if (lower && !c.planted) bump(c.end, scale(P, hit.t));
        return "limb-ik";
      }
    }
    bump(p.from, P); bump(p.to, P);
    return "end";
  }

  /** One frame. `phase` (the take's phase this frame: "transfer", "seated", ...) selects the law table's phase rows
   *  (the bolster's in/out transient); omitted, every pair reads its static law, as before phases existed. */
  function step(frame: number, body: Body, layers: readonly PlacedLayer[], o?: { readonly phase?: string }) {
    const pairs = pairsFor(body, layers, o?.phase);
    const none = new Map<string, M3>();
    const raw = compose(body, none);
    const rawHits = measure(body, raw.joints, raw.strands, pairs);
    // Target offsets: iterate on the corrected pose until the overlaps are within the skin.
    const target = new Map<string, M3>(), via = new Map<string, Correction["via"]>(), lastDepth = new Map<string, number>(), escalated = new Set<string>();
    let cur = raw;
    for (let it = 0; it < iterations; it++) {
      const hits = measure(body, cur.joints, cur.strands, pairs).filter(h => h.depth > 0);
      if (!hits.length) break;
      for (const h of hits) {
        const key = h.pair.proxy + "|" + h.pair.layer, was = lastDepth.get(key);
        // A limb push that did not remove at least half the overlap is blocked by its held end: escalate to the root.
        // Never for a self layer: moving what the limb hangs from moves that layer too (an arm in the ribs stays limb IK).
        if (was !== undefined && via.get(key) === "limb-ik" && h.depth > was * .5 && !h.pair.layer.startsWith("self:")) escalated.add(key);
        const escalate = escalated.has(key);
        via.set(key, push(body, h, h.depth + h.pair.skin, target, escalate));
        lastDepth.set(key, h.depth);
      }
      cur = compose(body, target);
    }
    // Blend toward the target at a bounded speed (and relax back when it is no longer needed).
    const next = new Map<string, M3>();
    for (const k of new Set([...target.keys(), ...applied.keys()])) {
      const a = applied.get(k) ?? [0, 0, 0], t = target.get(k) ?? [0, 0, 0], d = sub(t, a), l = len(d);
      const v = l <= maxSpeed ? t : add(a, scale(d, maxSpeed / l));
      if (len(v) > 1e-7) next.set(k, v);
    }
    applied = next;
    const out = compose(body, applied);
    const after = measure(body, out.joints, out.strands, pairs);
    // Log and spans.
    const corrections: Correction[] = [];
    for (let i = 0; i < rawHits.length; i++) {
      const r = rawHits[i]!, a = after[i]!;
      if (r.depth <= 0 && a.depth <= 0) continue;
      const key = r.pair.proxy + "|" + r.pair.layer;
      const p = body.proxies.find(x => x.id === r.pair.proxy);
      const moved = p ? Math.max(len(sub(out.joints[p.from]!, raw.joints[p.from]!)), len(sub(out.joints[p.to]!, raw.joints[p.to]!)))
        : Math.max(0, ...out.strands[r.pair.proxy]!.map((q, j) => len(sub(q, raw.strands[r.pair.proxy]![j]!))));
      const c: Correction = { frame, part: r.pair.proxy, layer: r.pair.layer, rawDepth: Math.max(0, r.depth), resolvedDepth: Math.max(0, a.depth), correction: moved, via: via.get(key) ?? "end" };
      corrections.push(c); log.push(c);
      const s = spans.get(key);
      if (!s) spans.set(key, { part: c.part, layer: c.layer, first: frame, last: frame, frames: 1, maxRaw: c.rawDepth, maxResolved: c.resolvedDepth, maxCorrection: c.correction, red: false, why: "" });
      else { s.last = frame; s.frames++; s.maxRaw = Math.max(s.maxRaw, c.rawDepth); s.maxResolved = Math.max(s.maxResolved, c.resolvedDepth); s.maxCorrection = Math.max(s.maxCorrection, c.correction); }
    }
    const active = new Set(corrections.map(c => c.part + "|" + c.layer));
    for (const [k, s] of spans) if (!active.has(k)) { closed.push(judge(s)); spans.delete(k); }
    return { joints: out.joints, strands: out.strands, corrections, raw: rawHits.map(h => ({ part: h.pair.proxy, layer: h.pair.layer, depth: h.depth })) };
  }

  function judge(s: CorrectionSpan): CorrectionSpan {
    const why: string[] = [];
    if (s.maxRaw > redCorrection) why.push(`the authored pose is ${(s.maxRaw * 100).toFixed(1)} cm inside (> ${(redCorrection * 100).toFixed(0)} cm)`);
    if (s.frames >= sustain && s.maxRaw > .005) why.push(`held ${s.frames} frames (>= ${sustain})`);
    if (s.maxResolved > skin + .001) why.push(`still ${(s.maxResolved * 100).toFixed(1)} cm inside after the solve`);
    return { ...s, red: why.length > 0, why: why.join("; ") || "small, brief: fine" };
  }

  return {
    step,
    /** All corrections so far. */
    log,
    /** Closed and open correction spans, judged: red = an authoring defect the gate reports. */
    report(): CorrectionSpan[] { return [...closed, ...[...spans.values()].map(judge)].sort((a, b) => b.maxRaw - a.maxRaw); },
    /** The pair graph for a body and placed layers: every (proxy, layer) pair, its allowance and the law that set it. */
    pairs(body: Body, layers: readonly PlacedLayer[], phase?: string): readonly { proxy: string; layer: string; allowance: number; law?: string }[] {
      return pairSpecsFor(body, layers, phase).map(p => ({ proxy: p.proxy, layer: p.layer, allowance: p.allowance, ...(p.law ? { law: p.law } : {}) }));
    },
    reset() { applied = new Map(); spans.clear(); closed.length = 0; log.length = 0; pairKey = ""; pairSpecs = []; },
  };
}
