// The KEEL collision contract (SYSTEM.md §9 + the tier addendum; pairing/recipes/COLLISION-CONTRACT.md, approved
// 2026-12-05). One table, one compiled world, read by BOTH the runtime resolver (layer-solver) and the offline swept
// checker (contact engineer), so they can never disagree about a limit:
//
//   tiers      hero / mid / far, from the renderer's screen tiers (@keel-engine/lod SCREEN_TIERS: one policy for
//              collision, hair density and the shadow LOD chain); pins force / floor / cap a tier as named data.
//   laws       keel/surface-classes 1.2.0: every law has a behaviour (solid / soft / ignore) and a per-tier tolerance.
//   overrides  named, capped exactly like table rows, logged in every event they change.
//   proxies    a ProxyChain per object type (ContactType.collision): hero / mid / far proxy sets, with `covers`.
//   actions    ActionContract: contact obligations as data, registered by begin / end hooks.
//   world      compileContactWorld: a flat CompiledPair[] per (objects, tier), compiled once; Hc identifies it.
//   garments   strands on layered clothing (SYSTEM.md §9): worn proxies name their garment stack layer and body
//              regions; a strand pairs only with the outermost layer at a region (or a tuck's lower layer).
//   events     CollisionEvent / CollisionReport: deterministic bytes (codec keel/collision-report), sorted, gridded.
//
// Plain arithmetic only (no platform transcendental Math): the same inputs give the same bits everywhere.

import { COLLISION_REPORT_LAYOUTS, CONTACT_WORLD_LAYOUTS, PROXY_CHAIN_LAYOUTS, encode, sha256, toHex } from "@keel-engine/codec";
import { GARMENT_LAYERS, LAYER_NAME, layerStack, type LayerStack } from "../layers.ts";
import { SCREEN_TIERS, SCREEN_TIERS_ORDER, coarserTier, screenTierOf, type ScreenTierPolicy } from "@keel-engine/lod";
import {
  ContactFreezeError, LAW_FIELDS, MAX_HOLD, PAIR_BEHAVIOURS, RED_DEPTH, RED_SUSTAIN, allowanceCap, callerLine, matches, pixelFloor, toleranceCap, transientCap,
  type ClassId, type FrozenClassTable, type LawField, type LawPatch, type PairBehaviour, type ResolvedLaw, type Tier, type TierTolerance,
} from "./classes.ts";

export type { PairBehaviour, Tier } from "./classes.ts";
export type V3 = readonly [number, number, number];
/** "her/body", "her/garment.jacket", "her/hair", "redline/seat", "redline/shell", "voltz/counter" ... */
export type LayerId = string;

const bad = (why: string): never => { throw new ContactFreezeError(why); };
const globRe = (pat: string) => new RegExp("^" + pat.replace(/[.+^${}()|[\]\\]/g, "\\$&").replace(/\*/g, ".*") + "$");
const hex16 = (bytes: Uint8Array) => toHex(sha256(bytes)).slice(0, 16);
const freezeDeep = <T>(o: T): T => { if (o && typeof o === "object") { for (const v of Object.values(o)) freezeDeep(v); Object.freeze(o); } return o; };
const strip = <T extends object>(o: T): T => Object.fromEntries(Object.entries(o).filter(([k, v]) => v !== undefined && k !== "at" && k !== "note")) as T;
/** Lengths on the 0.1 mm grid, points on 10 µm (no negative zero). */
export const q4 = (x: number) => { const v = Math.round(x * 1e4) / 1e4; return v === 0 ? 0 : v; };
export const q5 = (x: number) => { const v = Math.round(x * 1e5) / 1e5; return v === 0 ? 0 : v; };

/* ================================================================== 1. tiers */

/** Collision tiers, finest first (the order is part of the contract). */
export const TIERS = SCREEN_TIERS_ORDER;
export type TierPolicy = ScreenTierPolicy;
/** The tier policy is the renderer's: @keel-engine/lod SCREEN_TIERS (there is no collision-local default). */
export const TIER_POLICY: TierPolicy = SCREEN_TIERS;
const rank = (t: Tier) => TIERS.indexOf(t);
const isTier = (t: unknown): t is Tier => typeof t === "string" && (TIERS as readonly string[]).includes(t);

/** The renderer's LOD selector output for one object this frame. */
export interface LodSample {
  readonly object: string;
  /** Projected height in pixels of the object's reference height (a person: stature). */
  readonly screenPx: number;
  /** The render LOD level index the renderer chose (0 = finest), when it chose one. */
  readonly lod?: number;
}

/**
 * A pin: named recipe data that forces, floors or caps the tier. Never per-scene code.
 *   force: exactly this tier;  floor: at least this fine;  cap: at most this fine.
 * Scopes apply object, then pair, then action, then shot (a later scope overrides); within a scope force, floor, cap.
 */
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
  /** file:line of the declaration (not hashed). */
  readonly at?: string;
}
export interface TierContext {
  readonly action?: string;
  readonly shot?: string;
  readonly phase?: string;
  /** The pair's sides as "<layer>:<proxy>". */
  readonly pairA: string;
  readonly pairB: string;
}
export type ResolveTier = (lodA: LodSample, lodB: LodSample, ctx: TierContext) => { readonly tier: Tier; readonly pin?: string };

const SCOPE_ORDER = ["object", "pair", "action", "shot"] as const;
const MODE_ORDER = ["force", "floor", "cap"] as const;
const pinPair = (p: TierPin) => p.scope.kind === "pair" ? p.scope : p.scope.kind === "action" || p.scope.kind === "shot" ? p.scope.pair : undefined;
const sortedPair = (p: { a: string; b: string } | undefined) => p ? [p.a, p.b].sort().join("×") : "";
const scopeKey = (p: TierPin) => {
  const s = p.scope;
  return s.kind === "object" ? `object:${s.object}` : s.kind === "pair" ? `pair:${sortedPair(s)}` : s.kind === "action" ? `action:${s.action}|${sortedPair(s.pair)}` : `shot:${s.shot}|${sortedPair(s.pair)}`;
};
const overlap = (x?: readonly string[], y?: readonly string[]) => !x || !y || x.some(p => y.includes(p));

/** Validate pins: unique ids, known tiers / modes, phase names; two pins on one target that disagree are an error. */
export function validatePins(pins: readonly TierPin[], where = callerLine(/\/contact\/collision\.ts:/)): readonly TierPin[] {
  const ids = new Set<string>();
  for (const p of pins) {
    const at = p.at ?? where;
    if (!p.id || ids.has(p.id)) bad(`tier pin "${p.id}" is ${p.id ? "declared twice" : "unnamed"} (at ${at})`);
    ids.add(p.id);
    if (!isTier(p.tier)) bad(`tier pin ${p.id}: tier "${p.tier}" is not one of ${TIERS.join(", ")} (at ${at})`);
    if (!(MODE_ORDER as readonly string[]).includes(p.mode)) bad(`tier pin ${p.id}: mode "${p.mode}" is not force, floor or cap (at ${at})`);
    if (!(SCOPE_ORDER as readonly string[]).includes(p.scope.kind)) bad(`tier pin ${p.id}: scope "${(p.scope as { kind: string }).kind}" is not object, pair, action or shot (at ${at})`);
    if (p.during && (!p.during.length || p.during.some(x => !/^[a-z][a-z0-9-]*$/.test(x)))) bad(`tier pin ${p.id}: during must list phase names (at ${at})`);
    if (!p.reason) bad(`tier pin ${p.id}: a pin needs a reason (at ${at})`);
  }
  for (let i = 0; i < pins.length; i++) for (let j = i + 1; j < pins.length; j++) {
    const x = pins[i]!, y = pins[j]!;
    if (scopeKey(x) === scopeKey(y) && overlap(x.during, y.during) && (x.mode !== y.mode || x.tier !== y.tier))
      bad(`tier pins ${x.id} (${x.mode} ${x.tier}, at ${x.at ?? where}) and ${y.id} (${y.mode} ${y.tier}, at ${y.at ?? where}) disagree on ${scopeKey(x)}`);
  }
  return freezeDeep(pins.map(p => ({ ...p })));
}

const applyPin = (t: Tier, p: TierPin): Tier =>
  p.mode === "force" ? p.tier : p.mode === "floor" ? (rank(t) > rank(p.tier) ? p.tier : t) : (rank(t) < rank(p.tier) ? p.tier : t);
const sidePairMatches = (sel: { a: string; b: string }, A: string, B: string) =>
  (globRe(sel.a).test(A) && globRe(sel.b).test(B)) || (globRe(sel.a).test(B) && globRe(sel.b).test(A));

/** The object's tier: the renderer's tier for its size and LOD, then its object pins. */
export function objectTier(sample: LodSample, pins: readonly TierPin[] = [], phase?: string, policy: TierPolicy = TIER_POLICY): { tier: Tier; pin?: string } {
  let tier = screenTierOf(sample.screenPx, sample.lod, policy), pin: string | undefined;
  for (const mode of MODE_ORDER) for (const p of pins) {
    if (p.scope.kind !== "object" || p.mode !== mode || !globRe(p.scope.object).test(sample.object)) continue;
    if (p.during && (phase === undefined || !p.during.includes(phase))) continue;
    tier = applyPin(tier, p); pin = p.id;
  }
  return pin === undefined ? { tier } : { tier, pin };
}

/** The tier resolver: a pure function of (LOD samples, pins, context). */
export function resolveTier(pins: readonly TierPin[] = [], policy: TierPolicy = TIER_POLICY): ResolveTier {
  const ok = validatePins(pins);
  return (lodA, lodB, ctx) => {
    const ta = objectTier(lodA, ok, ctx.phase, policy), tb = objectTier(lodB, ok, ctx.phase, policy);
    let tier = coarserTier(ta.tier, tb.tier);
    let pin = rank(ta.tier) >= rank(tb.tier) ? ta.pin : tb.pin;
    for (const scope of SCOPE_ORDER.slice(1)) for (const mode of MODE_ORDER) for (const p of ok) {
      if (p.scope.kind !== scope || p.mode !== mode) continue;
      if (p.during && (ctx.phase === undefined || !p.during.includes(ctx.phase))) continue;
      if (p.scope.kind === "action" && p.scope.action !== ctx.action) continue;
      if (p.scope.kind === "shot" && p.scope.shot !== ctx.shot) continue;
      const pair = pinPair(p);
      if (pair && !sidePairMatches(pair, ctx.pairA, ctx.pairB)) continue;
      tier = applyPin(tier, p); pin = p.id;
    }
    return pin === undefined ? { tier } : { tier, pin };
  };
}

/**
 * The tiers the gate runs a take at: every tier any of its shots reaches (each shot's per-object samples, with object
 * pins), always hero; with no shot data (inspect takes) all three.
 */
export function tiersToRun(shots: readonly (readonly LodSample[])[] | undefined, pins: readonly TierPin[] = [], policy: TierPolicy = TIER_POLICY): readonly Tier[] {
  if (!shots) return TIERS;
  const got = new Set<Tier>(["hero"]);
  for (const shot of shots) for (const s of shot) got.add(objectTier(s, pins, undefined, policy).tier);
  return TIERS.filter(t => got.has(t));
}

/* ================================================================== 2. proxies (a chain per object type) */

export type ProxyShape =
  | { readonly kind: "sphere"; readonly bone: string; readonly center: V3; readonly radius: number }
  | { readonly kind: "capsule"; readonly a: { readonly bone: string; readonly at: V3 }; readonly b: { readonly bone: string; readonly at: V3 }; readonly radius: number }
  | { readonly kind: "box"; readonly bone: string; readonly center: V3; readonly half: V3; readonly round?: number }
  /** A surface SDF part: the evaluated mesh region (hero), sampled by the checker's narrow phase (partOverlap). */
  | { readonly kind: "sdf"; readonly region: string; readonly bones: readonly string[] }
  /** A ground footprint (far tier): convex polygon in the object's frame, at its sole height. */
  | { readonly kind: "footprint"; readonly bone: string; readonly polygon: readonly (readonly [number, number])[] }
  /** A boundary layer (static objects: seats, shells, counters): the type's boundary set layer of that id. */
  | { readonly kind: "layer"; readonly layer: string };

export interface CollisionProxy {
  /** Unique within the object type and tier. */
  readonly id: string;
  readonly layer: LayerId;
  readonly class: ClassId;
  readonly shape: ProxyShape;
  /** Coarser tiers: the hero proxies this one stands for. Hero proxies cover themselves. */
  readonly covers?: readonly string[];
  /** Proxies of one rigid body (per object) never pair. */
  readonly rigidGroup?: string;
  /** A worn surface (strands on layered clothing): its garment stack layer and the body regions it covers. Body
   *  capsules under clothes are layer "skin". A strand pairs only with the pair layer at a region (garmentPairLayer). */
  readonly garment?: ProxyGarment;
}
export interface ProxyGarment {
  /** A layer of the chain's stack (layers.ts GARMENT_LAYERS by default: skin < base < mid < outer < accessory). */
  readonly layer: string;
  /** Body regions (TUCK_REGION names: collar, shoulder.l, shoulder.r, upper-back, chest, upper-arm.l, upper-arm.r). */
  readonly regions: readonly string[];
}
/** A body region name: lowercase words with dashes, an optional side suffix ".l" / ".r". */
export const TUCK_REGION = /^[a-z][a-z0-9-]*(\.[lr])?$/;
export interface ProxyChain {
  readonly hero: readonly CollisionProxy[];
  readonly mid: readonly CollisionProxy[];
  readonly far: readonly CollisionProxy[];
  /** Hero proxies with no coarser stand-in, and why. */
  readonly dropped?: Readonly<Record<string, string>>;
  /** The garment stack its worn proxies use, lowest first (default GARMENT_LAYERS). */
  readonly stack?: readonly string[];
}

/** The bones a proxy hangs on (none for boundary layers). */
export function bonesOf(shape: ProxyShape): readonly string[] {
  switch (shape.kind) {
    case "sphere": case "box": case "footprint": return [shape.bone];
    case "capsule": return shape.a.bone === shape.b.bone ? [shape.a.bone] : [shape.a.bone, shape.b.bone];
    case "sdf": return shape.bones;
    case "layer": return [];
  }
}
/** Two proxies of one object that share a bone meet at a joint: the rig's business, never a contact pair. */
export const sharesBone = (x: ProxyShape, y: ProxyShape) => { const b = bonesOf(x); return bonesOf(y).some(v => b.includes(v)); };

/** The hero proxies a proxy stands for at its tier (sorted). */
export const coversOf = (p: CollisionProxy, tier: Tier): readonly string[] => tier === "hero" ? [p.id] : [...(p.covers ?? [p.id])].sort();

/**
 * The shipping rule: ids unique per tier, classes in the table, covers name hero proxies, and every hero proxy is
 * covered at every coarser tier or listed in `dropped` with a reason.
 */
export function validateProxyChain(chain: ProxyChain, table?: FrozenClassTable, where = "proxy chain"): ProxyChain {
  const hero = new Set(chain.hero.map(p => p.id));
  for (const t of TIERS) {
    const ids = new Set<string>();
    for (const p of chain[t]) {
      if (ids.has(p.id)) bad(`${where}: ${t} proxy "${p.id}" is declared twice`);
      ids.add(p.id);
      if (table && !table.has(p.class)) bad(`${where}: ${t} proxy "${p.id}" class "${p.class}" is not in ${table.id}@${table.version}`);
      if (t !== "hero") for (const c of coversOf(p, t)) if (!hero.has(c)) bad(`${where}: ${t} proxy "${p.id}" covers "${c}", which is no hero proxy`);
    }
  }
  const stack = chainStack(chain, where);
  for (const t of TIERS) for (const p of chain[t]) if (p.garment) {
    const g = p.garment;
    if (!Object.hasOwn(stack.order, g.layer)) bad(`${where}: ${t} proxy "${p.id}" garment layer "${g.layer}" is not in its stack (${stack.names.join(" < ")})`);
    if (!g.regions.length || g.regions.some(r => !TUCK_REGION.test(r)) || new Set(g.regions).size !== g.regions.length) bad(`${where}: ${t} proxy "${p.id}" garment regions ${JSON.stringify(g.regions)} must list distinct region names`);
    if (table?.has(p.class) && table.cls(p.class).kind === "strand") bad(`${where}: ${t} proxy "${p.id}" is a strand: strands are not worn layers`);
  }
  const dropped = chain.dropped ?? {};
  for (const [id, why] of Object.entries(dropped)) { if (!hero.has(id)) bad(`${where}: dropped "${id}" is no hero proxy`); if (!why) bad(`${where}: dropped "${id}" needs a reason`); }
  for (const t of ["mid", "far"] as const) {
    const covered = new Set(chain[t].flatMap(p => coversOf(p, t)));
    const missing = [...hero].filter(id => !covered.has(id) && !(id in dropped)).sort();
    if (missing.length) bad(`${where}: hero proxies ${missing.join(", ")} have no ${t} stand-in: cover them or list them in dropped with a reason`);
  }
  return chain;
}

/** A chain's garment stack (its own, or GARMENT_LAYERS). */
export function chainStack(chain: ProxyChain, where = "proxy chain"): LayerStack {
  try { return chain.stack ? layerStack(chain.stack) : DEFAULT_GARMENT_STACK; } catch (e) { return bad(`${where}: stack: ${(e as Error).message}`); }
}
const DEFAULT_GARMENT_STACK = layerStack(GARMENT_LAYERS);
const shapeRecord = (s: ProxyShape) => strip({ ...s }) as never;
const proxyRecord = (p: CollisionProxy) => strip({ id: p.id, layer: p.layer, class: p.class, shape: shapeRecord(p.shape), covers: p.covers ? [...p.covers] : undefined, rigidGroup: p.rigidGroup, garment: p.garment ? { layer: p.garment.layer, regions: [...p.garment.regions] } : undefined });
/** The chain's codec record (keel/collision-proxies). */
export const proxyChainRecord = (c: ProxyChain) => strip({ hero: c.hero.map(proxyRecord), mid: c.mid.map(proxyRecord), far: c.far.map(proxyRecord), dropped: c.dropped ? { ...c.dropped } : undefined, stack: c.stack ? [...c.stack] : undefined });
/** The oldest proxy-chain layout that holds the chain (a chain with no garment keeps its @1 bytes and Hs / Hc). */
export function proxyChainLayout(c: ProxyChain): (typeof PROXY_CHAIN_LAYOUTS)[number] {
  const worn = c.stack !== undefined || TIERS.some(t => c[t].some(p => p.garment !== undefined));
  return PROXY_CHAIN_LAYOUTS[worn ? 1 : 0];
}
/** The chain's canonical bytes (codec keel/collision-proxies, in the oldest layout that holds it). */
export const encodeProxyChain = (c: ProxyChain): Uint8Array => encode(proxyChainLayout(c).schema as (typeof PROXY_CHAIN_LAYOUTS)[1]["schema"], proxyChainRecord(c) as never);
/** sha256 of the chain's codec bytes, 16 hex. */
export const proxyChainHash = (c: ProxyChain) => hex16(encodeProxyChain(c));

/**
 * Today's flat body proxies (capsules from joint to joint, ContactType.proxies) as a chain: they are the mid tier, and
 * stand in at hero and far until a type authors those (each covers itself).
 */
export function proxyChainFromSpecs(proxies: readonly { readonly id: string; readonly from: string; readonly to: string; readonly radius: number; readonly class: ClassId }[], layer: LayerId): ProxyChain {
  const tier = (): CollisionProxy[] => proxies.map(p => ({ id: p.id, layer, class: p.class, shape: { kind: "capsule", a: { bone: p.from, at: [0, 0, 0] }, b: { bone: p.to, at: [0, 0, 0] }, radius: p.radius } }));
  return freezeDeep({ hero: tier(), mid: tier(), far: tier() });
}

/* ================================================================== 3. overrides (named, capped, logged) */

export interface ContactOverride {
  readonly id: string;
  readonly scope: { readonly kind: "type"; readonly type: string } | { readonly kind: "combo"; readonly types: readonly [string, string] };
  /** Each side: "<layer>:<proxy glob>" (a proxy), "<layer glob>" with a "/" (a layer), else a class glob. */
  readonly a: string; readonly b: string;
  /** A law patch: any law field incl. behaviour and tierTolerance (mid / far); capped exactly like table rows. */
  readonly law: LawPatch;
  readonly during?: readonly string[];
  readonly reason: string;
  readonly at?: string;
}

/** Validate overrides: unique ids, a reason, phase names, a known behaviour, a hold within 0.5 s, red only stricter. */
export function validateOverrides(overrides: readonly ContactOverride[], where = callerLine(/\/contact\/collision\.ts:/)): readonly ContactOverride[] {
  const ids = new Set<string>();
  for (const o of overrides) {
    const at = o.at ?? where;
    if (!o.id || ids.has(o.id)) bad(`override "${o.id}" is ${o.id ? "declared twice" : "unnamed"} (at ${at})`);
    ids.add(o.id);
    if (!o.reason) bad(`override ${o.id}: an override needs a reason (at ${at})`);
    if (o.during && (!o.during.length || o.during.some(x => !/^[a-z][a-z0-9-]*$/.test(x)))) bad(`override ${o.id}: during must list phase names (at ${at})`);
    if (o.law.behaviour !== undefined && !PAIR_BEHAVIOURS.includes(o.law.behaviour)) bad(`override ${o.id}: behaviour "${o.law.behaviour}" is not one of ${PAIR_BEHAVIOURS.join(", ")} (at ${at})`);
    if (o.law.hold !== undefined && !(o.law.hold >= 0 && o.law.hold <= MAX_HOLD + 1e-9)) bad(`override ${o.id}: hold ${o.law.hold} s is outside 0..${MAX_HOLD} s (at ${at})`);
    if (o.law.red && (o.law.red.depth > RED_DEPTH || o.law.red.sustainFrames > RED_SUSTAIN)) bad(`override ${o.id}: red is looser than ${RED_DEPTH * 100} cm / ${RED_SUSTAIN} frames (at ${at})`);
  }
  return freezeDeep(overrides.map(o => ({ ...o })));
}

/** Does an override side select a proxy? */
export function sideSelects(sel: string, side: { readonly layer: LayerId; readonly proxy: string; readonly class: ClassId }): boolean {
  if (sel.includes(":")) return globRe(sel).test(`${side.layer}:${side.proxy}`);
  if (sel.includes("/")) return globRe(sel).test(side.layer);
  return matches(sel, side.class);
}

/** Apply an override's patch to a resolved law, capped exactly like a table row (throws with the override's file:line). */
export function applyOverride(table: FrozenClassTable, law: ResolvedLaw, o: ContactOverride, phase?: string): ResolvedLaw {
  const A = table.cls(law.a), B = table.cls(law.b), eps = 1e-9, at = o.at ?? "unknown";
  const { tierTolerance: tierPatch, ...patch } = o.law;
  const m = { ...law, ...patch } as ResolvedLaw & { tierTolerance: TierTolerance };
  const transient = phase !== undefined && o.during !== undefined;
  const skinCompress = table.has("skin") ? table.cls("skin").compress : 0;
  const capA = transient ? transientCap(A, B, skinCompress) : allowanceCap(A, B), capT = transient ? capA + .006 : toleranceCap(A, B);
  if (m.allowance > capA + eps) bad(`override ${o.id}: ${law.a}×${law.b} allowance ${(m.allowance * 1000).toFixed(1)} mm is past the ${A.kind}×${B.kind} cap ${(capA * 1000).toFixed(1)} mm: an override may not hide a defect (at ${at})`);
  if (m.tolerance > capT + eps) bad(`override ${o.id}: ${law.a}×${law.b} tolerance ${(m.tolerance * 1000).toFixed(1)} mm is past the ${A.kind}×${B.kind} cap ${(capT * 1000).toFixed(1)} mm (at ${at})`);
  // A tier value the table derived is derived again from the override's tolerance; one a row set is kept (never tighter
  // than the new tolerance).
  const rowTier = law.from.tierTolerance !== undefined && law.from.tierTolerance.layer !== "derived";
  const mid = tierPatch?.mid ?? Math.max(m.tolerance, rowTier ? law.tierTolerance.mid : pixelFloor("mid"));
  const far = tierPatch?.far ?? Math.max(mid, m.tolerance, rowTier ? law.tierTolerance.far : pixelFloor("far"));
  for (const [t, v] of [["mid", mid], ["far", far]] as const) {
    const cap = Math.max(capT, m.tolerance, pixelFloor(t));
    if (v < m.tolerance - eps || v > cap + eps) bad(`override ${o.id}: ${law.a}×${law.b} tierTolerance.${t} ${(v * 1000).toFixed(1)} mm is outside ${(m.tolerance * 1000).toFixed(1)}..${(cap * 1000).toFixed(1)} mm (at ${at})`);
  }
  if (far < mid - eps) bad(`override ${o.id}: tierTolerance far is tighter than mid (at ${at})`);
  // A field the override sets is the override's (named, reasoned) value, no longer the row's unverified one.
  const unverified = law.unverified.filter(f => !(f in patch) && !(f === "tierTolerance" && tierPatch));
  return freezeDeep({ ...m, tierTolerance: { hero: m.tolerance, mid, far }, name: `override ${o.id}`, unverified });
}

/* ================================================================== 4. obligations (actions declare expected contacts) */

/** "<layer>:<proxy glob>" or "<layer>@<anchor>" (a typed anchor: "redline/seat@sit.support"). */
export type ProxySelector = string;

export interface ContactObligation {
  readonly id: string;
  readonly a: ProxySelector;
  readonly b: ProxySelector;
  /** Allowed signed gap, m (negative = compression); absent bounds come from the pair law (obligationGap). */
  readonly gap?: readonly [number | null, number | null];
  /** When it binds: action-local ticks (120 Hz, inclusive), or phases of the action. */
  readonly span: { readonly ticks: readonly [number, number] } | { readonly during: readonly string[] };
  /** Grace before a missed contact is an event, s (at most 0.25). Default 0. */
  readonly settle?: number;
  /** The tiers it binds at (default: obligationTiers). */
  readonly tiers?: readonly Tier[];
  /** The unverified class fields its gap bound was computed from (the sit solve's sink read skin.glute halfPressure
   *  ...): the checker copies them onto the event as `unverifiedClass`, so the verdict is amber, never silent. */
  readonly gapSource?: readonly ClassFieldRef[];
  readonly at?: string;
}
/** A class value field (SurfaceClass.unverified names it): { class: "skin.glute", field: "halfPressure" }. */
export interface ClassFieldRef { readonly class: ClassId; readonly field: string }
/** Class field refs in canonical order (class, then field), distinct; throws on an empty or repeated list. */
export function classFieldRefs(refs: readonly ClassFieldRef[], where: string): readonly ClassFieldRef[] {
  const keys = refs.map(r => `${r.class}\u0000${r.field}`);
  if (!refs.length || new Set(keys).size !== keys.length || refs.some(r => !r.class || !r.field)) bad(`${where}: ${JSON.stringify(refs)} must list distinct { class, field } refs`);
  return refs.map(r => ({ class: r.class, field: r.field })).sort((x, y) => cmp(x.class, y.class) || cmp(x.field, y.field));
}
export interface ActionContract {
  readonly id: string;
  readonly at: string;
  readonly obligations: readonly ContactObligation[];
  readonly pins?: readonly TierPin[];
  /** Tucks honoured only while the action is active (a hand tucking hair into a collar, a jacket put on over it). */
  readonly tucks?: readonly ContactTuck[];
}

/**
 * A tuck (strands on layered clothing, SYSTEM.md §9): the strands a selector picks lie UNDER a garment stack layer,
 * at the regions listed (all regions where that layer is worn when none), so they pair with the highest layer below
 * it there instead of the outermost. The recipe's `hair.tuck` (parseTuck) is a world tuck, always active and hashed in
 * Hc; an action's tucks bind only while it is active. A tuck is a named state, never a collision accident.
 */
export interface ContactTuck {
  /** "hair.tuck" for the recipe field. */
  readonly id: string;
  /** "<layer>:<proxy glob>": the strand proxies it moves ("her/hair:*"). */
  readonly strands: ProxySelector;
  /** A garment stack layer name ("outer": the strands go under the outer layer, onto the next one present). */
  readonly under: string;
  readonly regions?: readonly string[];
  readonly at?: string;
}
const TUCK_STRANDS = /^[a-z0-9][a-z0-9/._-]*:[A-Za-z0-9*._-]+$/;
/** Validate tucks: unique ids, a "<layer>:<glob>" strand selector, a layer name, region names. */
export function validateTucks(tucks: readonly ContactTuck[], where = callerLine(/\/contact\/collision\.ts:/)): readonly ContactTuck[] {
  const ids = new Set<string>();
  for (const t of tucks) {
    const at = t.at ?? where;
    if (!t.id || ids.has(t.id)) bad(`tuck "${t.id}" is ${t.id ? "declared twice" : "unnamed"} (at ${at})`);
    ids.add(t.id);
    if (!TUCK_STRANDS.test(t.strands)) bad(`tuck ${t.id}: strands "${t.strands}" is not "<layer>:<proxy glob>" (at ${at})`);
    if (!LAYER_NAME.test(t.under) || t.under === "skin") bad(`tuck ${t.id}: under "${t.under}" is not a garment layer name (nothing lies under the skin) (at ${at})`);
    if (t.regions && (!t.regions.length || t.regions.some(r => !TUCK_REGION.test(r)) || new Set(t.regions).size !== t.regions.length)) bad(`tuck ${t.id}: regions ${JSON.stringify(t.regions)} must list distinct region names (at ${at})`);
  }
  return freezeDeep(tucks.map(t => ({ ...t, ...(t.regions ? { regions: [...t.regions] } : {}) })));
}
/**
 * The recipe field `hair.tuck` as tucks: "none" (the hair lies over the outermost layer everywhere), or clauses
 * "under:<layer>[@<region>[+<region>...]]" joined by ",". One clause is id `id`; several are `id#1`, `id#2` ...
 *   "under:outer"                       inside an open jacket / cardigan, over the shirt
 *   "under:outer@collar"                tucked into the back collar
 *   "under:outer@shoulder.l+upper-arm.l" one side inside the jacket
 */
export function parseTuck(value: string, o: { readonly strands: ProxySelector; readonly id?: string; readonly at?: string }): readonly ContactTuck[] {
  const id = o.id ?? "hair.tuck";
  if (value === "none") return [];
  const clauses = value.split(",");
  const out = clauses.map((c, i): ContactTuck => {
    const m = /^under:([a-z][a-z0-9-]{0,31})(?:@([a-z0-9.+-]+))?$/.exec(c);
    if (!m) bad(`${id}: "${c}" is not "none" or "under:<layer>[@<region>[+<region>...]]"${o.at ? ` (at ${o.at})` : ""}`);
    return { id: clauses.length > 1 ? `${id}#${i + 1}` : id, strands: o.strands, under: m![1]!, ...(m![2] ? { regions: m![2].split("+") } : {}), ...(o.at ? { at: o.at } : {}) };
  });
  return validateTucks(out, o.at);
}
/** A tuck's identity for caches and Hc (file:line never). */
const tuckRecord = (t: ContactTuck) => strip({ id: t.id, strands: t.strands, under: t.under, regions: t.regions ? [...t.regions] : undefined });
export interface ObligationHooks {
  begin(action: ActionContract, tick: number): void;
  end(actionId: string, tick: number): void;
}
export const TICK_HZ = 120;
export const MAX_SETTLE = .25;

const HAND = /(^|[:@.])(hand|palm|finger|thumb)/;
const FEET = /(^|[:@.])(heel|foot|feet|sole|toe)/;
/** Default tiers: hand contacts hero + mid; feet on the floor every tier; everything else hero only. */
export function obligationTiers(o: ContactObligation): readonly Tier[] {
  if (o.tiers) return TIERS.filter(t => o.tiers!.includes(t));
  if (FEET.test(o.a) || FEET.test(o.b)) return TIERS;
  if (HAND.test(o.a) || HAND.test(o.b)) return ["hero", "mid"];
  return ["hero"];
}
/** The obligation's gap bounds under the pair's law: max = law.touch, min = -law.allowance where it gives none. */
export function obligationGap(o: ContactObligation, law: Pick<ResolvedLaw, "allowance" | "touch">): readonly [number, number] {
  return [o.gap?.[0] ?? -law.allowance, o.gap?.[1] ?? law.touch];
}

const SELECTOR = /^[a-z0-9][a-z0-9/._-]*(:[A-Za-z0-9*._-]+|@[A-Za-z0-9._-]+)$/;
/** Declare an action's contract: validated and frozen (its declaration's file:line is the action's `at`). */
export function defineAction(c: Omit<ActionContract, "at"> & { readonly at?: string }, at = callerLine(/\/contact\/collision\.ts:/)): ActionContract {
  const where = c.at ?? at;
  if (!c.id) bad(`an action contract needs an id (at ${where})`);
  const ids = new Set<string>();
  for (const o of c.obligations) {
    const w = `action ${c.id} obligation ${o.id} (at ${o.at ?? where})`;
    if (!o.id || ids.has(o.id)) bad(`${w}: ${o.id ? "declared twice" : "unnamed"}`);
    ids.add(o.id);
    for (const s of [o.a, o.b]) if (!SELECTOR.test(s)) bad(`${w}: selector "${s}" is not "<layer>:<proxy glob>" or "<layer>@<anchor>"`);
    if (o.gap) { const [lo, hi] = o.gap; if (lo !== null && hi !== null && lo > hi) bad(`${w}: gap [${lo}, ${hi}] has min above max`); }
    if (o.settle !== undefined && !(o.settle >= 0 && o.settle <= MAX_SETTLE)) bad(`${w}: settle ${o.settle} s is outside 0..${MAX_SETTLE} s`);
    if ("ticks" in o.span) { const [t0, t1] = o.span.ticks; if (!(Number.isInteger(t0) && Number.isInteger(t1) && t0 >= 0 && t1 >= t0)) bad(`${w}: span ticks [${t0}, ${t1}] must be whole, from 0, in order`); }
    else if (!o.span.during.length || o.span.during.some(p => !/^[a-z][a-z0-9-]*$/.test(p))) bad(`${w}: span.during must list phase names`);
    if (o.tiers && (!o.tiers.length || o.tiers.some(t => !isTier(t)))) bad(`${w}: tiers must list ${TIERS.join(", ")}`);
    if (o.gapSource) classFieldRefs(o.gapSource, `${w}: gapSource`);
  }
  const pins = validatePins(c.pins ?? [], where);
  for (const p of pins) if (p.scope.kind === "action" && p.scope.action !== c.id) bad(`action ${c.id}: pin ${p.id} is scoped to action ${p.scope.action}`);
  const tucks = validateTucks((c.tucks ?? []).map(t => ({ ...t, at: t.at ?? where })), where);
  return freezeDeep({ id: c.id, at: where, obligations: c.obligations.map(o => ({ ...o, at: o.at ?? where })), ...(pins.length ? { pins } : {}), ...(tucks.length ? { tucks } : {}) });
}

export interface ActiveObligation {
  readonly action: ActionContract;
  readonly obligation: ContactObligation;
  /** The action's begin tick; the obligation's span in take ticks. */
  readonly began: number;
  readonly from: number;
  readonly to: number;
}
/**
 * The obligation tracker: the action runtime (or, offline, the take's action timeline) calls begin / end; the resolver
 * and checker ask what binds at a tick. Hooks, not polling; the same ticks online and offline.
 */
export function createObligationTracker(): ObligationHooks & {
  active(tick: number, phase?: string): readonly ActiveObligation[];
  pins(tick: number): readonly TierPin[];
  /** The tucks of the actions active at a tick (pass them to world.pairs). */
  tucks(tick: number): readonly ContactTuck[];
  /** The action that owns a tick (the most recently begun active action), for an event's `action`. */
  owner(tick: number): { readonly id: string; readonly at: string } | null;
  readonly log: readonly { readonly tick: number; readonly kind: "begin" | "end"; readonly action: string }[];
} {
  const spans: { action: ActionContract; began: number; ended: number }[] = [];
  const log: { tick: number; kind: "begin" | "end"; action: string }[] = [];
  const open = (id: string) => spans.find(s => s.action.id === id && s.ended === Infinity);
  return {
    begin(action, tick) {
      if (!Number.isInteger(tick) || tick < 0) bad(`begin ${action.id}: tick ${tick} must be whole`);
      if (open(action.id)) bad(`begin ${action.id} at ${tick}: already active since ${open(action.id)!.began}`);
      spans.push({ action, began: tick, ended: Infinity }); log.push({ tick, kind: "begin", action: action.id });
    },
    end(id, tick) {
      const s = open(id) ?? bad(`end ${id} at ${tick}: not active`);
      if (tick < s.began) bad(`end ${id} at ${tick}: before its begin ${s.began}`);
      s.ended = tick; log.push({ tick, kind: "end", action: id });
    },
    active(tick, phase) {
      const out: ActiveObligation[] = [];
      for (const s of spans) {
        if (tick < s.began || tick > s.ended) continue;
        for (const o of s.action.obligations) {
          if ("ticks" in o.span) { const from = s.began + o.span.ticks[0], to = Math.min(s.ended, s.began + o.span.ticks[1]); if (tick >= from && tick <= to) out.push({ action: s.action, obligation: o, began: s.began, from, to }); }
          else if (phase !== undefined && o.span.during.includes(phase)) out.push({ action: s.action, obligation: o, began: s.began, from: s.began, to: s.ended });
        }
      }
      return out;
    },
    pins(tick) { return spans.filter(s => tick >= s.began && tick <= s.ended).flatMap(s => s.action.pins ?? []); },
    tucks(tick) { return spans.filter(s => tick >= s.began && tick <= s.ended).flatMap(s => s.action.tucks ?? []); },
    owner(tick) {
      let best: { action: ActionContract; began: number } | undefined;
      for (const s of spans) if (tick >= s.began && tick <= s.ended && (!best || s.began >= best.began)) best = s;
      return best ? { id: best.action.id, at: best.action.at } : null;
    },
    get log() { return log; },
  };
}

/* ================================================================== 5. events and the report (deterministic bytes) */

/**
 * Event kinds. `awaiting-dent` (amber; manager ruling 2026-12-05): a soft pair's depth past the law's allowance but within
 * the sit solve's solved sink (the obligation's gap lower bound), before the cushion dent is live. Deeper is red.
 */
export type EventKind = "tunnel" | "penetration" | "over-compression" | "awaiting-dent" | "missed-contact";
/** Canonical order of kinds (for sorting). */
export const EVENT_KIND_ORDER: readonly EventKind[] = ["tunnel", "penetration", "over-compression", "awaiting-dent", "missed-contact"];

export interface EventSide {
  readonly object: string;
  readonly layer: LayerId;
  readonly proxy: string;
  /** The hero proxies it stands for (sorted); [proxy] at hero. */
  readonly covers: readonly string[];
  readonly class: ClassId;
}
export type CollisionRule =
  | { readonly kind: "table"; readonly table: string; readonly row: string; readonly at: string }
  | { readonly kind: "override"; readonly id: string; readonly at: string }
  | { readonly kind: "obligation"; readonly id: string; readonly at: string };
/** One event. FIELD ORDER IS THE SERIALISATION ORDER (codec COLLISION_EVENT). */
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
  readonly rule: CollisionRule;
  /** One event per cause (ruling 2026-12-05): the secondary rule the same depth breaks (the pair's table / override
   *  rule under an obligation's event). Report layout @3. */
  readonly also?: CollisionRule;
  /** Unverified-source ruling (2026-12-05): the law fields this event's verdict reads that the table flags unverified
   *  (ResolvedLaw.unverified). An event carrying it is amber wherever shown, whatever its kind; the list is the source
   *  note. Sorted in LAW_FIELDS order, never empty. Report layout @4. */
  readonly unverified?: readonly LawField[];
  /** The unverified CLASS fields behind the event's bound (its obligation's gapSource). Amber like `unverified`;
   *  sorted by class then field, never empty. Report layout @5. */
  readonly unverifiedClass?: readonly ClassFieldRef[];
  readonly action: { readonly id: string; readonly at: string } | null;
  readonly sweep?: { readonly from: number; readonly to: number; readonly toi: number };
}
export interface CollisionReport {
  /** @1 unless an event needs a later layout (@2: awaiting-dent; @3: also; @4: unverified; @5: unverifiedClass); old reports keep their bytes. */
  readonly schema: "keel/collision-report@1" | "keel/collision-report@2" | "keel/collision-report@3" | "keel/collision-report@4" | "keel/collision-report@5";
  readonly contactHash: string;
  readonly take: string;
  readonly hz: 120;
  readonly tiersRun: readonly Tier[];
  readonly events: readonly CollisionEvent[];
  /** sha256 of the codec bytes of everything above, 16 hex. */
  readonly hash: string;
}

const sideKey = (s: EventSide) => `${s.layer}\u0000${s.proxy}`;
const cmp = (x: string | number, y: string | number) => x < y ? -1 : x > y ? 1 : 0;
const ruleId = (r: CollisionRule) => r.kind === "table" ? `${r.table} ${r.row}` : r.id;
/** The report's event order: tier, first tick, kind, a.layer, a.proxy, b.layer, b.proxy, rule id. */
export function compareEvents(x: CollisionEvent, y: CollisionEvent): number {
  return cmp(rank(x.tier), rank(y.tier)) || cmp(x.ticks[0], y.ticks[0]) || cmp(EVENT_KIND_ORDER.indexOf(x.kind), EVENT_KIND_ORDER.indexOf(y.kind))
    || cmp(x.a.layer, y.a.layer) || cmp(x.a.proxy, y.a.proxy) || cmp(x.b.layer, y.b.layer) || cmp(x.b.proxy, y.b.proxy) || cmp(ruleId(x.rule), ruleId(y.rule));
}

/** An event in canonical form: sides ordered (a < b by layer, proxy), covers sorted, lengths and points on the grid, keys in schema order. */
export function canonicalEvent(e: CollisionEvent): CollisionEvent {
  const side = (s: EventSide): EventSide => ({ object: s.object, layer: s.layer, proxy: s.proxy, covers: [...s.covers].sort(), class: s.class });
  const [a, b] = sideKey(e.a) <= sideKey(e.b) ? [e.a, e.b] : [e.b, e.a];
  if (!(Number.isInteger(e.ticks[0]) && Number.isInteger(e.ticks[1]) && e.ticks[0] >= 0 && e.ticks[1] >= e.ticks[0])) bad(`event ticks [${e.ticks}] must be whole, from 0, in order`);
  const ruleOf = (r: CollisionRule): CollisionRule => r.kind === "table" ? { kind: "table", table: r.table, row: r.row, at: r.at } : { kind: r.kind, id: r.id, at: r.at };
  const rule = ruleOf(e.rule);
  if (e.unverified !== undefined && (!e.unverified.length || e.unverified.some(f => !LAW_FIELDS.includes(f)) || new Set(e.unverified).size !== e.unverified.length))
    bad(`event unverified ${JSON.stringify(e.unverified)} must list distinct law fields (${LAW_FIELDS.join(", ")})`);
  const unverified = e.unverified ? LAW_FIELDS.filter(f => e.unverified!.includes(f)) : undefined;
  return {
    kind: e.kind, tier: e.tier, ...(e.pin !== undefined ? { pin: e.pin } : {}),
    a: side(a), b: side(b), ticks: [e.ticks[0], e.ticks[1]],
    worst: { tick: e.worst.tick, value: q4(e.worst.value), point: [q5(e.worst.point[0]), q5(e.worst.point[1]), q5(e.worst.point[2])] },
    limit: q4(e.limit), behaviour: e.behaviour, rule, ...(e.also ? { also: ruleOf(e.also) } : {}), ...(unverified ? { unverified } : {}),
    ...(e.unverifiedClass ? { unverifiedClass: classFieldRefs(e.unverifiedClass, "event unverifiedClass") } : {}),
    action: e.action ? { id: e.action.id, at: e.action.at } : null,
    ...(e.sweep ? { sweep: { from: e.sweep.from, to: e.sweep.to, toi: q4(e.sweep.toi) } } : {}),
  };
}

const reportRecord = (r: Pick<CollisionReport, "contactHash" | "take" | "hz" | "tiersRun" | "events">) =>
  ({ contactHash: r.contactHash, take: r.take, hz: r.hz, tiersRun: [...r.tiersRun], events: r.events.map(e => ({ ...e })) });

/** Build a report: events canonical and sorted, tiers in TIERS order, the hash over the codec bytes. */
export function collisionReport(o: { readonly contactHash: string; readonly take: string; readonly tiersRun: readonly Tier[]; readonly events: readonly CollisionEvent[] }): CollisionReport {
  for (const t of o.tiersRun) if (!isTier(t)) bad(`report ${o.take}: tier "${t}" is not one of ${TIERS.join(", ")}`);
  const tiersRun = TIERS.filter(t => o.tiersRun.includes(t));
  const events = o.events.map(canonicalEvent).sort(compareEvents);
  const body = { contactHash: o.contactHash, take: o.take, hz: TICK_HZ as 120, tiersRun, events };
  return freezeDeep({ schema: `keel/collision-report@${collisionReportLayout(body).version}` as CollisionReport["schema"], ...body, hash: hex16(encodeCollisionReport(body)) });
}
/** The oldest report layout that holds these events. */
export function collisionReportLayout(r: Pick<CollisionReport, "events">): (typeof COLLISION_REPORT_LAYOUTS)[number] {
  let i = COLLISION_REPORT_LAYOUTS.length - 1;
  const uses = (L: (typeof COLLISION_REPORT_LAYOUTS)[number]) => r.events.some(e =>
    (L.kinds as readonly string[]).includes(e.kind) || (L.fields as readonly string[]).some(f => (e as unknown as Record<string, unknown>)[f] !== undefined));
  while (i > 0 && !uses(COLLISION_REPORT_LAYOUTS[i]!)) i--;
  return COLLISION_REPORT_LAYOUTS[i]!;
}
/** The report's canonical bytes (codec keel/collision-report; the hash field is not part of them). */
export function encodeCollisionReport(r: Pick<CollisionReport, "contactHash" | "take" | "hz" | "tiersRun" | "events">): Uint8Array {
  return encode(collisionReportLayout(r).schema as (typeof COLLISION_REPORT_LAYOUTS)[4]["schema"], reportRecord(r) as never);
}
/** The report as JSON: the codec record with keys in schema order, then the hash. Byte-identical for equal reports. */
export function collisionReportJson(r: CollisionReport): string {
  return JSON.stringify({ schema: r.schema, contactHash: r.contactHash, take: r.take, hz: r.hz, tiersRun: r.tiersRun, events: r.events.map(canonicalEvent), hash: r.hash });
}

/* ================================================================== 6. the compiled world (one for resolver and checker) */

/** One object in the world: its id in the scene, its type's instance hash (Hs), and its proxy chain. */
export interface WorldObject {
  readonly object: string;
  readonly type: string;
  /** Hs (contact/types.ts ResolvedType.hash). */
  readonly hash: string;
  readonly collision: ProxyChain;
}
export interface CompiledLimits { readonly allowance: number; readonly tolerance: number; readonly touch: number; readonly hold: number }
export interface CompiledPair extends CompiledLimits {
  /** Sides ordered by (layer, proxy); proxy = index into world.proxies(object, tier). */
  readonly a: { readonly object: string; readonly proxy: number };
  readonly b: { readonly object: string; readonly proxy: number };
  readonly tier: Tier;
  readonly behaviour: Exclude<PairBehaviour, "ignore">;
  /** Phases whose limits differ from the static ones (phase rows, phased overrides). */
  readonly phased?: Readonly<Record<string, CompiledLimits>>;
  readonly rule: CollisionRule;
}
export interface ContactWorld {
  readonly table: { readonly id: string; readonly version: string; readonly hash: string };
  readonly objects: readonly WorldObject[];
  readonly overrides: readonly ContactOverride[];
  readonly pins: readonly TierPin[];
  readonly policy: TierPolicy;
  /** World tucks (the recipe's hair.tuck): always active. */
  readonly tucks: readonly ContactTuck[];
  /** Hc: a report and a runtime frame both carry it; a mismatch means they read different data. */
  readonly contactHash: string;
  /** An object's proxies at a tier (the indices CompiledPair uses). */
  proxies(object: string, tier: Tier): readonly CollisionProxy[];
  /** The flat pair list of these objects at a tier: compiled once per (object set, tier, active tucks), then cached.
   *  `tucks`: the active actions' tucks (tracker.tucks(tick)), on top of the world's. */
  pairs(objects: readonly string[], tier: Tier, tucks?: readonly ContactTuck[]): readonly CompiledPair[];
  /** The resolved law (table + overrides) for two proxies, in a phase: what a pair's limits came from. */
  law(a: { readonly object: string; readonly proxy: string }, b: { readonly object: string; readonly proxy: string }, tier: Tier, phase?: string): { readonly law: ResolvedLaw; readonly override?: string };
  /** An event side for a proxy at a tier. */
  side(object: string, tier: Tier, proxy: number): EventSide;
  /** The tier resolver over the world's pins (plus an action's pins). */
  tier: ResolveTier;
}

/** Hc: sha256 of the codec bytes of (table, every object's Hs and proxy-chain hash, overrides, pins, tier policy). */
export function contactWorldHash(o: { readonly table: FrozenClassTable; readonly objects: readonly WorldObject[]; readonly overrides: readonly ContactOverride[]; readonly pins: readonly TierPin[]; readonly policy: TierPolicy; readonly tucks?: readonly ContactTuck[] }): string {
  const law = (l: LawPatch) => strip({ ...l, ...(l.tierTolerance ? { tierTolerance: strip({ ...l.tierTolerance }) } : {}) });
  const rec = {
    table: `${o.table.id}@${o.table.version}`, tableHash: o.table.hash,
    objects: [...o.objects].sort((x, y) => cmp(x.object, y.object)).map(w => ({ object: w.object, hash: w.hash, proxies: proxyChainHash(w.collision) })),
    overrides: o.overrides.map(v => strip({ id: v.id, scope: v.scope.kind === "type" ? { kind: "type", type: v.scope.type } : { kind: "combo", types: [...v.scope.types] }, a: v.a, b: v.b, law: law(v.law), during: v.during ? [...v.during] : undefined, reason: v.reason })),
    pins: o.pins.map(p => strip({ id: p.id, mode: p.mode, tier: p.tier, scope: strip({ ...p.scope }), during: p.during ? [...p.during] : undefined, reason: p.reason })),
    // The collision's rows (codec keys as shipped: heroPx = contactHero, so Hc is unchanged).
    policy: { heroPx: o.policy.contactHero, midPx: o.policy.mid, farPx: o.policy.far, lodToTier: [...o.policy.lodToTier] },
    // @2: world tucks (a world without any keeps its @1 Hc).
    ...(o.tucks?.length ? { tucks: o.tucks.map(tuckRecord) } : {}),
  };
  const layout = CONTACT_WORLD_LAYOUTS[o.tucks?.length ? 1 : 0];
  return hex16(encode(layout.schema as (typeof CONTACT_WORLD_LAYOUTS)[1]["schema"], rec as never));
}

/**
 * Compile the world: validate every chain, override and pin, hash Hc. Pair lists are built on first use per (object
 * set, tier) and cached: never per frame. A pair is dropped when its law is `ignore`, when both sides share a rigid
 * group on one object, when they share a bone on one object (a joint: the rig's, not a contact), or when both are
 * static boundary layers.
 */
export function compileContactWorld(o: {
  readonly table: FrozenClassTable;
  readonly objects: readonly WorldObject[];
  readonly overrides?: readonly ContactOverride[];
  readonly pins?: readonly TierPin[];
  readonly policy?: TierPolicy;
  /** World tucks: the recipe's hair.tuck (parseTuck). */
  readonly tucks?: readonly ContactTuck[];
}, at = callerLine(/\/contact\/collision\.ts:/)): ContactWorld {
  const { table } = o, policy = o.policy ?? TIER_POLICY;
  const seen = new Set<string>();
  for (const w of o.objects) {
    if (seen.has(w.object)) bad(`contact world: object "${w.object}" is listed twice (at ${at})`);
    seen.add(w.object);
    validateProxyChain(w.collision, table, `object ${w.object} (${w.type})`);
  }
  const overrides = validateOverrides(o.overrides ?? [], at), pins = validatePins(o.pins ?? [], at), worldTucks = validateTucks(o.tucks ?? [], at);
  const objects = freezeDeep([...o.objects].sort((x, y) => cmp(x.object, y.object)));
  const byId = new Map(objects.map(w => [w.object, w]));
  const contactHash = contactWorldHash({ table, objects, overrides, pins, policy, tucks: worldTucks });
  const objectOf = (id: string) => byId.get(id) ?? bad(`contact world: no object "${id}"`);
  const proxiesOf = (id: string, tier: Tier) => objectOf(id).collision[tier];

  type Side = { object: WorldObject; proxy: CollisionProxy };
  const overrideFor = (x: Side, y: Side, phase: string | undefined): ContactOverride | undefined => {
    const hits: { o: ContactOverride; s: number }[] = [];
    for (const v of overrides) {
      if (v.during && (phase === undefined || !v.during.includes(phase))) continue;
      const scoped = v.scope.kind === "type" ? x.object.type === v.scope.type || y.object.type === v.scope.type
        : [x.object.type, y.object.type].sort().join("|") === [...v.scope.types].sort().join("|");
      if (!scoped) continue;
      const sx = { layer: x.proxy.layer, proxy: x.proxy.id, class: x.proxy.class }, sy = { layer: y.proxy.layer, proxy: y.proxy.id, class: y.proxy.class };
      if (!((sideSelects(v.a, sx) && sideSelects(v.b, sy)) || (sideSelects(v.a, sy) && sideSelects(v.b, sx)))) continue;
      hits.push({ o: v, s: (v.scope.kind === "combo" ? 2 : 0) + (v.during ? 1 : 0) });
    }
    if (!hits.length) return undefined;
    const top = Math.max(...hits.map(h => h.s)), best = hits.filter(h => h.s === top);
    if (best.length > 1) bad(`overrides ${best.map(h => `${h.o.id} (at ${h.o.at ?? at})`).join(" and ")} both apply to ${x.proxy.layer}:${x.proxy.id} × ${y.proxy.layer}:${y.proxy.id}: make one more specific`);
    return best[0]!.o;
  };
  const lawFor = (x: Side, y: Side, phase?: string) => {
    const base = table.law(x.proxy.class, y.proxy.class, phase), v = overrideFor(x, y, phase);
    return v ? { law: applyOverride(table, base, v, phase), override: v } : { law: base, override: undefined };
  };
  const limits = (l: ResolvedLaw, tier: Tier): CompiledLimits => ({ allowance: l.allowance, tolerance: l.tierTolerance[tier], touch: l.touch, hold: l.hold });
  const phases = [...new Set([...table.phases, ...overrides.flatMap(v => v.during ?? [])])].sort();
  const cache = new Map<string, readonly CompiledPair[]>();

  // Strands on layered clothing: a tuck must name a layer some object wears at (one of) its regions.
  const wornAt = (w: WorldObject, layer: string, regions: readonly string[] | undefined) =>
    TIERS.some(t => w.collision[t].some(p => p.garment?.layer === layer && (!regions || p.garment.regions.some(r => regions.includes(r)))));
  const checkTucks = (tucks: readonly ContactTuck[]) => {
    for (const t of tucks) if (!objects.some(w => wornAt(w, t.under, t.regions)))
      bad(`tuck ${t.id}: no object wears a "${t.under}" layer${t.regions ? ` at ${t.regions.join(", ")}` : ""}: the outfit doesn't allow it (at ${t.at ?? at})`);
  };
  checkTucks(worldTucks);
  const isStrand = (p: CollisionProxy) => table.cls(p.class).kind === "strand";

  function compile(ids: readonly string[], tier: Tier, tucks: readonly ContactTuck[]): readonly CompiledPair[] {
    const sides: Side[] = [];
    for (const id of [...new Set(ids)].sort()) for (const p of proxiesOf(id, tier)) sides.push({ object: objectOf(id), proxy: p });
    const index = (s: Side) => objectOf(s.object.object).collision[tier].indexOf(s.proxy);
    // Per worn object: the layers present at each region at this tier (ranks in its stack).
    const worn = new Map<string, { stack: LayerStack; at: Map<string, number[]> }>();
    const wornOf = (w: WorldObject) => {
      let hit = worn.get(w.object);
      if (!hit) {
        const stack = chainStack(w.collision), at2 = new Map<string, number[]>();
        for (const p of w.collision[tier]) if (p.garment) for (const r of p.garment.regions) { const l = at2.get(r) ?? []; l.push(stack.order[p.garment.layer]!); at2.set(r, l); }
        worn.set(w.object, hit = { stack, at: at2 });
      }
      return hit;
    };
    /** Does strand side `s` pair with worn side `g`? Only if g's layer is the pair layer at one of its regions. */
    const strandPairs = (s: Side, g: Side): boolean => {
      const { stack, at: present } = wornOf(g.object), rank = stack.order[g.proxy.garment!.layer]!;
      const mine = tucks.filter(t => sideSelects(t.strands, { layer: s.proxy.layer, proxy: s.proxy.id, class: s.proxy.class }) && Object.hasOwn(stack.order, t.under));
      return g.proxy.garment!.regions.some(r => {
        // The most-tucked clause at this region wins: strands go under the lowest named layer.
        let limit = Infinity;
        for (const t of mine) if (!t.regions || t.regions.includes(r)) limit = Math.min(limit, stack.order[t.under]!);
        const below = (present.get(r) ?? []).filter(k => k < limit);
        return below.length > 0 && Math.max(...below) === rank;
      });
    };
    const out: CompiledPair[] = [];
    for (let i = 0; i < sides.length; i++) for (let j = i + 1; j < sides.length; j++) {
      let x = sides[i]!, y = sides[j]!;
      const same = x.object === y.object;
      if (same && x.proxy.rigidGroup !== undefined && x.proxy.rigidGroup === y.proxy.rigidGroup) continue;
      if (same && sharesBone(x.proxy.shape, y.proxy.shape)) continue;
      if (x.proxy.shape.kind === "layer" && y.proxy.shape.kind === "layer") continue;
      // Strands on layered clothing: a strand never pairs with a worn layer beneath the pair layer at its regions.
      if (x.proxy.garment && isStrand(y.proxy) && !strandPairs(y, x)) continue;
      if (y.proxy.garment && isStrand(x.proxy) && !strandPairs(x, y)) continue;
      if (`${y.proxy.layer}\u0000${y.proxy.id}` < `${x.proxy.layer}\u0000${x.proxy.id}`) [x, y] = [y, x];
      const { law, override } = lawFor(x, y);
      if (law.behaviour === "ignore") continue;
      const phased: Record<string, CompiledLimits> = {};
      const stat = limits(law, tier);
      for (const ph of phases) {
        const l = limits(lawFor(x, y, ph).law, tier);
        if (l.allowance !== stat.allowance || l.tolerance !== stat.tolerance || l.touch !== stat.touch || l.hold !== stat.hold) phased[ph] = l;
      }
      const rule: CollisionRule = override ? { kind: "override", id: override.id, at: override.at ?? at }
        : { kind: "table", table: `${table.id}@${table.version}`, row: law.name, at: law.from.tolerance?.at ?? law.from.allowance?.at ?? table.at };
      out.push({
        a: { object: x.object.object, proxy: index(x) }, b: { object: y.object.object, proxy: index(y) }, tier,
        behaviour: law.behaviour, ...stat, ...(Object.keys(phased).length ? { phased } : {}), rule,
      });
    }
    const key = (p: CompiledPair) => { const pa = proxiesOf(p.a.object, tier)[p.a.proxy]!, pb = proxiesOf(p.b.object, tier)[p.b.proxy]!; return `${pa.layer}\u0000${pa.id}\u0001${pb.layer}\u0000${pb.id}\u0001${p.a.object}\u0000${p.b.object}`; };
    const keyed = out.map(p => [key(p), p] as const).sort((u, v) => cmp(u[0], v[0]));
    return freezeDeep(keyed.map(([, p]) => p));
  }

  const resolve = resolveTier(pins, policy);
  return Object.freeze({
    table: Object.freeze({ id: table.id, version: table.version, hash: table.hash }),
    objects, overrides, pins, policy, tucks: worldTucks, contactHash,
    proxies: proxiesOf,
    pairs(ids: readonly string[], tier: Tier, extra: readonly ContactTuck[] = []) {
      if (!isTier(tier)) bad(`contact world: tier "${tier}" is not one of ${TIERS.join(", ")}`);
      const tucks = extra.length ? [...worldTucks, ...extra] : worldTucks;
      const tk = extra.length ? [...new Set(extra.map(t => JSON.stringify(tuckRecord(t))))].sort().join("\u0001") : "";
      const k = `${tier}|${[...new Set(ids)].sort().join("\u0000")}|${tk}`;
      let hit = cache.get(k);
      if (!hit) { if (extra.length) checkTucks(extra); hit = compile(ids, tier, tucks); cache.set(k, hit); }
      return hit;
    },
    law(a: { object: string; proxy: string }, b: { object: string; proxy: string }, tier: Tier, phase?: string) {
      const side = (s: { object: string; proxy: string }): Side => { const w = objectOf(s.object); return { object: w, proxy: w.collision[tier].find(p => p.id === s.proxy) ?? bad(`contact world: ${s.object} has no ${tier} proxy "${s.proxy}"`) }; };
      const r = lawFor(side(a), side(b), phase);
      return r.override ? { law: r.law, override: r.override.id } : { law: r.law };
    },
    side(object: string, tier: Tier, proxy: number): EventSide {
      const p = proxiesOf(object, tier)[proxy] ?? bad(`contact world: ${object} has no ${tier} proxy #${proxy}`);
      return { object, layer: p.layer, proxy: p.id, covers: coversOf(p, tier), class: p.class };
    },
    tier: resolve,
  });
}
