// The contact path is deterministic to the bit: the layer solver, boundary sets, contact bounds, seat fit, affordance
// actions and the garment winding number run on core's dmath (docs/CONVENTIONS.md "Deterministic math"), never on
// this machine's Math.sin/cos/hypot/... Two checks:
//   1. while the solver path runs, the platform's non-exact Math functions THROW: nothing on the path may call them;
//   2. every number the path produces is folded (float64 bits, FNV-1a 64) and pinned below. The pins were computed by
//      this code itself (dmath), not by platform Math, so the same digest must come out on every CPU and engine.
// To re-pin after an intended change: KEEL_PIN_PRINT=1 node --test packages/entity/test/contact-determinism.test.ts
import assert from "node:assert/strict";
import test from "node:test";
import { createLayerSolver, freezeBoundarySet, placeBoundarySet, sdf, type Body, type BoundarySet, type V3 } from "../src/layer-solver.ts";
import { bodyFromStature, fitSeat, type SeatAffordance } from "../src/seat-fit.ts";
import { ACTIONS, actionResidual, trigger, type ActionSocket } from "../src/affordance-actions.ts";
import { boundDistance, capsuleFromPoints, hullFromPoints, shellFromMesh, topSurfaceFromMesh } from "../src/contact-layers.ts";
import { outwardByWinding, seatFromTriangles, selfContactBounds } from "../src/body-contact.ts";
import { windingNumber } from "../src/layers.ts";
import { rand } from "./reference.ts";

/* ------------------------------------------------------------------ platform Math, poisoned while the path runs */

const NON_EXACT = ["hypot", "sin", "cos", "tan", "asin", "acos", "atan", "atan2", "exp", "expm1", "log", "log1p", "log10", "log2", "pow", "cbrt", "sinh", "cosh", "tanh", "asinh", "acosh", "atanh"] as const;
function withoutPlatformMath<T>(run: () => T): T {
  const m = Math as unknown as Record<string, unknown>, saved = NON_EXACT.map(k => m[k]);
  for (const k of NON_EXACT) m[k] = () => { throw new Error(`platform Math.${k} called on the deterministic contact path`); };
  try { return run(); } finally { NON_EXACT.forEach((k, i) => { m[k] = saved[i]; }); }
}

/* ------------------------------------------------------------------ digest: float64 bits of every number, in walk order */

function digest(value: unknown): string {
  let h = 0xcbf29ce484222325n;
  const P = 0x100000001b3n, M = 0xffffffffffffffffn, f = new Float64Array(1), b = new Uint8Array(f.buffer);
  const byte = (x: number) => { h = ((h ^ BigInt(x & 0xff)) * P) & M; };
  const text = (s: string) => { for (let i = 0; i < s.length; i++) { const c = s.charCodeAt(i); byte(c); byte(c >> 8); } };
  const walk = (v: unknown): void => {
    if (typeof v === "number") { f[0] = v; byte(1); for (let i = 0; i < 8; i++) byte(b[i]!); return; }   // (little-endian on every platform node runs on)
    if (typeof v === "string") { byte(2); text(v); return; }
    if (typeof v === "boolean") { byte(v ? 3 : 4); return; }
    if (v === undefined || v === null) { byte(5); return; }
    if (ArrayBuffer.isView(v)) { byte(6); for (const x of Array.from(v as unknown as ArrayLike<number>)) walk(x); return; }
    if (v instanceof Map) { byte(7); for (const [k, x] of v) { walk(k); walk(x); } return; }
    if (Array.isArray(v)) { byte(8); for (const x of v) walk(x); return; }
    if (typeof v === "object") { byte(9); for (const k of Object.keys(v as object).sort()) { text(k); walk((v as Record<string, unknown>)[k]); } return; }
  };
  walk(value);
  return h.toString(16).padStart(16, "0");
}

const PINS: Record<string, string> = {
  // 1.1.0: the bolster compression law (body x seat.bolster* 10 -> 15 mm). With the old numbers it reads 263491debc2a551f.
  "layer-solver": "14275cfdf144e39f",
  "seat-fit": "ae246e23193ca265",
  "affordance-actions": "2ee796db61932e5d",
  "contact-bounds": "8d67b66dcd1e998b",
  "body-contact": "7eb045338c8c4e93",
  "layers-winding": "c15b15a5c25fb655",
};
const printed: Record<string, string> = {};
function pinned(name: string, value: unknown) {
  const d = digest(value);
  if (process.env["KEEL_PIN_PRINT"]) { printed[name] = d; console.log(`  "${name}": "${d}",`); return; }
  assert.equal(d, PINS[name], `${name}: digest ${d} != pinned ${PINS[name]} (re-pin only for an intended change)`);
}

/* ------------------------------------------------------------------ fixtures (inputs from a local mulberry32, not under test) */

const ID: V3 = [1, 0, 0];
const SET: BoundarySet = {
  type: "determinism-coupe", version: 1, source: "authored (test)", anchors: { hpoint: [0, .45, 0] },
  layers: [
    { id: "seat.back", prim: { kind: "box", center: [0, .85, -.27], axes: [ID, [0, 1, 0], [0, 0, 1]], half: [.25, .35, .10], round: .02 }, allowance: .010 },
    { id: "seat.headrest", prim: { kind: "box", center: [0, 1.22, -.24], axes: [ID, [0, 1, 0], [0, 0, 1]], half: [.12, .10, .07], round: .02 }, allowance: .010 },
    { id: "seat.bolster.left", prim: { kind: "box", center: [.10, .33, .18], axes: [ID, [0, 1, 0], [0, 0, 1]], half: [.06, .06, .15], round: .02 }, allowance: .010 },
    { id: "car.wheel", prim: { kind: "capsule", a: [-.2, .72, .45], b: [.2, .72, .45], radius: .03 }, allowance: .002 },
    { id: "car.door", prim: { kind: "sphere", center: [-.6, .7, .1], radius: .3 }, allowance: .002 },
    { id: "floor", prim: { kind: "plane", normal: [0, 1, 0], offset: 0 }, allowance: .002 },
  ],
};
// A rigid, slightly yawed cabin matrix (column-major), as a car would place the set.
const CABIN = [0.99955003374898, 0, -0.0299955002024957, 0, 0, 1, 0, 0, 0.0299955002024957, 0, 0.99955003374898, 0, .013, .002, -.021, 1];

function seatedBody(r: () => number): Body {
  const j = (x: number, y: number, z: number): V3 => [x + (r() - .5) * .10, y + (r() - .5) * .10, z + (r() - .5) * .14];
  return {
    joints: {
      pelvis: j(0, .5, 0), chest: j(0, .85, -.1), neck: j(0, 1, -.15), head: j(0, 1.15, -.17),
      "hip.l": j(.09, .5, 0), "knee.l": j(.1, .46, .42), "ankle.l": j(.1, .1, .5), "toe.l": j(.1, .07, .64),
      "hip.r": j(-.09, .5, 0), "knee.r": j(-.1, .46, .42), "ankle.r": j(-.1, .1, .5), "toe.r": j(-.1, .07, .64),
      "shoulder.r": j(-.19, .95, 0), "elbow.r": j(-.24, .7, .04), "wrist.r": j(-.2, .66, .4),
      "shoulder.l": j(.19, .95, 0), "elbow.l": j(.24, .7, .04), "wrist.l": j(.2, .66, .4),
    },
    spine: ["pelvis", "chest", "neck", "head"],
    proxies: [
      { id: "torso", from: "pelvis", to: "chest", radius: .11 }, { id: "chest", from: "chest", to: "neck", radius: .12 }, { id: "head", from: "neck", to: "head", radius: .09 },
      { id: "thigh.left", from: "hip.l", to: "knee.l", radius: .07 }, { id: "calf.left", from: "knee.l", to: "ankle.l", radius: .05 }, { id: "foot.left", from: "ankle.l", to: "toe.l", radius: .035 },
      { id: "thigh.right", from: "hip.r", to: "knee.r", radius: .07 }, { id: "calf.right", from: "knee.r", to: "ankle.r", radius: .05 }, { id: "foot.right", from: "ankle.r", to: "toe.r", radius: .035 },
      { id: "upperarm.right", from: "shoulder.r", to: "elbow.r", radius: .04 }, { id: "forearm.right", from: "elbow.r", to: "wrist.r", radius: .035 },
      { id: "upperarm.left", from: "shoulder.l", to: "elbow.l", radius: .04 }, { id: "forearm.left", from: "elbow.l", to: "wrist.l", radius: .035 },
    ],
    chains: {
      "leg.left": { root: "hip.l", mid: "knee.l", end: "ankle.l", attach: "pelvis", carry: ["toe.l"], planted: true },
      "leg.right": { root: "hip.r", mid: "knee.r", end: "ankle.r", attach: "pelvis", carry: ["toe.r"], planted: true },
      "arm.right": { root: "shoulder.r", mid: "elbow.r", end: "wrist.r", attach: "chest", planted: true },
      "arm.left": { root: "shoulder.l", mid: "elbow.l", end: "wrist.l", attach: "chest" },
    },
    strands: { "hair.0": { points: [j(0, 1.22, -.2), j(0, 1.12, -.26), j(0, 1.02, -.3), j(0, .92, -.32)], radius: .01, carry: "head" } },
  };
}

/** A lumpy closed-ish triangle soup (a sphere with noise), and a cushion-like slab. */
function soup(r: () => number, n = 600): number[] {
  const out: number[] = [];
  for (let i = 0; i < n; i++) for (let k = 0; k < 3; k++) {
    const u = r() * 2 - 1, v = r() * 2 - 1, w = r() * 2 - 1, l = Math.sqrt(u * u + v * v + w * w) || 1, s = .3 + r() * .02;
    out.push(u / l * s, .4 + v / l * s, w / l * s);
  }
  return out;
}

/* ------------------------------------------------------------------ the pinned runs */

test("layer solver: 240 noisy seated frames, joints + corrections + report, no platform Math, pinned bits", () => {
  const r = rand(0x5eed01);
  const out = withoutPlatformMath(() => {
    const set = freezeBoundarySet(SET), placed = placeBoundarySet(set, CABIN), solver = createLayerSolver();
    const frames: unknown[] = [set.hash, placed];
    for (let f = 0; f < 240; f++) { const s = solver.step(f, seatedBody(r), placed); frames.push(s.joints, s.strands, s.corrections, s.raw); }
    const probe: number[] = [];
    for (let i = 0; i < 400; i++) { const q: V3 = [(r() - .5) * 1.4, r() * 1.5, (r() - .5) * 1.4]; for (const l of placed) probe.push(sdf(l.prim, q)); }
    return { frames, probe, report: solver.report(), corrections: solver.log.length };
  });
  assert.ok(out.corrections > 100, `the fixture exercises the solver (${out.corrections} corrections)`);
  pinned("layer-solver", out);
});

test("seat fit: statures x soles on a tilting, reaching wheel, no platform Math, pinned bits", () => {
  const seat: SeatAffordance = {
    name: "fixture.driver", hpoint: [0, .30, -.10], track: [0, .05, .9987492177719088],
    fore: { min: -.10, max: .10 }, height: { min: -.03, max: .03 }, recline: { min: .2, max: .5, preferred: .35 },
    heel: [.18, .02, .75], wheel: { centre: [0, .70, .45], axisX: [1, 0, 0], axisY: [0, .94, .3411744421846396], normal: [0, -.3411744421846396, .94], radius: .18,
      tilt: { min: -.10, max: .10 }, reach: { min: 0, max: .05 } }, roof: 1.12,
  };
  const out = withoutPlatformMath(() => [1.48, 1.55, 1.62, 1.70, 1.78, 1.86, 1.95].flatMap(st => [0, .05].map(sole => fitSeat(seat, bodyFromStature(st, { sole, hair: .02 })))));
  pinned("seat-fit", out);
});

test("affordance actions: every verb sampled through its timing, plus residuals, no platform Math, pinned bits", () => {
  const sockets: Record<string, ActionSocket> = {
    grab: { name: "fixture.wheel grip.right", kind: "grab", pos: [.15, .72, .42], normal: [0, .3, -.95], axis: [0, .95, .3], extent: [.05, .015] },
    seat: { name: "fixture.seat", kind: "seat", pos: [0, .45, 0], normal: [0, 1, 0], axis: [0, 0, 1], extent: [.25, .25] },
    top: { name: "fixture.sill top", kind: "top", pos: [.5, .35, .2], normal: [0, 1, 0], axis: [0, 0, 1], extent: [.1, .4] },
    panel: { name: "fixture.terminal panel", kind: "panel", pos: [0, 1.1, .5], normal: [0, .2, -.98], axis: [1, 0, 0], extent: [.2, .12] },
    anchor: { name: "fixture.door handle", kind: "anchor", pos: [-.6, .9, .3], normal: [-1, 0, 0], axis: [0, 0, 1] },
  };
  const out = withoutPlatformMath(() => {
    const samples: unknown[] = [];
    for (const name of Object.keys(ACTIONS)) {
      const kind = ACTIONS[name]!.accepts.find(k => k in sockets)!;
      for (const side of ["left", "right", "both"] as const) {
        const play = trigger(name, { side, socket: sockets[kind]!, override: { offset: [.004, -.002, .003], roll: .07, curl: .05 } });
        for (let i = 0; i <= 120; i++) samples.push(play.at(i / 120 * (play.action.timing.duration * 1.1)));
      }
      const posed = { palm: { p: [sockets[kind]!.pos[0] + .01, sockets[kind]!.pos[1] - .006, sockets[kind]!.pos[2] + .004] as V3, y: [0.1, 0.99, 0.05] as V3 }, tips: [[sockets[kind]!.pos[0], sockets[kind]!.pos[1] + .002, sockets[kind]!.pos[2]] as V3] };
      try { samples.push(actionResidual(name, sockets[kind]!, {}, posed as never)); } catch (e) { samples.push(String(e)); }
    }
    return samples;
  });
  pinned("affordance-actions", out);
});

test("contact bounds: top surface, shell, hull, capsule from a noisy mesh, distances, no platform Math, pinned bits", () => {
  const r = rand(0x5eed02), tris = soup(r);
  const out = withoutPlatformMath(() => {
    const bounds = [topSurfaceFromMesh(tris, { up: [0, 1, 0], cell: .02 }), shellFromMesh(tris, { thickness: .03 }), hullFromPoints(tris), capsuleFromPoints(tris)];
    const d: number[] = [];
    for (let i = 0; i < 2000; i++) { const x = (r() - .5) * .9, y = r() * .9, z = (r() - .5) * .9; for (const b of bounds) d.push(boundDistance(b, x, y, z)); }
    return d;
  });
  pinned("contact-bounds", out);
});

test("body contact: winding-oriented self skins and a seat from triangles, no platform Math, pinned bits", () => {
  const r = rand(0x5eed03), tris = soup(r, 400);
  const out = withoutPlatformMath(() => {
    const axis: V3[] = [[0, .1, 0], [0, .4, 0], [0, .7, 0]];
    const outward = outwardByWinding(tris, axis);
    const self = selfContactBounds({ torso: { triangles: tris, axis }, hips: { left: [.09, .5, 0], right: [-.09, .5, 0] }, shoulders: { left: [.19, .95, 0] }, neck: [0, 1, -.1] });
    const seat = seatFromTriangles(tris, { seatX: 0, cushionZ: 0, top: .8, bottom: .0, backTop: 1.2, backBottom: .3 });
    const d: number[] = [];
    for (let i = 0; i < 1200; i++) { const x = (r() - .5) * .8, y = r() * .9, z = (r() - .5) * .8; for (const b of Object.values(self)) d.push(boundDistance(b, x, y, z)); d.push(seat.height(x, z) ?? -1); }
    return { outward: Array.from(outward), d };
  });
  pinned("body-contact", out);
});

test("garment layers: winding number over a closed mesh, no platform Math, pinned bits", () => {
  const r = rand(0x5eed04);
  // An octahedron, scaled a little unevenly: closed, so inside = 1 and outside = 0 up to rounding (the bits are pinned).
  const Q = [.31, .4, 0, -.29, .4, 0, 0, .73, 0, 0, .09, 0, 0, .4, .27, 0, .4, -.33], T = [0, 2, 4, 2, 1, 4, 1, 3, 4, 3, 0, 4, 2, 0, 5, 1, 2, 5, 3, 1, 5, 0, 3, 5];
  const out = withoutPlatformMath(() => { const w: number[] = []; for (let i = 0; i < 3000; i++) w.push(windingNumber(T, Q, (r() - .5) * .8, r() * .9, (r() - .5) * .8)); return w; });
  pinned("layers-winding", out);
});

test("the poison works: a platform Math call on the path throws", () => {
  assert.throws(() => withoutPlatformMath(() => Math.hypot(3, 4)), /platform Math.hypot/);
  assert.equal(Math.hypot(3, 4), 5, "restored afterwards");
});
