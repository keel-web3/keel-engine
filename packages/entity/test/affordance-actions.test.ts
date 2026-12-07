// One `grip` for any object socket: a test rod, a thick handle, a turning wheel. The residual says when an object needs
// an override and which one; with it set, the same check passes.
import { test } from "node:test";
import assert from "node:assert/strict";
import { ACTIONS, actionResidual, actionTarget, alignActionFrames, fitEdgeGrip, gripEdgeOnPart, gripWristFrame, layer, socketFrame, socketOnPart, trigger, type ActionFrame, type ActionOverride, type ActionSocket, type GripEdge, type V3 } from "../src/affordance-actions.ts";
import { parseContactRule } from "../src/contact-layers.ts";
import { solveTwoBone } from "../src/rig.ts";

// A toy right arm and hand: shoulder, 0.30 + 0.27 m bones; the curled fingers' pads sit `wrap(curl)` from the bar's axis
// (9 cm fingers: about 9 cm of pad travel per radian of curl).
const SHOULDER: V3 = [0.2, 1.4, 0];
const wrap = (curl: number) => .0172 - .09 * (curl - ACTIONS.grip!.curl);
function pose(target: ActionFrame, socket: ActionSocket, curl: number) {
  const arm = solveTwoBone(SHOULDER, target.p, .30, .27, [0, -1, 0]);
  const palm = { ...target, p: arm.end as unknown as V3 };   // (the wrist turns the palm onto the frame; the reach may fall short)
  const R = socket.extent![1];
  const centre = (p: V3): V3 => [p[0] - target.y[0] * (R + ACTIONS.grip!.standoff), p[1] - target.y[1] * (R + ACTIONS.grip!.standoff), p[2] - target.y[2] * (R + ACTIONS.grip!.standoff)];
  const c = centre(palm.p);
  const tips = [-1.2, -1.8, -2.4, -3.0].map(a => {
    const v: V3 = [Math.cos(a) * target.y[0] + Math.sin(a) * target.z[0], Math.cos(a) * target.y[1] + Math.sin(a) * target.z[1], Math.cos(a) * target.y[2] + Math.sin(a) * target.z[2]];
    return [c[0] + v[0] * wrap(curl), c[1] + v[1] * wrap(curl), c[2] + v[2] * wrap(curl)] as V3;
  });
  return { palm, tips };
}
/** Signed distance to a bar (capsule) socket. */
const barSurface = (s: ActionSocket) => (p: V3) => {
  const d: V3 = [p[0] - s.pos[0], p[1] - s.pos[1], p[2] - s.pos[2]];
  const along = d[0] * s.axis[0] + d[1] * s.axis[1] + d[2] * s.axis[2];
  return Math.hypot(d[0] - along * s.axis[0], d[1] - along * s.axis[1], d[2] - along * s.axis[2]) - s.extent![1];
};
function grip(socket: ActionSocket, override: ActionOverride = {}) {
  const play = trigger("grip", { side: "right", socket, override });
  const s = play.at(.5);                       // held
  const { palm, tips } = pose(s.frame, socket, s.curl);
  return actionResidual("grip", socket, override, { palm, tips }, barSurface(socket));
}

const ROD: ActionSocket = { name: "fixture.rod grip", kind: "grab", pos: [.15, 1.05, .45], normal: [0, .2, -1], axis: [1, 0, 0], extent: [.12, .015] };
const HANDLE: ActionSocket = { ...ROD, name: "fixture.handle grip", extent: [.06, .024] };

test("grip on a test rod: default OK", () => {
  const r = grip(ROD);
  console.log(r.line);
  assert.ok(r.ok, r.line);
  assert.match(r.line, /^default OK/);
});

test("grip on a thick handle: NEEDS OVERRIDE (fingers in it), suggested curl applied -> override OK", () => {
  const before = grip(HANDLE);
  console.log(before.line);
  assert.ok(!before.ok);
  assert.match(before.line, /^NEEDS OVERRIDE fixture\.handle grip grip: fingers \d+ mm into .*curl -/);
  const after = grip(HANDLE, layer({}, before.suggest));
  console.log(after.line);
  assert.ok(after.ok, after.line);
  assert.match(after.line, /^override OK/);
});

test("grip out of reach: NEEDS POSITION (move the body), not an object override", () => {
  const far: ActionSocket = { ...ROD, name: "fixture.far-rod grip", pos: [.15, 1.0, .75] };
  const r = grip(far);
  console.log(r.line);
  assert.ok(!r.ok);
  assert.match(r.line, /^NEEDS POSITION fixture\.far-rod grip grip: out of reach: hand \d+\.\d cm short; move the body \[/);
  assert.equal(r.suggest.offset, undefined);
});

test("a declared frame that is off the real grip: NEEDS OVERRIDE offset, which closes it", () => {
  // the object's declaration puts grip 3 cm along the bar from where the hand actually holds it
  const declared: ActionSocket = { ...ROD, name: "fixture.rod-misdeclared grip", pos: [.18, 1.05, .45] };
  const target = actionTarget("grip", ROD);
  const { palm, tips } = pose(target, ROD, ACTIONS.grip!.curl);
  const before = actionResidual("grip", declared, {}, { palm, tips }, barSurface(ROD));
  console.log(before.line);
  assert.match(before.line, /^NEEDS OVERRIDE .*3\.0 cm off frame; suggest offset \[-0\.030/);
  const after = actionResidual("grip", declared, layer(before.suggest), { palm, tips }, barSurface(ROD));
  assert.ok(after.ok, after.line);
});

test("a wheel's grip sockets turn with the steer; the hand stays within tolerance of them", () => {
  // the wheel: centre ahead of the chest, rim radius .18, tube .017, normal toward the dash (+z); grip.right at 2 o'clock
  const R = .18, local: ActionSocket = { name: "test.wheel grip.right", kind: "grab", pos: [R * Math.sin(1.05), R * Math.cos(1.05), 0],
    normal: [Math.sin(1.05), Math.cos(1.05), -.6], axis: [-Math.cos(1.05), Math.sin(1.05), 0], extent: [.05, .017] };
  const wheelAt = (steer: number) => {
    const c = Math.cos(-steer), s = Math.sin(-steer);   // + steer turns the rim top to the right (-z axis spin seen from the seat)
    return [c, s, 0, 0, -s, c, 0, 0, 0, 0, 1, 0, .2, 1.05, .32, 1];
  };
  let last: V3 | undefined;
  for (const steer of [-.6, -.3, 0, .3, .6]) {
    const socket = socketOnPart(local, wheelAt(steer));
    const target = actionTarget("grip", socket);
    if (last) assert.ok(Math.hypot(target.p[0] - last[0], target.p[1] - last[1], target.p[2] - last[2]) > .05, "the grip frame moves with the wheel");
    last = target.p;
    const r = grip(socket);
    assert.ok(r.ok, `steer ${steer}: ${r.line}`);
    assert.ok(r.frameOff < ACTIONS.grip!.tolerance.frame);
  }
});

test("an override layers over the type's: offsets add, the rest replace", () => {
  const o = layer({ offset: [0, .01, 0], curl: .1, note: "type" }, { offset: [.002, 0, 0], roll: .2, note: "seed 7" });
  assert.deepEqual(o.offset, [.002, .01, 0]);
  assert.equal(o.curl, .1); assert.equal(o.roll, .2); assert.equal(o.note, "seed 7");
});

test("every action's contact rules parse for the gate, filled in per body part and object", () => {
  for (const name of Object.keys(ACTIONS)) {
    const socket: ActionSocket = { ...ROD, kind: ACTIONS[name]!.accepts[0]! };
    const play = trigger(name, { socket, partName: "driver.hand.R", objectName: "car.wheel" });
    for (const rule of play.rules) assert.doesNotThrow(() => parseContactRule(rule), rule);
  }
  assert.throws(() => trigger("grip", { socket: { ...ROD, kind: "seat" } }), /grip takes sockets of kind grab/);
});

// PANELS: press / type on a socket of kind "panel" (a terminal's screen, a kiosk, a wall keypad).
const SCREEN: ActionSocket = { name: "terminal.screen panel", kind: "panel", pos: [0, 1.25, 0], normal: [0, .2, 1], axis: [1, 0, 0], extent: [.5, .3] };
const vlen = (a: V3, b: V3) => Math.hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]);

test("press: the fingertip reaches the glass (standoff), taps once inside the hold, lets go", () => {
  const play = trigger("press", { side: "right", socket: SCREEN });
  const target = actionTarget("press", SCREEN);
  assert.ok(Math.abs(vlen(target.p, SCREEN.pos) - ACTIONS.press!.standoff) < 1e-9);
  assert.equal(play.at(0).phase, "reach");
  assert.equal(play.at(0).weight, 0);
  const dur = ACTIONS.press!.timing.duration, { contact, release } = ACTIONS.press!.timing;
  const mid = play.at(dur * (contact + release) / 2);
  assert.equal(mid.phase, "hold");
  assert.ok(mid.tap! > .99, `deepest tap ${mid.tap}`);
  // the tap dips along -normal by `travel`, no more
  assert.ok(Math.abs(vlen(mid.frame.p, target.p) - ACTIONS.press!.travel!) < 1e-4);
  assert.ok(play.at(dur * contact + 1e-3).tap! < .05, "the tap starts from rest");
  assert.equal(play.at(dur * 2).phase, "done");
  assert.equal(play.at(dur * 2).weight, 0, "released: the hand is let go");
});

test("type with both hands: two frames a spread apart, alternating taps at the cadence, never both at depth", () => {
  const play = trigger("type", { side: "both", socket: SCREEN });
  const { contact, release, duration } = ACTIONS.type!.timing;
  let L = 0, R = 0, both = 0, taps = 0, last = 0;
  for (let t = duration * contact + .01; t < duration * release; t += 1 / 120) {
    const s = play.at(t);
    assert.ok(s.hands, "both hands present");
    assert.ok(Math.abs(vlen(s.hands.left.frame.p, s.hands.right.frame.p) - ACTIONS.type!.spread!) < ACTIONS.type!.travel! * 2 + 1e-6);
    L = Math.max(L, s.hands.left.tap); R = Math.max(R, s.hands.right.tap);
    if (s.hands.left.tap > .5 && s.hands.right.tap > .5) both++;
    if (s.hands.left.tap > .9 && last <= .9) taps++;
    last = s.hands.left.tap;
  }
  assert.ok(L > .99 && R > .99, "each hand taps");
  assert.equal(both, 0, "the hands alternate");
  // 5.5 taps/s over (.9 - .3) * 2.4 s = 1.44 s: about eight taps per hand
  assert.ok(taps >= 7 && taps <= 9, `${taps} taps by the left hand`);
  // the hands sit either side of the panel's centre, along its axis
  const mid = play.at(duration * contact + .01).hands!;
  assert.ok(mid.left.frame.p[0] < SCREEN.pos[0] && mid.right.frame.p[0] > SCREEN.pos[0]);
});

test("panel actions take panel sockets only; the residual says a palm 5 cm off the glass is out of tolerance", () => {
  assert.throws(() => trigger("press", { socket: { ...ROD } }), /press takes sockets of kind panel\/anchor/);
  assert.throws(() => trigger("type", { socket: { ...SCREEN, kind: "anchor" } }), /type takes sockets of kind panel/);
  const target = actionTarget("press", SCREEN);
  const good = actionResidual("press", SCREEN, {}, { palm: { ...target, p: [target.p[0] + .004, target.p[1], target.p[2]] }, tipDistances: [.002] });
  assert.ok(good.ok, good.line);
  const bad = actionResidual("press", SCREEN, {}, { palm: { ...target, p: [target.p[0] + .05, target.p[1], target.p[2]] }, tipDistances: [.05] });
  assert.ok(!bad.ok);
  assert.match(bad.line, /^NEEDS (POSITION|OVERRIDE) terminal\.screen panel press/);
});

// A flat handheld edge uses the same grip as a handle. The hand probe owns
// clearance, reach and digit contact. A named socket remains available when
// the generic edge is inaccessible.
const HANDSET_EDGE: GripEdge = { name: "handset.side", start: [-.06, 0, 0], end: [.06, 0, 0], normal: [0, 1, .2] };

test("an edge keeps the full hand on it and selects the nearest passing sample deterministically", () => {
  const fit = () => fitEdgeGrip([HANDSET_EDGE], .04, (target) => ({
    palm: target, tipDistances: target.p[0] < -.005 ? [.002, -.001] : [.024, 0],
  }));
  const result = fit();
  assert.deepEqual(result, fit());
  assert.equal(result.grip?.source, "edge");
  assert.equal(result.attempts.length, 2);
  assert.ok(Math.abs(result.grip!.socket.pos[0] + .01) < 1e-8);
  assert.ok(result.grip!.socket.extent![0] >= .04);
  assert.deepEqual(fitEdgeGrip([HANDSET_EDGE], .07, () => assert.fail("hand exceeds edge")).attempts, []);
});

test("a named grip is a fallback with the same posed-contact requirements", () => {
  const authored = [{ socket: { ...ROD, name: "handset.custom" }, override: { roll: .2 } }];
  const result = fitEdgeGrip([HANDSET_EDGE], .04, (target, { socket }) => ({
    palm: target, tipDistances: socket.name === "handset.custom" ? [0, .002] : [-.012, 0],
  }), authored);
  assert.equal(result.grip?.source, "authored");
  assert.equal(result.attempts.length, 6);
  assert.deepEqual(result.attempts.map(attempt => attempt.accepted), [false, false, false, false, false, true]);
  assert.equal(result.grip?.socket.name, "handset.custom");
  assert.equal(fitEdgeGrip([HANDSET_EDGE], .04, palm => ({ palm, tipDistances: [] }), authored).grip, undefined);
  assert.equal(fitEdgeGrip([HANDSET_EDGE], .04, palm => ({ palm, tipDistances: [NaN] }), authored).grip, undefined);
  const backwards = fitEdgeGrip([HANDSET_EDGE], .04, palm => ({
    palm: { ...palm, x: [-1, 0, 0], z: [0, 0, -1] }, tipDistances: [0],
  }));
  assert.equal(backwards.grip, undefined);
  assert.ok(backwards.attempts.every(attempt => !attempt.accepted && attempt.axisOff! > 3));
  assert.throws(() => fitEdgeGrip([{ ...HANDSET_EDGE, normal: [1, 0, 0] }], .04, () => undefined), RangeError);
});

test("a held object's authored socket follows position and all three axes as the hand turns", () => {
  const local = socketFrame({ ...ROD, pos: [.012, -.035, .008], axis: [0, 0, 1], normal: [1, 0, 0] });
  for (const turn of [-.65, 0, .95]) {
    const hand = socketFrame(socketOnPart(ROD, [Math.cos(turn), 0, -Math.sin(turn), 0, 0, 1, 0, 0,
      Math.sin(turn), 0, Math.cos(turn), 0, 1, .2, -2, 1]));
    const object = alignActionFrames(local, hand);
    const matrix = [...object.x, 0, ...object.y, 0, ...object.z, 0, ...object.p, 1];
    const actual = socketFrame(socketOnPart({ ...ROD, pos: local.p, axis: local.x, normal: local.y }, matrix));
    for (const key of ["p", "x", "y", "z"] as const) {
      assert.ok(Math.hypot(...actual[key].map((n, i) => n - hand[key][i]!)) < 1e-8, key);
    }
  }
});

test("one edge contract supports moving handles at different measured radii", () => {
  for (const [radius, steer] of [[.015, -.2], [.024, .2]] as const) {
    const edge: GripEdge = { name: "handle", start: [-.075, 0, 0], end: [.075, 0, 0], normal: [0, .2, -1], radius };
    const c = Math.cos(steer), s = Math.sin(steer);
    const world = gripEdgeOnPart(edge, [c, s, 0, 0, -s, c, 0, 0, 0, 0, 1, 0, .2, 1.05, .32, 1]);
    const result = fitEdgeGrip([world], .04, (target, { socket }) => {
      const { palm, tips } = pose(target, socket, ACTIONS.grip!.curl + (.0172 - radius) / .09);
      return { palm, tipDistances: tips.map(barSurface(socket)) };
    });
    assert.equal(result.grip?.source, "edge");
    assert.deepEqual(result.grip?.socket.pos, [.2, 1.05, .32]);
    assert.equal(result.grip?.socket.extent?.[1], radius);
    assert.ok(Math.abs(result.grip!.socket.axis[1] - s) < 1e-8);
  }
});

test("one socket supports across-rim and diagonal holds with different wrist fits", () => {
  const edge: GripEdge = { name: "rigid handle", start: [-.08, 0, 0], end: [.08, 0, 0], normal: [0, 1, 0], radius: .015 };
  const across = fitEdgeGrip([{ ...edge, pattern: { palmForward: [0, 0, -1], standoff: .0128 } }], .04, (palm) => {
    assert.deepEqual(palm.x, [0, 0, -1]);
    assert.deepEqual(palm.y, [0, 1, 0]);
    assert.equal(palm.p[1], .0278);
    const wrist = gripWristFrame(palm, [.072, 0, 0]);
    assert.deepEqual(wrist.p, [0, .0278, .072]);
    return { palm, tipDistances: [.001, .002, -.001] };
  });
  assert.equal(across.grip?.accepted, true);
  const connection = across.grip!;
  const diagonal = actionTarget("grip", connection.socket, { gripPattern: { palmForward: [1, 0, -1] } });
  assert.ok(diagonal.x[0] > .7 && diagonal.x[2] < -.7);
  assert.throws(() => actionTarget("grip", connection.socket, { gripPattern: { palmForward: [0, 1, 0] } }), /Invalid palm direction/);
});
