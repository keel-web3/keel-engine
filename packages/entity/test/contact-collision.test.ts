// The swept collision checker (contact/collision.ts): first proofs (manager, 2026-12-05).
//   (a) a hand through the torso in ONE tick: no frame overlaps (today's per-frame check misses it), the sweep is a tunnel
//   (b) a seated body floating over the cushion: a missed-contact on the sit obligation
//   (c) the same take twice: byte-identical reports
import { expect, test } from "bun:test";
import { createContactLayers, sphereBound, topSurfaceFromMesh, type Mat4 } from "../src/contact-layers.ts";
import { SURFACE_CLASSES } from "../src/contact/table.ts";
import { checkTake, compileWorld, reportJson, type ActionContract, type CollisionFrame, type CollisionType } from "../src/contact/collision.ts";

const at = (x: number, y: number, z: number): Mat4 => [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, y, z, 1];
/** A minimal body: torso capsule (spine), right hand capsule (hand bone), pelvis sphere; mid = same, far = torso only. */
const proxies = [
  { id: "torso", layer: "her/body", class: "skin", shape: { kind: "capsule" as const, a: { bone: "pelvis", at: [0, .1, 0] as const }, b: { bone: "chest", at: [0, 0, 0] as const }, radius: .13 } },
  { id: "hand.right", layer: "her/body", class: "skin", shape: { kind: "capsule" as const, a: { bone: "wrist.r", at: [0, 0, 0] as const }, b: { bone: "hand.r", at: [0, 0, 0] as const }, radius: .035 } },
  { id: "pelvis", layer: "her/body", class: "fabric.denim", shape: { kind: "sphere" as const, bone: "hips", center: [0, 0, 0] as const, radius: .12 } },
];
const HER: CollisionType = { type: "her", collision: { hero: proxies, mid: proxies, far: [{ ...proxies[0]!, covers: ["torso", "hand.right", "pelvis"] }] } };

/** The hand sweeps from 40 cm in front of the torso axis to 40 cm behind it between ticks 10 and 11. */
function handThrough(): CollisionFrame[] {
  const out: CollisionFrame[] = [];
  for (let t = 0; t <= 20; t++) {
    const z = t <= 10 ? .40 : -.40;
    out.push({ tick: t, objects: { her: { bones: { pelvis: at(0, .9, 0), chest: at(0, 1.4, 0), hips: at(0, 2.5, 0), "wrist.r": at(.0, 1.15, z), "hand.r": at(.0, 1.15, z + (z > 0 ? .08 : -.08)) } } } });
  }
  return out;
}

test("(a) a hand through the torso in one tick: the per-frame check sees nothing, the sweep reports a tunnel", () => {
  // today's per-frame check (contact-layers): the torso as a capsule bound, the hand as its surface points, each tick
  const layers = createContactLayers({ objects: [{ id: "torso", bound: { kind: "capsule", a: [0, 1.0, 0], b: [0, 1.4, 0], radius: .13 } }], rules: ["torso OUTSIDE driver.hand.* tol 3mm"] });
  for (const f of handThrough()) {
    const w = f.objects.her!.bones!["wrist.r"]! as number[];
    const pts = sphereBound([w[12]!, w[13]!, w[14]!], .035);
    const body = { positions: new Float32Array([pts.a[0], pts.a[1], pts.a[2] + .035, pts.a[0], pts.a[1], pts.a[2] - .035]), parts: [0, 0], partNames: ["driver.hand.right"] };
    expect(layers.check({ tick: f.tick, body }).hits.length).toBe(0);
  }
  const world = compileWorld({ table: SURFACE_CLASSES, objects: [{ object: "her", type: HER }] });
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
  expect(r.events.filter(x => x.kind === "penetration").length).toBe(0);
  // no sweep: nothing (the per-frame reading)
  expect(checkTake(world, { take: "x", frames: handThrough(), tiers: ["hero"], swept: false }).events.length).toBe(0);
});

test("(b) floating over the cushion while seated: missed-contact on sit.ischia, with the action's file:line", () => {
  // the cushion top at y = .40 (a heightfield layer), the pelvis sphere's underside 3 cm above it (a float)
  const cushion: number[] = [-.3, .4, -.3, .3, .4, .3, .3, .4, -.3, -.3, .4, -.3, -.3, .4, .3, .3, .4, .3];
  const SEAT: CollisionType = { type: "redline-seat", collision: { hero: [{ id: "seat.cushion", layer: "redline/seat", class: "seat.foam", shape: { kind: "layer", layer: "seat.cushion" } }], mid: [], far: [] } };
  const seat = topSurfaceFromMesh(cushion, { up: [0, 1, 0], cell: .02, depth: .10 });
  const sit: ActionContract = { id: "sit:redline-driver", at: "skyway/src/lobby/driver-performance.ts:1", obligations: [{ id: "sit.ischia", a: "her/body:pelvis", b: "redline/seat:seat.cushion", span: { during: ["seated"] }, settle: .1, tiers: ["hero", "mid"] }] };
  const frames: CollisionFrame[] = [];
  for (let t = 0; t <= 60; t++) {
    const lift = t < 30 ? 0 : .03;   // the first half rests on the foam (2 mm in), then floats 3 cm
    frames.push({ tick: t, phases: ["seated"], objects: {
      her: { bones: { pelvis: at(0, 2, 0), chest: at(0, 2.4, 0), hips: at(0, .4 + .12 - .002 + lift, 0), "wrist.r": at(1, 2, 0), "hand.r": at(1.08, 2, 0) } },
      seat: { layers: { "seat.cushion": { bound: seat } } },
    } });
  }
  const world = compileWorld({ table: SURFACE_CLASSES, objects: [{ object: "her", type: HER }, { object: "seat", type: SEAT }] });
  const r = checkTake(world, { take: "synthetic:float", frames, actions: [{ contract: sit, begin: 0, end: 1000 }], tiers: ["hero"] });
  const miss = r.events.filter(e => e.kind === "missed-contact");
  expect(miss.length).toBe(1);
  expect(miss[0]!.rule).toEqual({ kind: "obligation", id: "sit.ischia", at: "skyway/src/lobby/driver-performance.ts:1" });
  expect(miss[0]!.action).toEqual({ id: "sit:redline-driver", at: "skyway/src/lobby/driver-performance.ts:1" });
  expect(miss[0]!.ticks[0]).toBe(30 + 12);           // the 13th tick above: longer than the 0.1 s settle (12 ticks at 120 Hz)
  expect(miss[0]!.worst.value).toBeCloseTo(.028, 3);   // gap 2.8 cm (3 cm lift less the 2 mm it sat in)
  expect(miss[0]!.limit).toBe(.012);                   // the seat law's touch
});

test("(c) the same take twice: byte-identical reports and hash; any change moves the hash", () => {
  const world = compileWorld({ table: SURFACE_CLASSES, objects: [{ object: "her", type: HER }] });
  const a = checkTake(world, { take: "t", frames: handThrough() }), b = checkTake(compileWorld({ table: SURFACE_CLASSES, objects: [{ object: "her", type: HER }] }), { take: "t", frames: handThrough() });
  expect(reportJson(a)).toBe(reportJson(b));
  expect(a.hash).toBe(b.hash);
  expect(a.tiersRun).toEqual(["hero", "mid", "far"]);
  const moved = handThrough().map(f => f.tick === 11 ? { ...f, objects: { her: { bones: { ...f.objects.her!.bones!, "wrist.r": at(0, 1.15, -.30), "hand.r": at(0, 1.15, -.38) } } } } : f);
  expect(checkTake(world, { take: "t", frames: moved }).hash).not.toBe(a.hash);
});

test("compile: ignore pairs, joints and one rigid group never pair; uncovered hero proxies are freeze findings", () => {
  const hair = { id: "hair", layer: "her/hair", class: "strand.hair", shape: { kind: "sphere" as const, bone: "head", center: [0, 0, 0] as const, radius: .1 } };
  const hair2 = { ...hair, id: "hair.back" };
  const T: CollisionType = { type: "t", collision: { hero: [...proxies, hair, hair2], mid: proxies, far: [] } };
  const w = compileWorld({ table: SURFACE_CLASSES, objects: [{ object: "her", type: T }] });
  const ids = w.pairs(["her"], "hero").map(p => [w.proxies("her", "hero")[p.a.proxy]!.id, w.proxies("her", "hero")[p.b.proxy]!.id].join("x"));
  expect(ids).not.toContain("hairxhair.back");
  expect(ids).toContain("hand.rightxtorso");
  expect(w.problems.some(p => /hair is not covered at mid/.test(p))).toBe(true);
});
