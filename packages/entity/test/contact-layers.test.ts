import assert from "node:assert/strict";
import { mkdirSync, writeFileSync } from "node:fs";
import { join } from "node:path";
import test from "node:test";
import { encodePng } from "../../import/src/png.ts";
import {
  boundDistance, boxFromPoints, capsuleFromPoints, contactHeatRaster, contactOverlay, createContactLayers, createContactLog, createFrameEvaluator,
  formatContactHit, hullFromPoints, joinBody, labelBySegments, meshTriangles, parseContactRule, partOverlap, planeBound, shellFromMesh,
  topSurfaceFromMesh, type ContactReport, type Mat4, type V3,
} from "../src/contact-layers.ts";

// Optional evidence: CONTACT_LAYERS_OUT=dir node --test ... writes the red heat views of the broken fixtures.
const OUT = process.env.CONTACT_LAYERS_OUT;
const save = (name: string, report: ContactReport, view: { right?: V3; up?: V3 } = {}) => {
  if (!OUT) return;
  mkdirSync(OUT, { recursive: true });
  const r = contactHeatRaster(report, { width: 240, height: 240, ...view });
  writeFileSync(join(OUT, name), encodePng({ width: r.width, height: r.height, data: new Uint8Array(r.rgba.buffer) }));
};

/** Closed box as outward-wound triangles (a generated slab: cushion, door leaf, body panel). */
function boxTriangles([cx, cy, cz]: V3, [hx, hy, hz]: V3): Float32Array {
  const c = (sx: number, sy: number, sz: number) => [cx + sx * hx, cy + sy * hy, cz + sz * hz];
  const quads = [
    [c(1, -1, -1), c(1, 1, -1), c(1, 1, 1), c(1, -1, 1)], [c(-1, -1, 1), c(-1, 1, 1), c(-1, 1, -1), c(-1, -1, -1)],
    [c(-1, 1, -1), c(-1, 1, 1), c(1, 1, 1), c(1, 1, -1)], [c(-1, -1, 1), c(-1, -1, -1), c(1, -1, -1), c(1, -1, 1)],
    [c(-1, -1, 1), c(1, -1, 1), c(1, 1, 1), c(-1, 1, 1)], [c(1, -1, -1), c(-1, -1, -1), c(-1, 1, -1), c(1, 1, -1)],
  ];
  return new Float32Array(quads.flatMap(([a, b, d, e]) => [...a!, ...b!, ...d!, ...a!, ...d!, ...e!]));
}
/** Points on a sphere (a pelvis, a knee) in world space. */
function sphere([x, y, z]: V3, r: number, n = 400): Float32Array {
  const out = new Float32Array(n * 3);
  for (let i = 0; i < n; i++) {
    const t = Math.acos(1 - 2 * (i + .5) / n), p = Math.PI * (1 + Math.sqrt(5)) * i;
    out.set([x + r * Math.sin(t) * Math.cos(p), y + r * Math.cos(t), z + r * Math.sin(t) * Math.sin(p)], i * 3);
  }
  return out;
}
/** Points along a capsule (a calf). */
function limb(a: V3, b: V3, r: number, n = 600): Float32Array {
  const out = new Float32Array(n * 3);
  for (let i = 0; i < n; i++) {
    const s = (i % 30) / 29, k = Math.floor(i / 30), ang = k / (n / 30) * Math.PI * 2;
    const c = [a[0] + (b[0] - a[0]) * s, a[1] + (b[1] - a[1]) * s, a[2] + (b[2] - a[2]) * s];
    out.set([c[0]! + r * Math.cos(ang), c[1]!, c[2]! + r * Math.sin(ang)], i * 3);
  }
  return out;
}
const rotY = (a: number, t: V3 = [0, 0, 0]): Mat4 => [Math.cos(a), 0, -Math.sin(a), 0, 0, 1, 0, 0, Math.sin(a), 0, Math.cos(a), 0, t[0], t[1], t[2], 1];
const rotX = (a: number, t: V3 = [0, 0, 0]): Mat4 => [1, 0, 0, 0, 0, Math.cos(a), Math.sin(a), 0, 0, -Math.sin(a), Math.cos(a), 0, t[0], t[1], t[2], 1];
const shift = (p: Float32Array, [dx, dy, dz]: V3) => p.map((v, i) => v + [dx, dy, dz][i % 3]!);

/* ---------------------------------------------------------- seat cushion */

// A cushion slab on a car cabin at 0.30 m, 0.10 m thick: its top is at 0.35 in cabin space.
const cushion = boxTriangles([0, .30, 0], [.25, .05, .25]);
const seatBody = (pelvisY: number) => joinBody([
  { positions: sphere([0, pelvisY, 0], .12), parts: 0, names: ["driver.pelvis"] },
  { positions: limb([.09, pelvisY, 0], [.09, pelvisY, .45], .07), parts: 0, names: ["driver.thigh.right"] },
]);
// The cabin is turned and lifted in the world (the car on a raised deck): the bound must follow it.
const cabin = rotY(.6, [2, .4, -1]);
const toWorld = (p: Float32Array) => {
  const o = new Float32Array(p.length);
  for (let i = 0; i < p.length; i += 3) {
    const x = p[i]!, y = p[i + 1]!, z = p[i + 2]!;
    o[i] = cabin[0]! * x + cabin[4]! * y + cabin[8]! * z + cabin[12]!;
    o[i + 1] = cabin[1]! * x + cabin[5]! * y + cabin[9]! * z + cabin[13]!;
    o[i + 2] = cabin[2]! * x + cabin[6]! * y + cabin[10]! * z + cabin[14]!;
  }
  return o;
};
const seatLayers = () => createContactLayers({
  objects: [{ id: "seat.cushion", follow: "car.cabin", bound: topSurfaceFromMesh(cushion, { up: [0, 1, 0], cell: .01, depth: .10 }) }],
  rules: [
    "seat.cushion BELOW driver.pelvis,driver.thigh.* during descent|seated tol 12mm",
    "seat.cushion MUST_TOUCH driver.pelvis during seated tol 12mm",
  ],
});
const seatTick = (tick: number, pelvisY: number, phases = ["seated"]) => {
  const b = seatBody(pelvisY);
  return { tick, seconds: tick / 60, clip: `transfer@${(tick / 100).toFixed(2)}`, phases, transforms: { "car.cabin": cabin }, body: { ...b, positions: toWorld(b.positions as Float32Array) } };
};

test("seat BELOW pelvis: seated on the cushion passes, a lowered seat anchor fails naming part, tick, clip and depth; restored passes", () => {
  const layers = seatLayers();
  // Seated: pelvis sphere bottom 4 mm into the foam (compression within tolerance).
  const ok = layers.check(seatTick(90, .35 + .12 - .004));
  assert.equal(ok.violations.length, 0, ok.violations.map(formatContactHit).join("\n"));
  assert.ok(ok.active.length === 2);
  // Broken: the seat anchor drops 5 cm, the pelvis goes through the cushion.
  const broken = layers.check(seatTick(91, .35 + .12 - .05));
  const hit = broken.violations.find(h => h.part === "driver.pelvis" && h.relation === "below")!;
  assert.ok(hit, "pelvis through the cushion is red");
  assert.equal(hit.tick, 91);
  assert.equal(hit.clip, "transfer@0.91");
  assert.ok(Math.abs(hit.depth - .05) < .003, `depth ${hit.depth}`);
  assert.ok(broken.vertexStatus.some(s => s === 2) && broken.cells.some(c => c.status === 2));
  assert.match(formatContactHit(hit), /FAIL .*driver\.pelvis 5\.0cm below the top of seat\.cushion .*tick 91 1\.517s transfer@0\.91/);
  save("seat-below-broken.png", broken, { right: [Math.cos(.6), 0, -Math.sin(.6)] });
  // Restored: same rig, seat back up.
  const restored = layers.check(seatTick(92, .35 + .12 - .004));
  assert.equal(restored.violations.length, 0);
  save("seat-below-restored.png", restored, { right: [Math.cos(.6), 0, -Math.sin(.6)] });
});

test("MUST_TOUCH: a pelvis hovering over the cushion while 'seated' is red with its gap; outside the phase it is not checked", () => {
  const layers = seatLayers();
  const hover = layers.check(seatTick(10, .35 + .12 + .06));
  const gap = hover.violations.find(h => h.relation === "must-touch")!;
  assert.ok(gap && Math.abs(gap.depth - .06) < .003, `gap ${gap?.depth}`);
  assert.equal(gap.part, "driver.pelvis");
  const walking = layers.check(seatTick(11, .35 + .12 + .06, ["approach"]));
  assert.deepEqual(walking.active, []);
  assert.equal(walking.hits.length, 0);
});

test("below follows the surface normal, not world Y: a pitched cushion", () => {
  // Cushion pitched 20 degrees about X in its own node frame; the body sits along the pitched normal.
  const pitch = rotX(.35);
  const tris = meshTriangles(cushion, null, pitch);
  const n: V3 = [0, Math.cos(.35), Math.sin(.35)];
  const layers = createContactLayers({ objects: [{ id: "seat", bound: topSurfaceFromMesh(tris, { up: n, cell: .01, depth: .1 }) }], rules: ["seat BELOW p tol 5mm"] });
  // A point 3 cm below the pitched top along its normal (top centre is n * 0.35 from the cabin origin).
  const top = [n[0] * .35, n[1] * .35, n[2] * .35];
  const at = (d: number) => ({ tick: 0, body: { positions: new Float32Array([top[0]! - n[0] * d, top[1]! - n[1] * d, top[2]! - n[2] * d]), parts: [0], partNames: ["p"] } });
  const r = layers.check(at(.03));
  assert.ok(Math.abs(r.violations[0]!.depth - .03) < .002, `${r.violations[0]?.depth}`);
  assert.equal(layers.check(at(-.01)).hits.length, 0);
});

/* ------------------------------------------------------------- door leaf */

test("door leaf OUTSIDE the leg: the leaf follows its hinge; swung through the calf it is red, opened it passes", () => {
  // Leaf slab in hinge space: 1.0 m long along +z from the hinge, 0.5 m tall, 4 cm thick, hinge at the top (scissor door).
  const leaf = boxTriangles([0, -.25, .5], [.02, .25, .5]);
  const layers = createContactLayers({
    objects: [{ id: "door.leaf", follow: "car.door", bound: shellFromMesh(leaf, { thickness: .05 }) }],
    rules: ["door.leaf OUTSIDE driver.* except-parts driver.hand.* tol 5mm"],
  });
  // The trailing calf stands in the aperture plane x = 0 at z = 0.5.
  const calf = limb([0, .05, .5], [0, .45, .5], .06);
  const hand = sphere([0, .30, .2], .04, 80);
  const body = joinBody([{ positions: calf, parts: 0, names: ["driver.calf.left"] }, { positions: hand, parts: 0, names: ["driver.hand.right"] }]);
  // Hinge at y = 0.6 (closed: the leaf hangs down to 0.10 across the aperture). Open: rotated up 80 degrees about z.
  const hinge = (open: number): Mat4 => {
    const a = open * 1.4;
    return [Math.cos(a), Math.sin(a), 0, 0, -Math.sin(a), Math.cos(a), 0, 0, 0, 0, 1, 0, 0, .6, 0, 1];
  };
  const closed = layers.check({ tick: 418, clip: "transfer@0.71", signals: { door: .1 }, transforms: { "car.door": hinge(0) }, body });
  const hit = closed.violations[0]!;
  assert.equal(hit.part, "driver.calf.left");
  assert.equal(hit.object, "door.leaf");
  // A 4 cm slab can be entered at most 2 cm deep (its mid-plane): depth is "how far into the leaf", the red count is the extent.
  assert.ok(hit.depth > .015 && hit.redVertices > 20, `leaf through the calf by ${hit.depth}, ${hit.redVertices} red vertices`);
  assert.ok(!closed.hits.some(h => h.part === "driver.hand.right"), "the hand pulling the door is excused");
  save("door-leaf-broken.png", closed, { right: [0, 0, 1] });
  const open = layers.check({ tick: 419, transforms: { "car.door": hinge(1) }, body });
  assert.equal(open.violations.length, 0);
});

/* ----------------------------------------------------------------- floor */

test("floor BELOW soles: a sole pushed 3 cm under the floor is red; on the floor it is clear", () => {
  const layers = createContactLayers({
    objects: [{ id: "floor", bound: planeBound([0, 0, 0], [0, 1, 0], { depth: 1 }) }],
    rules: ["floor BELOW driver.sole.* tol 4mm"],
  });
  const sole = (y: number) => joinBody([{ positions: limb([0, y, 0], [0, y, .25], .04, 120).map((v, i) => i % 3 === 1 ? y : v), parts: 0, names: ["driver.sole.right"] }]);
  assert.equal(layers.check({ tick: 0, body: sole(.001) }).hits.length, 0);
  const pushed = layers.check({ tick: 7, clip: "latch@0.20", body: sole(-.03) });
  assert.equal(pushed.violations[0]!.part, "driver.sole.right");
  assert.ok(Math.abs(pushed.violations[0]!.depth - .03) < 1e-6);
  save("floor-sole-broken.png", pushed, { right: [1, 0, 0], up: [0, 1, 0] });
});

/* ---------------------------------------------------------- shell + cabin */

test("NOT_INSIDE a shell hull except the cabin volume: legs in the cabin pass, a knee in the body side fails", () => {
  // Car body: a k-DOP over the body's corners; the cabin is a box carved out of it.
  const bodyPts = boxTriangles([0, .6, 0], [.9, .6, 2.2]);
  const layers = createContactLayers({
    objects: [
      { id: "car.shell", follow: "car", bound: hullFromPoints(bodyPts) },
      { id: "car.cabin", follow: "car", bound: boxFromPoints(new Float32Array([-.75, .25, -.8, .75, 1.3, .9])) },
    ],
    rules: ["driver.* NOT_INSIDE car.shell except car.cabin tol 1cm"],
  });
  const car = rotY(.3, [5, 0, 0]);
  const inCabin = toCar(car, sphere([.3, .6, 0], .1));
  assert.equal(layers.check({ tick: 0, transforms: { car }, body: { positions: inCabin, parts: new Uint16Array(400), partNames: ["driver.knee.left"] } }).hits.length, 0);
  const inSide = toCar(car, sphere([.3, .6, 1.4], .1));
  const r = layers.check({ tick: 3, transforms: { car }, body: { positions: inSide, parts: new Uint16Array(400), partNames: ["driver.knee.left"] } });
  assert.equal(r.violations[0]!.part, "driver.knee.left");
  assert.ok(r.violations[0]!.depth > .4);
});
function toCar(m: Mat4, p: Float32Array) {
  const o = new Float32Array(p.length);
  for (let i = 0; i < p.length; i += 3) for (let a = 0; a < 3; a++) o[i + a] = m[a]! * p[i]! + m[a + 4]! * p[i + 1]! + m[a + 8]! * p[i + 2]! + m[a + 12]!;
  return o;
}

/* -------------------------------------------------------- grid exactness */

test("the grid's representative shortcut finds exactly what brute force finds (shell, box, capsule)", () => {
  let seed = 7;
  const rnd = () => (seed = (seed * 1103515245 + 12345) % 2147483648) / 2147483648;
  const pts = new Float32Array(30000).map(() => rnd() * 1.2 - .6);
  const bounds = {
    shell: shellFromMesh(boxTriangles([0, 0, 0], [.3, .2, .25]), { thickness: .04 }),
    box: boxFromPoints(new Float32Array([-.2, -.1, -.3, .25, .2, .1])),
    capsule: capsuleFromPoints(new Float32Array([-.3, 0, 0, .3, .1, .1, 0, -.1, -.1])),
  };
  for (const [name, bound] of Object.entries(bounds)) {
    const layers = createContactLayers({ objects: [{ id: name, bound }], rules: [{ id: name, relation: "not-inside", object: name, parts: ["*"], tolerance: .01, nearMiss: .005 }] });
    const r = layers.check({ tick: 0, body: { positions: pts, parts: new Uint16Array(10000), partNames: ["p"] } });
    for (let v = 0; v < 10000; v++) {
      const d = -boundDistance(bound, pts[v * 3]!, pts[v * 3 + 1]!, pts[v * 3 + 2]!);
      const expected = d > .01 ? 2 : d > .005 ? 1 : 0;
      assert.equal(r.vertexStatus[v], expected, `${name} vertex ${v} depth ${d}`);
    }
  }
});

test("a shell is a skin: behind a face within thickness is inside, deeper (the cabin air) is not", () => {
  const panel = shellFromMesh(boxTriangles([0, 0, 0], [1, 1, .01]), { thickness: .03 });
  // Thin closed slab: just behind the +z face is inside; in front is outside.
  assert.ok(boundDistance(panel, 0, 0, .005) < 0);
  assert.ok(boundDistance(panel, 0, 0, .05) > 0);
  // A single open surface (a body skin with nothing behind it): inside only within its thickness.
  const skin = shellFromMesh(new Float32Array([-1, -1, 0, 1, -1, 0, 1, 1, 0, -1, -1, 0, 1, 1, 0, -1, 1, 0]), { thickness: .03 });
  assert.ok(Math.abs(boundDistance(skin, 0, 0, -.02) + .02) < 1e-6);
  assert.ok(boundDistance(skin, 0, 0, -.05) > 0);
  // Winding disagreeing with the renderer's normals is fixed by passing them.
  const flipped = shellFromMesh(new Float32Array([-1, -1, 0, 1, 1, 0, 1, -1, 0]), { thickness: .03, outward: new Float32Array([0, 0, 1, 0, 0, 1, 0, 0, 1]) });
  assert.ok(boundDistance(flipped, .5, -.2, -.01) < 0);
});

/* ------------------------------------------------------------ log & tools */

test("the log keeps the worst tick per rule x part, with first/last red ticks and counts", () => {
  const layers = seatLayers(), log = createContactLog();
  const depths = [-.004, .02, .05, .03, -.004];
  depths.forEach((d, i) => log.add(layers.check(seatTick(100 + i, .35 + .12 - d - (d > 0 ? 0 : 0)))));
  const pelvis = log.failures().find(w => w.part === "driver.pelvis" && w.relation === "below")!;
  assert.equal(pelvis.tick, 102);
  assert.equal(pelvis.failingTicks, 3);
  assert.equal(pelvis.firstFailTick, 101);
  assert.equal(pelvis.lastFailTick, 103);
  assert.match(formatContactHit(pelvis), /\(3\/5 ticks red, first 101, last 103\)/);
});

test("rules parse from text; mistakes are errors, not silent passes", () => {
  const r = parseContactRule("door.leaf OUTSIDE driver.*,boot.* except-parts driver.hand.* while door<1 tol 5mm near 2mm");
  assert.deepEqual({ ...r, id: undefined }, { id: undefined, relation: "not-inside", object: "door.leaf", parts: ["driver.*", "boot.*"], exceptParts: ["driver.hand.*"], when: { signal: "door", op: "<", value: 1 }, tolerance: .005, nearMiss: .002 });
  assert.equal(parseContactRule("driver.* NOT_INSIDE car.shell except car.cabin tol 1cm").object, "car.shell");
  assert.throws(() => parseContactRule("seat below pelvis"));
  assert.throws(() => parseContactRule("seat BELOW pelvis tol twelve"));
  assert.throws(() => parseContactRule("seat BELOW pelvis sometimes x"));
  assert.throws(() => createContactLayers({ objects: [], rules: ["seat BELOW pelvis"] }), /no object seat/);
  assert.throws(() => createContactLayers({ objects: [{ id: "b", bound: boxFromPoints([0, 0, 0, 1, 1, 1]) }], rules: ["b BELOW p"] }), /needs a surface/);
  assert.throws(() => createContactLayers({ objects: [{ id: "f", follow: "car", bound: planeBound([0, 0, 0], [0, 1, 0]) }], rules: ["f BELOW p"] })
    .check({ tick: 0, body: { positions: [0, 0, 0], parts: [0], partNames: ["p"] } }), /no such transform/);
  // A signal gate.
  const gated = createContactLayers({ objects: [{ id: "f", bound: planeBound([0, 0, 0], [0, 1, 0]) }], rules: ["f BELOW p while door<1 tol 1mm"] });
  const under = { positions: [0, -.1, 0], parts: [0], partNames: ["p"] };
  assert.equal(gated.check({ tick: 0, signals: { door: 1 }, body: under }).hits.length, 0);
  assert.equal(gated.check({ tick: 0, signals: { door: .5 }, body: under }).violations.length, 1);
});

test("parts by nearest skeleton segment; overlay and heat view carry the red", () => {
  const pts = new Float32Array([0, .9, 0, 0, .5, .02, 0, .1, 0, .5, 1.4, 0]);
  const { parts, names } = labelBySegments(pts, [{ name: "thigh", a: [0, 1, 0], b: [0, .55, 0], radius: .07 }, { name: "calf", a: [0, .55, 0], b: [0, .1, 0], radius: .05 }], { fallback: "upper", maxDistance: .2 });
  assert.deepEqual([...parts].map(p => names[p]), ["thigh", "calf", "calf", "upper"]);
  const broken = seatLayers().check(seatTick(1, .35 + .12 - .05));
  const o = contactOverlay(broken);
  assert.ok(o.points.length / 3 === o.status.length && o.status.includes(2));
  assert.deepEqual([...o.colors.slice(0, 3)].length, 3);
  const raster = contactHeatRaster(broken, { width: 64, height: 64 });
  let red = 0;
  for (let i = 0; i < raster.rgba.length; i += 4) if (raster.rgba[i]! > 150 && raster.rgba[i + 1]! < 80) red++;
  assert.ok(red > 10, `red pixels ${red}`);
});

test("inspector hook: marks come back per mesh id and vertex; undrawn vertices and non-body meshes are never flagged", () => {
  const layers = createContactLayers({ objects: [{ id: "floor", bound: planeBound([0, 0, 0], [0, 1, 0], { depth: 1 }) }], rules: ["floor BELOW driver.sole.* tol 4mm"] });
  const evaluate = createFrameEvaluator(layers, {
    label: m => m.id === "driver.boot.right" ? "driver.sole.right" : undefined,
    context: f => ({ phases: [f.stage] }),
  });
  // Vertex 0 above the floor, 1 drawn and 3 cm under it, 2 under it but not in the index (masked).
  const boot = { id: "driver.boot.right", position: [0, .01, 0, .1, -.03, 0, .2, -.05, 0, .3, .01, 0], index: [0, 1, 3] };
  const car = { id: "car#0", position: [0, -1, 0, 1, -1, 0, 0, -1, 1], index: [0, 1, 2] };
  const r = evaluate({ tick: 42, seconds: .7, stage: "transfer", fraction: .5, phase: "boarding", meshes: [car, boot] });
  assert.deepEqual(r.marks.map(m => [m.id, [...m.flags]]), [["driver.boot.right", [0, 2, 0, 0]]]);
  assert.equal(r.violations![0]!.id, "driver.boot.right");
  assert.equal(r.violations![0]!.vertex, 1);
  assert.equal(r.violations![0]!.severity, "red");
  assert.equal(r.report.violations[0]!.clip, "transfer@0.50");
});

test("NO_SLIDE: a planted sole that skates is red with how far; a heel-to-toe roll and a step are not slides", () => {
  const layers = createContactLayers({ objects: [{ id: "deck", follow: "car", bound: planeBound([0, 0, 0], [0, 1, 0], { depth: .5 }) }], rules: ["deck NO_SLIDE driver.sole.* tol 12mm contact 4mm"] });
  const sole = (dx: number, lift = 0) => ({ positions: new Float32Array(Array.from({ length: 20 }, (_, i) => [dx + (i % 5) * .05, lift + (i < 10 ? 0 : 0), Math.floor(i / 5) * .03]).flat()), parts: new Uint16Array(20), partNames: ["driver.sole.left"] });
  const car = (x: number): Mat4 => [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, 0, 0, 1];
  // Planted while the deck (and the car frame it is tagged in) moves: no slide relative to the surface.
  for (let i = 0; i < 5; i++) assert.equal(layers.check({ tick: i, transforms: { car: car(i * .1) }, body: sole(i * .1) }).hits.length, 0);
  // Skating 4.4 cm relative to the surface over the next ticks.
  let r!: ContactReport;
  for (let i = 1; i <= 4; i++) r = layers.check({ tick: 4 + i, transforms: { car: car(.4) }, body: sole(.4 + i * .011) });
  const h = r.violations[0]!;
  assert.equal(h.part, "driver.sole.left");
  assert.ok(Math.abs(h.depth - .044) < 1e-6, `${h.depth}`);
  assert.match(formatContactHit(h), /slid 4\.4cm while planted on deck/);
  // A step: lift (anchors released), land 30 cm on: clear.
  layers.check({ tick: 9, transforms: { car: car(.4) }, body: sole(.6, .05) });
  assert.equal(layers.check({ tick: 10, transforms: { car: car(.4) }, body: sole(.7) }).hits.length, 0);
});

test("a single-sided open panel has no inside past its rim: a foot over a sill's top edge and a head under a lifted door edge are outside", () => {
  // Sill side panel: the plane x = .90 from y .10 to .40, facing +x (outside the car). Single-sided, open at the top.
  const tris: number[] = [];
  for (let i = 0; i < 10; i++) for (let j = 0; j < 6; j++) {
    const z0 = -.5 + i * .1, z1 = z0 + .1, y0 = .10 + j * .05, y1 = y0 + .05;
    tris.push(.9, y0, z0, .9, y1, z0, .9, y1, z1, .9, y0, z0, .9, y1, z1, .9, y0, z1);
  }
  const outward = new Float32Array(tris.length); for (let i = 0; i < outward.length; i += 3) outward[i] = 1;
  const shell = shellFromMesh(tris, { thickness: .03, outward }), old = shellFromMesh(tris, { thickness: .03, outward, openRims: "face-sign" });
  // 1.5 cm above the top edge and 1 cm inboard (the boot crossing the sill: Her x Wedge board tick 316).
  assert.ok(old.kind === "shell" && boundDistance(old, .89, .415, 0) < 0, "face sign: read as inside (the 2.9 cm ceiling)");
  assert.ok(boundDistance(shell, .89, .415, 0) > 0, "past the rim: outside");
  // Behind the panel face, below the rim: still inside the 3 cm skin.
  assert.ok(boundDistance(shell, .885, .30, 0) < -.01, "behind the face: inside");
});

test("an open panel's skin ends at its rim: just under the top edge and inboard, the depth is the way out past the rim", () => {
  const tris: number[] = [];
  for (let i = 0; i < 10; i++) for (let j = 0; j < 6; j++) {
    const z0 = -.5 + i * .1, z1 = z0 + .1, y0 = .10 + j * .05, y1 = y0 + .05;
    tris.push(.9, y0, z0, .9, y1, z0, .9, y1, z1, .9, y0, z0, .9, y1, z1, .9, y0, z1);
  }
  const outward = new Float32Array(tris.length); for (let i = 0; i < outward.length; i += 3) outward[i] = 1;
  const shell = shellFromMesh(tris, { thickness: .03, outward });
  // Sole 4 mm under the top edge (y .40), 2.9 cm inboard: 4 mm deep, not 2.9 cm (Her x Wedge board tick 316).
  const d = boundDistance(shell, .871, .396, 0);
  assert.ok(d < -.003 && d > -.006, `depth ${d}`);
  // Mid-panel, 2 cm behind the face: the full 2 cm.
  assert.ok(Math.abs(boundDistance(shell, .88, .25, 0) + .02) < 1e-3);
});

test("measured skins: a lone body panel has a 5 mm skin, a double wall its real gap, a closed slab its depth (capped)", () => {
  // The outer sill skin at x .9 facing +x (Her x Wedge tick 340: calf 2 cm inboard, no inner wall within 25 cm).
  const wall = (x: number, n: 1 | -1) => {
    const t: number[] = [];
    for (let i = 0; i < 10; i++) for (let j = 0; j < 6; j++) {
      const z0 = -.5 + i * .1, z1 = z0 + .1, y0 = .10 + j * .05, y1 = y0 + .05;
      t.push(x, y0, z0, x, y1, z0, x, y1, z1, x, y0, z0, x, y1, z1, x, y0, z1);
    }
    const o = new Array(t.length).fill(0); for (let i = 0; i < o.length; i += 3) o[i] = n;
    return { t, o };
  };
  const outer = wall(.9, 1);
  const lone = shellFromMesh(outer.t, { thickness: .03, outward: outer.o, measured: { floor: .005 } });
  assert.ok(lone.faceThickness!.every(v => Math.abs(v - .005) < 1e-6));
  assert.ok(boundDistance(lone, .88, .25, 0) > 0, "2 cm behind a lone skin is not inside it");
  assert.ok(Math.abs(boundDistance(lone, .897, .25, 0) + .003) < 1e-3, "3 mm behind it is 3 mm in");
  // Unmeasured, the same point reads the assumed 3 cm slab (the old reading).
  assert.ok(Math.abs(boundDistance(shellFromMesh(outer.t, { thickness: .03, outward: outer.o }), .88, .25, 0) + .02) < 1e-3);
  // A double wall: an inner face 1.5 cm inboard facing the cabin. Between the walls is inside, past the inner one is not.
  const inner = wall(.885, -1);
  const dbl = shellFromMesh([...outer.t, ...inner.t], { thickness: .03, outward: [...outer.o, ...inner.o], measured: { floor: .005 } });
  assert.ok(dbl.faceThickness!.subarray(0, 120).every(v => Math.abs(v - .015) < 1e-4), `outer skin ${dbl.faceThickness![0]}`);
  assert.ok(boundDistance(dbl, .894, .25, 0) < -.004, "inside the double wall");
  assert.ok(boundDistance(dbl, .875, .25, 0) > 0, "inboard of the inner wall");
  // A closed 10 cm slab keeps the 3 cm cap.
  const slab = shellFromMesh([...outer.t, ...wall(.8, -1).t], { thickness: .03, outward: [...outer.o, ...wall(.8, -1).o], measured: {} });
  assert.ok(slab.faceThickness!.subarray(0, 120).every(v => Math.abs(v - .03) < 1e-6));
  assert.ok(Math.abs(boundDistance(slab, .88, .25, 0) + .02) < 1e-3);
});

test("real-surface depth: a shin through a thin wheel rim reads how far the rim is inside the shin, not the rim's radius", () => {
  // A closed rim tube along x (radius 1.3 cm, axis y .30 z 0) and a shin (radius 5 cm, axis along y at z .03).
  const R = .013, tube: number[] = [], out: number[] = [];
  for (let i = 0; i < 40; i++) for (let j = 0; j < 16; j++) {
    const x0 = -.2 + i * .01, x1 = x0 + .01, a0 = j / 16 * 2 * Math.PI, a1 = (j + 1) / 16 * 2 * Math.PI;
    const p = (x: number, a: number) => [x, .30 + R * Math.cos(a), R * Math.sin(a)];
    const o = (a: number) => [0, Math.cos(a), Math.sin(a)];
    tube.push(...p(x0, a0), ...p(x1, a0), ...p(x1, a1), ...p(x0, a0), ...p(x1, a1), ...p(x0, a1));
    out.push(...o(a0), ...o(a0), ...o(a1), ...o(a0), ...o(a1), ...o(a1));
  }
  const rim = shellFromMesh(tube, { thickness: .03, outward: out, measured: { floor: .005 } });
  const shin: number[] = [];
  for (let k = 0; k <= 60; k++) for (let j = 0; j < 36; j++) { const a = j / 36 * 2 * Math.PI; shin.push(.05 * Math.cos(a), .10 + k * .005, .03 + .05 * Math.sin(a)); }
  // The rim's nearest surface is 3 - 1.3 = 1.7 cm from the shin's axis: 5 - 1.7 = 3.3 cm inside the shin.
  const real = partOverlap(rim, shin);
  assert.ok(Math.abs(real - .033) < .002, `real ${real}`);
  const layers = createContactLayers({ objects: [{ id: "car.shell", bound: rim }], rules: ["driver.* NOT_INSIDE car.shell tol 10mm"] });
  const r = layers.check({ tick: 0, body: { positions: new Float32Array(shin), parts: new Uint16Array(shin.length / 3), partNames: ["driver.calf.left"] } });
  const h = r.violations[0]!;
  assert.ok(h && h.skinDepth! <= R + 1e-3, `skin ${h?.skinDepth}`);
  assert.ok(Math.abs(h.depth - .033) < .002 && h.surfaceDepth === h.depth, `depth ${h?.depth}`);
  // Clear of the rim (axis 8 cm away): nothing.
  const clear = shin.map((v, i) => i % 3 === 2 ? v + .05 : v);
  assert.equal(layers.check({ tick: 0, body: { positions: new Float32Array(clear), parts: new Uint16Array(clear.length / 3), partNames: ["driver.calf.left"] } }).hits.length, 0);
  // A sole 6 mm into a floor slab's surface: the real depth is the sink (a broad floor, big triangles).
  const floor = [-.5, 0, -.5, .5, 0, .5, .5, 0, -.5, -.5, 0, -.5, -.5, 0, .5, .5, 0, .5];
  const slab = shellFromMesh(floor, { thickness: .03, outward: Array(18).fill(0).map((_, i) => i % 3 === 1 ? 1 : 0) });
  const foot: number[] = [];
  for (let k = 0; k <= 25; k++) for (let j = 0; j < 36; j++) { const a = j / 36 * 2 * Math.PI; foot.push(-.12 + k * .01, .034 + .04 * Math.cos(a), .04 * Math.sin(a)); }
  assert.ok(Math.abs(partOverlap(slab, foot) - .006) < .002, `foot ${partOverlap(slab, foot)}`);
});
