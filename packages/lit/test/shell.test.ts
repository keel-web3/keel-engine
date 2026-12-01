// Interior sets (src/geometry/shell.ts): open edges, the watertight set builder, the set loader.
import assert from "node:assert/strict";
import { test } from "node:test";
import { Attribute, Geometry, buildSet, buildSetSteps, createSetLoader, openEdges, runSync } from "../src/index.ts";

/** Quads (four corners each, counter-clockwise from the front) as one indexed geometry, each with its own vertices. */
function quads(list: number[][][]): Geometry {
  const pos: number[] = [], nor: number[] = [], idx: number[] = [];
  for (const q of list) {
    const i = pos.length / 3;
    for (const v of q) { pos.push(...v); nor.push(0, 1, 0); }
    idx.push(i, i + 1, i + 2, i, i + 2, i + 3);
  }
  const g = new Geometry();
  g.setAttribute("position", new Attribute(new Float32Array(pos), 3));
  g.setAttribute("normal", new Attribute(new Float32Array(nor), 3));
  g.setIndex(idx);
  return g;
}
const floor = (x0: number, x1: number, z0: number, z1: number) => [[x0, 0, z0], [x0, 0, z1], [x1, 0, z1], [x1, 0, z0]];

test("openEdges: two strips welded by position share their seam; a T-junction stays open", () => {
  // one long panel x 0..1, z 0..2 beside two short ones x 1..2 (z 0..1, 1..2): a T-junction along x = 1
  const g = quads([floor(0, 1, 0, 2), floor(1, 2, 0, 1), floor(1, 2, 1, 2)]);
  const open = openEdges(g);
  const p = g.attributes.position!.array;
  const onSeam = open.filter((e) => p[e.a * 3] === 1 && p[e.b * 3] === 1);
  assert.equal(onSeam.length, 3, "the long edge and both short edges along x = 1 are open (a T-junction)");
  // two strips with matching vertices: their seam is closed
  const h = quads([floor(0, 1, 0, 1), floor(1, 2, 0, 1)]);
  const hp = h.attributes.position!.array;
  assert.equal(openEdges(h).filter((e) => hp[e.a * 3] === 1 && hp[e.b * 3] === 1).length, 0);
  assert.equal(openEdges(h).length, 6);
});

import type { SetRecipe } from "../src/index.ts";

/** Every triangle faces into the air: its normal points from the face towards a point known to be inside. */
function facesInward(g: Geometry, inside: (p: number[]) => boolean): boolean {
  const p = g.attributes.position!.array, idx = g.index!.array;
  for (let t = 0; t < idx.length; t += 3) {
    const [a, b, c] = [idx[t]!, idx[t + 1]!, idx[t + 2]!].map((i) => [p[i * 3]!, p[i * 3 + 1]!, p[i * 3 + 2]!]);
    const e1 = a!.map((v, k) => b![k]! - v), e2 = a!.map((v, k) => c![k]! - v);
    const n = [e1[1]! * e2[2]! - e1[2]! * e2[1]!, e1[2]! * e2[0]! - e1[0]! * e2[2]!, e1[0]! * e2[1]! - e1[1]! * e2[0]!];
    const m = [0, 1, 2].map((k) => (a![k]! + b![k]! + c![k]!) / 3 + n[k]! * 1e-3 / Math.hypot(...n));
    if (Math.hypot(...n) > 1e-9 && !inside(m)) return false;
  }
  return true;
}

const TUBE: SetRecipe["pieces"][number] = { kind: "prism", id: "tube", group: "tube", profile: [[-4, 0], [4, 0], [4, 3], [0, 4], [-4, 3]], z: [-40, 0], step: 10, open: ["end"] };

test("buildSet: a minimal corridor is closed but for its declared mouth, and faces inward", () => {
  const { groups, report } = buildSet({ name: "corridor", pieces: [TUBE] });
  const g = groups.tube!;
  assert.equal(report.openSeams, 0);
  assert.equal(report.cells, 4);
  // the only open edges are the mouth's rim at z = 0
  const p = g.attributes.position!.array;
  const open = openEdges(g);
  assert.ok(open.length > 0 && open.every((e) => p[e.a * 3 + 2] === 0 && p[e.b * 3 + 2] === 0), "open edges only round the mouth");
  assert.ok(facesInward(g, ([x, y, z]) => Math.abs(x!) < 4 && y! > 0 && y! < 4 && z! > -40 && z! < 0.01));
  assert.equal(g.attributes.aShell!.itemSize, 4);
  // closed at both ends: no open edge at all
  assert.equal(openEdges(buildSet({ name: "sealed", pieces: [{ ...TUBE, open: [] }] }).groups.tube!).length, 0);
});

test("buildSet: a room with a portal is cut exactly to the connecting piece; together they are closed", () => {
  const room = { kind: "room", id: "hall", group: "hall", material: 1, min: [5, 0, -30], max: [20, 3, -14] } as const;
  // a side bore 2 m wide, 2.5 m tall, from inside the tube (x 3) into the hall (x 6)
  const bore = { kind: "sweep", id: "bore", group: "tube", material: 2, left: [[3, -21], [6, -21]], right: [[3, -23], [6, -23]], floor: 0, height: 2.5 } as const;
  const { groups, report } = buildSet({ name: "hall", pieces: [{ ...TUBE, open: [] }, room, bore], portals: [["tube", "bore"], ["hall", "bore"]] });
  assert.deepEqual(report.overlaps.map((o) => [...o].sort()).sort(), [["bore", "hall"], ["bore", "tube"]]);
  // the two groups welded together have no open edge: the holes are exactly the bore's section
  const merged = new Geometry(), pos: number[] = [], idx: number[] = [];
  for (const g of Object.values(groups)) {
    const base = pos.length / 3;
    pos.push(...g.attributes.position!.array);
    idx.push(...Array.from(g.index!.array, (i) => i + base));
  }
  merged.setAttribute("position", new Attribute(new Float32Array(pos), 3));
  merged.setIndex(idx);
  assert.equal(openEdges(merged).length, 0);
  // the hall's own wall at x = 5 has a hole exactly 2 x 2.5 m: its area is the wall's less the bore's section
  const hp = groups.hall!.attributes.position!.array, hi = groups.hall!.index!.array;
  let area = 0;
  for (let t = 0; t < hi.length; t += 3) {
    const v = [hi[t]!, hi[t + 1]!, hi[t + 2]!].map((i) => [hp[i * 3]!, hp[i * 3 + 1]!, hp[i * 3 + 2]!]);
    if (!v.every((q) => Math.abs(q[0]! - 5) < 1e-6)) continue;
    area += Math.abs((v[1]![1]! - v[0]![1]!) * (v[2]![2]! - v[0]![2]!) - (v[1]![2]! - v[0]![2]!) * (v[2]![1]! - v[0]![1]!)) / 2;
  }
  assert.ok(Math.abs(area - (16 * 3 - 2 * 2.5)) < 1e-4, `hall wall area ${area}`);
});

test("buildSet: fails loudly on an undeclared overlap or contact, a portal that does not open, a repeated id", () => {
  const room = { kind: "room", id: "hall", group: "hall", min: [5, 0, -30], max: [20, 3, -14] } as const;
  const bore = { kind: "sweep", id: "bore", group: "tube", left: [[3, -21], [6, -21]], right: [[3, -23], [6, -23]], floor: 0, height: 2.5 } as const;
  assert.throws(() => buildSet({ name: "x", pieces: [TUBE, room, bore], portals: [["tube", "bore"]] }), /"bore" and "hall" overlap or touch with no portal/);
  // a bore stopping 1 cm short of the hall: the portal does not open
  const short = { ...bore, left: [[3, -21], [4.99, -21]], right: [[3, -23], [4.99, -23]] } as const;
  assert.throws(() => buildSet({ name: "x", pieces: [TUBE, room, short], portals: [["tube", "bore"], ["hall", "bore"]] }), /portal between "bore" and "hall" does not open/);
  // pieces that only touch are joined there, so they need a portal too
  assert.throws(() => buildSet({ name: "x", pieces: [TUBE, { ...room, min: [4, 0, -30] }] }), /"hall" and "tube" overlap or touch/);
  assert.throws(() => buildSet({ name: "x", pieces: [TUBE, { ...TUBE, id: "tube" }] }), /two pieces are "tube"/);
});

test("createSetLoader: builds once per key, shares, persists, disposes", () => {
  const loader = createSetLoader();
  let builds = 0;
  const recipe = () => { builds++; return { name: "c", pieces: [TUBE] }; };
  const a = loader.acquire("scene-1", recipe), b = loader.acquire("scene-1", recipe);
  assert.equal(a, b);
  assert.equal(builds, 1);
  loader.persist("scene-1");
  loader.release("scene-1"); loader.release("scene-1");
  assert.equal(loader.acquire("scene-1", recipe), a, "a persisted set survives its users");
  assert.equal(builds, 1);
  loader.acquire("scene-2", recipe);
  assert.equal(builds, 2);
  loader.dispose();
  assert.notEqual(loader.acquire("scene-1", recipe), a);
});

test("buildSetSteps / acquireSteps: the same set as buildSet / acquire, shared with it", () => {
  const room = { kind: "room", id: "hall", group: "hall", min: [5, 0, -30], max: [20, 3, -14] } as const;
  const bore = { kind: "sweep", id: "bore", group: "tube", left: [[3, -21], [6, -21]], right: [[3, -23], [6, -23]], floor: 0, height: 2.5 } as const;
  const recipe = { name: "x", pieces: [TUBE, room, bore], portals: [["tube", "bore"], ["hall", "bore"]] } as const;
  const a = buildSet(recipe as any), b = runSync(buildSetSteps(recipe as any));
  assert.deepEqual(b.report, a.report);
  for (const g of Object.keys(a.groups)) for (const k of ["position", "normal", "aShell"]) assert.deepEqual(Array.from(b.groups[g]!.attributes[k]!.array as Float32Array), Array.from(a.groups[g]!.attributes[k]!.array as Float32Array));
  const loader = createSetLoader();
  const s = runSync(loader.acquireSteps("k", () => recipe as any));
  assert.equal(loader.acquire("k", () => { throw new Error("built twice"); }), s);
  assert.equal(runSync(loader.acquireSteps("k", () => { throw new Error("built twice"); })), s);
});
