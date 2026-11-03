// The TypeScript side of packages/shapes: what native/keel/test/vectors/shapes_ops.cpp is held to. A node goes in as the
// JSON an editor or an agent writes, so both sides read the same model.

import { SHAPES, boundsOf, detailFor, facetPoints, fill, meshOf, reachOf, sdfOf, shape, shapeParams, solidsOf, voxelBoxes } from "../../packages/shapes/src/index.ts";
import type { MeshData, Node, PlacedSolid, ShapeNode } from "../../packages/shapes/src/index.ts";
import { drawer, sha } from "./maths-ops.ts";
import { d, dOf, s, sOf, u, uOf, type Op } from "./tokens.ts";

const f64 = (a: number[]): Float64Array => new Float64Array(a);
const meshTokens = (m: MeshData): string[] => [u(m.positions.length / 3), u(m.indices.length / 3), sha(m.positions), sha(m.normals), sha(m.indices)];
const KIND = { box: 0, wedge: 1, capsule: 2 } as const;
function solidNumbers(list: readonly PlacedSolid[]): number[] {
  const out: number[] = [];
  for (const o of list) {
    if (o.kind === "capsule") out.push(KIND.capsule, ...o.a, ...o.b, o.r);
    else out.push(KIND[o.kind], ...o.c, ...o.h, o.kind === "wedge" ? o.low : 0, o.yaw);
  }
  return out;
}
/** Distances at `count` points drawn over a box half again as large as `half` round `mid`. */
function sampled(field: (x: number, y: number, z: number) => number, mid: readonly number[], half: readonly number[], seed: number, count: number): number[] {
  const r = drawer(seed), out: number[] = [];
  for (let i = 0; i < count; i += 1) {
    const a = r(), b = r(), c = r();
    out.push(field(mid[0]! + (a * 2 - 1) * half[0]! * 1.5, mid[1]! + (b * 2 - 1) * half[1]! * 1.5, mid[2]! + (c * 2 - 1) * half[2]! * 1.5));
  }
  return out;
}

export const SHAPES_OPS: Record<string, Op> = {
  "shapes.schema": ([id]) => {
    const def = shape(sOf(id!)), out = [s(def.label), s(def.family), s(def.distance), u(def.params.length)];
    for (const p of def.params) out.push(s(p.key), s(p.label), d(p.min), d(p.max), d(p.default), u(p.step ?? 0), s(p.unit));
    return out;
  },
  "shapes.params": ([id, input]) => Object.values(shapeParams(sOf(id!), JSON.parse(sOf(input!)) as Record<string, unknown>)).map(d),
  "shapes.sdf": ([id, input, seed, count]) => {
    const def = shape(sOf(id!)), p = shapeParams(sOf(id!), JSON.parse(sOf(input!)) as Record<string, unknown>), h = def.half(p);
    return [sha(f64([...h, ...sampled((x, y, z) => def.sdf(p, x, y, z), [0, 0, 0], h, uOf(seed!), uOf(count!))]))];
  },
  "shapes.mesh": ([id, input, detail, exact]) => {
    const p = shapeParams(sOf(id!), JSON.parse(sOf(input!)) as Record<string, unknown>), n = uOf(detail!);
    return meshTokens(shape(sOf(id!)).mesh(p, uOf(exact!) ? { sides: n } : n));
  },
  "shapes.node": ([json, detail]) => {
    const node = JSON.parse(sOf(json!)) as Node, b = boundsOf(node);
    const mid = [0, 1, 2].map((i) => (b.min[i]! + b.max[i]!) / 2), half = [0, 1, 2].map((i) => (b.max[i]! - b.min[i]!) / 2);
    return [...b.min.map(d), ...b.max.map(d), ...meshTokens(meshOf(node, { detail: uOf(detail!) })), sha(f64(sampled(sdfOf(node), mid, half, 7, 400)))];
  },
  "shapes.node.cell": ([json, detail, cell]) => meshTokens(meshOf(JSON.parse(sOf(json!)) as Node, { detail: uOf(detail!), cell: dOf(cell!) })),
  "shapes.facets": ([json, sides]) => {
    const node = JSON.parse(sOf(json!)) as ShapeNode, points = facetPoints(node, uOf(sides!));
    return [u(points.length), sha(f64(points.flat())), d(node.facets ? reachOf(node.facets) : 0)];
  },
  "shapes.solids": ([json, cell]) => {
    const { exact, solids } = solidsOf(JSON.parse(sOf(json!)) as Node, dOf(cell!));
    return [u(exact ? 1 : 0), u(solids.length), sha(f64(solidNumbers(solids)))];
  },
  "shapes.fill": ([json, cell]) => {
    const v = fill(JSON.parse(sOf(json!)) as Node, dOf(cell!));
    const boxes = voxelBoxes(v);
    return [...v.size.map(u), ...v.origin.map(d), sha(v.cells), u(boxes.length), sha(f64(solidNumbers(boxes.map((b) => ({ ...b, yaw: 0 })))))];
  },
  "shapes.detail": ([size, ppm]) => [u(detailFor(dOf(size!), dOf(ppm!)))],
  "shapes.error": ([json]) => {
    try {
      meshOf(JSON.parse(sOf(json!)) as Node);
      return [s("ok")];
    } catch (e) {
      return [s((e as Error).message)];
    }
  },
};

// ---------------------------------------------------------------- the cases

/** Parameters for a shape drawn inside (and a little past) each one's range, as the JSON an editor would send. */
function drawnParams(id: string, seed: number): string {
  const r = drawer(seed), out: Record<string, number> = {};
  for (const p of shape(id).params) out[p.key] = p.min + (Math.min(p.max, 4) - p.min) * (r() * 1.2 - 0.1);
  return JSON.stringify(out);
}

const NODES: readonly Node[] = [
  { shape: "sphere", at: [1, 2, 3], scale: 2 },
  { shape: "box", params: { width: 2, height: 0.5, depth: 1 }, yaw: 0.7 },
  { shape: "cylinder", turn: [0.2, 0.1, -0.3, 0.927361849549570], yaw: -1.1, at: [-0.5, 0, 2] },
  { shape: "wedge", params: { low: 0.3 }, yaw: 3.0, scale: 0.5 },
  { op: "union", parts: [{ shape: "box" }, { shape: "sphere", at: [0, 0.8, 0] }, { shape: "gear", at: [0, -0.7, 0], yaw: 0.2 }] },
  { op: "union", scale: 1.5, yaw: 0.4, parts: [{ shape: "capsule", turn: [0.70710678118654752, 0, 0, 0.70710678118654752] }, { shape: "torus", at: [0, 0.4, 0] }] },
  { op: "smooth", k: 0.3, parts: [{ shape: "sphere", at: [-0.35, 0, 0] }, { shape: "sphere", at: [0.35, 0, 0] }] },
  { op: "smooth", parts: [{ shape: "box", params: { width: 0.8, height: 0.8, depth: 0.8 } }, { shape: "cylinder", params: { radius: 0.25, height: 1.6 } }, { shape: "cone", at: [0, 0.8, 0] }] },
  { op: "cut", parts: [{ shape: "rounded-box", params: { round: 0.2 } }, { shape: "sphere", params: { radius: 0.62 } }] },
  { op: "intersect", yaw: 0.9, at: [0.5, 0, 0], parts: [{ shape: "box" }, { shape: "sphere", params: { radius: 0.66 } }] },
  { op: "cut", parts: [{ op: "union", parts: [{ shape: "tube" }, { shape: "dome", at: [0, 0.75, 0] }] }, { shape: "arch", params: { width: 2, height: 1, depth: 2 }, yaw: 1.5707963267948966 }] },
  { shape: "sphere", facets: { sides: 6 } },
  { shape: "cylinder", facets: { sides: 5, flat: false, moves: [{ point: 0, by: [0, -0.2, 0] }, { point: 3, by: [0.1, 0.05, -0.1] }, { point: 3, by: [0.05, 0, 0] }] } },
  { shape: "cone", facets: { sides: 3, moves: [{ point: 1, by: [0.3, 0, 0] }] }, yaw: 0.3 },
  { shape: "torus", facets: { sides: 7, flat: true }, scale: 3 },
  { op: "union", parts: [{ shape: "helix", facets: { sides: 4 } }, { shape: "superquadric", params: { e1: 1.6, e2: 0.2 } }] },
];

const SOLIDS: readonly (readonly [Node, number])[] = [
  [{ shape: "sphere", at: [1, 2, 3], scale: 2 }, 0.25],
  [{ shape: "box", yaw: 0.6, at: [0, 1, 0], scale: 1.5 }, 0.25],
  [{ shape: "box", turn: [0.2, 0, 0, 0.9797958971132712] }, 0.2],
  [{ shape: "wedge", params: { low: 0.5 }, yaw: -2 }, 0.25],
  [{ shape: "capsule", turn: [0, 0, 0.3826834323650898, 0.9238795325112867], at: [0, 0, 1] }, 0.25],
  [{ shape: "cylinder" }, 0.2],
  [{ shape: "torus" }, 0.1],
  [{ op: "union", parts: [{ shape: "box" }, { shape: "sphere", at: [0, 0.8, 0] }] }, 0.15],
  [{ op: "cut", parts: [{ shape: "box" }, { shape: "sphere", params: { radius: 0.6 } }] }, 0.1],
];

const ERRORS: readonly Node[] = [
  { shape: "teapot" },
  { shape: "sphere", facets: { sides: 6, moves: [{ point: 1000000, by: [0, 1, 0] }] } },
  { shape: "sphere", facets: { sides: 6, moves: [{ point: 1.5, by: [0, 1, 0] }] } },
  { shape: "sphere", facets: { sides: 6, moves: [{ point: -1, by: [0, 1, 0] }] } },
  { op: "smooth", parts: [] },
  { op: "union", parts: [] },
];

export const shapesCases = (line: (op: string, input: string[]) => string): string[] => {
  const out: string[] = [];
  const ids = SHAPES.map((x) => x.id);
  for (const id of ids) out.push(line("shapes.schema", [s(id)]));
  for (const id of ids) {
    const keys = shape(id).params.map((p) => p.key);
    const all = (v: unknown): string => JSON.stringify(Object.fromEntries(keys.map((k) => [k, v])));
    for (const input of ["{}", all(-5), all(1000), all("2"), all(0), drawnParams(id, 3), drawnParams(id, 4)]) out.push(line("shapes.params", [s(id), s(input)]));
    for (const [input, seed] of [["{}", 1], [drawnParams(id, 5), 2], [drawnParams(id, 6), 3]] as const) out.push(line("shapes.sdf", [s(id), s(input), u(seed), u(300)]));
    for (let level = 0; level <= 6; level += 1) out.push(line("shapes.mesh", [s(id), s("{}"), u(level), u(0)]));
    for (const sides of [3, 5, 6, 17]) out.push(line("shapes.mesh", [s(id), s("{}"), u(sides), u(1)]));
    for (const seed of [7, 8]) out.push(line("shapes.mesh", [s(id), s(drawnParams(id, seed)), u(2), u(0)]));
  }
  for (const node of NODES) for (const level of [0, 3]) out.push(line("shapes.node", [s(JSON.stringify(node)), u(level)]));
  for (const node of NODES.slice(6, 11)) out.push(line("shapes.node.cell", [s(JSON.stringify(node)), u(2), d(0.07)]));
  for (const node of NODES.filter((n): n is ShapeNode => "shape" in n)) for (const sides of [3, 8]) out.push(line("shapes.facets", [s(JSON.stringify(node)), u(sides)]));
  for (const [node, cell] of SOLIDS) out.push(line("shapes.solids", [s(JSON.stringify(node)), d(cell)]), line("shapes.fill", [s(JSON.stringify(node)), d(cell)]));
  for (const [size, ppm] of [[1, 1], [1, 7.99], [1, 8], [0.5, 100], [2, 200], [10, 99], [10, 100], [0, 5], [3, Infinity]] as const) out.push(line("shapes.detail", [d(size), d(ppm)]));
  for (const node of ERRORS) out.push(line("shapes.error", [s(JSON.stringify(node))]));
  return out;
};
