// Watertight interior shells (src/geometry/shell.ts): open edges, seam skirts, the hull box.
import assert from "node:assert/strict";
import { test } from "node:test";
import { Attribute, Geometry, hullBox, openEdges, sealSeams } from "../src/index.ts";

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

test("sealSeams: a skirt behind every open edge, attributes carried, original triangles kept", () => {
  const g = quads([floor(0, 1, 0, 2), floor(1, 2, 0, 1), floor(1, 2, 1, 2)]);
  g.setAttribute("aTag", new Attribute(new Float32Array(12).map((_, i) => Math.floor(i / 4) + 1), 1));
  const open = openEdges(g).length;
  const s = sealSeams(g, { depth: 0.5 });
  const n0 = g.attributes.position!.count;
  assert.equal(s.attributes.position!.count, n0 + open * 2);
  assert.equal(s.index!.count, g.index!.count + open * 6);
  assert.deepEqual(Array.from(s.index!.array).slice(0, g.index!.count), Array.from(g.index!.array));
  const p = s.attributes.position!.array, tag = s.attributes.aTag!.array;
  for (let i = n0; i < s.attributes.position!.count; i++) assert.equal(p[i * 3 + 1], -0.5, "the floor's skirts hang straight down, behind it");
  for (let i = n0; i < s.attributes.position!.count; i++) assert.ok(tag[i]! >= 1 && tag[i]! <= 3, "the skirt carries its panel's attributes");
  assert.equal(sealSeams(g, { keep: () => true }).attributes.position!.count, n0, "keep leaves an edge unskirted");
});

test("hullBox: closed and inward-facing; a hole is its only opening", () => {
  const closed = hullBox([-2, -1, -3], [2, 1, 3]);
  assert.equal(openEdges(closed).length, 0, "a closed hull has no open edge");
  const g = hullBox([-2, -1, -3], [2, 1, 3], [{ face: "+z", min: [-1, -0.5], max: [1, 0.5] }]);
  const open = openEdges(g);
  assert.equal(open.length, 4, "the hole's rim: four edges");
  const p = g.attributes.position!.array;
  for (const e of open) assert.equal(p[e.a * 3 + 2], 3);
  // every triangle faces the box's centre (normal attribute and winding agree)
  const idx = g.index!.array;
  for (let t = 0; t < idx.length / 3; t++) {
    const v = [idx[t * 3]!, idx[t * 3 + 1]!, idx[t * 3 + 2]!].map((i) => [p[i * 3]!, p[i * 3 + 1]!, p[i * 3 + 2]!]);
    const u = v[1]!.map((x, k) => x - v[0]![k]!), w = v[2]!.map((x, k) => x - v[0]![k]!);
    const n = [u[1]! * w[2]! - u[2]! * w[1]!, u[2]! * w[0]! - u[0]! * w[2]!, u[0]! * w[1]! - u[1]! * w[0]!];
    const c = v[0]!.map((x, k) => (x + v[1]![k]! + v[2]![k]!) / 3);
    assert.ok(n[0]! * -c[0]! + n[1]! * -c[1]! + n[2]! * -c[2]! > 0, `triangle ${t} faces inward`);
  }
});
