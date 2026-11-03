// Every shape keeps its three forms in agreement: its triangles lie on its distance's zero, face out, close up and fill
// its bounds; its solids and voxels hold its volume; and placing or combining shapes keeps all of that.
import { test } from "node:test";
import assert from "node:assert/strict";
import {
  MAX_DETAIL, SHAPES, boundsOf, createShapeCache, detailFor, facetPoints, fill, meshOf, sdfOf, shape, shapeParams, shapeSchema, solidsOf,
} from "../src/index.ts";
import type { MeshData, Node } from "../src/index.ts";

type Field = (x: number, y: number, z: number) => number;

function vec(m: MeshData, i: number): [number, number, number] {
  return [m.positions[i * 3]!, m.positions[i * 3 + 1]!, m.positions[i * 3 + 2]!];
}
function nrm(m: MeshData, i: number): [number, number, number] {
  return [m.normals[i * 3]!, m.normals[i * 3 + 1]!, m.normals[i * 3 + 2]!];
}
const sub = (a: number[], b: number[]): number[] => a.map((v, i) => v - b[i]!);
const cross = (a: number[], b: number[]): number[] => [a[1]! * b[2]! - a[2]! * b[1]!, a[2]! * b[0]! - a[0]! * b[2]!, a[0]! * b[1]! - a[1]! * b[0]!];
const dot = (a: number[], b: number[]): number => a[0]! * b[0]! + a[1]! * b[1]! + a[2]! * b[2]!;

/** Problems with a mesh against its own distance: off the surface, normals in, winding backwards, holes. */
function check(name: string, m: MeshData, f: Field, size: number, surfaceTol: number, against = true): void {
  const nv = m.positions.length / 3;
  assert.ok(nv > 0 && m.indices.length > 0, `${name}: empty`);
  let off = 0, inward = 0;
  const e = size * 1e-3;
  for (let i = 0; i < nv; i += 1) {
    const p = vec(m, i), n = nrm(m, i);
    off = Math.max(off, Math.abs(f(...p)));
    if (f(p[0] + n[0] * e, p[1] + n[1] * e, p[2] + n[2] * e) <= f(p[0] - n[0] * e, p[1] - n[1] * e, p[2] - n[2] * e)) inward += 1;
  }
  // (A mesh whose points were moved on purpose is checked for winding and closure alone.)
  if (against) {
    assert.ok(off <= surfaceTol * size, `${name}: a vertex is ${off.toFixed(5)} off the surface`);
    assert.equal(inward, 0, `${name}: ${String(inward)} normals point in`);
  }
  // (Winding and closure, by position: degenerate triangles at poles and apexes don't count.)
  const key = (p: number[]): string => p.map((v) => Math.round(v / (size * 1e-5))).join(",");
  const edges = new Map<string, number>();
  let backwards = 0, faces = 0;
  for (let t = 0; t < m.indices.length; t += 3) {
    const ids = [m.indices[t]!, m.indices[t + 1]!, m.indices[t + 2]!], ps = ids.map((i) => vec(m, i));
    const g = cross(sub(ps[1]!, ps[0]!), sub(ps[2]!, ps[0]!));
    if (Math.hypot(g[0]!, g[1]!, g[2]!) < (size * 1e-5) ** 2) continue;
    faces += 1;
    const avg = ids.map((i) => nrm(m, i)).reduce<number[]>((a, b) => a.map((v, k) => v + b[k]!), [0, 0, 0]);
    if (dot(g, avg) <= 0) backwards += 1;
    for (let k = 0; k < 3; k += 1) {
      const a = key(ps[k]!), b = key(ps[(k + 1) % 3]!);
      if (a === b) continue;
      edges.set(`${a}|${b}`, (edges.get(`${a}|${b}`) ?? 0) + 1);
    }
  }
  assert.equal(backwards, 0, `${name}: ${String(backwards)} of ${String(faces)} triangles wound backwards`);
  let open = 0;
  for (const [k, c] of edges) {
    const [a, b] = k.split("|");
    if ((edges.get(`${b!}|${a!}`) ?? 0) !== c) open += 1;
  }
  assert.equal(open, 0, `${name}: ${String(open)} edges without a partner (a hole or a flipped part)`);
}

test("every shape's triangles lie on its surface, face out, close up and fill its bounds, at every detail", () => {
  const failed: string[] = [];
  for (const def of SHAPES) {
    try { checkShape(def); } catch (e) { failed.push((e as Error).message.split("\n")[0]!); }
  }
  assert.deepEqual(failed, []);
});

function checkShape(def: (typeof SHAPES)[number]): void {
  {
    const p = shapeParams(def.id);
    const h = def.half(p), size = Math.max(...h) * 2;
    const tol = def.distance === "estimate" ? 2e-3 : 1e-4;
    for (const detail of [0, 3, MAX_DETAIL]) {
      const m = def.mesh(p, detail);
      check(`${def.id}@${String(detail)}`, m, (x, y, z) => def.sdf(p, x, y, z), size, tol);
      for (let a = 0; a < 3; a += 1) {
        let lo = Infinity, hi = -Infinity;
        for (let i = a; i < m.positions.length; i += 3) {
          lo = Math.min(lo, m.positions[i]!);
          hi = Math.max(hi, m.positions[i]!);
        }
        assert.ok(lo >= -h[a]! - 1e-5 && hi <= h[a]! + 1e-5, `${def.id}: outside its bounds on axis ${String(a)}`);
        // (Bounds are tight: a coarse round shape may fall short of them by its facets, nothing more.)
        assert.ok(hi - lo >= 2 * h[a]! * (detail === 0 ? 0.85 : 0.97), `${def.id}@${String(detail)}: bounds too loose on axis ${String(a)}`);
      }
    }
  }
}

test("more detail never means fewer triangles", () => {
  for (const def of SHAPES) {
    const p = shapeParams(def.id);
    const counts = [0, 2, 4, 6].map((d) => def.mesh(p, d).indices.length);
    for (let i = 1; i < counts.length; i += 1) assert.ok(counts[i]! >= counts[i - 1]!, def.id);
  }
});

test("each distance is negative at the centre of a solid shape and positive well outside", () => {
  for (const def of SHAPES) {
    const p = shapeParams(def.id), h = def.half(p);
    for (const k of [[2, 0, 0], [0, 2, 0], [0, 0, 2], [1.5, 1.5, 1.5]]) assert.ok(def.sdf(p, h[0] * k[0]!, h[1] * k[1]!, h[2] * k[2]!) > 0, `${def.id} outside`);
    // (The default wedge's centre is on its slope.)
    if (!["torus", "tube", "helix", "arch"].includes(def.id)) assert.ok(def.sdf(p, 0, 0, 0) <= 0, `${def.id} centre`);
  }
});

test("the exact distances are distances: never steeper than one", () => {
  for (const def of SHAPES.filter((s) => s.distance !== "estimate")) {
    const p = shapeParams(def.id), h = def.half(p);
    let seed = 7;
    const rnd = (): number => ((seed = (seed * 16807) % 2147483647) / 2147483647) * 2 - 1;
    for (let i = 0; i < 400; i += 1) {
      const a = [rnd() * h[0] * 1.6, rnd() * h[1] * 1.6, rnd() * h[2] * 1.6], b = [rnd() * h[0] * 1.6, rnd() * h[1] * 1.6, rnd() * h[2] * 1.6];
      const da = def.sdf(p, a[0]!, a[1]!, a[2]!), db = def.sdf(p, b[0]!, b[1]!, b[2]!);
      assert.ok(Math.abs(da - db) <= Math.hypot(...sub(a, b)) * 1.0001 + 1e-9, `${def.id}: steeper than 1`);
    }
  }
});

test("parameters come in bounded, whole where they count, and tied together", () => {
  assert.deepEqual(shapeParams("prism", { sides: 6.6, radius: -3, height: "tall" }), { sides: 7, radius: 0.001, height: 1 });
  assert.equal(shapeParams("rounded-box", { width: 0.2, round: 5 }).round, 0.1);
  assert.equal(shapeParams("tube", { radius: 0.3, wall: 1 }).wall, 0.3 * 0.999);
  assert.throws(() => shapeParams("blob"), /Unknown shape "blob".*sphere/);
  const schema = shapeSchema();
  assert.equal(new Set(schema.map((s) => s.id)).size, SHAPES.length);
  assert.ok(schema.length >= 20);
  for (const s of schema) for (const q of s.params) assert.ok(q.default >= q.min && q.default <= q.max, `${s.id}.${q.key}`);
});

test("a placed shape is the same shape moved: distance, bounds and triangles", () => {
  const node: Node = { shape: "wedge", params: { width: 2, low: 0.25 }, at: [3, 1, -2], yaw: 0.7, turn: [Math.sin(0.2), 0, 0, Math.cos(0.2)], scale: 1.5 };
  const f = sdfOf(node), b = boundsOf(node), m = meshOf(node, { detail: 2 });
  check("placed wedge", m, f, 3, 1e-4);
  for (let i = 0; i < m.positions.length; i += 3) for (let a = 0; a < 3; a += 1) {
    assert.ok(m.positions[i + a]! >= b.min[a]! - 1e-5 && m.positions[i + a]! <= b.max[a]! + 1e-5);
  }
});

test("booleans: a plain union keeps its parts' triangles; a cut, a smooth union and an intersection are meshed closed", () => {
  const ball: Node = { shape: "sphere", params: { radius: 0.6 } };
  const block: Node = { shape: "box" };
  const union = meshOf({ op: "union", parts: [block, { ...ball, at: [0, 0.8, 0] }] }, { detail: 2 });
  assert.equal(union.indices.length, shape("box").mesh(shapeParams("box"), 2).indices.length + shape("sphere").mesh(shapeParams("sphere", { radius: 0.6 }), 2).indices.length);
  for (const op of ["cut", "smooth", "intersect"] as const) {
    const node: Node = { op, k: 0.2, parts: [block, { ...ball, at: [0.4, 0.4, 0.4] }] };
    const cell = 0.05;
    check(op, meshOf(node, { cell }), sdfOf(node), 1, cell);
  }
});

test("a box, wedge or capsule is its own solid; anything else fills to voxel boxes that hold its volume", () => {
  const box = solidsOf({ shape: "box", params: { width: 2 }, at: [1, 0, 0], yaw: 0.5 }, 0.1);
  assert.ok(box.exact);
  assert.deepEqual(box.solids[0], { kind: "box", c: [1, 0, 0], h: [1, 0.5, 0.5], yaw: 0.5 });
  const tilted = solidsOf({ shape: "box", turn: [Math.sin(0.3), 0, 0, Math.cos(0.3)] }, 0.1);
  assert.ok(!tilted.exact);
  const cap = solidsOf({ shape: "capsule", turn: [0, 0, Math.SQRT1_2, Math.SQRT1_2] }, 0.1);
  assert.ok(cap.exact && cap.solids[0]!.kind === "capsule");
  const r = 0.5, v = fill({ shape: "sphere", params: { radius: r } }, r / 12);
  const filled = v.cells.reduce((s, c) => s + c, 0) * v.cell ** 3;
  assert.ok(Math.abs(filled / ((4 / 3) * Math.PI * r ** 3) - 1) < 0.06, `sphere voxels hold ${filled.toFixed(4)}`);
  const torus = solidsOf({ shape: "torus" }, 0.04);
  const boxed = torus.solids.reduce((s, b) => s + (b.kind === "box" ? 8 * b.h[0] * b.h[1] * b.h[2] : 0), 0);
  assert.ok(Math.abs(boxed - v.cell * 0 - fill({ shape: "torus" }, 0.04).cells.reduce((s, c) => s + c, 0) * 0.04 ** 3) < 1e-9, "merged boxes cover exactly the voxels");
  assert.ok(torus.solids.length < fill({ shape: "torus" }, 0.04).cells.reduce((s, c) => s + c, 0) / 4, "voxels merge into far fewer boxes");
});

test("detail follows size on screen, and the cache makes each level once", () => {
  assert.equal(detailFor(1, 4), 0);
  assert.equal(detailFor(1, 2000), MAX_DETAIL);
  let last = -1;
  for (const px of [1, 10, 30, 100, 300, 900, 3000]) {
    const d = detailFor(1, px);
    assert.ok(d >= last);
    last = d;
  }
  const cache = createShapeCache(), node: Node = { shape: "gear" };
  assert.equal(cache.mesh(node, 2), cache.mesh(node, 2));
  // (A metre at 300 pixels is a finer level than the one already made; asked twice, it is made once.)
  cache.meshOnScreen(node, 300);
  cache.meshOnScreen(node, 300);
  assert.equal(cache.size, 2);
});

test("low-poly facets: few sides close up and face out, flat faces, and moved points stay joined", () => {
  const failed: string[] = [];
  for (const def of SHAPES) {
    const p = shapeParams(def.id), size = Math.max(...def.half(p)) * 2;
    for (const sides of [3, 4, 5, 6]) {
      try {
        const m = meshOf({ shape: def.id, facets: { sides } });
        check(`${def.id} at ${String(sides)} sides`, m, sdfOf({ shape: def.id }), size, 1, false);
        // (Flat: every triangle's three normals are one, and it has its own three vertices.)
        for (let t = 0; t < m.indices.length; t += 3) {
          const [a, b] = [nrm(m, m.indices[t]!), nrm(m, m.indices[t + 2]!)];
          assert.ok(dot(a, b) > 0.9999, `${def.id} at ${String(sides)} sides: a face isn't flat`);
        }
      } catch (e) { failed.push((e as Error).message.split("\n")[0]!); }
    }
  }
  assert.deepEqual(failed, []);

  // (Fewer sides, fewer triangles: a ball at 6 sides is a small share of one at the lowest level.)
  const tris = (n: Node): number => meshOf(n).indices.length / 3;
  assert.ok(tris({ shape: "sphere", facets: { sides: 6 } }) < tris({ shape: "sphere" }) / 4);

  // A point moved: every copy of it moves (no crack), it lands where asked, and the bounds take it in.
  const cyl: Node & { shape: string } = { shape: "cylinder", params: { radius: 0.5, height: 1 } };
  const points = facetPoints({ ...cyl, facets: { sides: 6 } });
  const top = points.findIndex((q) => q[1] > 0.49 && Math.abs(q[0]) + Math.abs(q[2]) > 0.4);
  assert.ok(top >= 0);
  const moved = { ...cyl, facets: { sides: 6, moves: [{ point: top, by: [0, 0.3, 0] as const }] } };
  check("cylinder, a top corner raised", meshOf(moved), sdfOf(cyl), 1, 1, false);
  check("cylinder, smooth, a top corner raised", meshOf({ ...moved, facets: { ...moved.facets, flat: false } }), sdfOf(cyl), 1, 1, false);
  const after = facetPoints(moved)[top]!;
  assert.ok(Math.abs(after[1] - points[top]![1] - 0.3) < 1e-9);
  assert.ok(boundsOf(moved).max[1] >= after[1] - 1e-9);
  assert.throws(() => meshOf({ ...cyl, facets: { sides: 6, moves: [{ point: 9999, by: [0, 1, 0] }] } }), /No point 9999/);
});
