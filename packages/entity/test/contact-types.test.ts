// Contact types (DESIGN §1.2, P2): typed anchors, labels, derive ops, derivers, Ht / Hs, the one-definition registry.
// Nothing at runtime reads a ResolvedType yet: the legacy BoundarySet it carries must be byte-for-byte the set (and FNV
// hash) scenes load today, so P2 changes no solver correction and no gate reading.
// Re-pin after an intended change: KEEL_PIN_PRINT=1 node --test packages/entity/test/contact-types.test.ts
import assert from "node:assert/strict";
import test from "node:test";
import { CONTACT_TYPE, decode, encode } from "@keel-engine/codec";
import { freezeBoundarySet, type BoundarySet } from "../src/layer-solver.ts";
import { ContactFreezeError } from "../src/contact/classes.ts";
import {
  bodyContactType, boxTriangles, contactTypeFor, contactTypeHash, deriveAnchor, placeContactType, registerContactType, registerDeriver,
  resetContactTypes, resolveContactType, selects, type ContactGeometry, type ContactType,
} from "../src/contact/types.ts";

const NON_EXACT = ["hypot", "sin", "cos", "tan", "asin", "acos", "atan", "atan2", "exp", "expm1", "log", "log1p", "log10", "log2", "pow", "cbrt", "sinh", "cosh", "tanh", "asinh", "acosh", "atanh"] as const;
function withoutPlatformMath<T>(run: () => T): T {
  const m = Math as unknown as Record<string, unknown>, saved = NON_EXACT.map(k => m[k]);
  for (const k of NON_EXACT) m[k] = () => { throw new Error(`platform Math.${k} called on the contact-type path`); };
  try { return run(); } finally { NON_EXACT.forEach((k, i) => { m[k] = saved[i]; }); }
}

const PINS: Record<string, string> = {
  "counter.Ht": "0359b186f41d02a3",
  "counter.Hs": "b7d31d30ad437e0e",
  "chair.Ht": "ab7c599c0dfd1f94",
  "chair.Hs.seed-a": "5783ad304b77dd68",
  "chair.Hs.seed-b": "0b7f56a4cc13d6e3",
  "body.Ht": "90434e7dece49cac",
};
function pinned(name: string, d: string) {
  if (process.env["KEEL_PIN_PRINT"]) { console.log(`  "${name}": "${d}",`); return; }
  assert.equal(d, PINS[name], `${name}: ${d} != pinned ${PINS[name]} (re-pin only for an intended change)`);
}

/* ------------------------------------------------------------------ fixtures */

const COUNTER_GEOMETRY: ContactGeometry = {
  slab: { triangles: boxTriangles([-1.61, .9405, -.425], [1.61, .9805, .425]), material: "laminate", role: "trim" },
  base: { triangles: boxTriangles([-1.5, 0, -.35], [1.5, .9405, .35]), role: "primary" },
  rail: { triangles: boxTriangles([-1.2, .99, .44], [1.2, 1.01, .46]), material: "chrome" },
};
const COUNTER: ContactType = {
  type: "fixture/counter", version: 1, source: "test/contact-types.test.ts",
  labels: [{ select: "mat:laminate", class: "surface.laminate" }, { select: "layer:counter.*", class: "surface.laminate" }, { select: "part:rail", class: "rigid.prop" }],
  boundary: { kind: "authored", layers: [{ id: "counter.top", prim: { kind: "plane", normal: [0, 1, 0], offset: .9805, halfExtent: [1.61, .425], origin: [0, .9805, 0], tangent: [1, 0, 0] } }], anchors: { "work.top": [0, .9805, 0] } },
  anchors: {
    "work.top": { kind: "top", derive: { op: "top-surface", from: "part:slab" } },
    "rail.grab": { kind: "grab", derive: { op: "handle-bar", from: "part:rail" } },
    "stand.front": { kind: "stand", pos: [0, 0, .75], normal: [0, 1, 0], class: "floor" },
    base: { kind: "rest", derive: { op: "base-ring", from: "part:base" } },
  },
  recipes: ["stand-at-counter", "lean-on-counter"],
};

/** A generated chair: a cushion box whose size comes from a seed's numbers (a stand-in for a generator). */
const chairGeometry = (w: number, h: number, d: number): ContactGeometry => ({
  cushion: { triangles: boxTriangles([-w / 2, h - .1, -d / 2], [w / 2, h, d / 2]), role: "cushion", tags: ["sit"] },
  frame: { triangles: boxTriangles([-w / 2 - .03, 0, -d / 2 - .03], [w / 2 + .03, h - .1, d / 2 + .03]), material: "metal" },
});
const chairSet = (_p: Readonly<Record<string, unknown>>, input: unknown): BoundarySet => {
  const { w, h, d } = input as { w: number; h: number; d: number };
  return {
    type: "fixture/chair", version: 2, source: "fixture/chair@2",
    layers: [{ id: "seat.cushion", prim: { kind: "box", center: [0, h - .05, 0], axes: [[1, 0, 0], [0, 1, 0], [0, 0, 1]], half: [w / 2, .05, d / 2] }, allowance: .004 }],
    anchors: { "seat.front": [0, h, d / 2], "seat.contact": [0, h, d / 2 - .06], "h.range": [.36, .5, 0] },
  };
};
registerDeriver("fixture/chair@2", chairSet);
const CHAIR: ContactType = {
  type: "fixture/chair", version: 2, source: "test/contact-types.test.ts",
  labels: [{ select: "part:cushion", class: "seat.foam.lounge" }, { select: "layer:seat.*", class: "seat.foam.lounge" }],
  boundary: { kind: "derived", deriver: "fixture/chair@2", params: { tag: "sit" } },
  anchors: {
    "seat.front": { kind: "seat", derive: { op: "front-edge", from: "part:cushion" } },
    "seat.contact": { kind: "seat", derive: { op: "seat-contact", from: "tag:sit", params: { behindFront: .06 } } },
    "h.range": { kind: "range", derive: { op: "deriver" } },
  },
  recipes: ["sit-on-chair"],
};
const SEEDS = { "seed-a": { w: .56, h: .45, d: .52 }, "seed-b": { w: .6, h: .43, d: .55 } } as const;

/* ------------------------------------------------------------------ tests */

test("legacy compatibility: the resolved set is the set and FNV hash scenes load today; bare anchors stay points", () => {
  const legacy = freezeBoundarySet({ type: COUNTER.type, version: 1, layers: [{ id: "counter.top", prim: (COUNTER.boundary as Extract<ContactType["boundary"], { kind: "authored" }>).layers[0]!.prim }], anchors: { "work.top": [0, .9805, 0] }, source: COUNTER.source });
  const r = resolveContactType(COUNTER, { geometry: COUNTER_GEOMETRY });
  assert.equal(r.set.hash, legacy.hash);
  assert.deepEqual(JSON.parse(JSON.stringify(r.set)), JSON.parse(JSON.stringify(legacy)));
  // An undeclared legacy anchor stays a plain anchor; a declared bare V3 too.
  const pointOnly = resolveContactType({ ...COUNTER, anchors: { foot: [0, 0, .3] } }, { geometry: COUNTER_GEOMETRY });
  assert.deepEqual(pointOnly.anchors["foot"], { kind: "anchor", pos: [0, 0, .3] });
  assert.deepEqual(pointOnly.anchors["work.top"], { kind: "anchor", pos: [0, .9805, 0] });
  // A derived set from a deriver is the deriver's set, frozen as today.
  const chair = resolveContactType(CHAIR, { input: SEEDS["seed-a"], geometry: chairGeometry(.56, .45, .52), seed: "seed-a" });
  assert.equal(chair.set.hash, freezeBoundarySet(chairSet({}, SEEDS["seed-a"])).hash);
});

test("derive ops: top surface, front edge, seat contact, base ring, handle bar, with no platform Math", () => {
  const r = withoutPlatformMath(() => resolveContactType(COUNTER, { geometry: COUNTER_GEOMETRY }));
  assert.deepEqual(r.anchors["work.top"], { kind: "top", derive: { op: "top-surface", from: "part:slab" }, pos: [0, .9805, 0], normal: [0, 1, 0], axis: [0, 0, 1], extent: [1.61, .425], class: "surface.laminate" });
  assert.deepEqual(r.anchors["rail.grab"]!.pos, [0, 1, .45]);
  assert.deepEqual(r.anchors["rail.grab"]!.axis, [1, 0, 0]);
  assert.deepEqual(r.anchors["rail.grab"]!.extent, [1.2, .01]);
  assert.equal(r.anchors["rail.grab"]!.class, "rigid.prop");
  assert.deepEqual(r.anchors["base"]!.pos, [0, 0, 0]);
  assert.deepEqual(r.anchors["base"]!.normal, [0, -1, 0]);
  assert.deepEqual(r.anchors["stand.front"], { kind: "stand", pos: [0, 0, .75], normal: [0, 1, 0], class: "floor" });
  const c = withoutPlatformMath(() => resolveContactType(CHAIR, { input: SEEDS["seed-a"], geometry: chairGeometry(.56, .45, .52), seed: "seed-a" }));
  // The derived anchors agree with the deriver's own (to its 10 µm grid).
  for (const name of ["seat.front", "seat.contact"] as const) for (let k = 0; k < 3; k++) assert.ok(Math.abs(c.anchors[name]!.pos[k]! - c.set.anchors[name]![k]!) <= 1e-5, `${name}[${k}]`);
  assert.equal(c.anchors["seat.contact"]!.class, "seat.foam.lounge");
  // "deriver": the deriver's anchor of the same name; a range takes its [min, max] from it.
  assert.deepEqual(c.anchors["h.range"], { kind: "range", derive: { op: "deriver" }, pos: [.36, .5, 0], extent: [.36, .5] });
  assert.throws(() => resolveContactType({ ...CHAIR, anchors: { nope: { kind: "seat", derive: { op: "deriver" } } } }, { input: SEEDS["seed-a"] }), /made no "nope"/);
  assert.throws(() => deriveAnchor({ op: "top-surface", from: "part:nothing" }, COUNTER_GEOMETRY), ContactFreezeError);
  assert.throws(() => deriveAnchor({ op: "seat-contact", from: "part:slab" }, COUNTER_GEOMETRY), /behindFront/);
});

test("parametric sweep: derived anchors move continuously with the generator's numbers (no jumps, no flips)", () => {
  let prev: readonly number[] | undefined;
  for (let i = 0; i <= 40; i++) {
    const w = .5 + i * .005, h = .42 + i * .001, d = .5 + i * .002;
    const c = resolveContactType(CHAIR, { input: { w, h, d }, geometry: chairGeometry(w, h, d), seed: `sweep-${i}` });
    const p = [...c.anchors["seat.front"]!.pos, ...c.anchors["seat.contact"]!.pos];
    if (prev) for (let k = 0; k < p.length; k++) assert.ok(Math.abs(p[k]! - prev[k]!) <= .0051, `step ${i} component ${k} jumped ${prev[k]} -> ${p[k]}`);
    assert.ok(Math.abs(c.anchors["seat.front"]!.pos[2] - d / 2) <= 1e-5 && Math.abs(c.anchors["seat.contact"]!.pos[2] - (d / 2 - .06)) <= 1e-5);
    prev = p;
  }
});

test("labels: selectors, last label wins, table defaults by material / role, a part with no class is an error", () => {
  const part = { triangles: [], material: "chrome", role: "trim", tags: ["sit"] };
  assert.ok(selects("part:rail*", { kind: "part", name: "rail.left", part }));
  assert.ok(selects("mat:chrome & role:trim", { kind: "part", name: "x", part }));
  assert.ok(!selects("mat:chrome & role:cushion", { kind: "part", name: "x", part }));
  assert.ok(selects("tag:sit", { kind: "part", name: "x", part }));
  assert.ok(!selects("part:x", { kind: "layer", name: "x" }));
  assert.ok(selects("layer:seat.*", { kind: "layer", name: "seat.back" }));
  assert.throws(() => selects("colour:red", { kind: "part", name: "x", part }), /unknown term kind/);
  const r = resolveContactType(COUNTER, { geometry: COUNTER_GEOMETRY });
  assert.deepEqual(r.parts, { base: "rigid.panel", rail: "rigid.prop", slab: "surface.laminate" });
  assert.deepEqual(r.layers.map(l => [l.id, l.class]), [["counter.top", "surface.laminate"]]);
  assert.throws(() => resolveContactType(COUNTER, { geometry: { ...COUNTER_GEOMETRY, blob: { triangles: [] } } }), /part "blob" has no class/);
  assert.throws(() => resolveContactType({ ...COUNTER, labels: COUNTER.labels.filter(l => !l.select.startsWith("layer:")) }, { geometry: COUNTER_GEOMETRY }), /layer "counter.top" has no class/);
  assert.throws(() => resolveContactType({ ...COUNTER, labels: [{ select: "*", class: "surface.marble" }] }, { geometry: COUNTER_GEOMETRY }), /names no class "surface.marble"/);
  // Bodies: proxies are skin unless a label says otherwise (hair -> strand.hair by default).
  const body = resolveContactType(bodyContactType({ type: "fixture/her", version: 1, source: "test", proxies: [{ id: "torso", from: "spine", to: "neck", radius: .12 }, { id: "hair.back", from: "head", to: "hairTip", radius: .03 }] }));
  assert.deepEqual(body.proxies.map(p => [p.id, p.class]), [["torso", "skin"], ["hair.back", "strand.hair"]]);
  assert.equal(body.layers.length, 0);
});

test("hashes: Ht is the declaration, Hs the instance (seed and resolved values); both pinned", () => {
  const counter = resolveContactType(COUNTER, { geometry: COUNTER_GEOMETRY });
  const a = resolveContactType(CHAIR, { input: SEEDS["seed-a"], geometry: chairGeometry(.56, .45, .52), seed: "seed-a" });
  const b = resolveContactType(CHAIR, { input: SEEDS["seed-b"], geometry: chairGeometry(.6, .43, .55), seed: "seed-b" });
  assert.equal(a.typeHash, b.typeHash);
  assert.notEqual(a.hash, b.hash);
  assert.equal(counter.typeHash, contactTypeHash(COUNTER));
  // Ht ignores source text; changes with a label; Hs follows Ht.
  assert.equal(contactTypeHash({ ...COUNTER, source: "elsewhere" }), counter.typeHash);
  const relabelled = { ...COUNTER, labels: [...COUNTER.labels, { select: "part:base", class: "rigid.metal" }] };
  assert.notEqual(contactTypeHash(relabelled), counter.typeHash);
  assert.notEqual(resolveContactType(relabelled, { geometry: COUNTER_GEOMETRY }).hash, counter.hash);
  const body = bodyContactType({ type: "fixture/her", version: 1, source: "test", proxies: [{ id: "torso", from: "spine", to: "neck", radius: .12 }] });
  pinned("counter.Ht", counter.typeHash); pinned("counter.Hs", counter.hash);
  pinned("chair.Ht", a.typeHash); pinned("chair.Hs.seed-a", a.hash); pinned("chair.Hs.seed-b", b.hash);
  pinned("body.Ht", contactTypeHash(body));
});

test("CONTACT_TYPE codec: a declaration round-trips through its canonical bytes", () => {
  const rec = {
    type: "fixture/counter", version: 1, labels: COUNTER.labels.map(l => ({ ...l })),
    boundary: { kind: "derived", deriver: "fixture/chair@2", params: { tag: "sit", n: 3 } },
    anchors: { "work.top": { kind: "top", pos: [0, .9805, 0], normal: [0, 1, 0], extent: [1.61, .425], derive: { op: "top-surface", from: "part:slab" } }, foot: [0, 0, .3] },
    recipes: ["stand-at-counter"], source: "",
  };
  const bytes = encode(CONTACT_TYPE, rec as never);
  assert.deepEqual(encode(CONTACT_TYPE, decode(CONTACT_TYPE, bytes) as never), bytes);
});

test("registry: the first instance is THE instance; an equal one is fine; a different one throws with the path and caller", () => {
  resetContactTypes();
  const a = resolveContactType(CHAIR, { input: SEEDS["seed-a"], geometry: chairGeometry(.56, .45, .52), seed: "seed-a" });
  assert.equal(registerContactType(a), a);
  assert.equal(registerContactType(resolveContactType(CHAIR, { input: SEEDS["seed-a"], geometry: chairGeometry(.56, .45, .52), seed: "seed-a" })), a);
  assert.equal(contactTypeFor("fixture/chair", "seed-a"), a);
  // Another seed is another instance.
  registerContactType(resolveContactType(CHAIR, { input: SEEDS["seed-b"], geometry: chairGeometry(.6, .43, .55), seed: "seed-b" }));
  const moved = resolveContactType(CHAIR, { input: { ...SEEDS["seed-a"], h: .46 }, geometry: chairGeometry(.56, .46, .52), seed: "seed-a" });
  assert.throws(() => registerContactType(moved), (e: Error) => e instanceof ContactFreezeError && /fixture\/chair@seed-a/.test(e.message) && /\.anchors\.seat\.|\.layers\./.test(e.message) && /contact-types\.test\.ts:\d+/.test(e.message));
  // Derivers: one function per id@version.
  registerDeriver("fixture/chair@2", chairSet);
  assert.throws(() => registerDeriver("fixture/chair@2", (p, i) => chairSet(p, i)), /bump its version/);
  assert.throws(() => registerDeriver("Chair", chairSet), /name@version/);
  assert.throws(() => resolveContactType({ ...CHAIR, boundary: { kind: "derived", deriver: "fixture/none@1" } }), /not registered/);
  resetContactTypes();
});

test("placement: placeContactType places the legacy set and carries each layer's class", () => {
  const c = resolveContactType(CHAIR, { input: SEEDS["seed-a"], geometry: chairGeometry(.56, .45, .52), seed: "seed-a" });
  const placed = placeContactType(c, [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 2, 0, 0, 1]);
  assert.deepEqual(placed.map(l => [l.id, l.class, l.hash]), [["seat.cushion", "seat.foam.lounge", c.set.hash]]);
  assert.equal(placed[0]!.prim.kind === "box" && placed[0]!.prim.center[0], 2);
});
