// The runtime per-frame check (contact/frame-check.ts) reads the same compiled world as the swept checker: same limits,
// same statuses; temporal coherence never misses a contact the exhaustive pass sees.
import { expect, test } from "bun:test";
import { type Mat4 } from "../src/contact-layers.ts";
import { SURFACE_CLASSES } from "../src/contact/table.ts";
import { defineClassTable } from "../src/contact/classes.ts";
import { compileContactWorld, type CollisionProxy, type WorldObject } from "../src/contact/collision.ts";
import { createFrameChecker } from "../src/contact/frame-check.ts";
import { checkTake } from "../src/contact/swept.ts";

const at = (x: number, y: number, z: number): Mat4 => [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, y, z, 1];
const proxies: CollisionProxy[] = [
  { id: "torso", layer: "her/body", class: "skin", shape: { kind: "capsule", a: { bone: "pelvis", at: [0, .1, 0] }, b: { bone: "chest", at: [0, 0, 0] }, radius: .13 } },
  { id: "hand.right", layer: "her/body", class: "skin", shape: { kind: "capsule", a: { bone: "wrist.r", at: [0, 0, 0] }, b: { bone: "hand.r", at: [0, 0, 0] }, radius: .035 } },
];
const HER: WorldObject = { object: "her", type: "her", hash: "0000000000000001", collision: { hero: proxies, mid: proxies, far: [{ ...proxies[0]!, covers: ["hand.right", "torso"] }] } };
const FLOOR: WorldObject = { object: "lot", type: "lot", hash: "0000000000000002", collision: { hero: [{ id: "floor", layer: "lot/floor", class: "floor", shape: { kind: "layer", layer: "floor" } }], mid: [], far: [], dropped: { floor: "hero only" } } };
const bones = (z: number, y = 1.15) => ({ pelvis: at(0, .9, 0), chest: at(0, 1.4, 0), "wrist.r": at(0, y, z), "hand.r": at(0, y, z + .08) });

test("the hand in the torso: red at the pair's tier tolerance, the same frame the swept checker calls a penetration", () => {
  const world = compileContactWorld({ table: SURFACE_CLASSES, objects: [HER] });
  const fc = createFrameChecker(world, ["her"], "hero");
  const r = fc.check({ objects: { her: { bones: bones(.1) } } });
  expect(r.red).toBe(1);
  const sw = checkTake(world, { take: "t", frames: [{ tick: 0, objects: { her: { bones: bones(.1) } } }], tiers: ["hero"] });
  expect(sw.events.map(e => e.kind)).toEqual(["penetration"]);
  expect(-r.depth[0]!).toBeCloseTo(sw.events[0]!.worst.value, 3);
  expect(fc.check({ objects: { her: { bones: bones(.4) } } }).red).toBe(0);
});

test("coherence: the same statuses and depths as the exhaustive pass on a random walk (no missed contact)", () => {
  const world = compileContactWorld({ table: SURFACE_CLASSES, objects: [HER, FLOOR] });
  const a = createFrameChecker(world, ["her", "lot"], "hero"), b = createFrameChecker(world, ["her", "lot"], "hero", { coherence: false });
  let seed = 7; const rnd = () => (seed = (seed * 1103515245 + 12345) % 2147483648) / 2147483648;
  let z = .3, y = 1.0, skipped = 0, reds = 0;
  for (let t = 0; t < 2000; t++) {
    z += (rnd() - .5) * .06; y += (rnd() - .5) * .06; z = Math.max(-.5, Math.min(.6, z)); y = Math.max(-.1, Math.min(1.6, y));
    const frame = { objects: { her: { bones: bones(z, y) }, lot: { layers: { floor: { bound: { kind: "plane" as const, origin: [0, 0, 0] as const, normal: [0, 1, 0] as const } } } } } };
    const ra = a.check(frame), sa = Array.from(ra.status), rr = ra.red, rb = b.check(frame);
    expect(sa).toEqual(Array.from(rb.status));
    expect(rr).toBe(rb.red);
    for (let k = 0; k < sa.length; k++) if (rb.status[k]) expect(ra.depth[k]).toBe(rb.depth[k]!);
    skipped += ra.coherent; reds += rr;
  }
  expect(reds).toBeGreaterThan(0);
  expect(skipped).toBeGreaterThan(0);
});

test("unverified: a verdict that reads an unverified field is amber (flagged), never red or a silent pass", () => {
  const T = defineClassTable({ id: SURFACE_CLASSES.id, version: SURFACE_CLASSES.version, byMaterial: SURFACE_CLASSES.byMaterial, byRole: SURFACE_CLASSES.byRole, classes: SURFACE_CLASSES.classes,
    pairs: SURFACE_CLASSES.pairs.map(({ at: _at, ...r }) => r.a === "skin" && r.b === "rigid.panel" ? { ...r, unverified: ["tolerance"] } : r) } as never);
  const L = T.law("skin", "rigid.panel");
  const rigid = proxies.map(p => p.id === "torso" ? { ...p, class: "rigid.panel" } : p);
  const PANEL: WorldObject = { ...HER, collision: { hero: rigid, mid: rigid, far: [{ ...rigid[0]!, covers: ["hand.right", "torso"] }] } };
  const fc = createFrameChecker(compileContactWorld({ table: T, objects: [PANEL] }), ["her"], "hero");
  expect(fc.unverifiedFields[0]).toEqual(["tolerance"]);
  for (const into of [L.allowance + .002, L.tolerance + .01]) {
    const r = fc.check({ objects: { her: { bones: bones(.13 + .035 - into) } } });
    expect([r.red, r.amber, r.unverified[0], r.status[0]]).toEqual([0, 1, 1, 1]);
  }
  const cited = createFrameChecker(compileContactWorld({ table: SURFACE_CLASSES, objects: [PANEL] }), ["her"], "hero");
  expect(cited.check({ objects: { her: { bones: bones(.13 + .035 - (L.tolerance + .01)) } } }).red).toBe(1);
});
