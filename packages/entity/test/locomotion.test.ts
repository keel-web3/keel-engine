// Locomotion: scenes give goals (waypoints, stops, facings, obstacles), the planner walks them as one
// continuous performance. Pass-through waypoints never stop the walk, planted feet stay put, arrivals land
// on the planned stance in the requested facing, big standstill turns are two steps (never a spin), the
// path keeps clear of obstacles, an action starts before the last foot lands, the body leans into a turn
// and the head looks ahead into it. The review passes the planned route and fails the old scripted one.
import { test } from "node:test";
import assert from "node:assert/strict";
import { planWalk, sampleWalk, type GaitBody, type GaitRest, type GaitSide } from "../src/gait-kernel.ts";
import { TURN_IN_PLACE, place, planRoute, routeFootfalls, routeReviewPlan, routeStances, sampleRoute, type Route, type RouteGoal } from "../src/locomotion.ts";
import { locomotionReview, type LocoSample } from "../src/locomotion-review.ts";

const body: GaitBody = {
  hips: { right: [-.088, .875, -.012], left: [.088, .865, .004] },
  reach: { right: .823, left: .845 }, ankleHeight: .068, toe: .19, heel: -.05, hipHalfWidth: .166, stepWidth: .10,
};
const rest: GaitRest = { right: [-.082, .148], left: [.11, .258] };
const SIDES: GaitSide[] = ["right", "left"];
const wrap = (a: number) => Math.atan2(Math.sin(a), Math.cos(a));

// Two pass-through waypoints round an obstacle, a stop with a reach facing +x, then a return stop facing +z.
const goal: RouteGoal = {
  from: { at: [0, 0], yaw: 0 }, body, rest, obstacles: [{ at: [2.2, 2.6], radius: .3 }],
  to: [{ at: [.6, 2.2] }, { at: [2.6, 3.4] }, { at: [4, 2.2], stop: true, facing: Math.PI / 2, action: { name: "reach" } }, { at: [1, 0], stop: true, facing: 0 }],
};
const route = planRoute(goal);
const FPS = 60;
const frames = (r: Route) => Array.from({ length: Math.floor(r.duration * FPS) + 1 }, (_, i) => sampleRoute(r, i / FPS));
const S = frames(route);
const loco = (r: ReturnType<typeof frames>): LocoSample[] => r.map(s => ({
  t: s.time, pelvis: [s.pelvis.x, s.pelvis.z],
  feet: { left: { ...s.feet.left }, right: { ...s.feet.right } }, ...(s.action ? { action: s.action.weight } : {}),
}));

test("two stop-to-stop legs: pass-through waypoints are part of one walk", () => {
  assert.equal(route.legs.length, 2);
  assert.ok(route.legs[0]!.walk && !route.legs[0]!.turnIn);
});

test("pass-through waypoints keep the walk going: no standstill until the stop", () => {
  const w = route.legs[0]!.walk!, arrive = route.legs[0]!.arrive;
  const cruise = Math.max(...S.filter(s => s.leg === 0).map(s => s.speed));
  for (const s of S) if (s.time > w.start + 1.5 && s.time < arrive - 1.5) assert.ok(s.speed > .4 * cruise, `slowed to ${s.speed.toFixed(2)} at ${s.time.toFixed(2)} s`);
});

test("planted feet never slide (a step-turn's ball pivot keeps its ball fixed)", () => {
  for (let i = 1; i < S.length; i++) for (const side of SIDES) {
    const a = S[i - 1]!.feet[side], b = S[i]!.feet[side];
    if (!a.planted || !b.planted) continue;
    const d = a.pivot && b.pivot ? Math.hypot(a.pivot[0] - b.pivot[0], a.pivot[1] - b.pivot[1]) : Math.hypot(a.x - b.x, a.z - b.z);
    assert.ok(d < .001, `${side} slid ${(d * 1000).toFixed(2)} mm at ${S[i]!.time.toFixed(2)} s`);
  }
});

test("arrivals land on the planned stance in the requested facing", () => {
  const stances = routeStances(route);
  route.legs.forEach((leg, i) => {
    const s = sampleRoute(route, leg.arrive);
    assert.ok(Math.abs(wrap(s.pelvis.yaw - leg.end.yaw)) < .01);
    for (const side of SIDES) assert.ok(Math.hypot(s.feet[side].x - stances[i]![side].x, s.feet[side].z - stances[i]![side].z) < .005);
  });
  assert.ok(Math.abs(wrap(route.legs[0]!.end.yaw - Math.PI / 2)) < .01 && Math.abs(wrap(route.legs[1]!.end.yaw)) < .01);
});

test("a step-turn's planted foot swivels about its toe contact, at most .2 rad, and steps the rest", () => {
  // A close target behind: a big turn on the spot.
  const r = planRoute({ ...goal, obstacles: [], to: [{ at: [.3, -1.2], stop: true }] }), turn = r.legs[0]!.turnIn!;
  assert.ok(Math.abs(turn.to - turn.from) > 1.5);
  const F = frames(r).filter(s => s.time <= turn.duration);
  assert.ok(SIDES.some(side => F.some(s => s.feet[side].pivot)), "no foot swivelled on its ball");
  for (const side of SIDES) {
    const held = F.filter(s => s.feet[side].pivot);
    if (!held.length) continue;
    const swivel = Math.max(...held.map(s => Math.abs(wrap(s.feet[side].yaw - turn.from))));
    assert.ok(swivel <= .2 + 1e-9, `${side} swivelled ${swivel.toFixed(3)} rad on its ball`);
    // The pivot is the toe contact: body.toe ahead of the point under the ankle (no rocker here).
    const s = held.at(-1)!, f = s.feet[side], toe = place([f.x, f.z], f.yaw, 0, body.toe);
    assert.ok(Math.hypot(toe[0] - s.feet[side].pivot![0], toe[1] - s.feet[side].pivot![1]) < 1e-6);
    // Lands on the new facing.
    assert.ok(Math.abs(wrap(F.at(-1)!.feet[side].yaw - turn.to)) < 1e-6);
  }
});

test("only big standstill turns are turned in place, as two steps", () => {
  for (const leg of route.legs) for (const t of [leg.turnIn, leg.turnOut]) if (t) {
    assert.ok(Math.abs(t.to - t.from) > TURN_IN_PLACE - .45 - 1e-6);
    assert.equal(t.pairs, 1);
  }
  const turnSteps = routeFootfalls(route).filter(f => f.kind === "turn");
  assert.equal(turnSteps.length % 2, 0);
  // A modest change of direction from a standstill is walked off the stance, not turned first.
  const r = planRoute({ ...goal, obstacles: [], to: [{ at: [1.5, 2], stop: true }] });
  assert.ok(!r.legs[0]!.turnIn && r.legs[0]!.walk);
});

test("the path keeps the clearance from obstacles", () => {
  for (const s of S) assert.ok(Math.hypot(s.pelvis.x - 2.2, s.pelvis.z - 2.6) > .3 + .29);
});

test("the action starts before the last foot of the leg lands", () => {
  const leg = route.legs[0]!, last = routeFootfalls(route).filter(f => f.leg === 0).at(-1)!;
  assert.ok(leg.action && leg.action.onset < last.time - .1 && leg.action.onset > last.time - .7);
  const s = sampleRoute(route, last.time);
  assert.ok(s.action && s.action.weight > 0);
});

test("the body leans into a turn and the head looks into it", () => {
  const turning = S.filter(s => s.mode === "walk" && Math.abs(s.curvature) > .8 && s.speed > .5);
  assert.ok(turning.length > 10);
  for (const s of turning) assert.equal(Math.sign(s.bank), Math.sign(s.curvature));
  const look = turning.filter(s => Math.sign(s.thorax.yaw + s.head.yaw) === Math.sign(s.curvature)).length;
  assert.ok(look > .8 * turning.length, `head leads into the turn on ${look}/${turning.length} frames`);
});

test("review: the planned route passes every locomotion band", () => {
  const { metrics } = locomotionReview(loco(S), routeReviewPlan(route));
  for (const m of metrics) assert.notEqual(m.status, "red", `${m.label}: ${m.value} (${m.detail})`);
  for (const id of ["dwell", "headingRate", "startSteps", "stopSteps", "turnSteps", "arrival", "actionLead"] as const)
    assert.equal(metrics.find(m => m.id === id)!.status, "ok", id);
});

test("review: the scripted walk-stop-pivot route fails", () => {
  // The old segment list: straight legs, a full stop and an on-the-spot pivot at every corner.
  const pts: [number, number][] = [[0, 0], [.6, 2.2], [2.6, 3.4], [4, 2.2]];
  const out: LocoSample[] = [];
  let T = 0, yaw = 0;
  for (let i = 1; i < pts.length; i++) {
    const a = pts[i - 1]!, b = pts[i]!, h = Math.atan2(b[0] - a[0], b[1] - a[1]);
    for (let k = 0; k <= 18; k++) {
      const y = yaw + wrap(h - yaw) * k / 18, f = (side: GaitSide) => { const p = place(a, y, rest[side][0], rest[side][1]); return { x: p[0], z: p[1], planted: true, yaw: y }; };
      out.push({ t: T, pelvis: a, feet: { left: f("left"), right: f("right") } }); T += 1 / FPS;
    }
    const plan = planWalk({ distance: Math.hypot(b[0] - a[0], b[1] - a[1]), body, rest });
    for (let t = 0; t <= plan.duration; t += 1 / FPS) {
      const g = sampleWalk(plan, t / plan.duration), f = (side: GaitSide) => { const p = place(a, h, g.feet[side].x, g.feet[side].z); return { x: p[0], z: p[1], planted: g.feet[side].planted, yaw: h }; };
      out.push({ t: T, pelvis: place(a, h, g.pelvis.x, g.pelvis.z), feet: { left: f("left"), right: f("right") } }); T += 1 / FPS;
    }
    yaw = h;
  }
  const { metrics } = locomotionReview(out, { stops: [{ at: [4, 2.2] }] });
  const red = metrics.filter(m => m.status === "red").map(m => m.id);
  for (const id of ["dwell", "startSteps", "turnSteps"]) assert.ok(red.includes(id as never), `${id} not red: ${red.join(", ")}`);
});

test("a close target well behind is turned toward on the spot, then walked straight (no S-whip)", () => {
  // The Bay board's set-off: 1.1 m to the car door, 108 deg behind her right shoulder.
  const r = planRoute({ from: { at: [1.12, .97], yaw: 1.13 }, body, rest, to: [{ at: [1.26, -.16], stop: true, facing: 3.02 }] });
  assert.ok(r.legs[0]!.turnIn);
  for (const s of frames(r)) if (s.mode === "walk") assert.ok(Math.abs(s.curvature) < 3.3, `k ${s.curvature.toFixed(2)} at ${s.time.toFixed(2)} s`);
});

test("an arrival facing a short walk cannot curve into is turned on the stance (no bulge out and back)", () => {
  // The Bay return: 1.1 m back to where she stood, arriving 72 deg off the way in.
  const r = planRoute({ from: { at: [1.26, -.16], yaw: -1.16 }, body, rest, to: [{ at: [1.12, .97], stop: true, facing: 1.13 }] });
  assert.ok(r.legs[0]!.turnOut);
  for (const s of frames(r)) if (s.mode === "walk") assert.ok(Math.abs(s.curvature) < 2.4 && s.pelvis.x < 1.3, `k ${s.curvature.toFixed(2)} x ${s.pelvis.x.toFixed(2)}`);
  assert.ok(Math.abs(wrap(sampleRoute(r, r.duration).pelvis.yaw - 1.13)) < .01);
});
