// The swept collision checker (contact/swept.ts) on the collision contract (contact/collision.ts): first proofs
// (manager, 2026-12-05).
//   (a) a hand through the torso in ONE tick: no frame overlaps (the per-frame check misses it), the sweep is a tunnel
//   (b) a seated body floating over the cushion: a missed-contact on the sit.ischia obligation (begin / end hooks)
//   (c) the same take twice: byte-identical reports
import { expect, test } from "bun:test";
import { createContactLayers, sphereBound, topSurfaceFromMesh, type Mat4 } from "../src/contact-layers.ts";
import { SURFACE_CLASSES } from "../src/contact/table.ts";
import { defineClassTable } from "../src/contact/classes.ts";
import { collisionReportJson, collisionReportLayout, compileContactWorld, defineAction, type ProxyChain, type WorldObject } from "../src/contact/collision.ts";
import { checkTake, type CollisionFrame } from "../src/contact/swept.ts";

const at = (x: number, y: number, z: number): Mat4 => [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, y, z, 1];
/** A minimal body: torso capsule (spine), right hand capsule, pelvis sphere; mid = same, far = torso only. */
const proxies = [
  { id: "torso", layer: "her/body", class: "skin", shape: { kind: "capsule" as const, a: { bone: "pelvis", at: [0, .1, 0] as const }, b: { bone: "chest", at: [0, 0, 0] as const }, radius: .13 } },
  { id: "hand.right", layer: "her/body", class: "skin", shape: { kind: "capsule" as const, a: { bone: "wrist.r", at: [0, 0, 0] as const }, b: { bone: "hand.r", at: [0, 0, 0] as const }, radius: .035 } },
  { id: "pelvis", layer: "her/body", class: "fabric.denim", shape: { kind: "sphere" as const, bone: "hips", center: [0, 0, 0] as const, radius: .12 } },
];
const HER_CHAIN: ProxyChain = { hero: proxies, mid: proxies, far: [{ ...proxies[0]!, covers: ["hand.right", "pelvis", "torso"] }] };
const HER: WorldObject = { object: "her", type: "her", hash: "0000000000000001", collision: HER_CHAIN };

/** The hand sweeps from 40 cm in front of the torso axis to 40 cm behind it between ticks 10 and 11. */
function handThrough(): CollisionFrame[] {
  const out: CollisionFrame[] = [];
  for (let t = 0; t <= 20; t++) {
    const z = t <= 10 ? .40 : -.40;
    out.push({ tick: t, objects: { her: { bones: { pelvis: at(0, .9, 0), chest: at(0, 1.4, 0), hips: at(0, 2.5, 0), "wrist.r": at(0, 1.15, z), "hand.r": at(0, 1.15, z + (z > 0 ? .08 : -.08)) } } } });
  }
  return out;
}

test("(a) a hand through the torso in one tick: the per-frame check sees nothing, the sweep reports a tunnel", () => {
  // the per-frame check (contact-layers): the torso as a capsule bound, the hand as its surface points, each tick
  const layers = createContactLayers({ objects: [{ id: "torso", bound: { kind: "capsule", a: [0, 1.0, 0], b: [0, 1.4, 0], radius: .13 } }], rules: ["torso OUTSIDE driver.hand.* tol 3mm"] });
  for (const f of handThrough()) {
    const w = f.objects.her!.bones!["wrist.r"]! as number[];
    const pts = sphereBound([w[12]!, w[13]!, w[14]!], .035);
    const body = { positions: new Float32Array([pts.a[0], pts.a[1], pts.a[2] + .035, pts.a[0], pts.a[1], pts.a[2] - .035]), parts: [0, 0], partNames: ["driver.hand.right"] };
    expect(layers.check({ tick: f.tick, body }).hits.length).toBe(0);
  }
  const world = compileContactWorld({ table: SURFACE_CLASSES, objects: [HER] });
  const r = checkTake(world, { take: "synthetic:hand-through-torso", frames: handThrough(), tiers: ["hero"] });
  const tunnels = r.events.filter(e => e.kind === "tunnel");
  expect(tunnels.length).toBe(1);
  const e = tunnels[0]!;
  expect([e.a.proxy, e.b.proxy]).toEqual(["hand.right", "torso"]);
  expect(e.ticks).toEqual([10, 11]);
  expect(e.sweep!.from).toBe(10);
  expect(e.sweep!.toi).toBeGreaterThan(.2);
  expect(e.sweep!.toi).toBeLessThan(.35);
  expect(e.worst.value).toBeGreaterThan(.1);          // the hand passes the torso's axis: ~16 cm deep at the middle
  expect(e.behaviour).toBe("solid");
  expect(e.rule.kind).toBe("table");
  expect(e.limit).toBe(world.pairs(["her"], "hero").find(p => world.side("her", "hero", p.a.proxy).proxy === "hand.right" && world.side("her", "hero", p.b.proxy).proxy === "torso")!.tolerance);
  expect(r.events.filter(x => x.kind === "penetration").length).toBe(0);
  expect(r.contactHash).toBe(world.contactHash);
  // no sweep: nothing (the per-frame reading)
  expect(checkTake(world, { take: "x", frames: handThrough(), tiers: ["hero"], swept: false }).events.length).toBe(0);
});

test("(b) floating over the cushion while seated: missed-contact on sit.ischia, with the action's file:line", () => {
  // the cushion top at y = .40 (a heightfield layer), the pelvis sphere's underside 3 cm above it (a float)
  const cushion: number[] = [-.3, .4, -.3, .3, .4, .3, .3, .4, -.3, -.3, .4, -.3, -.3, .4, .3, .3, .4, .3];
  const SEAT: WorldObject = { object: "seat", type: "redline-seat", hash: "0000000000000002", collision: { hero: [{ id: "seat.cushion", layer: "redline/seat", class: "seat.foam", shape: { kind: "layer", layer: "seat.cushion" } }], mid: [], far: [], dropped: { "seat.cushion": "static, hero only" } } };
  const seat = topSurfaceFromMesh(cushion, { up: [0, 1, 0], cell: .02, depth: .10 });
  const sit = defineAction({ id: "sit:redline-driver", at: "skyway/src/lobby/driver-performance.ts:1", obligations: [{ id: "sit.ischia", a: "her/body:pelvis", b: "redline/seat:seat.cushion", span: { during: ["seated"] }, settle: .1 }] });
  const frames: CollisionFrame[] = [];
  for (let t = 0; t <= 60; t++) {
    const lift = t < 30 ? 0 : .03;   // the first half rests on the foam (2 mm in), then floats 3 cm
    frames.push({ tick: t, phases: ["seated"], objects: {
      her: { bones: { pelvis: at(0, 2, 0), chest: at(0, 2.4, 0), hips: at(0, .4 + .12 - .002 + lift, 0), "wrist.r": at(1, 2, 0), "hand.r": at(1.08, 2, 0) } },
      seat: { layers: { "seat.cushion": { bound: seat } } },
    } });
  }
  const world = compileContactWorld({ table: SURFACE_CLASSES, objects: [HER, SEAT] });
  const r = checkTake(world, { take: "synthetic:float", frames, actions: [{ contract: sit, begin: 0, end: 1000 }], tiers: ["hero"] });
  const miss = r.events.filter(e => e.kind === "missed-contact");
  expect(miss.length).toBe(1);
  expect(miss[0]!.rule).toEqual({ kind: "obligation", id: "sit.ischia", at: "skyway/src/lobby/driver-performance.ts:1" });
  expect(miss[0]!.action).toEqual({ id: "sit:redline-driver", at: "skyway/src/lobby/driver-performance.ts:1" });
  expect(miss[0]!.ticks[0]).toBe(30 + 12);           // the 13th tick above: longer than the 0.1 s settle (12 ticks at 120 Hz)
  expect(miss[0]!.ticks[1]).toBe(60);
  expect(miss[0]!.worst.value).toBeCloseTo(.028, 3);   // gap 2.8 cm (3 cm lift less the 2 mm it sat in)
  expect(miss[0]!.limit).toBe(world.law({ object: "her", proxy: "pelvis" }, { object: "seat", proxy: "seat.cushion" }, "hero").law.touch);
  expect([miss[0]!.a.layer, miss[0]!.b.layer]).toEqual(["her/body", "redline/seat"]);
  // a take cut from tick 20: the action begun at 0 still owns it (the hooks fire at their own ticks)
  const cut = checkTake(world, { take: "synthetic:float", frames: frames.filter(f => f.tick >= 20), actions: [{ contract: sit, begin: 0, end: 1000 }], tiers: ["hero"] });
  expect(cut.events.filter(e => e.kind === "missed-contact").map(e => e.ticks)).toEqual([[42, 60]]);
  // ended before the float: no obligation binds, no event
  expect(checkTake(world, { take: "synthetic:float", frames, actions: [{ contract: sit, begin: 0, end: 29 }], tiers: ["hero"] }).events.filter(e => e.kind === "missed-contact").length).toBe(0);
});

test("(c) the same take twice: byte-identical reports and hash; any change moves the hash", () => {
  const world = compileContactWorld({ table: SURFACE_CLASSES, objects: [HER] });
  const a = checkTake(world, { take: "t", frames: handThrough() });
  const b = checkTake(compileContactWorld({ table: SURFACE_CLASSES, objects: [HER] }), { take: "t", frames: handThrough().reverse() });
  expect(collisionReportJson(a)).toBe(collisionReportJson(b));
  expect(a.hash).toBe(b.hash);
  expect(a.tiersRun).toEqual(["hero", "mid", "far"]);
  const moved = handThrough().map(f => f.tick === 11 ? { ...f, objects: { her: { bones: { ...f.objects.her!.bones!, "wrist.r": at(0, 1.15, -.30), "hand.r": at(0, 1.15, -.38) } } } } : f);
  expect(checkTake(world, { take: "t", frames: moved }).hash).not.toBe(a.hash);
});

test("tiers: with LOD samples a pair runs at its resolved tier only; timings are per stage and outside the report", () => {
  const world = compileContactWorld({ table: SURFACE_CLASSES, objects: [HER] });
  const far = handThrough().map(f => ({ ...f, lod: [{ object: "her", screenPx: 100, lod: 3 }] }));
  const timings: Record<string, number> = {};
  const r = checkTake(world, { take: "t", frames: far, timings });
  expect(r.events.length).toBe(0);                     // far has the torso only (it covers the hand): no pair, no tunnel
  const near = handThrough().map(f => ({ ...f, lod: [{ object: "her", screenPx: 900, lod: 0 }] }));
  expect(checkTake(world, { take: "t", frames: near }).events.map(e => `${e.tier} ${e.kind}`)).toEqual(["hero tunnel"]);
  expect(Object.keys(timings).sort()).toEqual(["broad", "obligations", "pose"].concat(Object.keys(timings).filter(k => k === "narrow" || k === "sweep")).sort());
  expect(checkTake(world, { take: "t", frames: far }).hash).toBe(r.hash);
});

test("awaiting-dent: a soft pair past the allowance but within the obligation's solved sink is amber; deeper is red", () => {
  const cushion: number[] = [-.3, .4, -.3, .3, .4, .3, .3, .4, -.3, -.3, .4, -.3, -.3, .4, .3, .3, .4, .3];
  const SEAT: WorldObject = { object: "seat", type: "redline-seat", hash: "0000000000000002", collision: { hero: [{ id: "seat.cushion", layer: "redline/seat", class: "seat.foam", shape: { kind: "layer", layer: "seat.cushion" } }], mid: [], far: [], dropped: { "seat.cushion": "static, hero only" } } };
  const seat = topSurfaceFromMesh(cushion, { up: [0, 1, 0], cell: .02, depth: .10 });
  const world = compileContactWorld({ table: SURFACE_CLASSES, objects: [HER, SEAT] });
  const law = world.law({ object: "her", proxy: "pelvis" }, { object: "seat", proxy: "seat.cushion" }, "hero").law;
  const sink = law.allowance + .012;   // the solved sink: 12 mm past the allowance
  const sit = defineAction({ id: "sit:redline-driver", at: "skyway/src/lobby/driver-performance.ts:1", obligations: [{ id: "sit.ischia", a: "her/body:pelvis", b: "redline/seat:seat.cushion", gap: [-sink, null], gapSource: [{ class: "skin.glute", field: "halfPressure" }], span: { during: ["seated"] } }] });
  const run = (into: number, contract = sit) => checkTake(world, { take: "t", tiers: ["hero"], actions: [{ contract, begin: 0, end: 100 }], frames: Array.from({ length: 10 }, (_, t) => ({ tick: t, phases: ["seated"], objects: {
    her: { bones: { pelvis: at(0, 2, 0), chest: at(0, 2.4, 0), hips: at(0, .4 + .12 - into, 0), "wrist.r": at(1, 2, 0), "hand.r": at(1.08, 2, 0) } }, seat: { layers: { "seat.cushion": { bound: seat } } } } })) });
  const mid = run(law.allowance + .008);
  expect(mid.events.map(e => e.kind)).toEqual(["awaiting-dent"]);
  const e = mid.events[0]!;
  expect(e.rule).toEqual({ kind: "obligation", id: "sit.ischia", at: "skyway/src/lobby/driver-performance.ts:1" });
  expect(e.worst.value).toBeCloseTo(-(law.allowance + .008), 3);
  expect(e.limit).toBeCloseTo(-sink, 4);
  expect(e.ticks).toEqual([0, 9]);
  expect(e.unverifiedClass).toEqual([{ class: "skin.glute", field: "halfPressure" }]);   // the sink read an unverified class field
  expect(collisionReportLayout(mid).version).toBe(5);
  // past the sink: ONE red event (one event per cause): the obligation's, the table row it also broke as `also`
  const deep = run(sink + .01);
  expect(deep.events.length).toBe(1);
  const r = deep.events[0]!;
  expect(["penetration", "over-compression"]).toContain(r.kind);
  expect(r.rule).toEqual({ kind: "obligation", id: "sit.ischia", at: "skyway/src/lobby/driver-performance.ts:1" });
  expect(r.also?.kind).toBe("table");
  expect(r.action).toEqual({ id: "sit:redline-driver", at: "skyway/src/lobby/driver-performance.ts:1" });
  expect(r.limit).toBeCloseTo(-sink, 4);
  expect(r.worst.value).toBeCloseTo(-(sink + .01), 3);
  expect(r.unverifiedClass).toEqual([{ class: "skin.glute", field: "halfPressure" }]);
  expect(collisionReportLayout(deep).version).toBe(5);
  // no solved sink on the obligation: past the allowance is what the law says (no amber band)
  // no gapSource: awaiting-dent stays layout @2
  const quiet = defineAction({ id: "sit:redline-driver", at: "x:1", obligations: [{ id: "sit.ischia", a: "her/body:pelvis", b: "redline/seat:seat.cushion", gap: [-sink, null], span: { during: ["seated"] } }] });
  expect(collisionReportLayout(run(law.allowance + .008, quiet)).version).toBe(2);
  // no solved sink, deeper than the law's tolerance: still ONE event, the obligation's, the table row as also
  const noSink = defineAction({ id: "sit:redline-driver", at: "x:1", obligations: [{ id: "sit.ischia", a: "her/body:pelvis", b: "redline/seat:seat.cushion", span: { during: ["seated"] } }] });
  const one = run(law.tolerance + .02, noSink);
  expect(one.events.map(e => `${e.kind} ${e.rule.kind} ${e.also?.kind}`)).toEqual(["penetration obligation table"]);
  const plain = defineAction({ id: "sit:redline-driver", at: "x:1", obligations: [{ id: "sit.ischia", a: "her/body:pelvis", b: "redline/seat:seat.cushion", span: { during: ["seated"] } }] });
  expect(run(law.allowance + .008, plain).events.some(x => x.kind === "awaiting-dent")).toBe(false);
});

test("a hard seat: tissue sink on a solid pair is awaiting-dent (behaviour solid: the flattening corrective draws it); past it, one red", () => {
  const BENCH: WorldObject = { object: "bench", type: "bench", hash: "0000000000000003", collision: { hero: [{ id: "bench.top", layer: "bench/seat", class: "rigid.panel", shape: { kind: "layer", layer: "bench.top" } }], mid: [], far: [], dropped: { "bench.top": "hero only" } } };
  const top = topSurfaceFromMesh([-.3, .4, -.3, .3, .4, .3, .3, .4, -.3, -.3, .4, -.3, -.3, .4, .3, .3, .4, .3], { up: [0, 1, 0], cell: .02, depth: .10 });
  const world = compileContactWorld({ table: SURFACE_CLASSES, objects: [HER, BENCH] });
  const law = world.law({ object: "her", proxy: "pelvis" }, { object: "bench", proxy: "bench.top" }, "hero").law;
  expect(law.behaviour).toBe("solid");
  const tissue = law.allowance + .0015;
  const sit = defineAction({ id: "sit:bench", at: "x.ts:1", obligations: [{ id: "sit.ischia", a: "her/body:pelvis", b: "bench/seat:bench.top", gap: [-tissue, null], span: { during: ["seated"] } }] });
  const run = (into: number) => checkTake(world, { take: "t", tiers: ["hero"], actions: [{ contract: sit, begin: 0, end: 100 }], frames: Array.from({ length: 5 }, (_, t) => ({ tick: t, phases: ["seated"], objects: {
    her: { bones: { pelvis: at(0, 2, 0), chest: at(0, 2.4, 0), hips: at(0, .4 + .12 - into, 0), "wrist.r": at(1, 2, 0), "hand.r": at(1.08, 2, 0) } }, bench: { layers: { "bench.top": { bound: top } } } } })) });
  const amber = run(law.allowance + .0008);
  expect(amber.events.map(e => `${e.kind} ${e.behaviour}`)).toEqual(["awaiting-dent solid"]);
  const red = run(tissue + .002);
  expect(red.events.map(e => `${e.kind} ${e.rule.kind} ${e.also?.kind}`)).toEqual(["penetration obligation table"]);
});

test("unverified: a verdict that reads an unverified law field is amber with the field named (layout @4); never a silent pass", () => {
  // the table with skin x rigid.panel's tolerance flagged unverified (as a 1.5.0 row would); the torso as a rigid panel
  const T = defineClassTable({ id: SURFACE_CLASSES.id, version: SURFACE_CLASSES.version, byMaterial: SURFACE_CLASSES.byMaterial, byRole: SURFACE_CLASSES.byRole, classes: SURFACE_CLASSES.classes,
    pairs: SURFACE_CLASSES.pairs.map(({ at: _at, ...r }) => r.a === "skin" && r.b === "rigid.panel" ? { ...r, unverified: ["tolerance"] } : r) } as never);
  const L = T.law("skin", "rigid.panel");
  expect(L.unverified).toEqual(["tolerance"]);
  expect(L.allowance).toBeLessThan(L.tolerance);
  const rigid = proxies.map(p => p.id === "torso" ? { ...p, class: "rigid.panel" } : p);
  const PANEL: WorldObject = { ...HER, collision: { hero: rigid, mid: rigid, far: [{ ...rigid[0]!, covers: ["hand.right", "pelvis", "torso"] }] } };
  const frames = (z: number) => Array.from({ length: 3 }, (_, t) => ({ tick: t, objects: { her: { bones: { pelvis: at(0, .9, 0), chest: at(0, 1.4, 0), hips: at(0, 2.5, 0), "wrist.r": at(0, 1.15, z), "hand.r": at(0, 1.15, z + .08) } } } }));
  const world = compileContactWorld({ table: T, objects: [PANEL] });
  // 2 mm past the allowance, inside the (unverified) tolerance: with a cited table a pass; here amber, the field named
  const z = .13 + .035 - (L.allowance + .002);
  const r = checkTake(world, { take: "t", tiers: ["hero"], frames: frames(z) });
  expect(r.events.map(e => `${e.kind} ${e.unverified}`)).toEqual(["penetration tolerance"]);
  expect(r.events[0]!.limit).toBeCloseTo(L.allowance, 4);
  expect(collisionReportLayout(r).version).toBe(4);
  expect(checkTake(compileContactWorld({ table: SURFACE_CLASSES, objects: [PANEL] }), { take: "t", tiers: ["hero"], frames: frames(z) }).events).toEqual([]);
  // past the tolerance: red by an unverified number, so amber too, against the tolerance
  const deep = checkTake(world, { take: "t", tiers: ["hero"], frames: frames(.13 + .035 - (L.tolerance + .01)) });
  expect(deep.events.map(e => `${e.kind} ${e.unverified}`)).toEqual(["penetration tolerance"]);
  expect(deep.events[0]!.limit).toBeCloseTo(L.tolerance, 4);
});
