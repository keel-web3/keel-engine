// KEEL collision contract (SYSTEM.md §9, pairing/recipes/COLLISION-CONTRACT.md, approved 2026-12-05): the swept
// collision checker. One compiled pair list per cast (ContactWorld), read by the offline checker here and by the runtime
// resolver; the checker turns a take into a deterministic event list (keel/collision-report@1).
//
//   const world = compileWorld({ table: SURFACE_CLASSES, objects: [{ object: "her", type: herType }, ...] });
//   const report = checkTake(world, { take: "board", frames, actions, tiers: ["hero"] });   // same take -> same bytes
//
// Per tick (120 Hz) and tier, for every compiled pair whose bounds overlap (sweep-and-prune on x, then AABB):
//   penetration       depth past the tier's tolerance (held soft laws: past the allowance longer than `hold`, or 2 cm)
//   over-compression  soft pairs only: past the allowance, within the tolerance
// Between ticks, for every pair whose SWEPT bounds overlap and that is clear at both ends: conservative advancement to
// the first contact (s += d / motion bound), then a march at <= 2 mm of relative motion per step; deeper than the
// tolerance anywhere in between is a `tunnel` (the hand through the torso in one tick no frame shows).
// Obligations (ActionContract, registered by begin / end hooks): the pair's gap outside [min, max] (longer than
// `settle` above max) is a `missed-contact`.
//
// Narrow phase: segment-segment closed form for capsules and spheres; otherwise samples of one side through the other's
// distance field. A shell layer (contact-layers ShellBound) is measured against its REAL surface (partOverlap,
// keel-contact edb7aa27), not its skin. Static layers never pair with each other; proxies of one rigid group, or of
// one object sharing a bone (a joint: forearm and hand), never pair.
//
// Arithmetic: plain IEEE + core dmath (dhypot), fixed orders everywhere; numbers are rounded to the codec grid (0.1 mm,
// points 10 µm) before they are written.

import { COLLISION_REPORT, encode, sha256, toHex } from "@keel-engine/codec";
import { dhypot, sdBox } from "@keel-engine/core";
import { boundBox, boundDistance, invertAffine, partOverlap, type ContactBound, type Mat4, type ShellBound } from "../contact-layers.ts";
import type { ClassId, FrozenClassTable, ResolvedClass, ResolvedLaw } from "./classes.ts";

export type V3 = readonly [number, number, number];
export type LayerId = string;

/* ================================================================== tiers */

export const TIERS = ["hero", "mid", "far"] as const;
export type Tier = typeof TIERS[number];
const tierIndex = (t: Tier) => TIERS.indexOf(t);
export interface LodSample { readonly object: string; readonly screenPx: number; readonly lod: number }
/** Tier boundaries (px of reference height). `farPx` is the far tier's own floor (the 128 px LOD). The shared
 *  packages/lod policy supplies these (manager, 2026-12-05); the defaults are the design's placeholders. */
export interface TierPolicy { readonly heroPx: number; readonly midPx: number; readonly farPx?: number; readonly lodToTier: readonly Tier[]; readonly referenceHeight?: number }
export const DEFAULT_TIER_POLICY: TierPolicy = { heroPx: 540, midPx: 160, farPx: 128, lodToTier: ["hero", "hero", "mid", "far"], referenceHeight: 1.7 };
export const PX_FLOOR: { readonly [t in Tier]: number } = { hero: 0, mid: 0.5, far: 1 };

export interface TierPin {
  readonly id: string;
  readonly mode: "force" | "floor" | "cap";
  readonly tier: Tier;
  readonly scope:
    | { readonly kind: "object"; readonly object: string }
    | { readonly kind: "pair"; readonly a: string; readonly b: string }
    | { readonly kind: "action"; readonly action: string; readonly pair?: { readonly a: string; readonly b: string } }
    | { readonly kind: "shot"; readonly shot: string; readonly pair?: { readonly a: string; readonly b: string } };
  readonly during?: readonly string[];
  readonly reason: string;
  readonly at?: string;
}

/** The object's tier from its LOD sample: the finer of the LOD level's tier and the screen-size tier. */
export function lodTier(s: LodSample, policy: TierPolicy = DEFAULT_TIER_POLICY): Tier {
  const bySize: Tier = s.screenPx >= policy.heroPx ? "hero" : s.screenPx >= policy.midPx ? "mid" : "far";
  const byLod = policy.lodToTier[Math.min(policy.lodToTier.length - 1, Math.max(0, s.lod))] ?? "far";
  return tierIndex(bySize) <= tierIndex(byLod) ? bySize : byLod;
}
const finer = (a: Tier, b: Tier): Tier => tierIndex(a) <= tierIndex(b) ? a : b;
const coarser = (a: Tier, b: Tier): Tier => tierIndex(a) >= tierIndex(b) ? a : b;
function applyPin(t: Tier, p: TierPin): Tier { return p.mode === "force" ? p.tier : p.mode === "floor" ? finer(t, p.tier) : coarser(t, p.tier); }

/* ================================================================== behaviours and tier tolerances (surface-classes 1.2.0 columns) */

export type PairBehaviour = "solid" | "soft" | "ignore";
/** The design's derivation (COLLISION-CONTRACT.md §1) for rows that do not set `behaviour`. */
export function deriveBehaviour(A: Pick<ResolvedClass, "kind">, B: Pick<ResolvedClass, "kind">): PairBehaviour {
  const k = [A.kind, B.kind];
  if (k[0] === "strand" && k[1] === "strand") return "ignore";
  if (k.includes("compliant") || k.includes("cloth")) return "soft";
  if (k.includes("rigid")) return "solid";
  if (k[0] === "skin" && k[1] === "skin") return "solid";
  return "soft";   // strand x skin
}
/** tierTolerance.t = max(tolerance, PX_FLOOR[t] x metres per pixel at the tier's lower boundary). */
export function tierTolerance(tolerance: number, tier: Tier, policy: TierPolicy = DEFAULT_TIER_POLICY): number {
  const H = policy.referenceHeight ?? 1.7;
  const px = tier === "hero" ? policy.heroPx : tier === "mid" ? policy.midPx : (policy.farPx ?? 128);
  return Math.max(tolerance, PX_FLOOR[tier] * H / px);
}

/* ================================================================== proxies */

export type ProxyShape =
  | { readonly kind: "sphere"; readonly bone: string; readonly center: V3; readonly radius: number }
  | { readonly kind: "capsule"; readonly a: { readonly bone: string; readonly at: V3 }; readonly b: { readonly bone: string; readonly at: V3 }; readonly radius: number }
  | { readonly kind: "box"; readonly bone: string; readonly center: V3; readonly half: V3; readonly round?: number }
  | { readonly kind: "sdf"; readonly region: string; readonly bones: readonly string[] }
  | { readonly kind: "footprint"; readonly bone: string; readonly polygon: readonly (readonly [number, number])[] }
  | { readonly kind: "layer"; readonly layer: string };
export interface CollisionProxy {
  readonly id: string;
  readonly layer: LayerId;
  readonly class: ClassId;
  readonly shape: ProxyShape;
  readonly covers?: readonly string[];
  readonly rigidGroup?: string;
}
export interface ProxyChain {
  readonly hero: readonly CollisionProxy[];
  readonly mid: readonly CollisionProxy[];
  readonly far: readonly CollisionProxy[];
  readonly dropped?: Readonly<Record<string, string>>;
}
/** What the checker needs of a contact type: its id, version hash (Hs) and proxy chain. */
export interface CollisionType { readonly type: string; readonly hash?: string; readonly collision: ProxyChain }

/** Every hero proxy covered at every coarser tier, or dropped with a reason (the shipping rule, checked at compile). */
export function chainProblems(t: CollisionType): string[] {
  const out: string[] = [];
  const hero = t.collision.hero.map(p => p.id);
  for (const tier of ["mid", "far"] as const) {
    const covered = new Set(t.collision[tier].flatMap(p => p.covers ?? [p.id]));
    for (const h of hero) if (!covered.has(h) && !(t.collision.dropped && h in t.collision.dropped)) out.push(`${t.type}: hero proxy ${h} is not covered at ${tier} and not dropped`);
  }
  return out;
}

/* ================================================================== overrides, obligations, actions */

export interface ContactOverride {
  readonly id: string;
  readonly scope: { readonly kind: "type"; readonly type: string } | { readonly kind: "combo"; readonly types: readonly [string, string] };
  readonly a: string; readonly b: string;
  readonly law: Readonly<Record<string, unknown>>;
  readonly during?: readonly string[];
  readonly reason: string;
  readonly at?: string;
}
export type ProxySelector = string;
export interface ContactObligation {
  readonly id: string;
  readonly a: ProxySelector;
  readonly b: ProxySelector;
  readonly gap?: readonly [number | null, number | null];
  readonly span: { readonly ticks: readonly [number, number] } | { readonly during: readonly string[] };
  readonly settle?: number;
  readonly tiers?: readonly Tier[];
  readonly at?: string;
}
export interface ActionContract {
  readonly id: string;
  readonly at: string;
  readonly obligations: readonly ContactObligation[];
  readonly pins?: readonly TierPin[];
}
export interface ObligationHooks {
  begin(action: ActionContract, tick: number): void;
  end(actionId: string, tick: number): void;
}

/* ================================================================== events */

export type EventKind = "tunnel" | "penetration" | "missed-contact" | "over-compression";
export const EVENT_KIND_ORDER: readonly EventKind[] = ["tunnel", "penetration", "over-compression", "missed-contact"];
export interface EventSide { readonly object: string; readonly layer: LayerId; readonly proxy: string; readonly covers: readonly string[]; readonly class: ClassId }
export type EventRule =
  | { readonly kind: "table"; readonly table: string; readonly row: string; readonly at: string }
  | { readonly kind: "override"; readonly id: string; readonly at: string }
  | { readonly kind: "obligation"; readonly id: string; readonly at: string };
export interface CollisionEvent {
  readonly kind: EventKind;
  readonly tier: Tier;
  readonly pin?: string;
  readonly a: EventSide;
  readonly b: EventSide;
  readonly ticks: readonly [number, number];
  readonly worst: { readonly tick: number; readonly value: number; readonly point: V3 };
  readonly limit: number;
  readonly behaviour: PairBehaviour;
  readonly rule: EventRule;
  readonly action: { readonly id: string; readonly at: string } | null;
  readonly sweep?: { readonly from: number; readonly to: number; readonly toi: number };
}
export interface CollisionReport {
  readonly schema: "keel/collision-report@1";
  readonly contactHash: string;
  readonly take: string;
  readonly hz: 120;
  readonly tiersRun: readonly Tier[];
  readonly events: readonly CollisionEvent[];
  readonly hash: string;
}

/* ================================================================== the compiled world */

export interface CompiledPair {
  readonly a: { readonly object: string; readonly proxy: number };
  readonly b: { readonly object: string; readonly proxy: number };
  readonly tier: Tier;
  readonly behaviour: Exclude<PairBehaviour, "ignore">;
  readonly allowance: number; readonly tolerance: number; readonly touch: number; readonly hold: number;
  readonly phased?: Readonly<Record<string, { readonly allowance: number; readonly tolerance: number; readonly hold: number }>>;
  readonly rule: EventRule;
  /** For the held verdict: a 2 cm+ excess is red whatever the hold. */
  readonly redDepth: number;
}
export interface ContactWorld {
  readonly table: { readonly id: string; readonly version: string; readonly hash: string };
  readonly overrides: readonly ContactOverride[];
  readonly pins: readonly TierPin[];
  readonly policy: TierPolicy;
  readonly contactHash: string;
  /** The cast: object id -> its type. */
  readonly objects: ReadonlyMap<string, CollisionType>;
  /** The tier's proxies of an object (index = CompiledPair proxy index). */
  proxies(object: string, tier: Tier): readonly CollisionProxy[];
  pairs(objects: readonly string[], tier: Tier): readonly CompiledPair[];
  /** Freeze-time findings (uncovered hero proxies, unsupported pairs skipped). */
  readonly problems: readonly string[];
  /** The table's law for two classes (phase rows applied): obligations take their default gap from it. */
  law(a: ClassId, b: ClassId, phase?: string): ResolvedLaw;
}

const globRe = (g: string) => new RegExp("^" + g.split("*").map(s => s.replace(/[.+?^${}()|[\]\\]/g, "\\$&")).join(".*") + "$");
/** "layer:proxyGlob" / "layer" / class glob against a proxy. */
function selects(sel: string, p: CollisionProxy): boolean {
  const i = sel.indexOf(":");
  if (i >= 0) return globRe(sel.slice(0, i)).test(p.layer) && globRe(sel.slice(i + 1)).test(p.id);
  return globRe(sel).test(p.layer) || globRe(sel).test(p.class) || p.class.startsWith(sel.replace(/\.\*$/, "") + ".");
}
const bonesOf = (s: ProxyShape): string[] => s.kind === "capsule" ? [s.a.bone, s.b.bone] : s.kind === "sdf" ? [...s.bones] : s.kind === "layer" ? [] : [s.bone];
const isStatic = (s: ProxyShape) => s.kind === "layer";
const r4 = (x: number) => Math.round(x * 1e4) / 1e4;
const r5 = (x: number) => Math.round(x * 1e5) / 1e5;
const utf8 = (s: string) => new TextEncoder().encode(s);
const hex16 = (s: string) => toHex(sha256(utf8(s))).slice(0, 16);

export interface CompileInput {
  readonly table: FrozenClassTable;
  readonly objects: readonly { readonly object: string; readonly type: CollisionType }[];
  readonly overrides?: readonly ContactOverride[];
  readonly pins?: readonly TierPin[];
  readonly policy?: TierPolicy;
}

/** Compile the cast once: per tier, every pair the table cares about (ignore pairs and same-body pairs never exist). */
export function compileWorld({ table, objects, overrides = [], pins = [], policy = DEFAULT_TIER_POLICY }: CompileInput): ContactWorld {
  const map = new Map<string, CollisionType>();
  for (const o of objects) { if (map.has(o.object)) throw new RangeError(`collision: object ${o.object} twice`); map.set(o.object, o.type); }
  const problems: string[] = [];
  for (const t of new Set(objects.map(o => o.type))) problems.push(...chainProblems(t));
  const ids = [...map.keys()].sort();
  const typeHash = (t: CollisionType) => t.hash ?? hex16(JSON.stringify(t.collision));
  const contactHash = hex16(JSON.stringify([table.hash, ids.map(id => [id, map.get(id)!.type, typeHash(map.get(id)!)]), overrides.map(o => [o.id, o.scope, o.a, o.b, o.law, o.during ?? null]), pins.map(p => [p.id, p.mode, p.tier, p.scope, p.during ?? null])]));
  const lawCache = new Map<string, ResolvedLaw>();
  const lawOf = (a: ClassId, b: ClassId, phase?: string) => { const k = `${a}|${b}|${phase ?? ""}`; let l = lawCache.get(k); if (!l) lawCache.set(k, l = table.law(a, b, phase)); return l; };
  const cache = new Map<string, CompiledPair[]>();

  function compilePair(oa: string, ia: number, pa: CollisionProxy, ob: string, ib: number, pb: CollisionProxy, tier: Tier): CompiledPair | undefined {
    if (oa === ob && pa.rigidGroup !== undefined && pa.rigidGroup === pb.rigidGroup) return undefined;
    if (oa === ob && bonesOf(pa.shape).some(x => bonesOf(pb.shape).includes(x))) return undefined;   // a joint
    if (isStatic(pa.shape) && isStatic(pb.shape)) return undefined;
    if (pa.shape.kind === "sdf" && pb.shape.kind === "sdf") { problems.push(`${oa}:${pa.id} x ${ob}:${pb.id}: sdf x sdf is not measured (give one side a capsule)`); return undefined; }
    const A = table.cls(pa.class), B = table.cls(pb.class);
    let law: ResolvedLaw = lawOf(pa.class, pb.class);
    let behaviour = deriveBehaviour(A, B);
    let rule: EventRule = { kind: "table", table: `${table.id}@${table.version}`, row: law.name, at: law.from.tolerance?.at ?? law.from.allowance?.at ?? "derived" };
    const ta = map.get(oa)!.type, tb = map.get(ob)!.type;
    let patched: Record<string, unknown> | undefined;
    for (const o of overrides) {
      const inScope = o.scope.kind === "type" ? (ta === o.scope.type || tb === o.scope.type) : ([ta, tb].sort().join("|") === [...o.scope.types].sort().join("|"));
      if (!inScope || o.during) continue;
      if (!((selects(o.a, pa) && selects(o.b, pb)) || (selects(o.a, pb) && selects(o.b, pa)))) continue;
      patched = { ...(patched ?? {}), ...o.law };
      rule = { kind: "override", id: o.id, at: o.at ?? "unknown" };
    }
    if (patched?.behaviour) behaviour = patched.behaviour as PairBehaviour;
    if (behaviour === "ignore") return undefined;
    const num = (k: string, d: number) => typeof patched?.[k] === "number" ? patched[k] as number : d;
    const tolHero = num("tolerance", law.tolerance);
    const tt = patched?.tierTolerance as Record<Tier, number> | undefined;
    const tolerance = tt?.[tier] ?? tierTolerance(tolHero, tier, policy);
    const phased: Record<string, { allowance: number; tolerance: number; hold: number }> = {};
    for (const ph of table.phases) {
      const pl = lawOf(pa.class, pb.class, ph);
      if (pl.allowance !== law.allowance || pl.tolerance !== law.tolerance || pl.hold !== law.hold) phased[ph] = { allowance: pl.allowance, tolerance: tierTolerance(pl.tolerance, tier, policy), hold: pl.hold };
    }
    // sides ordered by (layer, proxy)
    const swap = pa.layer > pb.layer || (pa.layer === pb.layer && pa.id > pb.id);
    const sa = { object: oa, proxy: ia }, sb = { object: ob, proxy: ib };
    return {
      a: swap ? sb : sa, b: swap ? sa : sb, tier, behaviour, allowance: num("allowance", law.allowance), tolerance, touch: num("touch", law.touch), hold: num("hold", law.hold),
      ...(Object.keys(phased).length ? { phased } : {}), rule, redDepth: law.red.depth,
    };
  }

  const world: ContactWorld = {
    table: { id: table.id, version: table.version, hash: table.hash }, overrides, pins, policy, contactHash, objects: map, problems,
    proxies: (object, tier) => map.get(object)?.collision[tier] ?? [],
    law: lawOf,
    pairs(objs, tier) {
      const key = `${tier}|${[...objs].sort().join(",")}`;
      let out = cache.get(key);
      if (out) return out;
      out = [];
      const list = [...objs].sort();
      for (let i = 0; i < list.length; i++) for (let j = i; j < list.length; j++) {
        const oa = list[i]!, ob = list[j]!, PA = world.proxies(oa, tier), PB = world.proxies(ob, tier);
        for (let x = 0; x < PA.length; x++) for (let y = oa === ob ? x + 1 : 0; y < PB.length; y++) {
          const p = compilePair(oa, x, PA[x]!, ob, y, PB[y]!, tier);
          if (p) out.push(p);
        }
      }
      cache.set(key, out);
      return out;
    },
  };
  return world;
}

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

type Posed =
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
  readonly frames: Iterable<CollisionFrame> | readonly CollisionFrame[];
  /** The take's action timeline (120 Hz ticks): begin / end drive the obligation hooks. */
  readonly actions?: readonly TakeAction[];
  /** Tiers to run (default: all three; hero always runs). */
  readonly tiers?: readonly Tier[];
  /** The objects in the take (default: the world's cast). */
  readonly objects?: readonly string[];
  /** Sweep between ticks (default true). */
  readonly swept?: boolean;
}

interface Run { kind: EventKind; tier: Tier; pin?: string; pair: string; sides: [EventSide, EventSide]; t0: number; t1: number; worst: { tick: number; value: number; point: number[] }; limit: number; behaviour: PairBehaviour; rule: EventRule; action: { id: string; at: string } | null; sweep?: { from: number; to: number; toi: number }; holdTicks?: number; redOver?: boolean }

/** Offline: the exhaustive check of a take (every compiled pair, every tick, every tier asked). Deterministic bytes. */
export function checkTake(world: ContactWorld, input: CheckInput): CollisionReport {
  const objects = [...(input.objects ?? [...world.objects.keys()])].sort();
  const tiers = TIERS.filter(t => t === "hero" || (input.tiers ?? TIERS).includes(t));
  const swept = input.swept !== false;
  const frames = [...input.frames].sort((a, b) => a.tick - b.tick);
  const actions = [...(input.actions ?? [])].sort((a, b) => a.begin - b.begin || (a.contract.id < b.contract.id ? -1 : 1));
  const finished: Run[] = [];

  for (const tier of tiers) {
    // pins: a pair's tier = run tier, then object pins, pair pins, action pins (shots: none offline without shot data)
    const allPins = (active: readonly TakeAction[]) => [...world.pins, ...active.flatMap(a => (a.contract.pins ?? []).map(p => ({ p, action: a.contract.id })))];
    const sideOf = (o: string, t: Tier, i: number): EventSide => { const p = world.proxies(o, t)[i]!; return { object: o, layer: p.layer, proxy: p.id, covers: t === "hero" ? [p.id] : [...(p.covers ?? [p.id])].sort(), class: p.class }; };
    const coverSel = (sel: string, o: string, p: CollisionProxy) => { const i = sel.indexOf(":"); if (i < 0) return globRe(sel).test(p.layer); if (!globRe(sel.slice(0, i)).test(p.layer)) return false; const g = globRe(sel.slice(i + 1)); return (p.covers ?? [p.id]).some(c => g.test(c)) || g.test(p.id); };
    const pairTier = (cp: CompiledPair, pa: CollisionProxy, pb: CollisionProxy, active: readonly TakeAction[], phases: readonly string[]): { tier: Tier; pin?: string } => {
      let t: Tier = tier, pin: string | undefined;
      const order = { object: 0, pair: 1, action: 2, shot: 3 } as const, modeOrder = { force: 0, floor: 1, cap: 2 } as const;
      const ps = allPins(active).filter(({ p }) => !p.during || p.during.some(x => phases.includes(x)))
        .sort((x, y) => order[x.p.scope.kind] - order[y.p.scope.kind] || modeOrder[x.p.mode] - modeOrder[y.p.mode] || (x.p.id < y.p.id ? -1 : 1));
      for (const { p, action } of ps) {
        const sc = p.scope;
        const pairOk = (q?: { a: string; b: string }) => !q || (coverSel(q.a, cp.a.object, pa) && coverSel(q.b, cp.b.object, pb)) || (coverSel(q.a, cp.b.object, pb) && coverSel(q.b, cp.a.object, pa));
        const hit = sc.kind === "object" ? (globRe(sc.object).test(cp.a.object) || globRe(sc.object).test(cp.b.object))
          : sc.kind === "pair" ? pairOk(sc) : sc.kind === "action" ? (sc.action === action || active.some(a => a.contract.id === sc.action)) && pairOk(sc.pair) : false;
        if (hit) { const n = applyPin(t, p); if (n !== t) { t = n; pin = p.id; } else pin ??= p.mode === "force" ? p.id : pin; }
      }
      return pin !== undefined ? { tier: t, pin } : { tier: t };
    };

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

    // obligations registered by the hooks
    const registered = new Map<string, { action: TakeAction; ob: ContactObligation; above: number }>();
    const hooks: ObligationHooks = {
      begin(action, tick) { const ta = actions.find(a => a.contract === action && a.begin === tick) ?? { contract: action, begin: tick, end: Infinity }; for (const ob of action.obligations) registered.set(`${action.id}|${ob.id}`, { action: ta, ob, above: 0 }); },
      end(actionId) { for (const k of [...registered.keys()]) if (k.startsWith(actionId + "|")) registered.delete(k); },
    };

    let prev: { frame: CollisionFrame; posed: Map<string, Posed | undefined> } | undefined;
    const posedKey = (o: string, t: Tier, i: number) => `${o}|${t}|${i}`;
    for (const frame of frames) {
      const tick = frame.tick, phases = frame.phases ?? [];
      for (const a of actions) if (a.begin === tick) hooks.begin(a.contract, tick);
      for (const a of actions) if (a.end === tick) hooks.end(a.contract.id, tick);
      const active = actions.filter(a => a.begin <= tick && tick < a.end);
      const owner = (): { id: string; at: string } | null => { const a = active[active.length - 1]; return a ? { id: a.contract.id, at: a.contract.at } : null; };
      const posed = new Map<string, Posed | undefined>();
      const get = (o: string, t: Tier, i: number) => { const k = posedKey(o, t, i); if (!posed.has(k)) posed.set(k, pose(world.proxies(o, t)[i]!, frame.objects[o])); return posed.get(k); };

      // every tier's pairs that could be active this run (pins may move a pair to another tier's proxies)
      const cand: { cp: CompiledPair; tier: Tier; pin?: string }[] = [];
      for (const T of TIERS) for (const cp of world.pairs(objects, T)) {
        const pa = world.proxies(cp.a.object, T)[cp.a.proxy]!, pb = world.proxies(cp.b.object, T)[cp.b.proxy]!;
        const r = pairTier(cp, pa, pb, active, phases);
        if (r.tier === T) cand.push({ cp, ...r });
      }
      // broadphase: sweep-and-prune on x over this tick's (and, swept, last tick's) bounds, in compiled pair order
      const boxes = new Map<string, number[]>();
      const boxOf = (o: string, t: Tier, i: number) => { const k = posedKey(o, t, i); let b = boxes.get(k); if (!b) { const P = get(o, t, i); b = P ? aabb(P) : [Infinity, Infinity, Infinity, -Infinity, -Infinity, -Infinity]; const Q = swept && prev?.posed.get(k); if (Q) { const c = aabb(Q); b = [Math.min(b[0]!, c[0]), Math.min(b[1]!, c[1]), Math.min(b[2]!, c[2]), Math.max(b[3]!, c[3]), Math.max(b[4]!, c[4]), Math.max(b[5]!, c[5])]; } boxes.set(k, b); } return b; };
      const margin = .05;
      const overlap = (p: { cp: CompiledPair; tier: Tier }) => { const a = boxOf(p.cp.a.object, p.tier, p.cp.a.proxy), b = boxOf(p.cp.b.object, p.tier, p.cp.b.proxy); return a[0]! - margin <= b[3]! && b[0]! - margin <= a[3]! && a[1]! - margin <= b[4]! && b[1]! - margin <= a[4]! && a[2]! - margin <= b[5]! && b[2]! - margin <= a[5]!; };

      for (const { cp, tier: T, pin } of cand) {
        const key = `${T}|${cp.a.object}:${cp.a.proxy}|${cp.b.object}:${cp.b.proxy}`;
        if (!overlap({ cp, tier: T })) { for (const k of ["penetration", "over-compression"]) close(`${key}|${k}`); continue; }
        const A = get(cp.a.object, T, cp.a.proxy), B = get(cp.b.object, T, cp.b.proxy);
        if (!A || !B) continue;
        const ph = phases.find(p => cp.phased?.[p]);
        const lim = ph ? cp.phased![ph]! : cp;
        const { d, point } = separation(A, B);
        const depth = -d;
        const sides = (): [EventSide, EventSide] => [sideOf(cp.a.object, T, cp.a.proxy), sideOf(cp.b.object, T, cp.b.proxy)];
        const base = (kind: EventKind, limit: number) => ({ kind, tier: T, ...(pin !== undefined ? { pin } : {}), pair: key, sides: sides(), limit, behaviour: cp.behaviour as PairBehaviour, rule: cp.rule, action: owner() });
        const held = lim.hold > 0;
        const pen = held ? depth - lim.allowance > cp.redDepth : depth > lim.tolerance;
        const over = cp.behaviour === "soft" && !pen && depth > lim.allowance;
        if (pen) extend(`${key}|penetration`, () => base("penetration", held ? lim.allowance + cp.redDepth : lim.tolerance), tick, depth, point); else close(`${key}|penetration`);
        if (over) { const r = extend(`${key}|over-compression`, () => ({ ...base("over-compression", lim.allowance), holdTicks: held ? Math.round(lim.hold * 120) : 0 }), tick, depth, point); void r; } else close(`${key}|over-compression`);

        // swept: clear at both ends (within the tolerance), bounds overlapping over the interval
        if (swept && prev && prev.frame.tick < tick) {
          const k = posedKey(cp.a.object, T, cp.a.proxy), k2 = posedKey(cp.b.object, T, cp.b.proxy);
          const A0 = prev.posed.get(k), B0 = prev.posed.get(k2);
          if (A0 && B0 && depth <= lim.tolerance) {
            const d0 = separation(A0, B0).d;
            if (-d0 <= lim.tolerance) {
              const hit = sweepPair(A0, A, B0, B, lim.tolerance);
              if (hit) {
                const t0 = prev.frame.tick;
                finished.push({ ...base("tunnel", lim.tolerance), t0, t1: tick, worst: { tick: hit.s < .5 ? t0 : tick, value: hit.depth, point: hit.point }, sweep: { from: t0, to: tick, toi: hit.toi } });
              }
            }
          }
        }
      }

      // obligations
      for (const [rk, reg] of [...registered.entries()].sort((x, y) => x[0] < y[0] ? -1 : 1)) {
        const { ob, action } = reg;
        if (!(ob.tiers ?? ["hero"]).includes(tier)) continue;
        const local = tick - action.begin;
        const on = "ticks" in ob.span ? local >= ob.span.ticks[0] && local <= ob.span.ticks[1] : ob.span.during.some(p => phases.includes(p));
        const key = `${tier}|obl|${rk}`;
        if (!on) { reg.above = 0; close(key); continue; }
        let best: { d: number; point: number[]; ia: number; ib: number; oa: string; ob: string } | undefined;
        for (const oa of objects) for (const [ia, pa] of world.proxies(oa, tier).entries()) {
          if (!selects(ob.a, pa)) continue;
          for (const obj of objects) for (const [ib, pb] of world.proxies(obj, tier).entries()) {
            if (!selects(ob.b, pb)) continue;
            const A = get(oa, tier, ia), B = get(obj, tier, ib);
            if (!A || !B) continue;
            const s = separation(A, B);
            if (!best || s.d < best.d) best = { ...s, ia, ib, oa, ob: obj };
          }
        }
        if (!best) continue;
        const pa = world.proxies(best.oa, tier)[best.ia]!, pb = world.proxies(best.ob, tier)[best.ib]!;
        // absent bounds from the pair's law: max = touch, min = -allowance (phase rows applied)
        const law = world.law(pa.class, pb.class, phases.find(p => world.table && p) ?? undefined);
        const gmax = ob.gap?.[1] ?? law.touch, gmin = ob.gap?.[0] ?? -law.allowance;
        const above = best.d > gmax, below = best.d < gmin;
        reg.above = above ? reg.above + 1 : 0;
        const settleTicks = Math.round(Math.min(.25, ob.settle ?? 0) * 120);
        if ((above && reg.above > settleTicks) || below) {
          const sa = sideOf(best.oa, tier, best.ia), sb = sideOf(best.ob, tier, best.ib);
          const swap = pa.layer > pb.layer || (pa.layer === pb.layer && pa.id > pb.id);
          extend(key, () => ({ kind: "missed-contact", tier, pair: key, sides: swap ? [sb, sa] : [sa, sb], limit: above ? gmax : gmin, behaviour: "soft", rule: { kind: "obligation", id: ob.id, at: ob.at ?? action.contract.at }, action: { id: action.contract.id, at: action.contract.at } }), tick, above ? best.d : gmin - best.d, best.point);
        } else close(key);
      }
      prev = { frame, posed: new Map(posed) };
      // keep every proxy of the tick posed for the next sweep
      for (const T of TIERS) for (const o of objects) world.proxies(o, T).forEach((_, i) => { const k = posedKey(o, T, i); if (!prev!.posed.has(k)) prev!.posed.set(k, pose(world.proxies(o, T)[i]!, frame.objects[o])); });
    }
    for (const k of [...open.keys()]) close(k);
  }

  // held soft laws: an over-compression shorter than the hold is allowed
  const events = finished.filter(r => !(r.kind === "over-compression" && r.holdTicks && r.t1 - r.t0 + 1 <= r.holdTicks)).map(toEvent);
  events.sort(compareEvents);
  const body = { schema: "keel/collision-report@1" as const, contactHash: world.contactHash, take: input.take, hz: 120 as const, tiersRun: tiers, events };
  const bytes = encode(COLLISION_REPORT, { ...body, events: events.map(e => ({ ...e, action: e.action ?? undefined })) } as never);
  return { ...body, hash: toHex(sha256(bytes)).slice(0, 16) };
}

function toEvent(r: Run): CollisionEvent {
  const [a, b] = r.sides;
  return {
    kind: r.kind, tier: r.tier, ...(r.pin !== undefined ? { pin: r.pin } : {}), a, b, ticks: [r.t0, r.t1],
    worst: { tick: r.worst.tick, value: r4(r.worst.value), point: [r5(r.worst.point[0]!), r5(r.worst.point[1]!), r5(r.worst.point[2]!)] },
    limit: r4(r.limit), behaviour: r.behaviour, rule: r.rule, action: r.action, ...(r.sweep ? { sweep: { from: r.sweep.from, to: r.sweep.to, toi: r4(r.sweep.toi) } } : {}),
  };
}
const ruleId = (r: EventRule) => r.kind === "table" ? `${r.table}:${r.row}` : r.id;
export function compareEvents(x: CollisionEvent, y: CollisionEvent): number {
  const c = (p: string, q: string) => p < q ? -1 : p > q ? 1 : 0;
  return tierIndex(x.tier) - tierIndex(y.tier) || x.ticks[0] - y.ticks[0] || EVENT_KIND_ORDER.indexOf(x.kind) - EVENT_KIND_ORDER.indexOf(y.kind)
    || c(x.a.layer, y.a.layer) || c(x.a.proxy, y.a.proxy) || c(x.b.layer, y.b.layer) || c(x.b.proxy, y.b.proxy) || c(ruleId(x.rule), ruleId(y.rule))
    || c(x.a.object, y.a.object) || c(x.b.object, y.b.object);
}
/** The report as JSON with keys in schema order (the codec record's field order): byte-stable. */
export const reportJson = (r: CollisionReport) => JSON.stringify(r);

/**
 * Between two ticks: conservative advancement to the first contact (s += d / motion bound; d is a lower bound on the
 * separation, the bound on how fast any point of either side moves), then a march at <= 2 mm of relative motion per
 * step to the deepest overlap. A crossing deeper than `tolerance` is a tunnel.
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
