// Contact types: what one OBJECT TYPE declares for placement & contact (DESIGN §1.2, P2). A type labels its surfaces
// with global classes, says how its boundary layers come from its own mesh (a registered deriver) or are authored,
// and declares TYPED anchors (seat, top, grab, stand, rest, range...) that are derived from the mesh where they can be.
// A type resolves per instance (its seed, or the mesh it was built with) into:
//   - the legacy BoundarySet, unchanged: the same layers, allowances, anchors and FNV hash the solver and scenes load
//     today (layer-solver.ts) -- classes and typed anchors ride beside it, they do not alter it;
//   - classed layers and typed anchors;
//   - two hashes: Ht (the type's declaration) and Hs (this instance: Ht + seed + resolved layers and anchors), sha256
//     of their codec bytes (keel/contact-type, keel/contact-instance).
// registerContactType is the one-definition rule (SKYWAY's registerBoundarySet, generalised): the first instance
// registered for a type (and seed) is THE instance; a different one throws with the first differing path and the
// caller's file:line.
//
//   registerDeriver("skyway/cockpit-seat@4", (params, geometry) => cockpitSeatSet(...));
//   const wedge = resolveContactType(WEDGE_COCKPIT, { input: src });   // { set, layers, anchors, typeHash, hash }
//   registerContactType(wedge);
//
// Derive ops are plain arithmetic over the type's own triangles (no transcendental Math): deterministic everywhere.

import { CONTACT_INSTANCE, CONTACT_TYPE, PROXY_CHAIN, encode, sha256, toHex } from "@keel-engine/codec";
import { freezeBoundarySet, placeBoundarySet, type BoundaryLayer, type Mat4, type PlacedLayer, type BoundarySet, type FrozenBoundarySet, type Prim, type ProxySpec, type V3 } from "../layer-solver.ts";
import { ContactFreezeError, callerLine, type ClassId, type FrozenClassTable } from "./classes.ts";
import { SURFACE_CLASSES } from "./table.ts";
import { proxyChainRecord, validateProxyChain, type ProxyChain } from "./collision.ts";

/* ------------------------------------------------------------------ types */

export type AnchorKind = "seat" | "top" | "grab" | "panel" | "stand" | "hang" | "rest" | "hpoint" | "heel" | "view" | "range" | "anchor" | (string & {});
export type DeriveOp = "authored" | "deriver" | "top-surface" | "front-edge" | "seat-contact" | "base-ring" | "handle-bar";
export interface DeriveSpec {
  readonly op: DeriveOp;
  /** Selector over the type's parts (part:, mat:, role:, tag:). Not for authored / deriver. */
  readonly from?: Selector;
  readonly params?: Readonly<Record<string, number>>;
}
export interface TypedAnchor {
  readonly kind: AnchorKind;
  readonly pos: V3;
  readonly normal?: V3;
  readonly axis?: V3;
  /** grab: [half length, bar radius]. top/seat: half [x, z]. panel: half [w, h]. range: [min, max]. */
  readonly extent?: readonly [number, number];
  readonly class?: ClassId;
  /** How it is obtained. "deriver": the boundary deriver's anchor of the same name (pos only). */
  readonly derive?: DeriveSpec;
}
/** A legacy anchor is a bare point: [x, y, z] == { kind: "anchor", pos }. */
export type AnchorEntry = V3 | TypedAnchor;
/** An anchor to resolve: a point, a typed anchor, or a derive request (its pos comes from the derivation). */
export type AnchorDecl = V3 | TypedAnchor | (Omit<TypedAnchor, "pos"> & { readonly pos?: V3; readonly derive: DeriveSpec });

/**
 * "part:<glob>", "layer:<glob>", "proxy:<glob>", "mat:<glob>", "role:<glob>", "tag:<name>", or "*"; terms joined by
 * "&" all have to hold. A term of one subject (part / layer / proxy) never matches another subject.
 */
export type Selector = string;
export interface LabelRule { readonly select: Selector; readonly class: ClassId }

/** A part of a type's geometry, in the type's own frame: triangles (9 per triangle) and what it is made of. */
export interface ContactPart { readonly triangles: ArrayLike<number>; readonly material?: string; readonly role?: string; readonly tags?: readonly string[] }
export type ContactGeometry = Readonly<Record<string, ContactPart>>;

export type BoundaryRecipe =
  | { readonly kind: "authored"; readonly layers: readonly (BoundaryLayer & { readonly class?: ClassId })[]; readonly anchors?: Readonly<Record<string, V3>> }
  /** A registered deriver ("name@version"); `params` are the type's own constants (hashed in Ht). */
  | { readonly kind: "derived"; readonly deriver: string; readonly params?: Readonly<Record<string, unknown>> };

export interface ContactType {
  readonly type: string;
  readonly version: number;
  readonly labels: readonly LabelRule[];
  readonly boundary: BoundaryRecipe;
  readonly anchors: Readonly<Record<string, AnchorDecl>>;
  readonly recipes: readonly string[];
  /** Body types: proxies (classed by "proxy:" labels, skin when none matches). */
  readonly proxies?: readonly ProxySpec[];
  /** Collision contract (1.2.0): the type's proxy chain per tier (hero / mid / far). Today's flat `proxies` are the
   *  mid tier of a chain the type has not authored yet (collision.ts proxyChainFromSpecs). Part of Ht when present. */
  readonly collision?: ProxyChain;
  readonly source: string;
}
export interface ClassedLayer extends BoundaryLayer { readonly class: ClassId }
export interface ClassedProxy extends ProxySpec { readonly class: ClassId }

export interface ResolvedType {
  readonly type: string; readonly version: number;
  /** The legacy set every scene and the solver load (unchanged by classes; its FNV `hash` as today). */
  readonly set: FrozenBoundarySet;
  readonly layers: readonly ClassedLayer[];
  readonly anchors: Readonly<Record<string, TypedAnchor>>;
  readonly proxies: readonly ClassedProxy[];
  /** The type's proxy chain, validated against the table (the shipping rule), when it declares one. */
  readonly collision: ProxyChain | undefined;
  /** Class of each geometry part (labels, then the table's material / role defaults). */
  readonly parts: Readonly<Record<string, ClassId>>;
  readonly seed: string | undefined;
  /** Ht: the declaration. Hs: this instance. Both 16 hex digits. */
  readonly typeHash: string;
  readonly hash: string;
  readonly table: string;
}

/* ------------------------------------------------------------------ helpers */

type M3 = [number, number, number];
const r5 = (x: number) => Math.round(x * 1e5) / 1e5;
const bad = (why: string): never => { throw new ContactFreezeError(why); };
const globRe = (pat: string) => new RegExp("^" + pat.replace(/[.+^${}()|[\]\\]/g, "\\$&").replace(/\*/g, ".*") + "$");
const freezeDeep = <T>(o: T): T => { if (o && typeof o === "object" && !ArrayBuffer.isView(o)) { for (const v of Object.values(o)) freezeDeep(v); Object.freeze(o); } return o; };
const isV3 = (a: unknown): a is V3 => Array.isArray(a) && a.length === 3 && a.every(x => typeof x === "number");
const hashOf = (bytes: Uint8Array) => toHex(sha256(bytes)).slice(0, 16);

type Subject = { kind: "part"; name: string; part: ContactPart } | { kind: "layer"; name: string } | { kind: "proxy"; name: string };
/** Does a selector hold for a subject? */
export function selects(sel: Selector, s: Subject): boolean {
  if (sel.trim() === "*") return true;
  return sel.split("&").map(t => t.trim()).every(term => {
    const i = term.indexOf(":"); if (i < 0) bad(`selector "${sel}": "${term}" is not kind:value`);
    const k = term.slice(0, i), v = term.slice(i + 1), re = globRe(v);
    if (k === "part" || k === "layer" || k === "proxy") return s.kind === k && re.test(s.name);
    if (s.kind !== "part") return false;
    if (k === "mat") return s.part.material !== undefined && re.test(s.part.material);
    if (k === "role") return s.part.role !== undefined && re.test(s.part.role);
    if (k === "tag") return (s.part.tags ?? []).includes(v);
    return bad(`selector "${sel}": unknown term kind "${k}" (part, layer, proxy, mat, role, tag)`);
  });
}
/** The last label rule that selects the subject wins. */
const labelOf = (labels: readonly LabelRule[], s: Subject) => { let c: ClassId | undefined; for (const l of labels) if (selects(l.select, s)) c = l.class; return c; };

/* ------------------------------------------------------------------ derive ops (over a selection's triangles) */

interface Faces { tris: number[]; minX: number; maxX: number; minY: number; maxY: number; minZ: number; maxZ: number }
function gather(geometry: ContactGeometry | undefined, from: Selector | undefined, want: "up" | "down" | "any"): Faces {
  if (!geometry) return bad(`derive: no geometry given`);
  if (!from) return bad(`derive: no "from" selector`);
  const names = Object.keys(geometry).sort();
  const f: Faces = { tris: [], minX: Infinity, maxX: -Infinity, minY: Infinity, maxY: -Infinity, minZ: Infinity, maxZ: -Infinity };
  for (const name of names) {
    const part = geometry[name]!;
    if (!selects(from, { kind: "part", name, part })) continue;
    const T = part.triangles;
    for (let t = 0; t + 8 < T.length; t += 9) {
      const ux = T[t + 3]! - T[t]!, uy = T[t + 4]! - T[t + 1]!, uz = T[t + 5]! - T[t + 2]!, vx = T[t + 6]! - T[t]!, vy = T[t + 7]! - T[t + 1]!, vz = T[t + 8]! - T[t + 2]!;
      const nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx, l2 = nx * nx + ny * ny + nz * nz;
      if (!(l2 > 0)) continue;
      // Facing by |n.y| >= .5 |n| (winding either way on generated parts); "up"/"down" then by which side is higher.
      const facing = ny * ny >= .25 * l2;
      if (want !== "any" && !facing) continue;
      for (let k = 0; k < 9; k++) f.tris.push(T[t + k]!);
    }
  }
  if (!f.tris.length) return bad(`derive: "${from}" selects no ${want === "any" ? "" : want + "-facing "}triangles`);
  // For up/down: keep the band within 5 mm of the extreme height of those faces' centroids.
  const cy = (t: number) => (f.tris[t + 1]! + f.tris[t + 4]! + f.tris[t + 7]!) / 3;
  if (want !== "any") {
    let ext = want === "up" ? -Infinity : Infinity;
    for (let t = 0; t < f.tris.length; t += 9) ext = want === "up" ? Math.max(ext, cy(t)) : Math.min(ext, cy(t));
    const band: number[] = [];
    for (let t = 0; t < f.tris.length; t += 9) if (Math.abs(cy(t) - ext) <= .005) for (let k = 0; k < 9; k++) band.push(f.tris[t + k]!);
    f.tris = band;
  }
  for (let i = 0; i < f.tris.length; i += 3) {
    const x = f.tris[i]!, y = f.tris[i + 1]!, z = f.tris[i + 2]!;
    f.minX = Math.min(f.minX, x); f.maxX = Math.max(f.maxX, x); f.minY = Math.min(f.minY, y); f.maxY = Math.max(f.maxY, y); f.minZ = Math.min(f.minZ, z); f.maxZ = Math.max(f.maxZ, z);
  }
  return f;
}

/** Run one derive op. Positions are rounded to 10 µm (the boundary hash's precision). */
export function deriveAnchor(spec: DeriveSpec, geometry: ContactGeometry | undefined): Pick<TypedAnchor, "pos" | "normal" | "axis" | "extent"> {
  const p = spec.params ?? {};
  switch (spec.op) {
    case "top-surface": {
      const f = gather(geometry, spec.from, "up");
      return { pos: [r5((f.minX + f.maxX) / 2), r5(f.maxY), r5((f.minZ + f.maxZ) / 2)], normal: [0, 1, 0], axis: [0, 0, 1], extent: [r5((f.maxX - f.minX) / 2), r5((f.maxZ - f.minZ) / 2)] };
    }
    case "front-edge": {
      const f = gather(geometry, spec.from, "up");
      return { pos: [r5((f.minX + f.maxX) / 2), r5(f.maxY), r5(f.maxZ - (p["inset"] ?? 0))], normal: [0, 1, 0], axis: [0, 0, 1] };
    }
    case "seat-contact": {
      const f = gather(geometry, spec.from, "up"), behind = p["behindFront"] ?? bad(`seat-contact needs params.behindFront`);
      return { pos: [r5((f.minX + f.maxX) / 2), r5(f.maxY), r5(f.maxZ - behind)], normal: [0, 1, 0], axis: [0, 0, 1] };
    }
    case "base-ring": {
      const f = gather(geometry, spec.from, "down");
      return { pos: [r5((f.minX + f.maxX) / 2), r5(f.minY), r5((f.minZ + f.maxZ) / 2)], normal: [0, -1, 0], axis: [0, 0, 1], extent: [r5((f.maxX - f.minX) / 2), r5((f.maxZ - f.minZ) / 2)] };
    }
    case "handle-bar": {
      const f = gather(geometry, spec.from, "any");
      const half = [(f.maxX - f.minX) / 2, (f.maxY - f.minY) / 2, (f.maxZ - f.minZ) / 2] as const;
      const k = half[0] >= half[1] && half[0] >= half[2] ? 0 : half[1] >= half[2] ? 1 : 2;   // the longest box axis (ties: x, then y)
      const others = [0, 1, 2].filter(i => i !== k).map(i => half[i]!);
      const axis: M3 = [0, 0, 0]; axis[k] = 1;
      return { pos: [r5((f.minX + f.maxX) / 2), r5((f.minY + f.maxY) / 2), r5((f.minZ + f.maxZ) / 2)], axis, extent: [r5(half[k]!), r5(Math.min(...others))] };
    }
    default: return bad(`derive op "${spec.op}" is not a geometry op`);
  }
}

/* ------------------------------------------------------------------ derivers (boundary sets from a type's mesh) */

/** A deriver turns the type's params plus the instance's input (its mesh, its generator's numbers) into a legacy set. */
export type Deriver = (params: Readonly<Record<string, unknown>>, input: unknown) => BoundarySet | FrozenBoundarySet;
const DERIVERS = new Map<string, Deriver>();
/** Register "name@version" once. Re-registering the same function is fine; a different one throws. */
export function registerDeriver(id: string, fn: Deriver): void {
  if (!/^[a-z0-9][a-z0-9/-]*@\d+$/.test(id)) bad(`deriver id "${id}" must be "name@version" (e.g. "skyway/cockpit-seat@4")`);
  const prior = DERIVERS.get(id);
  if (prior && prior !== fn) bad(`deriver ${id} is already registered with a different function: bump its version`);
  DERIVERS.set(id, fn);
}
export const deriverOf = (id: string) => DERIVERS.get(id);

/* ------------------------------------------------------------------ records and hashes */

const anchorRecord = (a: TypedAnchor | V3) => isV3(a) ? a : Object.fromEntries(Object.entries({
  kind: a.kind, pos: a.pos, normal: a.normal, axis: a.axis, extent: a.extent, class: a.class,
  derive: a.derive ? { op: a.derive.op, from: a.derive.from, params: a.derive.params } : undefined,
}).filter(([, v]) => v !== undefined).map(([k, v]) => [k, k === "derive" ? Object.fromEntries(Object.entries(v as object).filter(([, x]) => x !== undefined)) : v]));
const layerRecord = (l: BoundaryLayer & { class?: ClassId | undefined }) => ({ id: l.id, class: l.class ?? UNCLASSED, prim: { ...l.prim } as never, ...(l.allowance !== undefined ? { allowance: l.allowance } : {}) });
/** In Ht only: an authored layer / proxy whose class comes from a label is hashed by that label (the labels are hashed). */
const UNCLASSED = "unclassed";
const canonicalParams = (x: unknown): unknown => Array.isArray(x) ? x.map(canonicalParams) : x && typeof x === "object" ? Object.fromEntries(Object.keys(x).sort().map(k => [k, canonicalParams((x as Record<string, unknown>)[k])])) : x;

/** Ht: sha256 of the declaration's codec bytes (notes and source text are not part of it). */
export function contactTypeHash(def: ContactType): string {
  const rec = {
    type: def.type, version: def.version,
    labels: def.labels.map(l => ({ select: l.select, class: l.class })),
    boundary: def.boundary.kind === "authored"
      ? { kind: "authored" as const, layers: def.boundary.layers.map(l => layerRecord({ ...l, class: l.class ?? labelOf(def.labels, { kind: "layer", name: l.id }) })) }
      : { kind: "derived" as const, deriver: def.boundary.deriver, params: canonicalParams(def.boundary.params ?? {}) as never },
    anchors: Object.fromEntries(Object.entries(def.anchors).map(([k, a]) => [k, anchorRecord((isV3(a) ? a : { pos: [0, 0, 0], ...a }) as TypedAnchor)])),
    recipes: [...def.recipes],
    ...(def.proxies ? { proxies: def.proxies.map(p => ({ id: p.id, from: p.from, to: p.to, radius: p.radius, class: labelOf(def.labels, { kind: "proxy", name: p.id }) ?? "skin" })) } : {}),
    source: "",
  };
  const bytes = encode(CONTACT_TYPE, rec as never);
  if (!def.collision) return hashOf(bytes);
  // A declared proxy chain joins Ht (a type without one hashes exactly as before 1.2.0).
  const chain = encode(PROXY_CHAIN, proxyChainRecord(def.collision) as never), both = new Uint8Array(bytes.length + chain.length);
  both.set(bytes); both.set(chain, bytes.length);
  return hashOf(both);
}

/* ------------------------------------------------------------------ resolve */

export interface ResolveOptions {
  readonly table?: FrozenClassTable;
  /** The type's geometry by part, own frame (for labels on parts and geometry derive ops). */
  readonly geometry?: ContactGeometry;
  /** What a "derived" boundary's deriver reads (the instance's mesh selection, its generator's numbers). */
  readonly input?: unknown;
  /** Generated instances: the seed (part of Hs). */
  readonly seed?: string;
}

export function resolveContactType(def: ContactType, o: ResolveOptions = {}): ResolvedType {
  const table = o.table ?? SURFACE_CLASSES;
  const where = `${def.type} v${def.version} (${def.source})`;
  for (const l of def.labels) if (!table.has(l.class)) bad(`${where}: label "${l.select}" names no class "${l.class}" in ${table.id}@${table.version}`);
  // The legacy set.
  let legacy: BoundarySet;
  if (def.boundary.kind === "authored") {
    legacy = { type: def.type, version: def.version, layers: def.boundary.layers.map(({ class: _c, ...l }) => l), anchors: { ...(def.boundary.anchors ?? {}) }, source: def.source };
  } else {
    const fn = DERIVERS.get(def.boundary.deriver) ?? bad(`${where}: deriver ${def.boundary.deriver} is not registered`);
    legacy = fn(def.boundary.params ?? {}, o.input);
    if (legacy.type !== def.type && !legacy.type.startsWith(def.type)) bad(`${where}: deriver ${def.boundary.deriver} made a set for "${legacy.type}"`);
  }
  const set = "hash" in legacy ? legacy as FrozenBoundarySet : freezeBoundarySet(legacy);
  // Classes: parts, layers (authored class, else a "layer:" label), proxies ("proxy:" label, else skin).
  const parts: Record<string, ClassId> = {};
  for (const name of Object.keys(o.geometry ?? {}).sort()) {
    const part = o.geometry![name]!, c = labelOf(def.labels, { kind: "part", name, part }) ?? table.classOf(part);
    if (c === undefined) bad(`${where}: part "${name}" has no class: label it ("part:${name}") or give it a material / role the table knows`);
    parts[name] = c!;
  }
  const authoredClass = (id: string) => def.boundary.kind === "authored" ? def.boundary.layers.find(l => l.id === id)?.class : undefined;
  const layers: ClassedLayer[] = set.layers.map(l => {
    const c = authoredClass(l.id) ?? labelOf(def.labels, { kind: "layer", name: l.id });
    if (c === undefined) return bad(`${where}: layer "${l.id}" has no class: label it ("layer:${l.id}")`);
    if (!table.has(c)) bad(`${where}: layer "${l.id}" class "${c}" is not in ${table.id}@${table.version}`);
    return { ...l, class: c };
  });
  const proxies: ClassedProxy[] = (def.proxies ?? []).map(p => ({ ...p, class: labelOf(def.labels, { kind: "proxy", name: p.id }) ?? "skin" }));
  if (def.collision) validateProxyChain(def.collision, table, where);
  // Anchors: points stay points; typed ones resolve their derive op.
  const anchors: Record<string, TypedAnchor> = {};
  for (const [name, a] of Object.entries(def.anchors)) {
    if (isV3(a)) { anchors[name] = { kind: "anchor", pos: a }; continue; }
    const d = a.derive;
    let got: Partial<TypedAnchor> = {};
    if (d && d.op === "deriver") { const p = set.anchors[name] ?? bad(`${where}: anchor ${name} derives from the deriver, which made no "${name}"`); got = { pos: p }; }
    else if (d && d.op !== "authored") got = deriveAnchor(d, o.geometry);
    const pos = got.pos ?? a.pos ?? bad(`${where}: anchor ${name} has no pos and no derive op that makes one`);
    if (a.kind === "range" && !a.extent && isV3(set.anchors[name])) got = { ...got, extent: [set.anchors[name]![0], set.anchors[name]![1]] };
    const cls = a.class ?? (d?.from ? Object.entries(parts).find(([n]) => selects(d.from!, { kind: "part", name: n, part: o.geometry![n]! }))?.[1] : undefined);
    anchors[name] = freezeDeep(Object.fromEntries(Object.entries({ ...a, ...got, pos, class: cls }).filter(([, v]) => v !== undefined)) as unknown as TypedAnchor);
  }
  // Legacy anchors the declaration does not type stay as plain anchors (so nothing the set carries is lost).
  for (const [name, p] of Object.entries(set.anchors)) if (!(name in anchors)) anchors[name] = { kind: "anchor", pos: p };
  const typeHash = contactTypeHash(def);
  const instance = {
    type: def.type, version: def.version, typeHash, ...(o.seed !== undefined ? { seed: o.seed } : {}),
    layers: layers.map(l => layerRecord(l)),
    anchors: Object.fromEntries(Object.keys(anchors).sort().map(k => [k, anchorRecord(anchors[k]!)])),
  };
  const hash = hashOf(encode(CONTACT_INSTANCE, instance as never));
  return freezeDeep({ type: def.type, version: def.version, set, layers, anchors, proxies, collision: def.collision, parts, seed: o.seed, typeHash, hash, table: table.hash });
}

/* ------------------------------------------------------------------ one definition per type (and seed) */

const registry = new Map<string, ResolvedType>();
const keyOf = (r: ResolvedType) => r.seed === undefined ? r.type : `${r.type}@${r.seed}`;
/** The first instance registered for a type (and seed) is THE instance; a different one throws with the path and caller. */
export function registerContactType(r: ResolvedType, where = callerLine(/\/contact\/types\.ts:/)): ResolvedType {
  const prior = registry.get(keyOf(r));
  if (!prior) { registry.set(keyOf(r), r); return r; }
  if (prior.hash === r.hash) return prior;
  const walk = (a: unknown, b: unknown, path: string): string | undefined => {
    if (typeof a === "number" && typeof b === "number") return Math.abs(a - b) > 5e-6 ? `${path}: ${a} != ${b}` : undefined;
    if (a && b && typeof a === "object" && typeof b === "object") {
      for (const k of [...new Set([...Object.keys(a), ...Object.keys(b)])].sort()) { const d = walk((a as Record<string, unknown>)[k], (b as Record<string, unknown>)[k], `${path}.${k}`); if (d) return d; }
      return undefined;
    }
    return a === b ? undefined : `${path}: ${JSON.stringify(a)} != ${JSON.stringify(b)}`;
  };
  const diff = walk({ layers: prior.layers, anchors: prior.anchors, typeHash: prior.typeHash }, { layers: r.layers, anchors: r.anchors, typeHash: r.typeHash }, keyOf(r)) ?? `${keyOf(r)}: hash ${prior.hash} != ${r.hash}`;
  throw new ContactFreezeError(`contact type ${keyOf(r)} v${prior.version} (${prior.hash}) overridden: ${diff} (at ${where})`);
}
export const contactTypeFor = (type: string, seed?: string) => registry.get(seed === undefined ? type : `${type}@${seed}`);
/** Tests only: forget every registered instance. */
export function resetContactTypes(): void { registry.clear(); }

/* ------------------------------------------------------------------ placement */

/** A resolved type's layers in world space, each carrying its class: the solver reads its law (P3), not the legacy id map. */
export function placeContactType(r: ResolvedType, matrix?: Mat4): PlacedLayer[] {
  return placeBoundarySet(r.set, matrix).map((l, i) => ({ ...l, class: r.layers[i]!.class }));
}

/* ------------------------------------------------------------------ body types */

/** A body's contact type: its proxies classed by "proxy:" labels (skin unless labelled), no boundary layers of its own. */
export function bodyContactType(o: { readonly type: string; readonly version: number; readonly proxies: readonly ProxySpec[]; readonly labels?: readonly LabelRule[]; readonly anchors?: Readonly<Record<string, AnchorDecl>>; readonly recipes?: readonly string[]; readonly collision?: ProxyChain; readonly source: string }): ContactType {
  return { type: o.type, version: o.version, labels: o.labels ?? [{ select: "proxy:hair.*", class: "strand.hair" }], boundary: { kind: "authored", layers: [] }, anchors: o.anchors ?? {}, recipes: o.recipes ?? [], proxies: o.proxies, ...(o.collision ? { collision: o.collision } : {}), source: o.source };
}

/** Box triangles (12, outward winding) for a box from min to max: tests and authored types that only know a box. */
export function boxTriangles(min: V3, max: V3): number[] {
  const [x0, y0, z0] = min, [x1, y1, z1] = max;
  const q = (a: V3, b: V3, c: V3, d: V3) => [...a, ...b, ...c, ...a, ...c, ...d];
  return [
    ...q([x0, y1, z0], [x0, y1, z1], [x1, y1, z1], [x1, y1, z0]), ...q([x0, y0, z0], [x1, y0, z0], [x1, y0, z1], [x0, y0, z1]),
    ...q([x0, y0, z1], [x1, y0, z1], [x1, y1, z1], [x0, y1, z1]), ...q([x0, y0, z0], [x0, y1, z0], [x1, y1, z0], [x1, y0, z0]),
    ...q([x1, y0, z0], [x1, y1, z0], [x1, y1, z1], [x1, y0, z1]), ...q([x0, y0, z0], [x0, y0, z1], [x0, y1, z1], [x0, y1, z0]),
  ];
}
export type { Prim };
