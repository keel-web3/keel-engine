// Idle layers (idles.ts idleLayers / layerIdle): what keeps a held body alive between performances. For every held
// state: seeded and deterministic whatever order it is sampled in; breathing 12-16 a minute; weight shifts every
// 4-10 s; blends in and out with no pops (weight 0 is the held pose, untouched); a layer the performance animates is
// off; planted feet stay planted, a seated pelvis stays on its seat, a driver's tapping fingers stay within the grip's
// tip tolerance; a fidget that touches an object is that object's affordance action.

import { test } from "node:test";
import assert from "node:assert/strict";
import { ACTIONS } from "../src/affordance-actions.ts";
import type { ActionSocket } from "../src/affordance-actions.ts";
import {
  HUMANOID_CLIPS, IDLE_FIDGET_DEFS, IDLE_LEG, IDLE_SETS, IDLE_STATES, entityOf, idleFidgetAction, idleLayers, idleStyle, layerIdle, poseSkeleton,
} from "../src/index.ts";
import type { HumanoidSpec, IdleSample, IdleState } from "../src/index.ts";

const specs = Array.from({ length: 6 }, (_, i) => entityOf(`idle-layer${i}`, { kind: i % 3 === 2 ? "anthro" : "humanoid" }) as HumanoidSpec);
const SEEDS = [1, 7, 42, 0x5eed, 99991];
const HZ = 60;
const range = (t0: number, t1: number, hz = HZ) => Array.from({ length: Math.floor((t1 - t0) * hz) }, (_, i) => t0 + i / hz);
const SEATED = new Set<IdleState>(["seated-chair", "seated-car"]);

test("seeded and deterministic: the same seed is the same frame, whatever order it is asked for in", () => {
  for (const state of IDLE_STATES) for (const seed of SEEDS) {
    const ts = range(0, 90, 7);
    const fwd = idleLayers(state, { seed }), back = idleLayers(state, { seed }), jump = idleLayers(state, { seed });
    const a = ts.map((t) => fwd.at(t));
    const b = [...ts].reverse().map((t) => back.at(t)).reverse();
    jump.at(89);
    const c = ts.map((t) => jump.at(t));
    assert.deepEqual(b, a, `${state} #${seed} reversed`);
    assert.deepEqual(c, a, `${state} #${seed} after a jump ahead`);
    assert.deepEqual(fwd.events(0, 90), back.events(0, 90));
  }
  const one = idleLayers("standing", { seed: 1 }).events(0, 60), two = idleLayers("standing", { seed: 2 }).events(0, 60);
  assert.notDeepEqual(one, two, "another seed, another idle");
});

test("breathing: 12-16 breaths a minute, every state, every seed", () => {
  for (const state of IDLE_STATES) for (const seed of SEEDS) {
    const p = idleLayers(state, { seed });
    let n = 0, prev = p.at(2).breath.value;
    for (const t of range(2, 122, 30)) {
      const v = p.at(t).breath.value;
      if (prev < 0 && v >= 0) n += 1;
      prev = v;
    }
    const perMin = n / 2;
    assert.ok(perMin >= 12 && perMin <= 16, `${state} #${seed}: ${perMin} breaths a minute`);
  }
  // a calmer style still breathes in band
  const slow = idleLayers("seated-chair", { seed: 3, style: idleStyle({ breathsPerMin: 12.5 }) });
  let n = 0, prev = slow.at(0).breath.value;
  for (const t of range(0, 120, 30)) { const v = slow.at(t).breath.value; if (prev < 0 && v >= 0) n += 1; prev = v; }
  assert.ok(n / 2 >= 11.5 && n / 2 <= 13.5, `slow style: ${n / 2}`);
});

test("weight shifts every 4-10 s standing; leaning and the hand-off shift less; seated bodies settle instead", () => {
  for (const seed of SEEDS) {
    const ev = idleLayers("standing", { seed }).events(0, 600).filter((e) => e.layer === "shift");
    assert.ok(ev.length >= 55, `#${seed}: ${ev.length} shifts in 10 min`);
    for (let i = 1; i < ev.length; i += 1) {
      const gap = ev[i]!.t - ev[i - 1]!.t;
      assert.ok(gap >= 4 - 1e-9 && gap <= 10 + 1e-9, `#${seed}: shift ${i} after ${gap.toFixed(2)} s`);
    }
    const stand = idleLayers("standing", { seed }), lean = idleLayers("leaning", { seed });
    const peak = (p: typeof stand) => Math.max(...range(0, 120, 20).map((t) => Math.abs(p.at(t).hips[0])));
    assert.ok(peak(lean) < peak(stand) * 0.6, "leaning: the hips are against something");
    for (const state of SEATED) {
      const p = idleLayers(state as IdleState, { seed });
      assert.equal(p.events(0, 120).filter((e) => e.layer === "shift").length, 0);
      assert.ok(p.events(0, 120).filter((e) => e.layer === "settle").length >= 5, `${state}: settles`);
    }
  }
});

test("gaze: fixations with saccades between them (eyes fast, head following part way) and blinks", () => {
  for (const seed of SEEDS) {
    const p = idleLayers("standing", { seed }), ev = p.events(0, 120);
    const sac = ev.filter((e) => e.layer === "gaze"), blinks = ev.filter((e) => e.layer === "blink");
    assert.ok(sac.length >= 40 && sac.length <= 260, `#${seed}: ${sac.length} saccades in 2 min`);
    for (const s of sac) assert.ok(s.dur >= 0.02 && s.dur < 0.15, `saccade ${s.dur.toFixed(3)} s`);
    assert.ok(blinks.length >= 20 && blinks.length <= 70, `#${seed}: ${blinks.length} blinks in 2 min`);
    let eye = 0, head = 0;
    for (const t of range(5, 120, 30)) { const s = p.at(t); eye = Math.max(eye, Math.abs(s.gaze.yaw)); head = Math.max(head, Math.abs(s.head.yaw)); }
    assert.ok(head > 0.05 && head < eye, `the head follows part of the way (${head.toFixed(2)} of ${eye.toFixed(2)})`);
  }
});

test("blends in and out with no pops: weight 0 is the held pose, untouched, and nothing jumps frame to frame", () => {
  const spec = specs[0]!;
  for (const state of IDLE_STATES) for (const seed of SEEDS) {
    const enter = 3.3, exit = 40, p = idleLayers(state, { seed, enter });
    const base = HUMANOID_CLIPS.idle(spec, enter, { phase: 0, landT: 99 });
    assert.deepEqual(poseSkeleton(spec.rig, layerIdle(spec, base, p.at(enter), state)).bones, poseSkeleton(spec.rig, base).bones, `${state}: weight 0 is the held pose`);
    assert.equal(p.at(enter - 1).weight, 0);
    assert.equal(p.at(exit + 0.8 + 1e-6, exit).weight, 0, "handed back by exit + blendOut");
    let prev: IdleSample | undefined;
    for (const t of range(enter - 0.5, exit + 1)) {
      const s = p.at(t, exit);
      if (prev) {
        const d = (a: number, b: number) => Math.abs(a - b);
        assert.ok(d(s.weight, prev.weight) < 0.05, `${state} #${seed} @${t.toFixed(2)}: weight jumped`);
        assert.ok(d(s.hips[0], prev.hips[0]) < 0.003, `${state} @${t.toFixed(2)}: hips jumped ${d(s.hips[0], prev.hips[0])}`);
        assert.ok(d(s.head.yaw, prev.head.yaw) < 0.04 && d(s.head.pitch, prev.head.pitch) < 0.04, `${state} @${t.toFixed(2)}: head jumped`);
        assert.ok(d(s.settle.lean, prev.settle.lean) < 0.003 && d(s.settle.recline, prev.settle.recline) < 0.003, `${state}: settle jumped`);
        assert.ok(d(s.breath.chest, prev.breath.chest) < 0.001, `${state}: breath jumped`);
        assert.ok(d(s.fidget?.weight ?? 0, prev.fidget?.weight ?? 0) < 0.12, `${state} @${t.toFixed(2)}: fidget popped`);
      }
      prev = s;
    }
  }
});

test("authored motion wins: a layer the performance animates is off", () => {
  const p = idleLayers("seated-car", { seed: 5, authored: ["gaze", "breath", "hands", "fidget"] });
  for (const t of range(1, 60, 10)) {
    const s = p.at(t);
    assert.deepEqual([s.gaze.yaw, s.gaze.pitch, s.head.yaw, s.head.pitch, s.breath.chest], [0, 0, 0, 0, 0]);
    assert.equal(s.fidget, undefined);
    assert.deepEqual(s.fingers, [0, 0, 0, 0, 0]);
  }
  assert.ok(p.events(0, 60).every((e) => e.layer === "settle" || e.layer === "blink" || e.layer === "fatigue"));
});

test("contacts: planted feet stay planted, a seated pelvis stays on the seat, hands stay within grip tolerance", () => {
  for (const spec of specs) for (const state of IDLE_STATES) {
    const p = idleLayers(state, { seed: 11 });
    let feet = 0, pelvis = 0, slide = 0;
    const was: Record<string, { at: number[]; planted: boolean } | undefined> = {};
    for (const t of range(1, 90, 12)) {
      const base = HUMANOID_CLIPS.idle(spec, t, { phase: 0, landT: 99 });
      // the held pose's feet pinned where they stand (the idle moves a foot only by a step)
      for (const [side, x] of [["L", -1], ["R", 1]] as const) base.ik[`leg.${side}`] = { at: [x * spec.body.hipW * 1.1, spec.body.ankleH, 0], w: 1 };
      const s = p.at(t);
      const held = poseSkeleton(spec.rig, base).bones, live = poseSkeleton(spec.rig, layerIdle(spec, base, s, state)).bones;
      for (const [f, x, ft] of [["foot.L", -1, s.feet.left], ["foot.R", 1, s.feet.right]] as const) {
        // the foot is where its steps put it (the held goal plus the step), however the hips shift over it
        const legK = Math.min(1, (spec.body.hipH - spec.body.ankleH) / IDLE_LEG);
        const want = [held[f]!.p[0]! + x * ft.out * legK, held[f]!.p[1]! + ft.lift * legK, held[f]!.p[2]! + ft.fwd * legK];
        feet = Math.max(feet, Math.hypot(...[0, 1, 2].map((k) => live[f]!.p[k]! - want[k]!)));
        // and while it is planted it does not travel
        const prev = was[f];
        if (ft.planted && prev?.planted) slide = Math.max(slide, Math.hypot(live[f]!.p[0]! - prev.at[0]!, live[f]!.p[2]! - prev.at[2]!));
        was[f] = { at: [...live[f]!.p], planted: ft.planted };
      }
      pelvis = Math.max(pelvis, Math.hypot(...[0, 1, 2].map((k) => live["hips"]!.p[k]! - held["hips"]!.p[k]!)));
    }
    assert.ok(feet < 0.002, `${spec.species} ${state}: a foot is ${(feet * 1000).toFixed(1)} mm off its place`);
    assert.ok(slide < 0.002, `${spec.species} ${state}: a planted foot slid ${(slide * 1000).toFixed(1)} mm`);
    if (SEATED.has(state)) assert.equal(pelvis, 0, `${state}: the pelvis left the seat`);
    else assert.ok(pelvis > 0.005 || state === "handoff", `${state}: the hips shift (${pelvis})`);
  }
  // at the wheel: the tap lifts fingers under the grip's 12 mm tip tolerance and never moves the hand
  const tol = ACTIONS["grip"]!.tolerance.gap;
  const car = idleLayers("seated-car", { seed: 2 });
  let lift = 0, taps = 0;
  for (const t of range(0, 300, 30)) {
    const s = car.at(t);
    if (s.fidget?.name === "tap") { taps += 1; assert.equal(s.fidget.inPlace, true); }
    lift = Math.max(lift, ...s.fingers);
  }
  assert.ok(taps > 0 && lift > 0.002 && lift <= 0.012 && tol > 0, `tap lift ${(lift * 1000).toFixed(1)} mm`);
  // every state hands the gate the contacts it must keep with the idle on
  for (const state of IDLE_STATES) {
    const rules = idleLayers(state).rules;
    assert.ok(rules.length >= 2 && rules.every((r) => /BELOW|MUST_TOUCH|NO_SLIDE/.test(r)), `${state}: ${rules.join("; ")}`);
    if (SEATED.has(state)) assert.ok(rules.some((r) => r.startsWith("seat ") && r.includes("hips.pelvis")));
    else assert.ok(rules.includes("foot.L NO_SLIDE floor") && rules.includes("foot.R NO_SLIDE floor"));
  }
});

test("fidgets: the state's own, each an affordance action on its object's socket (or a hand to the body)", () => {
  const seen = new Map<IdleState, Set<string>>();
  for (const state of IDLE_STATES) for (const seed of SEEDS) {
    const names = idleLayers(state, { seed }).events(0, 900).filter((e) => e.layer === "fidget" || e.layer === "hands").map((e) => e.what.split(" ")[0]!);
    for (const n of names) assert.ok(IDLE_SETS[state].fidgets.includes(n as never), `${state}: ${n} is not one of its fidgets`);
    const s = seen.get(state) ?? new Set(); for (const n of names) s.add(n); seen.set(state, s);
  }
  assert.deepEqual([...seen.get("seated-car")!].sort(), ["glasses", "mirror", "regrip", "tap"], "the driver taps the wheel, re-grips it, glances at the mirror, fixes the glasses");
  assert.equal(seen.get("handoff")!.size, 0, "a hand-off keeps its hands to itself");
  assert.ok(seen.get("standing")!.size >= 4);

  const wheel: ActionSocket = { name: "wedge.wheel grip.right", kind: "grab", pos: [0.15, 0.95, 0.4], normal: [0, 0.3, -1], axis: [0, 1, 0], extent: [0.06, 0.014] };
  const mirror: ActionSocket = { name: "wedge.mirror mirror.rear", kind: "view", pos: [0, 1.2, 0.6], normal: [0, 0, -1], axis: [1, 0, 0] };
  const p = idleLayers("seated-car", { seed: 2 });
  let checked = 0;
  for (const t of range(0, 300, 10)) {
    const f = p.at(t).fidget;
    if (!f || f.u < 0.4 || f.u > 0.6) continue;
    const def = IDLE_FIDGET_DEFS[f.name];
    if (!def.action) continue;
    const play = idleFidgetAction(f, def.action.name === "look-at" ? mirror : wheel)!;
    assert.equal(play.action.name, def.action.name);
    const now = play.at(t - f.start);
    assert.equal(now.phase, "hold", `${f.name} at u ${f.u.toFixed(2)} holds`);
    if (def.action.name === "grip") assert.ok(play.rules.some((r) => r.includes("hand.R") || r.includes("hand.L")), play.rules.join("; "));
    checked += 1;
  }
  assert.ok(checked > 3, `${checked} fidget actions checked`);
});
