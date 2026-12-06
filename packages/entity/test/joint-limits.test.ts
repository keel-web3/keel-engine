// Human limbs by construction (joint-limits.ts): the ROM by recipe, the measurements' signs, the checks that catch the
// owner's cases (an arm through the back to the front, a limb flipping the other way), the anatomical pole that can't
// flip, the solver that keeps the human pose and reports the residual, and the planner that goes round the body.
import { test } from "node:test";
import assert from "node:assert/strict";
import {
  ROM_BANDS, boneLengthFinding, checkBoneLengths, POLE_FIELD, anatomicalPole, bodyCores, carriedPole, clearPoint, inflateCapsules, limitSwivel, reachWeight, checkPose, createLimbMonitor, measureArm, measureLeg, measurePose, planLimbPath, poleSingularity,
  romFor, shoulderMaxElevation, solveLimb, spansOf,
} from "../src/joint-limits.ts";
import type { BodyAxes, PoseIn, V3 } from "../src/joint-limits.ts";

const AX: BodyAxes = { o: [0, 1, 0], left: [1, 0, 0], up: [0, 1, 0], fwd: [0, 0, 1] };
const PELVIS: BodyAxes = { ...AX, o: [0, 0.95, 0] };
const S: V3 = [0.15, 1.4, 0], L: [number, number] = [0.3, 0.25];
const n = (v: readonly number[]): V3 => { const l = Math.hypot(...v); return [v[0]! / l, v[1]! / l, v[2]! / l]; };
const at = (o: V3, d: readonly number[], l: number): V3 => { const u = n(d); return [o[0] + u[0] * l, o[1] + u[1] * l, o[2] + u[2] * l]; };
const dot = (a: V3, b: V3) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
const near = (a: number, b: number, tol: number, what: string) => assert.ok(Math.abs(a - b) <= tol, `${what}: ${a} vs ${b}`);
const body = (left: { e: V3; w: V3 }): PoseIn => ({
  pelvis: PELVIS, torso: AX,
  arms: { left: { shoulder: S, elbow: left.e, wrist: left.w }, right: { shoulder: [-0.15, 1.4, 0], elbow: [-0.17, 1.1, -0.02], wrist: [-0.17, 0.86, 0.04] } },
  legs: { left: { hip: [0.09, 0.95, 0], knee: [0.1, 0.5, 0.01], ankle: [0.1, 0.08, 0] }, right: { hip: [-0.09, 0.95, 0], knee: [-0.1, 0.5, 0.01], ankle: [-0.1, 0.08, 0] } },
  head: { ...AX, o: [0, 1.62, 0.02] },
});

test("ROM: pure, by sex, age band and flexibility", () => {
  assert.deepEqual(romFor({ sex: "female", age: 30 }), romFor({ sex: "female", age: 30 }));
  const m = romFor({ sex: "male" }), f = romFor({ sex: "female" }), old = romFor({ sex: "male", age: 78 }), kid = romFor({ sex: "male", age: 10 }), stiff = romFor({ sex: "male", flexibility: -1 });
  assert.ok(f.knee.flex[0] < m.knee.flex[0], "women hyperextend the knee further");
  assert.ok(f.shoulder.twist[1] > m.shoulder.twist[1]);
  assert.ok(old.hip.flex[1] < m.hip.flex[1] && kid.hip.flex[1] > m.hip.flex[1], "range falls with age");
  assert.ok(stiff.spine.twist < m.spine.twist);
  assert.ok(shoulderMaxElevation(m, 0) >= 165 && shoulderMaxElevation(m, 180) <= 62, "flexion overhead, extension 60");
  near(shoulderMaxElevation(m, -180), shoulderMaxElevation(m, 180), 1e-9, "the cone is cyclic");
});

test("measure: signs of the shoulder, elbow, hip and knee", () => {
  // hanging, the forearm forward: elevation 0, elbow 90, twist 0
  const a = measureArm("left", AX, { shoulder: S, elbow: at(S, [0, -1, 0], 0.3), wrist: at(at(S, [0, -1, 0], 0.3), [0, 0, 1], 0.25) });
  near(a.elevation, 0, 1e-6, "elevation"); near(a.elbow, 90, 1e-6, "elbow"); near(a.twist, 0, 1e-6, "twist");
  // the forearm across the belly: internal rotation +90
  const b = measureArm("left", AX, { shoulder: S, elbow: at(S, [0, -1, 0], 0.3), wrist: at(at(S, [0, -1, 0], 0.3), [-1, 0, 0], 0.25) });
  near(b.twist, 90, 1e-6, "internal +");
  // the right arm mirrored reads the same
  const SR: V3 = [-0.15, 1.4, 0];
  const c = measureArm("right", AX, { shoulder: SR, elbow: at(SR, [0, -1, 0], 0.3), wrist: at(at(SR, [0, -1, 0], 0.3), [1, 0, 0], 0.25) });
  near(c.twist, 90, 1e-6, "mirror");
  // abducted to the side: plane +90, elevation 90
  const d = measureArm("left", AX, { shoulder: S, elbow: at(S, [1, 0, 0], 0.3), wrist: at(S, [1, 0, 0], 0.55) });
  near(d.plane, 90, 1e-6, "plane"); near(d.elevation, 90, 1e-6, "elev");
  // seated: thigh forward (hip flexion 90), shin down (knee 90), no twist
  const l = measureLeg("left", PELVIS, { hip: [0.09, 0.95, 0], knee: [0.09, 0.95, 0.45], ankle: [0.09, 0.5, 0.45] });
  near(l.flex, 90, 1e-6, "hip flex"); near(l.knee, 90, 1e-6, "knee"); near(l.twist, 0, 1e-6, "hip twist");
});

test("check: the arm behind the back past extension, an elbow bent backward, a knee bent forward", () => {
  const rom = romFor({ sex: "male" });
  // the humerus 80 deg behind (extension 60 allowed)
  const E = at(S, [0, -Math.cos(80 * Math.PI / 180), -Math.sin(80 * Math.PI / 180)], 0.3);
  const f1 = checkPose(measurePose(body({ e: E, w: at(E, [0, -1, 0], 0.25) })), rom);
  assert.ok(f1.some((f) => f.joint === "arm.left.shoulder" && f.kind === "cone"), JSON.stringify(f1));
  // the forearm folding back behind a hanging humerus: reverse bend
  const E2 = at(S, [0, -1, 0], 0.3);
  const f2 = checkPose(measurePose(body({ e: E2, w: at(E2, [0, 0, -1], 0.25) })), rom);
  assert.ok(f2.some((f) => f.joint === "arm.left.elbow" && f.kind === "reverse-bend"), JSON.stringify(f2));
  // a natural pose: nothing
  const f3 = checkPose(measurePose(body({ e: E2, w: at(E2, [0, -0.3, 1], 0.25) })), rom);
  assert.deepEqual(f3, []);
  // the shin folding forward of a hanging thigh
  const p = body({ e: E2, w: at(E2, [0, -0.3, 1], 0.25) });
  const legs = { ...p.legs!, left: { hip: [0.09, 0.95, 0] as V3, knee: [0.09, 0.5, 0] as V3, ankle: [0.09, 0.2, 0.3] as V3 } };
  const f4 = checkPose(measurePose({ ...p, legs }), rom);
  assert.ok(f4.some((f) => f.joint === "leg.left.knee" && f.kind === "reverse-bend"), JSON.stringify(f4));
});

test("monitor: an elbow flipping between frames, and a hand swept through the trunk (the owner's cases)", () => {
  const rom = romFor({ sex: "female" });
  // the elbow out to the side, then the next frame out the other way round the same reach
  const W = at(S, [0, -1, 0.3], 0.45);
  const mid = (pole: V3): V3 => { const d = n([W[0] - S[0], W[1] - S[1], W[2] - S[2]]), D = Math.hypot(W[0] - S[0], W[1] - S[1], W[2] - S[2]); const x = (0.09 - 0.0625 + D * D) / (2 * D), h = Math.sqrt(0.09 - x * x); const pp = n([pole[0] - d[0] * dot(pole, d), pole[1] - d[1] * dot(pole, d), pole[2] - d[2] * dot(pole, d)]); return [S[0] + d[0] * x + pp[0] * h, S[1] + d[1] * x + pp[1] * h, S[2] + d[2] * x + pp[2] * h]; };
  const m = createLimbMonitor({ rom, fps: 60 });
  m.push(0, body({ e: mid([1, 0, -0.2]), w: W }));
  const f = m.push(1 / 60, body({ e: mid([-1, 0, -0.2]), w: W }));
  assert.ok(f.some((x) => x.joint === "arm.left.elbow" && x.kind === "pole-flip"), JSON.stringify(f.map((x) => x.kind)));
  // a hand going from behind the back to the front, straight through the chest in one frame
  const m2 = createLimbMonitor({ rom, fps: 60 });
  const Eb: V3 = [0.2, 1.15, -0.1];
  m2.push(0, body({ e: Eb, w: [0.05, 1.15, -0.25] }));
  const g = m2.push(1 / 60, body({ e: Eb, w: [0.05, 1.18, 0.12] }));
  assert.ok(g.some((x) => x.kind === "swept-through-body" || x.kind === "inside-body"), JSON.stringify(g.map((x) => `${x.joint} ${x.kind}`)));
  assert.ok(spansOf(m2.events, 1 / 60).length > 0);
});

test("anatomical pole: continuous over every reachable direction; its one singularity is in the body", () => {
  for (const kind of ["arm", "leg"] as const) {
    let worst = 0;
    const N = 72;
    for (let i = 1; i < N; i++) for (let j = 0; j < 2 * N; j++) {
      const th = (i / N) * Math.PI, ph = (j / N) * Math.PI;
      const d = n([Math.sin(th) * Math.cos(ph), Math.cos(th), Math.sin(th) * Math.sin(ph)]);
      if (poleSingularity(kind, "left", AX, d) < 30) continue;
      const th2 = th + Math.PI / N / 4, d2 = n([Math.sin(th2) * Math.cos(ph), Math.cos(th2), Math.sin(th2) * Math.sin(ph)]);
      const a = anatomicalPole(kind, "left", AX, d), b = anatomicalPole(kind, "left", AX, d2);
      worst = Math.max(worst, Math.acos(Math.max(-1, Math.min(1, dot(a, b)))) * 180 / Math.PI);
      assert.ok(Math.abs(dot(a, d)) < 1e-6, "the pole is off the reach");
    }
    // (a 0.6 deg step in reach turns the pole a few degrees at most, 30 deg or more from the singular direction)
    assert.ok(worst < 6, `${kind}: ${worst} deg`);
  }
  // the singular direction is medial (into the body) for the arm, upward for the leg
  assert.ok(POLE_FIELD.arm.a0[0] > 0.25 && POLE_FIELD.leg.a0[1] < -0.8);
  // at the hanging reach the elbow points back, at the wheel down; the knee forward
  assert.ok(anatomicalPole("arm", "left", AX, [0, -1, 0])[2] < -0.9);
  assert.ok(anatomicalPole("arm", "left", AX, n([-0.15, -0.35, 1]))[1] < -0.8);
  assert.ok(anatomicalPole("leg", "right", PELVIS, [0, -1, 0])[2] > 0.95);
});

test("solveLimb: no flip round the body, bones kept, the residual reported for an unreachable target", () => {
  const rom = romFor({ sex: "female" });
  let prev: number | undefined, prevN: V3 | undefined;
  for (let i = 0; i <= 120; i++) {
    const a = (i / 120) * Math.PI * 1.2;
    const s = solveLimb({ kind: "arm", side: "left", root: S, target: [0.15 - 0.22 * Math.sin(a), 0.95, 0.2 * Math.cos(a)], lengths: L, axes: AX, rom, ...(prev !== undefined ? { prevSwivel: prev } : {}) });
    prev = s.swivel;
    near(Math.hypot(s.mid[0] - S[0], s.mid[1] - S[1], s.mid[2] - S[2]), 0.3, 1e-9, "humerus");
    near(Math.hypot(s.end[0] - s.mid[0], s.end[1] - s.mid[1], s.end[2] - s.mid[2]), 0.25, 1e-9, "forearm");
    const u: V3 = [s.mid[0] - S[0], s.mid[1] - S[1], s.mid[2] - S[2]], w: V3 = [s.end[0] - s.mid[0], s.end[1] - s.mid[1], s.end[2] - s.mid[2]];
    const nn: V3 = [u[1] * w[2] - u[2] * w[1], u[2] * w[0] - u[0] * w[2], u[0] * w[1] - u[1] * w[0]];
    if (prevN) assert.ok(dot(nn, prevN) > 0, `flip at ${i}`);
    prevN = nn;
  }
  // too far: the arm stays human (no stretch), the clavicle helps up to 3 cm, the rest is the residual
  const far = solveLimb({ kind: "arm", side: "left", root: S, target: [0.9, 1.4, 0], lengths: L, axes: AX, rom, assist: 0.03 });
  near(Math.hypot(far.rootShift[0], far.rootShift[1], far.rootShift[2]), 0.03, 1e-9, "assist");
  assert.ok(!far.reached && Math.hypot(...far.residual) > 0.1);
  assert.ok(far.flex >= 0 && !far.findings.some((f) => f.severity === "red" && f.kind !== "cone"));
  // behind the back past the cone: held at the cone, the residual says how far
  const behind = solveLimb({ kind: "arm", side: "left", root: S, target: at(S, [0, 0.2, -1], 0.5), lengths: L, axes: AX, rom });
  assert.ok(!behind.findings.some((f) => f.severity === "red" && f.joint.endsWith("shoulder") && f.kind === "cone"), JSON.stringify(behind.findings));
  assert.ok(Math.hypot(...behind.residual) > 0.05);
  // deterministic
  assert.deepEqual(solveLimb({ kind: "leg", side: "right", root: [-0.09, 0.95, 0], target: [-0.1, 0.1, 0.3], lengths: [0.44, 0.42], axes: PELVIS, rom }), solveLimb({ kind: "leg", side: "right", root: [-0.09, 0.95, 0], target: [-0.1, 0.1, 0.3], lengths: [0.44, 0.42], axes: PELVIS, rom }));
});

test("planLimbPath: front pocket to back pocket goes round the hip, never through it; ends exact; min-jerk", () => {
  const rom = romFor({ sex: "female" });
  const cores = bodyCores(body({ e: [0.17, 1.1, 0], w: [0.17, 0.85, 0] })).filter((c) => !c.name.startsWith("thigh"));
  const from: V3 = [0.1, 0.95, 0.12], to: V3 = [0.08, 0.92, -0.13];
  const p = planLimbPath({ kind: "arm", side: "left", root: S, lengths: L, axes: AX, rom, from, to, obstacles: cores });
  assert.ok(p.clear, `clearance ${p.clearance}`);
  assert.deepEqual(p.at(0), [...from]); assert.deepEqual(p.at(1), [...to]);
  // the straight line would pass through the pelvis core; the planned one never comes within it
  for (let u = 0; u <= 1; u += 1 / 64) { const q = p.at(u); for (const c of cores) { const ab = [c.b[0] - c.a[0], c.b[1] - c.a[1], c.b[2] - c.a[2]] as V3, t = Math.max(0, Math.min(1, dot([q[0] - c.a[0], q[1] - c.a[1], q[2] - c.a[2]], ab) / dot(ab, ab))); assert.ok(Math.hypot(q[0] - c.a[0] - ab[0] * t, q[1] - c.a[1] - ab[1] * t, q[2] - c.a[2] - ab[2] * t) > c.r, `${c.name} at ${u}`); } }
  // eases: the first and last steps are short
  const step = (u: number) => Math.hypot(...p.at(u + 0.01).map((x, k) => x - p.at(u)[k]!));
  assert.ok(step(0) < step(0.45) / 5 && step(0.99) < step(0.45) / 5);
});

test("carriedPole: the author's pole at rest, continuous where the fixed pole flips", () => {
  // (the standing rig's left arm: rest hand at the hip, a fixed pole down and a little back; the grip sweeps the hand
  // up across the chest and out past the pole's line, where a fixed pole turns the bend plane over)
  const rest = n([0.06, -1, 0.2]), authored: V3 = n([0.32, -0.95, -0.15]);
  const p0 = carriedPole("arm", "left", AX, rest, authored, rest);
  const a0 = n(authored.map((x, k) => x - rest[k]! * dot(authored, rest)));
  near(dot(p0, a0), 1, 1e-9, "at rest the authored pole");
  let prev: V3 | undefined, prevFixed: V3 | undefined, fixedFlip = 0;
  for (let k = 0; k <= 400; k++) {
    const u = k / 400, d = n([0.35 - 0.6 * u, -1 + 1.25 * u, 0.25 + 0.5 * Math.sin(u * Math.PI)]);
    const q = carriedPole("arm", "left", AX, rest, authored, d);
    near(dot(q, d), 0, 1e-9, "perpendicular to the reach");
    const fixed = n(authored.map((x, i) => x - d[i]! * dot(authored, d)));
    if (prev) assert.ok(dot(prev, q) > Math.cos(6 * Math.PI / 180), `carried pole jumped at ${u}`);
    if (prevFixed && dot(prevFixed, fixed) < 0) fixedFlip++;
    prev = q; prevFixed = fixed;
  }
  void fixedFlip;
});

test("reachWeight: a hand holds in front and at the side, lets go of a grip behind the shoulder in the body", () => {
  for (const d of [[0, -1, 0.2], [0.2, -0.3, 1], [1, 0, 0], [0.3, -0.8, -0.5], [-0.4, -0.6, 0.7]]) near(reachWeight("arm", "left", AX, n(d)), 1, 1e-9, `holds ${d}`);
  const inside = POLE_FIELD.arm.a0.map((x) => -x) as unknown as V3;
  near(reachWeight("arm", "left", AX, inside), 0, 1e-9, "the singular direction");
  // (the egress case: the wheel rim behind and medial at shoulder height, outward [-0.32, 0.07, -0.95])
  assert.ok(reachWeight("arm", "left", AX, n([-0.32, 0.07, -0.95])) < 0.05);
  // smooth: no jump on a fine sweep from inside to the front (smoothstep over 40 deg)
  let prev = 0;
  const f: V3 = [0, -0.2, 1], pf = dot(f, inside), perp = n([f[0] - inside[0] * pf, f[1] - inside[1] * pf, f[2] - inside[2] * pf]);
  for (let k = 0; k <= 180; k++) { const a = k * Math.PI / 180, d = n(inside.map((x, i) => x * Math.cos(a) + perp[i]! * Math.sin(a))); const w = reachWeight("arm", "left", AX, d); assert.ok(Math.abs(w - prev) < 0.04, `step at ${k}`); prev = w; }
});

test("limitSwivel: a rig's pole passes near the anatomical side, eases back past 60 deg, continuous through the reverse", () => {
  // (the stand-in's knee: a forward step whose projected forward pole points back down the leg)
  const reach = n([0.1, -0.9, 0.45]), f = anatomicalPole("leg", "left", AX, reach);
  const pp = (deg: number) => { const r = deg * Math.PI / 180, c = Math.cos(r), s = Math.sin(r), k = reach; const x = [k[1] * f[2] - k[2] * f[1], k[2] * f[0] - k[0] * f[2], k[0] * f[1] - k[1] * f[0]]; return n(f.map((v, i) => v * c + x[i]! * s)); };
  const sw = (p: V3) => { const x = [reach[1] * f[2] - reach[2] * f[1], reach[2] * f[0] - reach[0] * f[2], reach[0] * f[1] - reach[1] * f[0]] as V3; return Math.atan2(dot(p, x), dot(p, f)) * 180 / Math.PI; };
  near(sw(limitSwivel("leg", "left", AX, reach, pp(40))), 40, 1e-6, "kept within 60");
  near(sw(limitSwivel("leg", "left", AX, reach, pp(-55))), -55, 1e-6, "kept within 60");
  assert.ok(Math.abs(sw(limitSwivel("leg", "left", AX, reach, pp(170)))) < 6, "a reversed knee pole comes back to the anatomical side");
  let prev = sw(limitSwivel("leg", "left", AX, reach, pp(-180)));
  for (let k = -179; k <= 180; k++) { const q = sw(limitSwivel("leg", "left", AX, reach, pp(k))); assert.ok(Math.abs(q - prev) < 1.2, `jump at ${k}`); prev = q; }
});

test("clearPoint: a hand on the hip rests on the skin capsule, not through the waist", () => {
  const cores = inflateCapsules(bodyCores(body({ e: at(S, [0.2, -1, -0.1], L[0]), w: at(at(S, [0.2, -1, -0.1], L[0]), [0, -0.3, 1], L[1]) })), 0.05);
  const pelvis = cores.find((c) => c.name.startsWith("pelvis"))!;
  const inside: V3 = [pelvis.a[0], pelvis.a[1], pelvis.a[2] + 0.01];
  const r = clearPoint(inside, cores, 0.012);
  for (const c of cores) { const ab = [c.b[0] - c.a[0], c.b[1] - c.a[1], c.b[2] - c.a[2]] as V3, q = r.point, t = Math.max(0, Math.min(1, dot([q[0] - c.a[0], q[1] - c.a[1], q[2] - c.a[2]], ab) / (dot(ab, ab) || 1))); assert.ok(Math.hypot(q[0] - c.a[0] - ab[0] * t, q[1] - c.a[1] - ab[1] * t, q[2] - c.a[2] - ab[2] * t) >= c.r + 0.012 - 1e-6, c.name); }
  const out: V3 = [2, 2, 2]; assert.deepEqual(clearPoint(out, cores).point, [2, 2, 2]);
});

test("planLimbPath endsTouch: a hand that ends on the hip isn't routed round it as if blocked", () => {
  const pose = body({ e: at(S, [0.2, -1, -0.1], L[0]), w: at(at(S, [0.2, -1, -0.1], L[0]), [0, -0.3, 1], L[1]) });
  const skin = inflateCapsules(bodyCores(pose).filter((c) => c.name !== "head"), 0.05);
  const rom = romFor({ sex: "female" });
  const from = at(S, [0.25, -1, 0.35], 0.5);
  // on the side of the hip, 2 cm inside the skin-level pelvis capsule (a hand resting on it)
  const pc = skin.find((c) => c.name.startsWith("pelvis"))!, end = pc.a[0] > pc.b[0] ? pc.a : pc.b;
  const hip: V3 = [end[0] + pc.r - 0.02, end[1], end[2]];
  const strict = planLimbPath({ kind: "arm", side: "left", root: S, lengths: L, axes: AX, rom, from, to: hip, obstacles: skin, clearance: 0.01 });
  const touch = planLimbPath({ kind: "arm", side: "left", root: S, lengths: L, axes: AX, rom, from, to: hip, obstacles: skin, clearance: 0.01, endsTouch: 0.25 });
  assert.ok(touch.clearance > strict.clearance, `${touch.clearance} vs ${strict.clearance}`);
  assert.ok(touch.keys.length <= strict.keys.length, "no extra via for a contact end");
  near(Math.hypot(...touch.at(1).map((x, k) => x - hip[k]!)), 0, 0.02, "ends at the hip");
});

test("bone lengths: held to the record within 0.5 mm absolute (a 6 mm stretch is red; the fraction rule let it through)", () => {
  assert.equal(boneLengthFinding("leg.left.thigh", 0.4204, 0.42), undefined);
  const f = boneLengthFinding("leg.left.thigh", 0.426, 0.42)!;
  assert.ok(f && f.kind === "stretch" && f.severity === "red" && Math.abs(f.value - 6) < 1e-6, JSON.stringify(f));
  const hip: V3 = [0.09, 0.9, 0], knee: V3 = [0.09, 0.9 - 0.426, 0], ankle: V3 = [0.09, 0.9 - 0.426 - 0.4, 0];
  const pose: PoseIn = { pelvis: AX, legs: { left: { hip, knee, ankle } } };
  const rec = { "leg.left.thigh": 0.42, "leg.left.shin": 0.4 };
  assert.deepEqual(checkBoneLengths(pose, rec).map((x) => x.joint), ["leg.left.thigh"]);
  const mon = createLimbMonitor({ rom: romFor({}), fps: 60, boneLengths: rec });
  assert.ok(mon.push(0, pose).some((e) => e.kind === "stretch" && e.joint === "leg.left.thigh"));
});

test("ROM bands: forearm rotation from the CDC table (mean verified, SD derived), amber past mean + 1 SD, red past the clamp", () => {
  const male = ROM_BANDS.find((b) => b.key === "elbow.pron" && b.side === "hi" && b.sex === "male")!;
  assert.equal(male.mean, 76.9); assert.equal(male.status.mean, "verified"); assert.equal(male.status.sd, "derived");
  assert.ok(male.url.startsWith("https://"));
  const rom = romFor({ sex: "male" });
  near(rom.elbow.pron[1], male.clamp, 1e-9, "hard pronation = the clamp");
  assert.ok(male.mean + male.sd > 82.6 && male.clamp > 85, `${male.mean + male.sd} ${male.clamp}`);
  for (const b of ROM_BANDS) assert.ok(b.source && b.url && b.sd > 0 && b.clamp > b.mean, b.key);
});
