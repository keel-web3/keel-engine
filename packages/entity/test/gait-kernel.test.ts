// Gait kernel: a human walk between two standing poses. Planted feet stay put, stride and cadence
// follow speed, stance is ~60%, legs never overreach, the pelvis is lowest at double support, and
// the arms swing opposite the same-side leg outside the hips. Timing is the crowd gait's footCycle.
import { test } from "node:test";
import assert from "node:assert/strict";
import { WALK } from "../src/clips.ts";
import { pitchedAnkle, planWalk, sampleWalk, soleRoll, walkFootfalls, type GaitBody, type GaitRest, type GaitSide } from "../src/gait-kernel.ts";

// A 1.63 m adult measured the way a host rig is (SKYWAY Her): hips, bone lengths, ankle and sole pivots.
// She stands in contrapposto: weight on the straight right leg, the longer free left leg bent.
const body: GaitBody = {
  hips: { right: [-.088, .875, -.012], left: [.088, .865, .004] },
  reach: { right: .823, left: .845 }, ankleHeight: .068, toe: .19, heel: -.05, hipHalfWidth: .166, stepWidth: .10,
};
const rest: GaitRest = { right: [-.082, .148], left: [.11, .258] };
const SIDES: GaitSide[] = ["right", "left"];
const run = (plan: ReturnType<typeof planWalk>, n = 600) => Array.from({ length: n + 1 }, (_, i) => sampleWalk(plan, i / n));

test("one timing with the crowd gait: the walk duty is WALK.duty", () => {
  assert.equal(planWalk({ distance: 3, speed: 1.25, body, rest }).duty, WALK.duty);
});

test("starts and stops in the standing pose, pelvis from 0 to the distance", () => {
  const plan = planWalk({ distance: 3.3, speed: 1.2, body, rest });
  const a = sampleWalk(plan, 0), b = sampleWalk(plan, 1);
  for (const side of SIDES) {
    assert.deepEqual([a.feet[side].x, a.feet[side].z], [rest[side][0], rest[side][1]]);
    assert.ok(Math.abs(b.feet[side].z - (3.3 + rest[side][1])) < 1e-9 && Math.abs(b.feet[side].x - rest[side][0]) < 1e-9);
    assert.equal(b.feet[side].pitch, 0);
  }
  assert.equal(a.pelvis.z, 0);
  assert.ok(Math.abs(b.pelvis.z - 3.3) < 1e-9);
  assert.equal(a.weight, 0); assert.equal(b.weight, 0);
});

test("a planted sole never slides, and footfalls alternate starting with the rear foot", () => {
  const plan = planWalk({ distance: 4, speed: 1.3, body, rest });
  const samples = run(plan, 1200);
  for (const side of SIDES) {
    let at: [number, number] | undefined;
    for (const g of samples) {
      const f = g.feet[side];
      if (!f.planted) { at = undefined; continue; }
      if (at) assert.ok(Math.hypot(f.x - at[0], f.z - at[1]) < 1e-12, `${side} slid`);
      at = [f.x, f.z];
    }
  }
  const falls = walkFootfalls(plan);
  assert.equal(falls[0]!.side, "right");
  falls.forEach((f, i) => { if (i) { assert.notEqual(f.side, falls[i - 1]!.side); assert.ok(f.at > falls[i - 1]!.at); } });
});

test("speed changes stride length and cadence together; casual cadence is 100-125 steps/min", () => {
  const slow = planWalk({ distance: 8, speed: 1.0, body, rest }), fast = planWalk({ distance: 8, speed: 1.6, body, rest });
  assert.ok(fast.stepLength > slow.stepLength);
  assert.ok(fast.cadence > slow.cadence);
  const casual = planWalk({ distance: 8, speed: 1.2, body, rest });
  assert.ok(casual.cadence > 100 && casual.cadence < 125, `cadence ${casual.cadence}`);
  assert.ok(casual.stepLength > .55 && casual.stepLength < .75, `step ${casual.stepLength}`);
  // A hurried walk does not overstride: past ~.9 leg length the cadence quickens instead.
  const hurried = planWalk({ distance: 1, duration: .82, body, rest });
  assert.ok(hurried.stepLength <= .9 * (body.reach.right + body.reach.left) / 2 + 1e-9, `hurried step ${hurried.stepLength}`);
  const sprint = planWalk({ distance: 8, speed: 3.2, body, rest, running: true });
  assert.ok(sprint.cadence > 150 && sprint.duty < .5);
});

test("stance is ~60% of the cycle at cruise, with double support", () => {
  const plan = planWalk({ distance: 8, speed: 1.25, body, rest });
  const mid = run(plan, 2000).filter(g => g.phase > 3 && g.phase < plan.steps.length - 3);
  const stance = mid.reduce((n, g) => n + (Number(g.feet.right.planted) + Number(g.feet.left.planted)) / 2, 0) / mid.length;
  const double = mid.filter(g => g.feet.right.planted && g.feet.left.planted).length / mid.length;
  assert.ok(stance > .58 && stance < .66, `stance ${stance}`);
  assert.ok(double > .15 && double < .32, `double ${double}`);
});

test("legs never overreach; the pelvis bobs 3-6.5 cm, lowest at double support", () => {
  const plan = planWalk({ distance: 6, speed: 1.25, body, rest });
  const samples = run(plan, 1500);
  for (const g of samples) for (const side of SIDES) {
    const h = body.hips[side], c = Math.cos(g.pelvis.yaw), s = Math.sin(g.pelvis.yaw);
    const hip = [g.pelvis.x + h[0] * c + h[2] * s, h[1] + h[0] * g.pelvis.roll - g.pelvis.drop, g.pelvis.z - h[0] * s + h[2] * c];
    const a = pitchedAnkle(body, g.feet[side]);
    assert.ok(Math.hypot(hip[0]! - a[0], hip[1]! - a[1], hip[2]! - a[2]) <= body.reach[side] + 1e-9);
  }
  const mid = samples.filter(g => g.phase > 2 && g.phase < plan.steps.length - 2);
  const drops = mid.map(g => g.pelvis.drop);
  const bob = Math.max(...drops) - Math.min(...drops);
  assert.ok(bob > .03 && bob < .065, `bob ${bob}`);
  const lowest = mid.filter(g => g.pelvis.drop > Math.max(...drops) - .25 * bob);
  const atDouble = lowest.filter(g => g.feet.right.planted && g.feet.left.planted).length / lowest.length;
  assert.ok(atDouble > .6, `lowest at double support ${atDouble}`);
});

test("heel strike, foot flat, heel off, toe off", () => {
  const plan = planWalk({ distance: 6, speed: 1.25, body, rest });
  const samples = run(plan, 3000);
  for (let i = 1; i < samples.length; i++) for (const side of SIDES) {
    const a = samples[i - 1]!.feet[side], b = samples[i]!.feet[side];
    if (samples[i]!.phase < 2 || samples[i]!.phase > plan.steps.length - 2) continue;
    if (!a.planted && b.planted) assert.ok(b.pitch < -.1, "lands heel first (toe up)");
    if (a.planted && !b.planted) assert.ok(a.pitch > .4, "leaves from the toe (heel up)");
  }
});

test("a foot's pitch is continuous as it lifts: the first swing leaves from the heel-up its stance reached", () => {
  for (const distance of [1.5, 3.3, 6]) {
    const plan = planWalk({ distance, speed: 1.22, body, rest });
    const samples = run(plan, 6000);
    let lifts = 0;
    for (let i = 1; i < samples.length; i++) for (const side of SIDES) {
      const a = samples[i - 1]!.feet[side], b = samples[i]!.feet[side];
      if (!a.planted || b.planted) continue;
      lifts++;
      // (samples under a millisecond apart; a real toe off rolls about 1 rad in 0.1 s)
      assert.ok(Math.abs(b.pitch - a.pitch) < .03, `${distance} m ${side} lifts at phase ${samples[i]!.phase.toFixed(3)}: pitch ${a.pitch.toFixed(3)} -> ${b.pitch.toFixed(3)}`);
    }
    assert.ok(lifts >= plan.steps.length - 1, `${distance} m: ${lifts} lifts`);
  }
});

test("arms swing opposite the same-side leg, the hand passes outside the hips", () => {
  const plan = planWalk({ distance: 6, speed: 1.25, body, rest });
  const mid = run(plan, 1500).filter(g => g.phase > 2 && g.phase < plan.steps.length - 2);
  for (const side of SIDES) {
    const arm = mid.map(g => g.arms[side].hand[2]), leg = mid.map(g => g.feet[side].z - g.pelvis.z);
    const ma = arm.reduce((a, b) => a + b) / arm.length, ml = leg.reduce((a, b) => a + b) / leg.length;
    let n = 0, da = 0, dl = 0;
    arm.forEach((v, i) => { n += (v - ma) * (leg[i]! - ml); da += (v - ma) ** 2; dl += (leg[i]! - ml) ** 2; });
    assert.ok(n / Math.sqrt(da * dl) < -.6, `${side} arm vs leg ${n / Math.sqrt(da * dl)}`);
    for (const g of mid) assert.ok(Math.abs(g.arms[side].hand[0]) >= body.hipHalfWidth + .04);
  }
});

test("with the host's arms, a walk carries them like a person: hanging close, a loose elbow, hands by the thighs", () => {
  // SKYWAY Her: shoulders relative to the pelvis at hip-joint height, upper arm .318, forearm .257.
  const arm = { shoulder: { right: [-.148, .47, -.01], left: [.148, .47, -.01] } as const, upper: .318, fore: .257 };
  const plan = planWalk({ distance: 6, speed: 1.25, body: { ...body, arm }, rest });
  const mid = run(plan, 1500).filter(g => g.phase > 2 && g.phase < plan.steps.length - 2);
  const deg = (r: number) => r * 180 / Math.PI;
  for (const side of SIDES) {
    const a = mid.map(g => g.arms[side]);
    const flex = a.map(x => deg(x.shoulderFlex!)), elbow = a.map(x => deg(x.elbowFlex!)), abd = a.map(x => deg(x.abduction!));
    // Shoulder ~+20 / -15 deg opposite the legs (Murray 1967), not a stiff pendulum from the hips.
    assert.ok(Math.max(...flex) > 15 && Math.max(...flex) < 25 && Math.min(...flex) < -10 && Math.min(...flex) > -20, `${side} shoulder ${Math.min(...flex)}..${Math.max(...flex)}`);
    // Upper arm hangs close: only as much abduction as the hand needs to clear the hips.
    assert.ok(Math.max(...abd) < 12, `${side} abduction ${Math.max(...abd)}`);
    // Elbow relaxed 8-30 deg, bending more on the forward swing than the back swing.
    assert.ok(Math.min(...elbow) > 5 && Math.max(...elbow) < 32 && Math.max(...elbow) - Math.min(...elbow) > 6, `${side} elbow ${Math.min(...elbow)}..${Math.max(...elbow)}`);
    const fwd = a.filter(x => x.shoulderFlex! > .15).map(x => x.elbowFlex!), back = a.filter(x => x.shoulderFlex! < -.12).map(x => x.elbowFlex!);
    assert.ok(fwd.reduce((p, q) => p + q) / fwd.length > back.reduce((p, q) => p + q) / back.length + .1);
    // Hands pass beside the thighs: just outside the hip width, the wrist at or below the hip joints (it reaches
    // trochanter height at the forward peak), never held out at the side.
    for (const x of a) {
      assert.ok(Math.abs(x.hand[0]) >= body.hipHalfWidth + .02 && Math.abs(x.hand[0]) <= body.hipHalfWidth + .07, `${side} hand x ${x.hand[0]}`);
      assert.ok(x.hand[1] < .02 && x.hand[1] > -.2, `${side} hand y ${x.hand[1]}`);
    }
  }
});

test("walking and running, the leading hand is the one opposite the leading foot through the whole stride", () => {
  // A run's stance is short, so its swing foot passes the stance foot early in the step: the arms must
  // cross with the feet, not half a stride-phase later (a same-side arm and leg forward together).
  for (const [plan, label] of [
    [planWalk({ distance: 6, speed: 1.25, body, rest }), "walk"],
    [planWalk({ distance: 6, speed: 3, body, rest, running: true }), "run"],
    [planWalk({ distance: 3.3, body, rest, running: true }), "short run"],
  ] as const) {
    let strides = 0, opposed = 0;
    for (const g of run(plan, 1500)) {
      if (g.armWeight < .99) continue;
      const feet = g.feet.right.z - g.feet.left.z - (rest.right[1] - rest.left[1]);
      if (Math.abs(feet) < .14) continue;
      strides++;
      if (feet * (g.arms.left.hand[2] - g.arms.right.hand[2]) > 0) opposed++;
    }
    assert.ok(strides > 100, `${label} strides ${strides}`);
    assert.ok(opposed / strides > .95, `${label} opposed ${opposed}/${strides}`);
  }
});

test("the pelvis levels a contrapposto rest pose and lists the stance hip up; alternate steps ride level", () => {
  // A standing pose on the right leg: the free left leg is longer than its hip height needs.
  const leaning: GaitBody = { ...body, reach: { right: .823, left: .845 } };
  const plan = planWalk({ distance: 6, speed: 1.25, body: leaning, rest });
  assert.ok(plan.level > 0, "raises the free (left) hip");
  assert.equal(plan.midDrop.right, plan.midDrop.left);
  const a = sampleWalk(plan, 0), b = sampleWalk(plan, 1);
  assert.equal(a.pelvis.roll, 0); assert.equal(b.pelvis.roll, 0);
  const mid = run(plan, 1500).filter(g => g.phase > 2 && g.phase < plan.steps.length - 2);
  const rolls = mid.map(g => g.pelvis.roll - plan.level);
  assert.ok(Math.max(...rolls) > .04 && Math.min(...rolls) < -.04, "lists about 3 deg each way");
  // Stance hip up: during right single support the left (swing) hip is lower than level.
  for (const g of mid) if (g.feet.right.planted && !g.feet.left.planted && g.stepFraction > .4 && g.stepFraction < .7) assert.ok(g.pelvis.roll < plan.level);
  // Peak pelvis height over the left stance equals the right stance (no limp).
  const peak = (side: GaitSide) => Math.max(...mid.filter(g => g.feet[side].planted && !g.feet[side === "left" ? "right" : "left"].planted).map(g => -g.pelvis.drop));
  assert.ok(Math.abs(peak("left") - peak("right")) < .004, `left ${peak("left")} right ${peak("right")}`);
});

test("the closing step takes a real step's time after the pelvis arrives", () => {
  for (const distance of [1.5, 3.3, 6]) {
    const plan = planWalk({ distance, speed: 1.22, body, rest });
    const falls = walkFootfalls(plan);
    for (let i = 1; i < falls.length; i++) assert.ok((falls[i]!.at - falls[i - 1]!.at) * plan.duration > .3, `${distance} m step ${i}`);
  }
});

test("at either standing pose a leg on its rest spot is not lowered or heeled up (the host knee stays as authored)", () => {
  const plan = planWalk({ distance: 3.3, speed: 1.22, body, rest });
  for (const g of run(plan, 2000)) for (const side of SIDES) {
    const f = g.feet[side];
    const atStart = Math.hypot(f.x - rest[side][0], f.z - rest[side][1]) < 1e-9 && g.pelvis.z < .002;
    const atEnd = Math.hypot(f.x - rest[side][0], f.z - 3.3 - rest[side][1]) < 1e-9 && g.pelvis.z > 3.3 - .002;
    if (!(atStart || atEnd) || !f.planted) continue;
    assert.ok(body.hips[side][0] * g.pelvis.roll - g.pelvis.drop > -1e-3, `${side} hip lowered ${g.pelvis.drop} at ${g.pelvis.z}`);
    if (atStart) assert.ok(f.pitch < .002, `${side} heel up before the pelvis moves`);
  }
});

test("a platform sole rolls over its rounded toe and heel: the arc stays on the floor and nothing slides", () => {
  // SKYWAY Her on 9.3 cm platforms: ankle 15.75 cm above the floor, toe 19 cm, heel -5 cm, rocker 3 cm.
  const r = .03, toe = .19, heel = -.05;
  for (const [pivot, sign] of [[toe, 1], [heel, -1]] as const) {
    let last: { forward: number; up: number } | undefined, lastP = 0;
    for (let k = 1; k <= 40; k++) {
      const p = sign * k * .7 / 40, o = soleRoll(pivot, r, p);
      // The arc's centre (cz, r) in the sole frame, carried by the roll: still r above the floor (touching it, not in it).
      const cz = pivot - sign * r, cy = r;
      const y = o.up - cz * Math.sin(p) + cy * Math.cos(p), z = o.forward + cz * Math.cos(p) + cy * Math.sin(p);
      assert.ok(Math.abs(y - r) < 1e-12, `${sign > 0 ? "toe" : "heel"} arc centre at ${y}`);
      // Rolling without slip: the centre advances by r per radian of roll.
      assert.ok(Math.abs(z - (cz + r * p)) < 1e-12);
      if (last) assert.ok(Math.abs(p - lastP) > 0);
      last = o; lastP = p;
    }
  }
  // No rocker is the sharp pivot the kernel always had.
  for (const p of [-.3, .2, .6]) {
    const o = soleRoll(p > 0 ? toe : heel, 0, p), pivot = p > 0 ? toe : heel;
    assert.ok(Math.abs(o.up - pivot * Math.sin(p)) < 1e-12 && Math.abs(o.forward - pivot * (1 - Math.cos(p))) < 1e-12);
  }
  // A walk on the platforms: planted soles still never slide, and the knee is never asked past the leg's reach.
  const platform: GaitBody = { ...body, ankleHeight: .1575, rocker: r, hips: { right: [-.088, .96, -.012], left: [.088, .95, .004] }, reach: { right: .81, left: .83 } };
  const plan = planWalk({ distance: 5, speed: 1.2, body: platform, rest });
  const samples = run(plan, 1200);
  for (const side of SIDES) {
    let at: [number, number] | undefined;
    for (const g of samples) {
      const f = g.feet[side];
      if (!f.planted) { at = undefined; continue; }
      if (at) assert.ok(Math.hypot(f.x - at[0], f.z - at[1]) < 1e-9);
      at = [f.x, f.z];
    }
  }
});
