// Recipes: a model checks with paths an agent can act on, builds into copies placed where its joints, mirrors,
// repeats and tracks say, and every view frames all of it; the builder's programs go through the same door.
import { test } from "node:test";
import assert from "node:assert/strict";
import { meshOf } from "@keel-engine/shapes";
import {
  MODEL_FORMAT, NAMED_VIEWS, bakeMesh, buildRecipe, checkRecipe, compose, describeViewable, determinant3, kindOf, mirrorX, multiply,
  point, poseModel, recipeKinds, sampleTrack, shapeModelKind, viewAngles, viewCamera, viewableBounds,
} from "../src/index.ts";
import type { ShapeModel, ViewCamera } from "../src/index.ts";
import "../src/builder.ts";

const example = (shapeModelKind.reference() as { example: ShapeModel }).example;
const paths = (input: unknown): string[] => {
  const r = checkRecipe(input);
  return r.ok ? [] : r.errors.map((e) => e.path);
};

test("the reference's own example checks, builds and reads back", () => {
  assert.deepEqual(checkRecipe(example), { ok: true });
  const v = buildRecipe(example), text = describeViewable(v);
  assert.equal(v.pose().length, 8);
  assert.match(text, /8 drawn copies of 3 meshes/);
  assert.match(text, /leg x6/);
  assert.match(text, /walk \(0\.80 s, loops\)/);
  // (It stands on the ground: its lowest point within a couple of centimetres of y = 0.)
  assert.ok(Math.abs(viewableBounds(v).min[1]) < 0.02);
});

test("a bad model says where, and what would be right", () => {
  const bad = {
    format: MODEL_FORMAT, id: "Bad Id", title: "Bad",
    parts: [
      { name: "body", node: { shape: "blob" } },
      { name: "arm", parent: "hand", node: { shape: "capsule", params: { radius: 400, girth: 1 } } },
      { name: "body", node: { shape: "sphere", facets: { sides: 6, moves: [{ point: 999, by: [0, 1, 0] }] } } },
    ],
    animations: [{ name: "wave", length: 1, tracks: [{ part: "wing", channel: "turn.w", keys: [[0.5, 1], [0.2, 2]] }] }],
  };
  const r = checkRecipe(bad);
  assert.equal(r.ok, false);
  const errors = r.ok ? [] : r.errors, at = (p: string): string => errors.find((e) => e.path === p)?.message ?? "";
  assert.match(at("id"), /lowercase/);
  assert.match(at("parts[0].node.shape"), /the shapes are sphere, ellipsoid/);
  assert.match(at("parts[1].parent"), /listed before/);
  assert.match(at("parts[1].node.params.radius"), /runs 0\.001 to/);
  assert.match(at("parts[1].node.params.girth"), /its parameters are radius, length/);
  assert.match(at("parts[2].name"), /already parts\[0\]/);
  assert.match(at("parts[2].node.facets.moves[0].point"), /has points 0 to/);
  assert.match(at("animations[0].tracks[0].part"), /No part "wing"/);
  assert.match(at("animations[0].tracks[0].channel"), /turn\.x/);
  assert.match(at("animations[0].tracks[0].keys[1]"), /time order/);
  assert.deepEqual(paths({ format: "nope" }), ["format"]);
  assert.throws(() => buildRecipe(bad), /doesn't check/);
});

test("mirrors, repeats and tracks place every copy", () => {
  const pose = poseModel(example), by = new Map(pose.map((p) => [p.name, p.matrix]));
  const at = (name: string): readonly number[] => point(by.get(name)!, [0, 0, 0]);
  // (A mirrored copy stands across x = 0 from its twin, and draws in a mirrored frame.)
  assert.ok(Math.abs(at("leg/1")[0]! + at("leg/1m")[0]!) < 1e-9);
  assert.ok(determinant3(by.get("leg/1m")!) < 0 && determinant3(by.get("leg/1")!) > 0);
  // (Repeats step 0.2 m back to front.)
  assert.ok(Math.abs(at("leg/2")[2]! - at("leg/0")[2]! - 0.4) < 1e-9);

  // In the walk the mirrored side runs half a cycle behind: leg/0m now is leg/0 0.4 s ago, mirrored.
  const now = poseModel(example, "walk", 0.5), earlier = poseModel(example, "walk", 0.1);
  const m = (pose: typeof now, name: string): Float64Array => pose.find((p) => p.name === name)!.matrix;
  // (The body only stands up off the ground, so mirroring across its x = 0 is mirroring across the model's.)
  const tip = [0, -0.25, 0], a = point(m(now, "leg/0m"), tip), b = point(multiply(mirrorX(), m(earlier, "leg/0")), tip);
  assert.ok(Math.hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]) < 1e-9, "the mirrored leg repeats its twin, half a cycle on");
  // (And each repeat copy runs `phase` later: leg/1 now is leg/0 0.13 s ago.)
  const later = poseModel(example, "walk", 0.63), p1 = point(m(later, "leg/1"), tip), p0 = point(m(now, "leg/0"), tip);
  assert.ok(Math.abs(p1[1] - p0[1]) < 1e-9 && Math.abs(p1[2] - p0[2] - 0.2) < 1e-9);
  assert.throws(() => poseModel(example, "fly"), /No animation "fly"; the model has walk/);
});

test("a track eases between keys and wraps round a loop", () => {
  const tr = { part: "x", channel: "turn.x" as const, keys: [[0, 0], [1, 10]] as [number, number][] };
  assert.equal(sampleTrack({ ...tr, ease: "linear" }, 0.25, 2, true), 2.5);
  assert.equal(sampleTrack(tr, 0.5, 2, true), 5);
  // (From the last key, 1 s, back round to the first at 2 s: halfway is 1.5 s.)
  assert.equal(sampleTrack(tr, 1.5, 2, true), 5);
  assert.equal(sampleTrack(tr, 3.5, 2, true), 5);
  assert.equal(sampleTrack(tr, 1.5, 2, false), 10);
});

/** A point in a camera's frame, as -1..1 across the picture (and its depth). */
function project(cam: ViewCamera, aspect: number, p: readonly number[]): [number, number, number] {
  const f = cam.target.map((t, i) => t - cam.position[i]!), fl = Math.hypot(...f), fw = f.map((c) => c / fl);
  const cross = (a: number[], b: readonly number[]): number[] => [a[1]! * b[2]! - a[2]! * b[1]!, a[2]! * b[0]! - a[0]! * b[2]!, a[0]! * b[1]! - a[1]! * b[0]!];
  const r0 = cross(fw, cam.up), rl = Math.hypot(...r0), r = r0.map((c) => c / rl), u = cross(r, fw);
  const d = p.map((c, i) => c - cam.position[i]!), dot = (a: number[]): number => a[0]! * d[0]! + a[1]! * d[1]! + a[2]! * d[2]!;
  const z = dot(fw), t = Math.tan((cam.fov * Math.PI) / 360);
  return [dot(r) / (z * t * aspect), dot(u) / (z * t), z];
}

test("every view frames the whole thing, from the side it's named for", () => {
  const box = { min: [-0.3, 0, -0.5], max: [0.3, 0.4, 0.5] };
  for (const aspect of [1, 16 / 9, 0.6]) {
    for (const view of viewAngles([...Object.keys(NAMED_VIEWS), "turntable:12", { yaw: 77, pitch: -40 }])) {
      const cam = viewCamera(view, box, { aspect });
      for (let c = 0; c < 8; c += 1) {
        const [x, y, z] = project(cam, aspect, [c & 1 ? box.max[0]! : box.min[0]!, c & 2 ? box.max[1]! : box.min[1]!, c & 4 ? box.max[2]! : box.min[2]!]);
        assert.ok(Math.abs(x) <= 1 && Math.abs(y) <= 1, `${view.name} at ${aspect.toFixed(2)}: a corner falls outside (${x.toFixed(2)}, ${y.toFixed(2)})`);
        assert.ok(z > cam.near && z < cam.far, `${view.name}: a corner is clipped`);
      }
    }
  }
  const [front, left, top] = viewAngles(["front", "left", "top"]).map((v) => viewCamera(v, box));
  assert.ok(front!.position[2] > 1 && Math.abs(front!.position[0]) < 1e-9, "front stands on +z");
  assert.ok(left!.position[0] > 1, "left stands on +x, the thing's left");
  assert.ok(top!.position[1] > 1 && project(top!, 1, [0, 0.2, 0.5])[1] < 0, "from the top, the front is at the bottom of the frame");
  assert.throws(() => viewAngles(["sideways"]), /Unknown view "sideways"; the views are front/);
});

test("a mesh baked into a mirrored frame turns its triangles round", () => {
  const m = meshOf({ shape: "wedge" }), baked = bakeMesh(m, multiply(mirrorX(), compose([1, 0, 0], [0, 0, 0, 1], 2)));
  let agree = 0;
  for (let t = 0; t < baked.indices.length; t += 3) {
    const [a, b, c] = [0, 1, 2].map((k) => { const i = baked.indices[t + k]!; return [baked.positions[i * 3]!, baked.positions[i * 3 + 1]!, baked.positions[i * 3 + 2]!]; }) as [number[], number[], number[]];
    const e1 = b.map((v, i) => v - a[i]!), e2 = c.map((v, i) => v - a[i]!);
    const g = [e1[1]! * e2[2]! - e1[2]! * e2[1]!, e1[2]! * e2[0]! - e1[0]! * e2[2]!, e1[0]! * e2[1]! - e1[1]! * e2[0]!];
    const i = baked.indices[t]!, n = [baked.normals[i * 3]!, baked.normals[i * 3 + 1]!, baked.normals[i * 3 + 2]!];
    if (g[0]! * n[0]! + g[1]! * n[1]! + g[2]! * n[2]! > 0) agree += 1;
  }
  assert.equal(agree, baked.indices.length / 3, "every triangle winds the way its normal faces");
});

test("the builder's programs are a kind like any other", () => {
  assert.deepEqual(recipeKinds().map((k) => k.format), [MODEL_FORMAT, "keel-generative-program@1", "keel-generative-recipe@1"]);
  const program = { format: "keel-generative-program@1", id: "tower", title: "Tower", ops: [
    { op: "new", unit: 0.05 },
    { op: "box", from: [-2, 0, -2], to: [2, { $range: [3, 8], integer: true, key: "height" }, 2], role: "primary" },
    { op: "sphere", center: [0, 9, 0], radius: 2, role: "accent" },
  ] };
  assert.deepEqual(checkRecipe(program), { ok: true });
  const v = buildRecipe(program, { seed: "7" });
  assert.deepEqual([...v.meshes.keys()].sort(), ["accent", "primary"]);
  assert.ok(v.pose().every((p) => /^#[0-9a-f]{6}$/.test(p.colour)));
  const b = viewableBounds(v);
  assert.ok(Math.abs(b.min[1]) < 1e-6, "it stands on y = 0, as the builder places it");
  assert.match(describeViewable(v), /Tower \(keel-generative-program@1\)/);
  const bad = checkRecipe({ ...program, ops: [{ op: "box" }] });
  assert.equal(bad.ok, false);
  assert.ok(!bad.ok && bad.errors.length > 0 && bad.errors.every((e) => typeof e.path === "string"));
  assert.equal(kindOf(program).title, "Builder program");
});
