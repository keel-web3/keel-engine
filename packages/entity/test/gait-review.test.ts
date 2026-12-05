import assert from "node:assert/strict";
import test from "node:test";
import { formatGaitMetric, gaitReview, type GaitSample, type V3 } from "../src/gait-review.ts";

/** A synthetic textbook walk along +Z: 1.1 Hz stride, 62% stance, heel-first, toe-off, 4 cm bob, counter-rotation. */
function walk({ crossing = 0, sameSideArms = false, skate = 0, width = .10, sway = 0, seconds = 4, fps = 60, hz = 1.0, stance = .62, speed = 1.3, bob = .02, kneeSwing = 55, kneeLoad = 70 } = {}): GaitSample[] {
  const out: GaitSample[] = [];
  const stride = 1 / hz;
  for (let t = 0; t <= seconds * fps; t++) {
    const s = t / fps, z = speed * s;
    // Lateral sway: the pelvis moves over each stance foot once per stride (left foot at phase 0).
    const sx = sway * Math.cos(2 * Math.PI * s / stride);
    const pelvis: V3 = [sx, .95 + bob * Math.cos(4 * Math.PI * s / stride), z];
    const rot = .07 * Math.sin(2 * Math.PI * s / stride);
    const foot = (side: "left" | "right") => {
      const phase = ((s / stride) + (side === "left" ? 0 : .5)) % 1;
      const lateral = (side === "left" ? 1 : -1) * (width / 2 - crossing);
      const cycleStart = Math.floor((s / stride) + (side === "left" ? 0 : .5));
      const strikeZ = speed * ((cycleStart - (side === "left" ? 0 : .5)) * stride) + .35;
      if (phase < stance) {
        // stance: heel down first 10%, flat, heel lifts after 70% of stance; skate drifts the planted foot
        const heelUp = phase > stance * .7 ? (phase - stance * .7) * .4 : 0, toeUp = phase < stance * .08 ? .03 * (1 - phase / (stance * .08)) : 0;
        const zz = strikeZ + skate * phase / stance;
        return { heel: [lateral, heelUp, zz] as V3, toe: [lateral, toeUp, zz + .22] as V3, knee: phase < stance * .2 ? 5 + kneeLoad * phase : 10 };
      }
      const u = (phase - stance) / (1 - stance);
      const zz = strikeZ + speed * stride * u;
      return { heel: [lateral, .06 * Math.sin(Math.PI * u) + .02, zz] as V3, toe: [lateral, .03 + .02 * Math.sin(Math.PI * u), zz + .22] as V3, knee: 10 + kneeSwing * Math.sin(Math.PI * Math.min(1, u * 1.3)) };
    };
    const L = foot("left"), Rt = foot("right");
    const hips = { left: [sx + .09 * Math.cos(rot), .95, z - .09 * Math.sin(rot)] as V3, right: [sx - .09 * Math.cos(rot), .95, z + .09 * Math.sin(rot)] as V3 };
    const shoulders = { left: [.18 * Math.cos(-rot), 1.4, z - .18 * Math.sin(-rot)] as V3, right: [-.18 * Math.cos(-rot), 1.4, z + .18 * Math.sin(-rot)] as V3 };
    const armSign = sameSideArms ? 1 : -1;
    const wrist = { left: [.2, .85, z + armSign * (L.heel[2] - z) * .4] as V3, right: [-.2, .85, z + armSign * (Rt.heel[2] - z) * .4] as V3 };
    out.push({ tick: t, seconds: s, pelvis, hips, shoulders, heel: { left: L.heel, right: Rt.heel }, toe: { left: L.toe, right: Rt.toe }, ground: { left: 0, right: 0 },
      knee: { left: L.knee, right: Rt.knee }, wrist });
  }
  return out;
}

const byId = (g: ReturnType<typeof gaitReview>) => Object.fromEntries(g.metrics.map(m => [m.id, m]));

test("a textbook walk measures as one: cadence, stance, heel-first, knee, bob, counter-rotation, arms, width", () => {
  const g = byId(gaitReview(walk()));
  for (const id of ["cadence", "stance", "heelFirst", "toeLast", "pelvisBob", "shoulderCounter", "armVsLeg", "stepWidth", "midline", "skate"]) {
    assert.equal(g[id]!.status, "ok", formatGaitMetric(g[id]!));
  }
  assert.ok(Math.abs(g.cadence!.value - 120) < 6, formatGaitMetric(g.cadence!));
  assert.ok(Math.abs(g.stepWidth!.value - 10) < .5, formatGaitMetric(g.stepWidth!));
});

test("broken walks are named: feet crossing the midline, arms swinging with their own leg, a skating stance", () => {
  const cross = byId(gaitReview(walk({ crossing: .08 })));
  assert.equal(cross.midline!.status, "red", formatGaitMetric(cross.midline!));
  assert.match(cross.midline!.detail, /left 3\.0cm over/);
  const arms = byId(gaitReview(walk({ sameSideArms: true })));
  assert.equal(arms.armVsLeg!.status, "red", formatGaitMetric(arms.armVsLeg!));
  const skate = byId(gaitReview(walk({ skate: .05 })));
  assert.equal(skate.skate!.status, "red", formatGaitMetric(skate.skate!));
  assert.ok(skate.skate!.value > 2.5, formatGaitMetric(skate.skate!)); // flat-foot part of a 5 cm drift over stance
});

test("a shuffle with no lift is reported as having no step cycle, not as a pass", () => {
  const flat = walk().map(s => ({ ...s, heel: { left: [s.heel.left[0], 0, s.heel.left[2]] as V3, right: [s.heel.right[0], 0, s.heel.right[2]] as V3 }, toe: { left: [s.toe.left[0], 0, s.toe.left[2]] as V3, right: [s.toe.right[0], 0, s.toe.right[2]] as V3 } }));
  const g = byId(gaitReview(flat));
  assert.equal(g.cadence!.status, "n/a");
  assert.match(g.cadence!.detail, /no repeating step cycle/);
});

test("step width does not depend on lateral sway: the same 10 cm feet read 10 cm with 0, 3.2 and 5 cm of sway", () => {
  for (const sway of [0, .032, .05]) {
    const g = byId(gaitReview(walk({ sway })));
    assert.ok(Math.abs(g.stepWidth!.value - 10) < .5, `sway ${sway * 100} cm: ${formatGaitMetric(g.stepWidth!)}`);
    assert.equal(g.midline!.value, 0, `sway ${sway * 100} cm: ${formatGaitMetric(g.midline!)}`);
  }
});

/** A recreational run: 1.45 Hz stride (174 steps/min), 38% stance with flight, swing knee ~95 deg, 7 cm bob, 3.3 m/s. */
const run = () => walk({ hz: 1.45, stance: .38, speed: 3.3, bob: .035, kneeSwing: 85, kneeLoad: 300, width: .05 });

test("runs get running bands: judged as a walk the run is RED, judged as a run it is in band", () => {
  const asWalk = byId(gaitReview(run()));
  for (const id of ["cadence", "stance", "kneeSwing"]) assert.equal(asWalk[id]!.status, "red", formatGaitMetric(asWalk[id]!));
  const asRun = gaitReview(run(), { mode: "run" });
  assert.equal(asRun.mode, "run");
  const r = byId(asRun);
  for (const id of ["cadence", "stance", "kneeSwing", "pelvisBob", "stepWidth", "midline", "skate"]) assert.equal(r[id]!.status, "ok", formatGaitMetric(r[id]!));
});

test("a walk forced into the run bands is flagged (the mode comes from the plan, not the measurement)", () => {
  const g = byId(gaitReview(walk(), { mode: "run" }));
  for (const id of ["cadence", "stance", "kneeSwing"]) assert.equal(g[id]!.status, "red", formatGaitMetric(g[id]!));
});

/** Arms hung from walk()'s shoulders by forward kinematics: shoulder flexion swinging opposite the legs, elbow bend
 *  (rest + more on the forward swing), abduction from vertical; the trunk leaned forward by `lean` (deg). */
function carriage(samples: GaitSample[], { swing = 18, elbowRest = 16, elbowFore = 9, abduct = 4, lean = 2, hz = 1.0 } = {}): GaitSample[] {
  const r = Math.PI / 180;
  return samples.map(s => {
    const phase = 2 * Math.PI * s.seconds * hz;
    const shoulders = {} as Record<"left" | "right", V3>, elbows = {} as Record<"left" | "right", V3>, wrist = {} as Record<"left" | "right", V3>;
    for (const side of ["left", "right"] as const) {
      const sg = side === "left" ? 1 : -1, base = s.shoulders![side];
      // Trunk lean: the shoulder moves forward over the pelvis.
      const S: V3 = [base[0], s.pelvis[1] + (base[1] - s.pelvis[1]) * Math.cos(lean * r), s.pelvis[2] + (base[1] - s.pelvis[1]) * Math.sin(lean * r)];
      // walk(): the left foot lands at phase 0 and is ahead in its stance, so the left arm is back then.
      const w = side === "left" ? -Math.cos(phase) : Math.cos(phase);
      const flex = swing * r * w, elbow = (elbowRest + elbowFore * w) * r, ab = abduct * r;
      const E: V3 = [S[0] + sg * .3 * Math.sin(ab), S[1] - .3 * Math.cos(ab) * Math.cos(flex), S[2] + .3 * Math.sin(flex)];
      const W: V3 = [E[0] + sg * .26 * Math.sin(ab), E[1] - .26 * Math.cos(ab) * Math.cos(flex + elbow), E[2] + .26 * Math.sin(flex + elbow)];
      shoulders[side] = S; elbows[side] = E; wrist[side] = W;
    }
    return { ...s, shoulders, elbows, wrist };
  });
}

test("posture and arm carriage: a person's carriage is in band; chicken-wing arms and a stooped trunk are not", () => {
  const ids = ["trunkLean", "armAbduction", "shoulderSwing", "elbowFlexion", "elbowSwing", "handToThigh"];
  const good = byId(gaitReview(carriage(walk()), { hipHalfWidth: .17 }));
  for (const id of ids) assert.equal(good[id]!.status, "ok", formatGaitMetric(good[id]!));
  // O9 (c2): arms held out and bent ~75 deg the whole way, a stiff pendulum from the shoulder.
  const wings = byId(gaitReview(carriage(walk(), { abduct: 24, elbowRest: 76, elbowFore: 0, swing: 12 }), { hipHalfWidth: .17 }));
  for (const id of ["armAbduction", "elbowFlexion"]) assert.equal(wings[id]!.status, "red", formatGaitMetric(wings[id]!));
  assert.notEqual(wings.elbowSwing!.status, "ok", formatGaitMetric(wings.elbowSwing!));
  // O8: a trunk pitched forward over the hips (chest out front, seat out behind).
  const stoop = byId(gaitReview(carriage(walk(), { lean: 14 }), { hipHalfWidth: .17 }));
  assert.equal(stoop.trunkLean!.status, "red", formatGaitMetric(stoop.trunkLean!));
  // Without joints the carriage is n/a, not a pass.
  const bare = byId(gaitReview(walk()));
  assert.equal(bare.elbowSwing!.status, "n/a");
});
