// Runtime layer enforcement on synthetic fixtures: each break resolves to within the skin, the correction is logged
// with raw and resolved depth, nothing pops (per-frame joint speed is bounded), a planted end stays planted, and a big
// or sustained correction is RED. Boundary sets: one hash per object, a scene override is caught with its path.
import assert from "node:assert/strict";
import test from "node:test";
import { createLayerSolver, freezeBoundarySet, placeBoundarySet, sameBoundary, sdf, type Body, type BoundarySet, type V3 } from "../src/layer-solver.ts";

type J = Record<string, V3>;
/** A seated driver facing +Z: seat back behind (z < -.17), headrest, a bolster under the left thigh, floor y = 0. */
function pose(edit: (j: Record<string, [number, number, number]>) => void = () => {}): Body {
  const j: Record<string, [number, number, number]> = {
    pelvis: [0, .50, 0], chest: [0, .85, 0], neck: [0, 1.0, 0], head: [0, 1.15, 0],
    "hip.l": [.09, .50, 0], "knee.l": [.10, .50, .42], "ankle.l": [.10, .10, .50], "toe.l": [.10, .07, .64],
    "hip.r": [-.09, .50, 0], "knee.r": [-.10, .50, .42], "ankle.r": [-.10, .10, .50], "toe.r": [-.10, .07, .64],
    "shoulder.r": [-.19, .95, 0], "elbow.r": [-.24, .70, .04], "wrist.r": [-.22, .55, .26],
  };
  edit(j);
  return {
    joints: j as J, spine: ["pelvis", "chest", "neck", "head"],
    proxies: [
      { id: "torso", from: "pelvis", to: "chest", radius: .11 }, { id: "head", from: "neck", to: "head", radius: .09 },
      { id: "thigh.left", from: "hip.l", to: "knee.l", radius: .07 }, { id: "calf.left", from: "knee.l", to: "ankle.l", radius: .05 }, { id: "foot.left", from: "ankle.l", to: "toe.l", radius: .035 },
      { id: "thigh.right", from: "hip.r", to: "knee.r", radius: .07 }, { id: "calf.right", from: "knee.r", to: "ankle.r", radius: .05 }, { id: "foot.right", from: "ankle.r", to: "toe.r", radius: .035 },
      { id: "upperarm.right", from: "shoulder.r", to: "elbow.r", radius: .04 }, { id: "forearm.right", from: "elbow.r", to: "wrist.r", radius: .035 },
    ],
    chains: {
      "leg.left": { root: "hip.l", mid: "knee.l", end: "ankle.l", attach: "pelvis", carry: ["toe.l"], planted: true },
      "leg.right": { root: "hip.r", mid: "knee.r", end: "ankle.r", attach: "pelvis", carry: ["toe.r"], planted: true },
      "arm.right": { root: "shoulder.r", mid: "elbow.r", end: "wrist.r", attach: "chest" },
    },
  };
}
const ID = (): [number, number, number] => [1, 0, 0];
const CAR: BoundarySet = {
  type: "fixture-coupe", version: 1, source: "authored (test)",
  anchors: { hpoint: [0, .45, 0] },
  layers: [
    { id: "seat.back", prim: { kind: "box", center: [0, .85, -.27], axes: [ID(), [0, 1, 0], [0, 0, 1]], half: [.25, .35, .10], round: .02 }, allowance: .010 },
    { id: "seat.headrest", prim: { kind: "box", center: [0, 1.22, -.24], axes: [ID(), [0, 1, 0], [0, 0, 1]], half: [.12, .10, .07], round: .02 }, allowance: .010 },
    { id: "seat.bolster.left", prim: { kind: "box", center: [.10, .33, .18], axes: [ID(), [0, 1, 0], [0, 0, 1]], half: [.06, .06, .15], round: .02 }, allowance: .010 },
    { id: "floor", prim: { kind: "plane", normal: [0, 1, 0], offset: 0 }, allowance: .002 },
  ],
};
const car = freezeBoundarySet(CAR);
const layers = placeBoundarySet(car);
const d = (a: V3, b: V3) => Math.hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]);

/** Run a held broken pose for n frames; returns the solver, the last step, and the largest per-frame joint move. */
function hold(body: Body, n = 24) {
  const solver = createLayerSolver();
  let last: ReturnType<typeof solver.step> | undefined, prev: Record<string, V3> | undefined, speed = 0;
  for (let f = 0; f < n; f++) {
    last = solver.step(f, body, layers);
    const now = prev ?? body.joints;
    for (const k of Object.keys(last.joints)) speed = Math.max(speed, d(last.joints[k]!, now[k]!));
    prev = last.joints;
  }
  return { solver, last: last!, speed };
}
const resolvedOf = (h: ReturnType<typeof hold>, part: string, layer: string) => h.last.corrections.find(c => c.part === part && c.layer === layer);

test("clean seated pose: no correction, the pose is untouched", () => {
  const body = pose(), h = hold(body, 3);
  assert.deepEqual(h.last.corrections, []);
  for (const k of Object.keys(body.joints)) assert.ok(d(h.last.joints[k]!, body.joints[k]!) < 1e-9, k);
});

test("head into headrest (3 cm): spine bends the head out to the skin; logged; no pop", () => {
  const body = pose(j => { j.head![2] = -.12; j.neck![2] = -.05; });
  const h = hold(body);
  const c = resolvedOf(h, "head", "seat.headrest")!;
  assert.ok(c, "logged"); assert.equal(c.via, "spine");
  assert.ok(c.rawDepth > .02, `raw ${c.rawDepth}`);
  assert.ok(c.resolvedDepth <= .002 + 1e-4, `resolved ${c.resolvedDepth}`);
  assert.ok(h.speed <= .0075, `speed ${h.speed}`);
  assert.ok(d(h.last.joints.pelvis!, body.joints.pelvis!) < 1e-9, "the pelvis stays");
});

test("back into seat back (6 cm): the whole body moves forward out of the back, the planted feet stay", () => {
  const body = pose(j => { for (const k of ["pelvis", "chest", "neck", "head", "hip.l", "hip.r", "shoulder.r", "elbow.r", "wrist.r"]) j[k]![2] -= .14; });
  const h = hold(body, 40);
  const c = resolvedOf(h, "torso", "seat.back")!;
  assert.ok(c && c.rawDepth > .03, JSON.stringify(c));
  assert.ok(c.resolvedDepth <= .002 + 1e-4, `resolved ${c.resolvedDepth}`);
  assert.ok(h.speed <= .0075);
  assert.ok(d(h.last.joints["ankle.l"]!, body.joints["ankle.l"]!) < 1e-9 && d(h.last.joints["ankle.r"]!, body.joints["ankle.r"]!) < 1e-9, "planted feet stay");
  const red = h.solver.report().find(s => s.part === "torso" && s.layer === "seat.back")!;
  assert.ok(red.red, "a 5+ cm correction is an authoring defect");
});

test("arm into ribs: the elbow is pushed out of the torso by two-bone IK, lengths kept", () => {
  const body = pose(j => { j["elbow.r"] = [-.10, .70, .02]; });
  const h = hold(body);
  const c = resolvedOf(h, "upperarm.right", "self:torso")!;
  assert.ok(c && c.rawDepth > .02, JSON.stringify(h.last.corrections));
  assert.equal(c.via, "limb-ik");
  assert.ok(c.resolvedDepth <= .002 + 1e-4, `resolved ${c.resolvedDepth}`);
  const l1 = d(body.joints["shoulder.r"]!, body.joints["elbow.r"]!), l1b = d(h.last.joints["shoulder.r"]!, h.last.joints["elbow.r"]!);
  assert.ok(Math.abs(l1 - l1b) < 1e-6, "upper arm length kept");
});

test("thigh into bolster (pelvis 8 cm low, 1 cm foam allowed): the knee push cannot clear it with the foot planted, so the pelvis lifts (escalation); the foot stays, foam within allowance is not a violation", () => {
  // The pelvis authored 8 cm too low (c1's thigh-into-bolster): the thigh near the hip sinks 3 cm past the foam.
  const body = pose(j => { for (const k of ["pelvis", "chest", "neck", "head", "hip.l", "hip.r", "shoulder.r", "elbow.r", "wrist.r"]) j[k]![1] -= .08; });
  const h = hold(body);
  const c = resolvedOf(h, "thigh.left", "seat.bolster.left")!;
  assert.equal(c.via, "root", "escalated from the knee to the pelvis");
  assert.ok(c && c.rawDepth > .015, JSON.stringify(h.last.corrections));
  assert.ok(c.resolvedDepth <= .002 + 1e-4, `resolved ${c.resolvedDepth}`);
  assert.ok(d(h.last.joints["ankle.l"]!, body.joints["ankle.l"]!) < 1e-9, "planted foot stays");
  // 6 mm into the foam: within the 10 mm allowance, no correction.
  const foam = pose(j => { j["hip.l"]![1] = .50; j["knee.l"] = [.10, .446, .40]; });
  const f = hold(foam, 3);
  assert.equal(f.last.corrections.filter(x => x.layer === "seat.bolster.left").length, 0, JSON.stringify(f.last.corrections));
});

test("foot through floor (5 cm): the planted foot is lifted onto the floor, the knee re-solved", () => {
  const body = pose(j => { j["ankle.l"]![1] = -.01; j["toe.l"]![1] = -.03; });
  const h = hold(body);
  const c = resolvedOf(h, "foot.left", "floor")!;
  assert.ok(c && c.rawDepth > .04, JSON.stringify(h.last.corrections));
  assert.ok(c.resolvedDepth <= .002 + 1e-4, `resolved ${c.resolvedDepth}`);
  assert.ok(h.speed <= .0075);
  assert.ok(sdf({ kind: "plane", normal: [0, 1, 0], offset: 0 }, h.last.joints["toe.l"]!) >= .035 - .0021, "toe on the floor");
});

test("relaxes back without a pop when the overlap ends", () => {
  const broken = pose(j => { j.head![2] = -.12; j.neck![2] = -.05; }), clean = pose();
  const solver = createLayerSolver();
  for (let f = 0; f < 20; f++) solver.step(f, broken, layers);
  let prev = solver.step(20, clean, layers).joints, speed = 0, f = 21;
  for (; f < 60; f++) { const j = solver.step(f, clean, layers).joints; speed = Math.max(speed, d(j.head!, prev.head!)); prev = j; }
  assert.ok(speed <= .0075, `speed ${speed}`);
  assert.ok(d(prev.head!, clean.joints.head!) < 1e-9, "back on the authored pose");
});

test("boundary set: frozen, hashed once per object; a scene that offsets one is caught with the path", () => {
  assert.ok(Object.isFrozen(car) && Object.isFrozen(car.layers[0]!.prim), "frozen");
  assert.equal(sameBoundary(car, JSON.parse(JSON.stringify(CAR))).same, true);
  const moved = JSON.parse(JSON.stringify(CAR)); moved.layers[0].prim.center[2] = -.25;
  const r = sameBoundary(car, moved);
  assert.equal(r.same, false); assert.match(r.diff!, /layers\.0\.prim\.center\.2: -0\.27 != -0\.25/);
  // Placing it in a scene changes only the transform: same hash on every placed layer.
  const T = [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 3, 0, -2, 1];
  assert.ok(placeBoundarySet(car, T).every(l => l.hash === car.hash));
});

test("perf: two bodies + a car (4 layers + 10 self pairs each) per frame", () => {
  const a = pose(j => { j.head![2] = -.12; }), b = pose(j => { for (const k of ["pelvis", "hip.l", "hip.r"]) j[k]![1] -= .08; });
  const s1 = createLayerSolver(), s2 = createLayerSolver();
  const n = 600, t0 = performance.now();
  for (let f = 0; f < n; f++) { s1.step(f, a, layers); s2.step(f, b, layers); }
  const ms = (performance.now() - t0) / n;
  console.log(`layer solver: ${ms.toFixed(3)} ms per frame for 2 bodies + a car`);
  assert.ok(ms < 4, `${ms} ms`);
});
