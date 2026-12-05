// The idle as a performer (idles.ts idleLayers' stance, hold, point-of-interest gaze and fatigue layers, idlePersonality):
// the free foot steps only once the weight has left it, heel off, swing, heel down; the hands settle and stay, one with
// a cigarette in it only rests and smokes; a share of the gaze goes to the scene's points of interest, the head further;
// the posture tires and resets; a personality per seed; nothing repeats within a minute; a foot is handed back to the
// next performance only as that performance lifts it; and the whole sample is cheap.

import { test } from "node:test";
import assert from "node:assert/strict";
import { IDLE_ACTS, IDLE_PERIOD, IDLE_STYLE, idleActPose, entityOf, idleLayers, idlePersonality, idleRepeat, idleStyle, releaseFoot } from "../src/index.ts";
import type { HumanoidSpec, IdlePoi, IdleSample } from "../src/index.ts";

const SEEDS = [1, 7, 42, 0x5eed, 99991];
const range = (t0: number, t1: number, hz = 60) => Array.from({ length: Math.floor((t1 - t0) * hz) }, (_, i) => t0 + i / hz);
/** the pose numbers a viewer would see move */
const sig = (s: IdleSample) => [s.hips[0], s.hipRoll, s.head.yaw, s.head.pitch, s.breath.chest * 50, s.feet.left.out + s.feet.left.fwd, s.feet.right.out + s.feet.right.fwd,
  s.hold.left.to === "rest" ? 0 : s.hold.left.k, s.hold.right.to === "rest" ? 0 : s.hold.right.k, s.fidget?.weight ?? 0, s.fatigue];

test("steps: the free foot only, after the weight has left it; heel off, a low swing, heel down; the other foot stays", () => {
  let steps = 0;
  for (const seed of SEEDS) {
    const p = idleLayers("standing", { seed, style: idleStyle({ stepChance: 0.6 }) });
    const ev = p.events(0, 300).filter((e) => e.layer === "stance");
    for (const e of ev) {
      steps += 1;
      const side = e.what.startsWith("left") ? "left" : "right";
      for (const u of [0.05, 0.3, 0.5, 0.7, 0.95]) {
        const s = p.at(e.t + u * e.dur), foot = s.feet[side], other = s.feet[side === "left" ? "right" : "left"];
        // the weight is on the other foot all through the step
        assert.ok(side === "left" ? s.shift > 0.4 : s.shift < -0.4, `#${seed} ${e.what} @${u}: weight ${s.shift.toFixed(2)}`);
        assert.ok(other.planted && other.lift === 0 && other.step === -1, `#${seed}: the loaded foot moved`);
        assert.ok(foot.step >= 0 && foot.step <= 1);
        if (u < 0.2) assert.ok(foot.pitch > 0 && foot.lift === 0 && foot.planted, "heel off over the toe, the toe planted");
        if (u > 0.25 && u < 0.75) assert.ok(!foot.planted && foot.lift > 0 && foot.lift < 0.04, `a low swing (${foot.lift.toFixed(3)})`);
        if (u > 0.85) assert.ok(foot.pitch <= 0 && foot.lift === 0 && foot.planted, "heel down, then flat");
      }
      const after = p.at(e.t + e.dur + 0.01).feet[side];
      assert.ok(after.planted && after.pitch === 0 && Math.hypot(after.out, after.fwd) < 0.13, "planted where it went, near its rest");
    }
  }
  assert.ok(steps >= 15, `${steps} steps in 5 x 5 min`);
  // with no stance layer (leaning) the feet never move
  const lean = idleLayers("leaning", { seed: 3 });
  for (const t of range(0, 120, 4)) { const s = lean.at(t); assert.deepEqual([s.feet.left.out, s.feet.left.fwd, s.feet.right.out, s.feet.right.fwd], [0, 0, 0, 0]); }
});

test("hand settles: held for a while, a cigarette hand only rests and smokes, folding takes both arms", () => {
  const pp = idleLayers("standing", { seed: 9, props: { left: "cigarette" } });
  const ev = pp.events(0, 600);
  const holds = ev.filter((e) => e.layer === "hold"), fid = ev.filter((e) => e.layer === "fidget");
  assert.ok(holds.length >= 20, `${holds.length} settles in 10 min`);
  for (const h of holds) assert.ok(!h.what.includes("left hand"), `the cigarette hand settled: ${h.what}`);
  assert.ok(fid.some((f) => f.what.startsWith("smoke (left")), "drags on the cigarette");
  for (const f of fid) if (!f.what.startsWith("smoke")) assert.ok(f.what.includes("(right"), `a fidget with the cigarette hand: ${f.what}`);
  for (let i = 1; i < holds.length; i += 1) assert.ok(holds[i]!.t - holds[i - 1]!.t >= IDLE_STYLE.holdEvery[0] - 1e-9, "a settle is held a while");
  const fold = idleLayers("standing", { seed: 4, style: idleStyle({ holds: { fold: 4 } }) });
  const fe = fold.events(0, 600).filter((e) => e.layer === "hold" && e.what.includes("-> fold"));
  assert.ok(fe.length > 0 && fe.every((e) => e.what.includes("left hand") && e.what.includes("right hand")), "both arms fold together");
  for (const e of fe) { const s = fold.at(e.t + e.dur + 0.1); assert.equal(s.hold.left.to, "fold"); assert.equal(s.hold.right.to, "fold"); }
});

test("points of interest: a share of fixations go to them, the head further; moving points never pop the head", () => {
  for (const seed of SEEDS) {
    const p = idleLayers("standing", { seed, style: idleStyle({ fidgets: { sleeve: 0, phone: 0, keys: 0, neck: 0, hair: 0, glasses: 0, face: 0 } }) });
    let onPoi = 0, n = 0, prev: IdleSample | undefined, jump = 0, share = 0;
    for (const t of range(2, 120, 30)) {
      const pois: IdlePoi[] = [{ yaw: 0.5 + 0.2 * Math.sin(t * 0.3), pitch: 0.05, name: "lens" }, { yaw: -0.7, pitch: 0.1, weight: 0.5, name: "car" }];
      const s = p.at(t, undefined, { pois });
      n += 1;
      if (s.gaze.poi !== undefined) {
        onPoi += 1;
        const want = pois[s.gaze.poi]!;
        if (Math.abs(s.gaze.yaw - want.yaw) < 0.01) share = Math.max(share, s.head.yaw / want.yaw);
      }
      if (prev) jump = Math.max(jump, Math.abs(s.head.yaw - prev.head.yaw), Math.abs(s.head.pitch - prev.head.pitch));
      prev = s;
    }
    assert.ok(onPoi / n > 0.2 && onPoi / n < 0.9, `#${seed}: ${(100 * onPoi / n).toFixed(0)}% of the time on a point of interest`);
    assert.ok(share > 0.7, `#${seed}: the head takes ${share.toFixed(2)} of a look at a point of interest`);
    assert.ok(jump < 0.08, `#${seed}: head jumped ${jump.toFixed(3)} rad in a 30 Hz frame`);
  }
});

test("fatigue: the posture sinks over a long hold, a reset straightens it, and it starts again", () => {
  const p = idleLayers("standing", { seed: 5 });
  const resets = p.events(0, 300).filter((e) => e.layer === "fatigue");
  assert.ok(resets.length >= 4, `${resets.length} resets in 5 min`);
  for (const r of resets) {
    assert.ok(p.at(r.t - 0.05).fatigue > 0.8, "tired just before a reset");
    assert.ok(p.at(r.t + r.dur + 0.05).fatigue < 0.05, "fresh after it");
    assert.ok((p.at(r.t + r.dur / 2).reset?.weight ?? 0) > 0.9);
  }
});

test("personality: drawn from the seed (choiceStream performance.idle.*), the same seed the same person, others differ, all in band", () => {
  const a = idlePersonality("0xa11ce"), b = idlePersonality("0xa11ce"), c = idlePersonality("0xb0b");
  assert.deepEqual(a, b);
  assert.notDeepEqual(a, c);
  for (let i = 0; i < 200; i += 1) {
    const s = idlePersonality(`seed-${i}`);
    assert.ok(s.breathsPerMin >= 12 && s.breathsPerMin <= 16);
    assert.ok(s.shiftEvery[0] >= 4 && s.shiftEvery[1] <= 10);
    assert.ok(s.energy >= 0 && s.energy <= 1 && Math.abs(s.lead) <= 0.8);
    assert.ok(s.poiShare >= 0 && s.poiShare <= 0.9 && s.stepChance <= 0.85);
  }
  // a pinned field stays pinned
  assert.equal(idlePersonality("0xa11ce", IDLE_STYLE, { breathsPerMin: 13 }).breathsPerMin, 13);
});

test("no visible repeat over a minute (a loop of the old acts scores ~0; the layered idle does not)", () => {
  const spec = entityOf("idle-repeat", { kind: "humanoid" }) as HumanoidSpec;
  // a looped act repeats at its period
  const act = "stretch" as const;
  const loop = idleRepeat((t) => { const p = idleActPose(spec, act, t / IDLE_PERIOD[act], t); return [p.root.off[0], p.rot["head"]?.[1] ?? 0, p.rot["head"]?.[0] ?? 0]; }, 0, 70);
  assert.ok(loop.score < 0.15, `the loop scores ${loop.score.toFixed(3)} (lag ${(loop.at[1] - loop.at[0]).toFixed(1)} s)`);
  assert.ok(IDLE_ACTS.length > 0);
  for (const seed of SEEDS) {
    const p = idleLayers("standing", { seed, props: { left: "cigarette" } });
    const r = idleRepeat((t) => sig(p.at(t)), 2, 92);
    assert.ok(r.score > 0.6, `#${seed}: closest 4 s windows within a minute score ${r.score.toFixed(3)} (${r.at[0].toFixed(1)} vs ${r.at[1].toFixed(1)} s)`);
  }
});

test("a foot goes back to the performance only while the performance moves it", () => {
  let off = 0.08;
  for (let i = 0; i < 60; i += 1) off = releaseFoot(off, { moving: false, dt: 1 / 60, sinceExit: i / 60 });
  assert.equal(off, 0.08, "planted: it stays");
  let n = 0;
  while (off > 0 && n < 120) { off = releaseFoot(off, { moving: true, dt: 1 / 60, sinceExit: 1 }); n += 1; }
  assert.ok(n > 5 && n < 40, `swung home in ${n} frames`);
  let late = 0.05;
  for (let i = 0; i < 240; i += 1) late = releaseFoot(late, { moving: false, dt: 1 / 60, sinceExit: 2.6 + i / 60 });
  assert.equal(late, 0, "a foot never lifted eases home after the patience runs out");
});

test("cost: a sample is cheap (well under 0.05 ms), however long the hold", () => {
  const p = idleLayers("standing", { seed: 77, props: { left: "cigarette" } });
  const pois: IdlePoi[] = [{ yaw: 0.3, pitch: 0 }, { yaw: -0.6, pitch: 0.1 }];
  p.at(3600, undefined, { pois });
  const t0 = performance.now(), N = 20000;
  for (let i = 0; i < N; i += 1) p.at(3000 + i / 60, undefined, { pois });
  const per = (performance.now() - t0) / N;
  assert.ok(per < 0.05, `${(per * 1000).toFixed(1)} us a sample`);
});
