// The TypeScript side of tree-growth, from keel-modules: what native/keel/test/vectors/tree_growth_ops.cpp is held to. Empty when
// that source isn't here (keel-modules.ts). A limb and the parts table are cut from the whole by the rules the C++ states, so a
// limb grown alone has to land on the whole's bits.

import { createTreeMechanics } from "../../packages/tree-mechanics/src/index.ts";
import type { MechanicsOptions, TreeForces } from "../../packages/tree-mechanics/src/index.ts";
import { moduleSource } from "./keel-modules.ts";
import { sha } from "./maths-ops.ts";
import { d, dOf, s, sOf, u, uOf, type Op, type Tokens } from "./tokens.ts";

export interface Slots { count: number; node: Int32Array; dx: Float32Array; dy: Float32Array; dz: Float32Array; rank: Float32Array; size: Float32Array; tone: Uint8Array }
export interface Model {
  species: Record<string, unknown> & { id: string; palm: unknown; evergreen: boolean }; seed: number; cycles: number; matureAt: number; count: number; parent: Int32Array; x: Float32Array; y: Float32Array; z: Float32Array; order: Uint8Array;
  birth: Float32Array; span: Float32Array; deadAt: Float32Array; shedAt: Float32Array; phase: Float32Array; leaves: Slots; blossoms: Slots; fruit: Slots; roots: ReadonlyArray<{ angle: number; reach: number }>;
}
export interface Frame {
  cycle: number; grow: Float32Array; radius: Float32Array; dead: Float32Array; fall: Float32Array; rot: Float32Array; tips: Float32Array; x: Float32Array; y: Float32Array; z: Float32Array; baseX: Float32Array; baseY: Float32Array; baseZ: Float32Array; visible: number; height: number; scale: number;
}
export interface Growth {
  SPECIES_IDS: string[];
  growTree(input: unknown): Model;
  treeFrame(model: Model, cycle: number, options?: unknown): Frame;
  bendFrame(model: Model, frame: Frame, loads: ReadonlyArray<{ node: number; weight: number }>): Frame;
  cycleAt(model: Model, age: number, lifespan: number): number;
  grandAt(model: Model, cycle: number, grand?: boolean | number): { up: number; out: number; girth: number };
  yearState(input: unknown): Record<string, number | boolean>;
  sectors(model: Model, shares: readonly number[]): Uint8Array;
  kindOrnaments(model: Model, species: string, kinds: Uint8Array, kind: number): { flower: { slots: Slots } | null; fruit: { slots: Slots } | null };
  mixShares(mix: Record<string, number>): Array<[string, number]>;
  blendSpecies(mix: Record<string, number>): Model["species"];
  speciesOf(id: string): Model["species"];
}

export const growth = (await moduleSource("tree-growth")) as Growth | null;
export const SPECIES_NAMES: string[] = growth?.SPECIES_IDS ?? [];

const NUMBERS = ["cycles", "height", "apical", "vigor", "maxShoot", "sideShoot", "angle", "divergence", "whorl", "straight", "light", "up", "lateralUp", "weep", "flat", "crownAt", "lift", "spread", "cone", "ceiling", "shed", "leafSlots", "leafSpread", "hang", "radiusTip", "pipe"];
const ORNAMENT = (o: unknown): string => { const v = o as { kind: string; on: string; perNode: number; window: number[]; from: number; above?: number } | null; return v ? `${v.kind}|${v.on}|${[v.perNode, ...v.window, v.from, v.above ?? 0].map(d).join(",")}` : "-"; };
function speciesTokens(sp: Model["species"]): Tokens {
  const f = sp.phenology as { leaf: number[]; color: number[]; drop: number[]; dropMax: number; flush: number[]; marcescent: number };
  const palm = sp.palm as { fronds: number; frond: number; frondLife: number; trunk: number; lean: number } | null;
  return [s(sp.id), ...NUMBERS.map((k) => d((sp[k] as number | undefined) ?? 0)), s(ORNAMENT(sp.flower)), s(ORNAMENT(sp.fruit)), s(String(sp.evergreen)), s(palm ? [palm.fronds, palm.frond, palm.frondLife, palm.trunk, palm.lean].map(d).join(",") : "-"), ...[...f.leaf, ...f.color, ...f.drop, f.dropMax, ...f.flush, f.marcescent].map(d)];
}

export const slotBytes = (x: Slots): string[] => [u(x.count), sha(new Uint8Array(x.node.buffer, x.node.byteOffset, x.node.byteLength)), sha(x.dx), sha(x.dy), sha(x.dz), sha(x.rank), sha(x.size), sha(x.tone)];
const modelTokens = (m: Model): Tokens => [u(m.count), u(m.seed), d(m.cycles), d(m.matureAt), sha(new Uint8Array(m.parent.buffer)), sha(m.x), sha(m.y), sha(m.z), sha(m.order), sha(m.birth), sha(m.span), sha(m.deadAt), sha(m.shedAt), sha(m.phase), ...slotBytes(m.leaves), ...slotBytes(m.blossoms), ...slotBytes(m.fruit), sha(new Float64Array(m.roots.flatMap((r) => [r.angle, r.reach])))];
export const frameTokens = (f: Frame): Tokens => [d(f.cycle), u(f.visible), d(f.height), d(f.scale), ...([f.grow, f.radius, f.dead, f.fall, f.rot, f.tips, f.x, f.y, f.z, f.baseX, f.baseY, f.baseZ].map((a) => sha(a)))];

const held = new Map<string, Model>();
export function grown(text: string): Model {
  let model = held.get(text);
  if (!model) { model = growth!.growTree(JSON.parse(text)); held.set(text, model); }
  return model;
}

/** Each node's part, as a base node: a node higher in order than its parent starts one. The trunk is 0. */
export function nodeParts(m: Model): Int32Array {
  const part = new Int32Array(m.count);
  for (let node = 1; node < m.count; node += 1) {
    const parent = m.parent[node]!;
    if (parent >= 0) part[node] = m.order[node]! > m.order[parent]! ? node : part[parent]!;
  }
  return part;
}

function partRows(m: Model): string[] {
  const part = nodeParts(m), sizes = new Map<number, number>(), paths = new Map<number, string>([[0, "trunk"]]);
  for (const p of part) sizes.set(p, (sizes.get(p) ?? 0) + 1);
  const rows = [`trunk|trunk|0|0|${sizes.get(0) ?? 0}`], limb = m.species.palm ? "frond" : "limb";
  for (let node = 1; node < m.count; node += 1) {
    if (part[node] !== node) continue;
    const up = part[m.parent[node]!]!, kind = up === 0 ? limb : "branch", path = `${up === 0 ? "" : `${paths.get(up)!}.`}${kind}[${node}]`;
    paths.set(node, path);
    rows.push(`${path}|${kind}|${node}|${node}|${sizes.get(node) ?? 0}`);
  }
  const list = (x: Slots, kind: string): void => { for (let i = 0; i < x.count; i += 1) rows.push(`${paths.get(part[x.node[i]!]!)!}.${kind}[${i}]|${kind}|${i}|${x.node[i]!}|1`); };
  list(m.leaves, "leaf"); list(m.blossoms, "blossom"); list(m.fruit, "fruit");
  m.roots.forEach((_, i) => rows.push(`root[${i}]|root|${i}|-1|0`));
  return rows;
}

/** Limbs, by the order they start in; the kth or, past the end, the last. -1 with none. */
export function limbBase(m: Model, k: number): number {
  const part = nodeParts(m), limbs: number[] = [];
  for (let node = 1; node < m.count; node += 1) if (part[node] === node && part[m.parent[node]!] === 0) limbs.push(node);
  return limbs.length === 0 ? -1 : limbs[Math.min(k, limbs.length - 1)]!;
}

export function limbMask(m: Model, base: number): Uint8Array {
  const inside = new Uint8Array(m.count);
  if (base < 0) return inside;
  inside[base] = 1;
  for (let node = base + 1; node < m.count; node += 1) { const up = m.parent[node]!; if (up >= 0 && inside[up]) inside[node] = 1; }
  return inside;
}

function cutSlots(x: Slots, inside: Uint8Array): Slots {
  const keep = Array.from({ length: x.count }, (_, i) => i).filter((i) => inside[x.node[i]!]);
  const f = (a: Float32Array): Float32Array => Float32Array.from(keep, (i) => a[i]!);
  return { count: keep.length, node: Int32Array.from(keep, (i) => x.node[i]!), dx: f(x.dx), dy: f(x.dy), dz: f(x.dz), rank: f(x.rank), size: f(x.size), tone: Uint8Array.from(keep, (i) => x.tone[i]!) };
}

function limbTokens(m: Model, base: number): Tokens {
  if (base < 0) return [u(0)];
  const inside = limbMask(m, base), nodes = Array.from({ length: m.count }, (_, i) => i).filter((i) => inside[i]);
  const f = (a: Float32Array): string => sha(Float32Array.from(nodes, (i) => a[i]!));
  return [u(base), u(nodes.length), sha(new Uint8Array(Int32Array.from(nodes, (i) => m.parent[i]!).buffer)), f(m.x), f(m.y), f(m.z), sha(Uint8Array.from(nodes, (i) => m.order[i]!)), f(m.birth), f(m.span), f(m.deadAt), f(m.shedAt), f(m.phase), ...slotBytes(cutSlots(m.leaves, inside)), ...slotBytes(cutSlots(m.blossoms, inside)), ...slotBytes(cutSlots(m.fruit, inside))];
}

type Entry = { cycle?: number; steps?: number; wind?: number; dir?: number; snow?: number; loads?: Array<{ node: number; mass: number }> };
const POSE = ["x", "y", "z", "baseX", "baseY", "baseZ", "fall", "rot"] as const;
function drive(text: string): Tokens {
  const scene = JSON.parse(text) as { grow: unknown; cycle: number; options?: MechanicsOptions; script: Entry[] };
  const g = growth!, model = g.growTree(scene.grow), m = createTreeMechanics(model, scene.options);
  const seen: number[] = [];
  let frame = g.treeFrame(model, scene.cycle), elapsed = 0;
  for (const e of scene.script) {
    if (e.cycle !== undefined) frame = g.treeFrame(model, e.cycle);
    for (let i = 0; i < (e.steps ?? 1); i += 1) {
      const forces: TreeForces = { elapsed, dt: 1 / 60, wind: e.wind ?? 0, ...(e.dir !== undefined ? { dir: e.dir } : {}), ...(e.snow !== undefined ? { snow: e.snow } : {}), ...(e.loads ? { loads: e.loads } : {}) };
      const o = m.update(frame, forces);
      for (const name of POSE) seen.push(...o[name]);
      elapsed += 1 / 60;
    }
  }
  return [u(model.count), sha(new Float64Array(seen)), u(m.breaks.length)];
}

export const TREE_GROWTH_OPS: Record<string, Op> = growth === null ? {} : {
  "js.log2": ([x]) => [d(Math.log2(dOf(x!)))],
  "js.cbrt": ([x]) => [d(Math.cbrt(dOf(x!)))],
  "tree-growth.species": ([id]) => speciesTokens(growth.speciesOf(sOf(id!))),
  "tree-growth.blend": ([mix]) => { const m = JSON.parse(sOf(mix!)) as Record<string, number>; return [...growth.mixShares(m).flatMap(([id, share]) => [s(id), d(share)]), ...speciesTokens(growth.blendSpecies(m))]; },
  "tree-growth.grow": ([text]) => modelTokens(grown(sOf(text!))),
  "tree-growth.parts": ([text]) => { const rows = partRows(grown(sOf(text!))); return [u(rows.length), sha(Buffer.from(rows.join("\n")))]; },
  "tree-growth.limb": ([text, k]) => { const m = grown(sOf(text!)); return limbTokens(m, limbBase(m, uOf(k!))); },
  "tree-growth.steps": ([text]) => modelTokens(grown(sOf(text!))),
  "tree-growth.age": ([text, age, life]) => { const m = grown(sOf(text!)), c = growth.cycleAt(m, dOf(age!), dOf(life!)), g = growth.grandAt(m, c), h = growth.grandAt(m, c, 0.5); return [d(c), d(g.up), d(g.out), d(g.girth), d(h.up), d(h.out), d(h.girth)]; },
  "tree-growth.frame": ([text, cycle, options]) => frameTokens(growth.treeFrame(grown(sOf(text!)), dOf(cycle!), JSON.parse(sOf(options!)))),
  "tree-growth.bend": ([text, cycle, loads]) => { const m = grown(sOf(text!)); return frameTokens(growth.bendFrame(m, growth.treeFrame(m, dOf(cycle!)), JSON.parse(sOf(loads!)) as Array<{ node: number; weight: number }>)); },
  "tree-growth.year": ([species, day, year, hemisphere, climate]) => {
    const y = growth.yearState({ species: sOf(species!), day: dOf(day!), year: dOf(year!), hemisphere: sOf(hemisphere!), climate: sOf(climate!) });
    return ["bloom", "petals", "fruit", "fruitDrop", "leaf", "color", "drop", "litter", "flush"].map((k) => d(y[k] as number)).concat(s(`${String(y.withered)},${String(y.dormant)}`));
  },
  "tree-growth.sectors": ([text, shares, species]) => {
    const m = grown(sOf(text!)), kinds = growth.sectors(m, JSON.parse(sOf(shares!)) as number[]), o = growth.kindOrnaments(m, sOf(species!), kinds, 1);
    return [sha(kinds), ...(o.flower ? slotBytes(o.flower.slots) : [s("-")]), ...(o.fruit ? slotBytes(o.fruit.slots) : [s("-")])];
  },
  "tree-growth.drive": ([text]) => drive(sOf(text!)),
};
