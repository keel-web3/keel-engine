import { test } from "bun:test";
import assert from "node:assert/strict";
import { Mesh, Group, Geometry, Attribute, CustomMaterial } from "@keel-engine/lit";
import { coveredTriangles, createSceneCache, createViewTiers, jsKernel, mergeArrays, planMerges, projectedPx, shadowCasters, lightsFor, wasmKernel, bestKernel, type TriMesh } from "../src/index.ts";
import { createStaticMerger, cullCoveredLayers } from "../src/lit.ts";

// A cylinder (open ends) of radius r, height h, around y, outward-facing; `gap`: an open front slit of that angle (rad).
function cylinder(r: number, h: number, seg = 48, rows = 12, gap = 0, y0 = 0): TriMesh {
  const pos: number[] = [], index: number[] = [];
  const a0 = gap / 2, a1 = Math.PI * 2 - gap / 2, cols = seg;
  for (let j = 0; j <= rows; j++) for (let i = 0; i <= cols; i++) {
    const a = gap > 0 ? a0 + (a1 - a0) * (i / cols) : (i / cols) * Math.PI * 2;
    pos.push(Math.sin(a) * r, y0 + (j / rows) * h, Math.cos(a) * r);   // a = 0 faces +z (the front)
  }
  for (let j = 0; j < rows; j++) for (let i = 0; i < cols; i++) {
    const a = j * (cols + 1) + i, b = a + 1, c = a + cols + 1, d = c + 1;
    index.push(a, b, c, b, d, c);
  }
  return { pos: new Float32Array(pos), index: new Uint32Array(index) };
}
const frontTri = (m: TriMesh, t: number) => { const z = (m.pos[m.index[t * 3]! * 3 + 2]! + m.pos[m.index[t * 3 + 1]! * 3 + 2]! + m.pos[m.index[t * 3 + 2]! * 3 + 2]!) / 3; return z; };
const yTri = (m: TriMesh, t: number) => (m.pos[m.index[t * 3]! * 3 + 1]! + m.pos[m.index[t * 3 + 1]! * 3 + 1]! + m.pos[m.index[t * 3 + 2]! * 3 + 1]!) / 3;

test("a shirt fully inside a closed, taller jacket is culled; one poking out below the hem keeps the tail", () => {
  const jacket = cylinder(0.16, 1.6, 48, 32, 0, -0.5);   // (long: a grazing ray up the 1 cm gap between them escapes out an open end, which is right)
  const shirt = cylinder(0.15, 0.5, 48, 10, 0, 0.05);
  const r = coveredTriangles(shirt, [jacket], { kernel: jsKernel, directions: 48 });
  // (an open tube: rays escape along the axis from near its ends, so the shirt ends stay; the middle goes)
  let midKept = 0, mid = 0;
  for (let t = 0; t < r.keep.length; t++) { const y = yTri(shirt, t); if (y > 0.2 && y < 0.4) { mid++; midKept += r.keep[t]!; } }
  assert.ok(mid > 0 && midKept === 0, `the covered middle is culled (${midKept}/${mid} kept)`);
  const tail = cylinder(0.15, 0.5, 48, 10, 0, -0.6);   // its lower 10 cm hang below the jacket's hem (at -0.5)
  const r2 = coveredTriangles(tail, [jacket], { kernel: jsKernel, directions: 48 });
  for (let t = 0; t < r2.keep.length; t++) if (yTri(tail, t) < -0.52) assert.equal(r2.keep[t], 1, "the shirt tail below the hem survives");
});

test("an open jacket front: the shirt behind the opening stays, the shirt under the closed back goes", () => {
  const jacket = cylinder(0.16, 1.6, 48, 32, 0.9, -0.5);    // a 0.9 rad open front (long: see above)
  const shirt = cylinder(0.15, 0.4, 48, 8, 0, 0.1);
  const r = coveredTriangles(shirt, [jacket], { kernel: jsKernel, directions: 64 });
  let frontKept = 0, front = 0, backKept = 0, back = 0;
  for (let t = 0; t < r.keep.length; t++) {
    const z = frontTri(shirt, t), y = yTri(shirt, t);
    if (y < 0.2 || y > 0.4) continue;
    if (z > 0.14) { front++; frontKept += r.keep[t]!; }
    if (z < -0.14) { back++; backKept += r.keep[t]!; }
  }
  assert.equal(frontKept, front, "every shirt triangle seen through the opening is kept");
  assert.equal(backKept, 0, "the shirt under the closed back is culled");
  assert.ok(r.culled > 0 && r.kept > 0);
});

test("the WASM (C++ SIMD) kernel gives the JS kernel's answer", () => {
  assert.equal(bestKernel().name, "wasm", "the module instantiates under bun");
  const jacket = cylinder(0.16, 0.6, 40, 10, 0.7, 0), shirt = cylinder(0.15, 0.45, 40, 9, 0, 0.08);
  const a = coveredTriangles(shirt, [jacket], { kernel: jsKernel, directions: 48 });
  const b = coveredTriangles(shirt, [jacket], { kernel: wasmKernel, directions: 48 });
  let diff = 0;
  for (let t = 0; t < a.keep.length; t++) diff += a.keep[t] !== b.keep[t] ? 1 : 0;
  assert.ok(diff <= Math.ceil(a.keep.length * 0.002), `${diff} of ${a.keep.length} differ (f32 vs f64 at grazing rays)`);
});

test("a pose range keeps the union: a triangle uncovered in one pose survives", () => {
  const jacket = cylinder(0.16, 1.6, 32, 24, 0, -0.5), shirt = cylinder(0.15, 0.4, 32, 8, 0, 0.1);
  const lifted = Float32Array.from(jacket.pos as Float32Array, (v, i) => (i % 3 === 1 ? v + 1.3 : v));   // the jacket raised: the shirt's lower half shows
  const one = coveredTriangles(shirt, [jacket], { kernel: jsKernel, directions: 32 });
  const two = coveredTriangles(shirt, [jacket], { kernel: jsKernel, directions: 32, poses: [{ inner: shirt.pos, outers: [lifted] }] });
  assert.ok(two.kept > one.kept, `${two.kept} > ${one.kept}`);
});

test("view tiers: hysteresis, dwell, fades, camera caps", () => {
  const T = createViewTiers({ band: 1.15, dwell: 0.5, fade: 0.3 });
  assert.equal(T.update("her", 600, 1 / 60, "close").tier, "hero");
  // just under the hero row (540): inside the band, no change
  assert.equal(T.update("her", 520, 1 / 60, "close").tier, "hero");
  assert.equal(T.update("her", 520, 1 / 60, "close").fading, undefined);
  // well under: a fade to mid after the dwell
  let s = T.update("her", 300, 1, "close");
  assert.equal(s.fading?.to, "mid");
  for (let i = 0; i < 30; i++) s = T.update("her", 300, 1 / 60, "close");
  assert.equal(s.tier, "mid"); assert.equal(s.fading, undefined);
  // the overview camera never shows hero, however big
  const O = createViewTiers();
  assert.equal(O.update("her", 2000, 1 / 60, "overview").tier, "mid");
  assert.equal(O.update("cup", 2000, 1 / 60, "overview", "prop").tier, "far");
  assert.ok(Math.abs(projectedPx(1.7, 3, Math.PI / 4, 700) - 1.7 * 700 / (6 * Math.tan(Math.PI / 8))) < 1e-9);
});

test("budgets and cache", () => {
  const c = shadowCasters([{ key: "car", px: 400, wants: true }, { key: "her", px: 300, wants: true }, { key: "cup", px: 3, wants: true }, { key: "x", px: 900, wants: false }], 2, 6);
  assert.deepEqual([...c], ["car", "her"]);
  assert.deepEqual(lightsFor([0, 0, 0], [{ key: "a", pos: [1, 0, 0], intensity: 1, range: 5 }, { key: "b", pos: [3, 0, 0], intensity: 4, range: 5 }, { key: "c", pos: [9, 0, 0], intensity: 99, range: 5 }], 2), ["a", "b"]);
  const cache = createSceneCache<number>(2); let builds = 0;
  cache.get("a", () => ++builds); cache.get("a", () => ++builds); cache.get("b", () => ++builds); cache.get("c", () => ++builds); cache.get("a", () => ++builds);
  assert.equal(builds, 4);
});

test("merge plan and arrays", () => {
  assert.deepEqual(planMerges([{ id: 0, key: "k", mergeable: true }, { id: 1, key: "k", mergeable: true }, { id: 2, key: "k", mergeable: false }, { id: 3, key: "z", mergeable: true }]), [[0, 1]]);
  const m = mergeArrays([{ attributes: { position: { array: [0, 0, 0, 1, 0, 0, 0, 1, 0], itemSize: 3 } }, index: [0, 1, 2], vertexCount: 3 }, { attributes: { position: { array: [5, 5, 5, 6, 5, 5, 5, 6, 5], itemSize: 3 } }, index: null, vertexCount: 3 }]);
  assert.deepEqual([...m.index], [0, 1, 2, 3, 4, 5]);
  assert.equal(m.attributes.position!.array[9], 5);
});

const geo = (t: TriMesh, name?: string) => { const g = new Geometry(); g.setAttribute("position", new Attribute(new Float32Array(t.pos as Float32Array), 3)); g.setIndex(new Attribute(new Uint32Array(t.index as Uint32Array), 1)); if (name) (g as any).partName = name; return g; };

test("lit: covered layers culled on a private geometry, cached per key; static merges verified per frame", () => {
  const root = new Group(), torso = new Group(); root.add(torso);
  const mat = new CustomMaterial({ vertexShader: "", fragmentShader: "" } as any);
  const shirtG = geo(cylinder(0.15, 0.4, 32, 8, 0, 0.1), "tee");
  const shirt = new Mesh(shirtG, mat), jacket = new Mesh(geo(cylinder(0.16, 1.6, 32, 24, 0.8, -0.5), "jacket"), mat);
  torso.add(shirt, jacket);
  const rep = cullCoveredLayers(root, [{ inner: "tee", outers: ["jacket"] }], "outfit-1", { directions: 48 });
  assert.equal(rep.length, 1); assert.ok(rep[0]!.culled > 0);
  assert.notEqual(shirt.geometry, shirtG, "a private geometry"); assert.equal(shirtG.getIndex()!.count, 32 * 8 * 6, "the original untouched");
  assert.equal(shirt.geometry.getIndex()!.count, (rep[0]!.triangles - rep[0]!.culled) * 3);

  // merges: two unnamed parts of one material and transform become one draw; moving one undoes it
  const car = new Group(), a = new Mesh(geo(cylinder(0.1, 0.1, 8, 2)), mat), b = new Mesh(geo(cylinder(0.2, 0.1, 8, 2)), mat), named = new Mesh(geo(cylinder(0.3, 0.1, 8, 2)), mat);
  named.name = "doorL";
  // a part with a normalized byte colour is never merged (its values would change in a float array)
  const colG = geo(cylinder(0.25, 0.1, 8, 2)); colG.setAttribute("color", new Attribute(new Uint8Array(colG.getAttribute("position")!.count * 3).fill(255), 3, true));
  const colG2 = geo(cylinder(0.26, 0.1, 8, 2)); colG2.setAttribute("color", new Attribute(new Uint8Array(colG2.getAttribute("position")!.count * 3).fill(255), 3, true));
  car.add(a, b, named, new Mesh(colG, mat), new Mesh(colG2, mat));
  const M = createStaticMerger();
  const s = M.merge(car);
  assert.deepEqual(s, { before: 5, after: 4, groups: 1 });
  assert.equal(a.layers.mask, 0); assert.equal(car.children.length, 6);
  M.verify(); assert.equal(M.stats.groups, 1);
  // a caster layer enabled on the sources (a shadow system's traversal) moves to the merged draw; the sources stay hidden
  a.layers.enable(3); b.layers.enable(3); M.verify();
  assert.equal(M.stats.groups, 1); assert.equal(a.layers.mask, 0); assert.ok(car.children.some((c) => (c.userData as any).keelMerged && c.layers.isEnabled(3)));
  a.position.x = 1; a.updateMatrix(); M.verify();
  assert.equal(M.stats.groups, 0); assert.equal(M.stats.undone, 1); assert.notEqual(a.layers.mask, 0); assert.equal(car.children.length, 5);
});
