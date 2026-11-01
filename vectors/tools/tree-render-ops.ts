// The TypeScript side of tree-render, from keel-modules, drawn with the real keel/lit: what native/keel/test/vectors/tree_render_ops.cpp
// is held to. Empty when that source isn't here (keel-modules.ts). Poses are read from a live tree object with fallers and litter off,
// baked levels from a live forest; a limb is cut from the whole by node, so one made alone has to land on the whole's bits.

import * as lit from "../../packages/lit/src/index.ts";
import { moduleSource } from "./keel-modules.ts";
import { sha } from "./maths-ops.ts";
import { d, dOf, s, sOf, u, uOf, type Op, type Tokens } from "./tokens.ts";
import { growth, grown, limbBase, limbMask, type Frame, type Model, type Slots } from "./tree-growth-ops.ts";

interface Attribute { array: Float32Array; count: number }
interface Geometry { index?: { array: Uint16Array | Uint32Array } | null; attributes: Record<string, Attribute | undefined>; toNonIndexed(): Geometry }
interface Mesh { geometry: Geometry; instanceMatrix: { array: Float32Array }; instanceColor: { array: Float32Array } | null }
interface Group { children: Mesh[] }
interface Look { size: readonly number[]; lift: number; colors?: readonly string[]; green?: string; fall: number }
interface Point { x: number; y: number; z: number; radius: number; gone: boolean }
interface Shard { x: number; y: number; z: number; size: readonly number[]; angle: number; tilt: number; roll: number; tone: number }
interface Render {
  TREE_FEATURES: readonly string[];
  treeFeatures(text: string): Record<string, boolean>;
  smoothstep(a: number, b: number, c: number): number;
  hash32(value: number): number;
  seededRandom(seed: number): () => number;
  breezeAt(elapsed: number, base: number, seed: number): { wind: number; dir: number };
  sway(out: { x: number; z: number }, x: number, y: number, z: number, elapsed: number, wind: number, height: number, dir: number): { x: number; z: number };
  leafFlutter(elapsed: number, wind: number, rank: number, phase: number, along?: number): { droop: number; twist: number; nod: number };
  clearSlot(a: Float32Array, i: number): void;
  writeBox(a: Float32Array, i: number, ...rest: number[]): void;
  writeSlab(a: Float32Array, i: number, ...rest: number[]): void;
  writeVoxel(a: Float32Array, i: number, ...rest: number[]): void;
  writeSegment(a: Float32Array, i: number, p: number[], q: number[], radius: number): void;
  writeBlade(a: Float32Array, i: number, p: number[], n: number[], size: number, motion: unknown, long: number): void;
  writeShard(a: Float32Array, i: number, shard: unknown): void;
  treeShapes(host: unknown): Record<string, Geometry>;
  speciesBlade(host: unknown, id: string): Geometry;
  lightSprig(host: unknown, kind: string, count: number): Geometry;
  needleGeometry(host: unknown, kind: string): Geometry;
  ornamentLook(spec: { kind: string }, species: string): Look;
  rootBreaks(roots: Model["roots"], trunk: number, ground: unknown, seed: number): Array<{ heave: number; burst: number; hang: number }>;
  rootPath(root: Model["roots"][number], trunk: number, ground: unknown, plan: unknown): Point[];
  rootShards(root: Model["roots"][number], index: number, trunk: number, ground: unknown, plan: unknown, seed: number): Shard[];
  crownShade(frame: Frame, slots: Slots): Float32Array;
  createTreeRender(host: unknown, model: Model, options: unknown): { meshes: Record<string, Mesh | null>; update(frame: Frame, year: unknown, motion: unknown): void };
  createForest(host: unknown, options: unknown): { group: Group; update(input: unknown): void; dispose(): void };
  forestPlaces(input: unknown): Array<{ x: number; y: number; z: number; yaw: number; scale: number; variant: number; tint: number }>;
}

export const render = (await moduleSource("tree-render")) as Render | null;

const orNone = (a: Float32Array | null | undefined): string => (a && a.length > 0 ? sha(a) : s("-"));
const toTokens = (a: readonly number[]): Tokens => [u(a.length), sha(new Float64Array(a))];

function groundOf(g: Record<string, unknown> | undefined): unknown {
  if (!g) return undefined;
  const out: Record<string, unknown> = { ...g };
  if (Array.isArray(g.lip)) { const [r, a] = g.lip as number[]; out.lip = (angle: number): number => r! + a! * Math.sin(3 * angle); }
  if (Array.isArray(g.surface)) { const [r, a, b] = g.surface as number[]; out.surface = (angle: number, y: number): number => r! + a! * Math.cos(angle * 2) + b! * y; }
  return out;
}

function meshTokens(g: Geometry): Tokens {
  const a = g.attributes;
  return [u(a.position!.array.length), orNone(a.position?.array), orNone(a.normal?.array), orNone(a.color?.array), g.index ? sha(new Uint8Array(new Uint32Array(g.index.array).buffer)) : s("-")];
}

function shapeNamed(name: string): Geometry {
  const r = render!;
  if (name.startsWith("sprig:")) { const [, kind, count] = name.split(":"); return r.lightSprig(lit, kind!, Number(count)); }
  if (name.startsWith("needle:")) return r.needleGeometry(lit, name.slice(7));
  if (name.startsWith("species:")) return r.speciesBlade(lit, name.slice(8));
  return r.treeShapes(lit)[name]!;
}

function write(kind: string, a: number[]): Tokens {
  const r = render!, m = new Float32Array(32).fill(7);
  const n = (i: number): number => a[i]!;
  if (kind === "clear") r.clearSlot(m, 1);
  if (kind === "box") r.writeBox(m, 1, ...a);
  if (kind === "slab") r.writeSlab(m, 1, ...a);
  if (kind === "voxel") r.writeVoxel(m, 1, ...a);
  if (kind === "segment") r.writeSegment(m, 1, a.slice(0, 3), a.slice(3, 6), n(6));
  if (kind === "blade") r.writeBlade(m, 1, a.slice(0, 3), a.slice(3, 6), n(6), { droop: n(7), twist: n(8), nod: n(9) }, n(10));
  if (kind === "shard") r.writeShard(m, 1, { x: n(0), y: n(1), z: n(2), size: a.slice(3, 6), angle: n(6), tilt: n(7), roll: n(8), tone: 1 });
  return [sha(m)];
}

function roots(text: string, trunk: number, groundText: string, seed: number): Tokens {
  const r = render!, model = grown(text), ground = groundOf(JSON.parse(groundText) as Record<string, unknown>);
  const plans = r.rootBreaks(model.roots, trunk, ground, seed);
  const numbers: number[] = [];
  model.roots.forEach((root, i) => {
    const plan = plans[i]!;
    numbers.push(plan.heave, plan.burst, plan.hang);
    for (const p of r.rootPath(root, trunk, ground, plan)) numbers.push(p.x, p.y, p.z, p.radius, p.gone ? 1 : 0);
    for (const p of r.rootShards(root, i, trunk, ground, plan, seed)) numbers.push(p.x, p.y, p.z, p.size[0]!, p.size[1]!, p.size[2]!, p.angle, p.tilt, p.roll, p.tone);
  });
  return toTokens(numbers);
}

function posed(text: string, cycle: number, yearText: string, motion: string, drawText: string): { model: Model; meshes: Record<string, Mesh | null> } {
  const model = grown(text), draw = JSON.parse(drawText) as Record<string, unknown>;
  const tree = render!.createTreeRender(lit, model, { ...draw, ground: groundOf(draw.ground as Record<string, unknown> | undefined), features: `${(draw.features as string | undefined) ?? ""},-fallers,-litter` });
  tree.update(growth!.treeFrame(model, cycle), growth!.yearState(JSON.parse(yearText)), JSON.parse(motion));
  return { model, meshes: tree.meshes };
}

function pose(text: string, cycle: number, year: string, motion: string, draw: string): Tokens {
  const { meshes: m } = posed(text, cycle, year, motion, draw);
  const matrix = (mesh: Mesh | null | undefined): string => orNone(mesh?.instanceMatrix.array);
  return [matrix(m.wood), matrix(m.leaves), matrix(m.flowers), matrix(m.fruit), matrix(m.snow), matrix(m.shards), orNone(m.wood?.instanceColor?.array), orNone(m.leaves?.instanceColor?.array), orNone(m.shards?.instanceColor?.array)];
}

function poseLimb(text: string, cycle: number, year: string, motion: string, draw: string, k: number): Tokens {
  const { model, meshes: m } = posed(text, cycle, year, motion, draw);
  const base = limbBase(model, k);
  if (base < 0) return [u(0)];
  const mask = limbMask(model, base);
  const nodes: number[] = [], slots: number[] = [];
  for (let node = 0; node < model.count; node += 1) if (mask[node]) nodes.push(node);
  for (let i = 0; i < model.leaves.count; i += 1) if (mask[model.leaves.node[i]!]) slots.push(i);
  const pick = (a: Float32Array | undefined, ids: number[], size: number): Float32Array | null => {
    if (!a) return null;
    const out = new Float32Array(ids.length * size);
    ids.forEach((id, i) => { out.set(a.subarray(id * size, id * size + size), i * size); });
    return out;
  };
  return [u(base), u(nodes.length), u(m.leaves ? slots.length : 0), orNone(pick(m.wood?.instanceMatrix.array, nodes, 16)), orNone(pick(m.leaves?.instanceMatrix.array, slots, 16)), orNone(pick(m.wood?.instanceColor?.array, nodes, 3)), orNone(pick(m.leaves?.instanceColor?.array, slots, 3))];
}

// ---------------------------------------------------------------- baked levels

const SPECS = [{ wood: 0.012, sides: 9, leaves: 6000, fill: 4 }, { wood: 0.025, sides: 6, leaves: 1600, fill: 1 }, { wood: 0.03, sides: 3, leaves: 280, fill: 1 }] as const;
const SPRIGS = [24, 9, 4];
const REST = { bloom: 0, petals: 0, fruit: 0, fruitDrop: 0, withered: false, leaf: 1, color: 0, drop: 0, litter: 0, flush: 0 };
/** Stands inside each level: the first two end at 11.7 and 26, the last at 57. */
const VIEW = [5, 20, 40];
const NAMES = ["position", "normal", "color", "aLeaf", "aStalk", "aWind"] as const;
const SIZES = [3, 3, 3, 2, 3, 1];

function baked(model: Model, frame: Frame, colors: unknown, level: number): { forest: ReturnType<Render["createForest"]>; geometry: Geometry } {
  const forest = render!.createForest(lit, { variants: [{ model, frame, colors }], places: [{ x: 0, y: 0, z: 0, yaw: 0, scale: 1, variant: 0, tint: 1 }] });
  forest.update({ camera: { position: { x: VIEW[level]!, y: 0, z: 0 } }, year: REST, elapsed: 0, wind: 0 });
  return { forest, geometry: forest.group.children[0]!.geometry };
}

const leafy = (frame: Frame, node: number, limit: number): boolean => frame.grow[node]! > 0.25 && frame.dead[node]! < 0.25 && frame.fall[node] === 0 && frame.tips[node]! <= limit;
const needly = (id: string): boolean => id === "pine" || id === "spruce" || id === "redwood";

function bake(text: string, cycle: number, colorsText: string, level: number): Tokens {
  const model = grown(text), frame = growth!.treeFrame(model, cycle);
  const { forest, geometry } = baked(model, frame, JSON.parse(colorsText), level);
  const a = geometry.attributes;
  const out = [u(a.aWind!.array.length), u(pieces(model, frame, level, a.aWind!.array.length).length), ...NAMES.map((name) => orNone(a[name]!.array))];
  forest.dispose();
  return out;
}

interface Piece { kind: "wood" | "clump" | "leaf"; node: number; count: number }

/** The mesh as pieces, walked by the rules that make it: everything that isn't wood or a leaf is a clump. */
function pieces(model: Model, frame: Frame, level: number, total: number): Piece[] {
  const spec = SPECS[level]!, needles = needly(model.species.id);
  const woodVerts = (lit.cylinder(0.5, 0.5, 1, spec.sides, 1) as unknown as Geometry).toNonIndexed().attributes.position!.count;
  const blade = needles ? render!.lightSprig(lit, model.species.id, SPRIGS[level]!) : render!.speciesBlade(lit, model.species.id);
  const bladeVerts = blade.attributes.position!.count;
  const out: Piece[] = [];
  for (let node = 0; node < model.count; node += 1) {
    if (frame.grow[node]! < 0.5 || frame.fall[node]! > 0 || frame.rot[node]! > 0.5 || frame.radius[node]! < spec.wood) continue;
    out.push({ kind: "wood", node, count: woodVerts });
  }
  const leaves: Piece[] = [];
  const stride = Math.max(1, Math.ceil(model.leaves.count / spec.leaves));
  const limit = needles ? 40 : model.species.evergreen ? 7 : 2.6;
  for (let i = 0; i < model.leaves.count; i += stride) {
    const node = model.leaves.node[i]!;
    if (leafy(frame, node, limit)) leaves.push({ kind: "leaf", node, count: bladeVerts * (stride === 1 && !needles ? spec.fill : 1) });
  }
  const used = [...out, ...leaves].reduce((n, piece) => n + piece.count, 0);
  const ball = (lit.icosahedron(1, 1) as unknown as Geometry).attributes.position!.count;
  for (let left = total - used; left > 0; left -= ball) out.push({ kind: "clump", node: -1, count: ball });
  return [...out, ...leaves];
}

function bakeLimb(text: string, cycle: number, colorsText: string, level: number, k: number): Tokens {
  const model = grown(text), base = limbBase(model, k);
  if (base < 0) return [u(0)];
  const frame = growth!.treeFrame(model, cycle), mask = limbMask(model, base);
  const { forest, geometry } = baked(model, frame, JSON.parse(colorsText), level);
  const a = geometry.attributes, all = pieces(model, frame, level, a.aWind!.array.length);
  const kept: Piece[] = [];
  const runs: Array<[number, number]> = [];
  let at = 0;
  for (const piece of all) {
    if (piece.node >= 0 && mask[piece.node]) { kept.push(piece); runs.push([at, piece.count]); }
    at += piece.count;
  }
  const vertices = kept.reduce((n, piece) => n + piece.count, 0);
  const cut = NAMES.map((name, n) => {
    const size = SIZES[n]!, from = a[name]!.array, out = new Float32Array(vertices * size);
    let to = 0;
    for (const [start, count] of runs) { out.set(from.subarray(start * size, (start + count) * size), to); to += count * size; }
    return orNone(out);
  });
  forest.dispose();
  return [u(base), u(vertices), u(kept.length), ...cut];
}

function places(text: string): Tokens {
  const input = JSON.parse(text) as Record<string, unknown>;
  const list = render!.forestPlaces({ ...input, height: (x: number, z: number): number | null => (x + z * 0.5 > 30 ? null : Math.sin(x * 0.1) * 2 + z * 0.01) });
  return [u(list.length), toTokens(list.flatMap((p) => [p.x, p.y, p.z, p.yaw, p.scale, p.variant, p.tint]))[1]!];
}

function shared(text: string, cycle: number, colorsText: string): Tokens {
  const r = render!, model = grown(text), frame = growth!.treeFrame(model, cycle), colors = JSON.parse(colorsText) as unknown;
  const first = baked(model, frame, colors, 2), second = baked(model, frame, colors, 2);
  const out = [s(r.treeShapes(lit) === r.treeShapes(lit) ? "same" : "two"), s(r.speciesBlade(lit, model.species.id) === r.speciesBlade(lit, model.species.id) ? "same" : "two"), s(first.geometry === second.geometry ? "same" : "two")];
  first.forest.dispose();
  second.forest.dispose();
  return out;
}

export const TREE_RENDER_OPS: Record<string, Op> = render === null ? {} : {
  "tree-render.features": ([text]) => { const f = render.treeFeatures(sOf(text!)); return [s(render.TREE_FEATURES.map((name) => (f[name] ? "1" : "0")).join(""))]; },
  "tree-render.math": ([a, b, c]) => [d(render.smoothstep(dOf(a!), dOf(b!), dOf(c!))), u(render.hash32(dOf(c!)))],
  "tree-render.random": ([seed]) => { const random = render.seededRandom(dOf(seed!)); return [d(random()), d(random()), d(random()), d(random())]; },
  "tree-render.wind": ([text]) => {
    const [e, w, seed, x, y, z, h, dir, rank, phase] = JSON.parse(sOf(text!)) as [number, number, number, number, number, number, number, number, number, number];
    const b = render.breezeAt(e, w, seed), o = render.sway({ x: 0, z: 0 }, x, y, z, e, w, h, dir), one = render.leafFlutter(e, w, rank, phase), two = render.leafFlutter(e, w, rank, phase, x);
    return [b.wind, b.dir, o.x, o.z, one.droop, one.twist, one.nod, two.droop, two.twist, two.nod].map(d);
  },
  "tree-render.write": ([kind, args]) => write(sOf(kind!), JSON.parse(sOf(args!)) as number[]),
  "tree-render.shape": ([name]) => meshTokens(shapeNamed(sOf(name!))),
  "tree-render.look": ([kind, species]) => { const l = render.ornamentLook({ kind: sOf(kind!) }, sOf(species!)); return [d(l.size[0]!), d(l.size[1]!), d(l.size[2]!), d(l.lift), s(`${(l.colors ?? []).map((c) => `${c},`).join("")}|${l.green ?? ""}`), d(l.fall)]; },
  "tree-render.roots": ([text, trunk, ground, seed]) => roots(sOf(text!), dOf(trunk!), sOf(ground!), dOf(seed!)),
  "tree-render.shade": ([text, cycle]) => { const m = grown(sOf(text!)); return [orNone(render.crownShade(growth!.treeFrame(m, dOf(cycle!)), m.leaves))]; },
  "tree-render.pose": ([text, cycle, year, motion, draw]) => pose(sOf(text!), dOf(cycle!), sOf(year!), sOf(motion!), sOf(draw!)),
  "tree-render.pose-limb": ([text, cycle, year, motion, draw, k]) => poseLimb(sOf(text!), dOf(cycle!), sOf(year!), sOf(motion!), sOf(draw!), uOf(k!)),
  "tree-render.bake": ([text, cycle, colors, level]) => bake(sOf(text!), dOf(cycle!), sOf(colors!), uOf(level!)),
  "tree-render.bake-limb": ([text, cycle, colors, level, k]) => bakeLimb(sOf(text!), dOf(cycle!), sOf(colors!), uOf(level!), uOf(k!)),
  "tree-render.places": ([text]) => places(sOf(text!)),
  "tree-render.shared": ([text, cycle, colors]) => shared(sOf(text!), dOf(cycle!), sOf(colors!)),
};
