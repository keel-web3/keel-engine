// The named body presets on synthetic fixtures: break each one, it fails with the right part, tick and depth; restore
// it, it passes. Same grid detector and log as every other contact layer.
import assert from "node:assert/strict";
import test from "node:test";
import { contactPresetRules, presetOf, seatFromTriangles, selfContactBounds, selfContactObjects, type ContactPresetName } from "../src/body-contact.ts";
import { boundDistance, createContactLayers, createContactLog, formatContactHit, planeBound, type ContactBound, type V3 } from "../src/contact-layers.ts";

/* ---------------------------------------------------------------- fixtures */

/** Closed box as 12 triangles. */
function box(lo: V3, hi: V3): number[] {
  const c = (i: number): V3 => [i & 1 ? hi[0] : lo[0], i & 2 ? hi[1] : lo[1], i & 4 ? hi[2] : lo[2]];
  const quads = [[0, 1, 3, 2], [4, 6, 7, 5], [0, 4, 5, 1], [2, 3, 7, 6], [0, 2, 6, 4], [1, 5, 7, 3]];
  return quads.flatMap(([a, b, d, e]) => [...c(a!), ...c(b!), ...c(d!), ...c(a!), ...c(d!), ...c(e!)]);
}
/** Capped cylinder skin from a to b: vertices (dense rings, 1 cm apart) and triangles. */
function limb(a: V3, b: V3, r: number, seg = 20) {
  const ab: V3 = [b[0] - a[0], b[1] - a[1], b[2] - a[2]], len = Math.hypot(...ab), d: V3 = [ab[0] / len, ab[1] / len, ab[2] / len];
  const t0: V3 = Math.abs(d[1]) < .9 ? [0, 1, 0] : [1, 0, 0];
  const u = norm(cross(d, t0)), v = cross(d, u);
  const rings = Math.max(2, Math.ceil(len / .01) + 1), verts: number[] = [];
  for (let i = 0; i < rings; i++) for (let k = 0; k < seg; k++) {
    const t = i / (rings - 1), th = 2 * Math.PI * k / seg;
    for (let q = 0; q < 3; q++) verts.push(a[q]! + ab[q]! * t + r * (Math.cos(th) * u[q]! + Math.sin(th) * v[q]!));
  }
  const tris: number[] = [], at = (i: number, k: number) => verts.slice((i * seg + (k % seg)) * 3, (i * seg + (k % seg)) * 3 + 3);
  for (let i = 0; i + 1 < rings; i++) for (let k = 0; k < seg; k++) tris.push(...at(i, k), ...at(i + 1, k), ...at(i + 1, k + 1), ...at(i, k), ...at(i + 1, k + 1), ...at(i, k + 1));
  return { verts, tris };
}
function cross(a: V3, b: V3): V3 { return [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]; }
function norm(a: V3): V3 { const l = Math.hypot(...a); return [a[0] / l, a[1] / l, a[2] / l]; }

/** A bucket seat in cabin space facing +Z: cushion, two bolsters, back and headrest. */
const SEAT = { seatX: 0, cushionZ: 0 };
const seatTris = [
  ...box([-.20, .25, -.30], [.20, .40, .25]),          // cushion, top .40
  ...box([-.27, .25, -.30], [-.20, .45, .25]),         // right bolster, top .45
  ...box([.20, .25, -.30], [.27, .45, .25]),           // left bolster
  ...box([-.25, .46, -.45], [.25, 1.15, -.30]),        // back, front face z -.30
  ...box([-.12, 1.15, -.42], [.12, 1.40, -.30]),       // headrest
];
const seat = seatFromTriangles(seatTris, SEAT);

/** A seated driver: pelvis on the cushion, thighs forward over it, torso against the back, head in front of the headrest. */
function driver(o: { headZ?: number; elbow?: V3; leftKnee?: V3; drop?: number } = {}) {
  const drop = o.drop ?? 0;
  const hip = { left: [.09, .50 - drop, -.18] as V3, right: [-.09, .50 - drop, -.18] as V3 };
  const knee = { left: o.leftKnee ?? [.10, .50 - drop, .33] as V3, right: [-.10, .50 - drop, .33] as V3 };
  const ankle = { left: [knee.left[0], .10, knee.left[2] + .10] as V3, right: [-.10, .10, .43] as V3 };
  const torso = limb([0, .55 - drop, -.20], [0, 1.05, -.20], .095);
  const head = limb([0, 1.15, o.headZ ?? -.20], [0, 1.30, o.headZ ?? -.20], .085);
  const neck = limb([0, 1.05, -.20], [0, 1.15, -.20], .045);
  const shoulder = { left: [.17, 1.02, -.20] as V3, right: [-.17, 1.02, -.20] as V3 };
  const upper = limb(shoulder.left, o.elbow ?? [.18, .76, -.14], .035), fore = limb(o.elbow ?? [.18, .76, -.14], [.17, .62, .05], .03);
  const legs = { left: [limb(hip.left, knee.left, .07), limb(knee.left, ankle.left, .05)], right: [limb(hip.right, knee.right, .07), limb(knee.right, ankle.right, .05)] };
  const pieces: [string, number[]][] = [
    ["driver.torso", torso.verts], ["driver.head", head.verts], ["driver.neck", neck.verts],
    ["driver.upperarm.left", upper.verts], ["driver.forearm.left", fore.verts],
    ["driver.thigh.left", legs.left[0]!.verts], ["driver.calf.left", legs.left[1]!.verts],
    ["driver.thigh.right", legs.right[0]!.verts], ["driver.calf.right", legs.right[1]!.verts],
  ];
  const names = pieces.map(p => p[0]), positions: number[] = [], parts: number[] = [];
  pieces.forEach(([, v], i) => { positions.push(...v); for (let k = 0; k < v.length / 3; k++) parts.push(i); });
  const bounds = selfContactBounds({
    torso: { triangles: torso.tris, axis: [[0, .45, -.20], [0, 1.10, -.20]] },
    legs: { left: { triangles: [...legs.left[0]!.tris, ...legs.left[1]!.tris], axis: [hip.left, ankle.left] }, right: { triangles: [...legs.right[0]!.tris, ...legs.right[1]!.tris], axis: [hip.right, ankle.right] } },
    shoulders: shoulder, hips: hip,
  });
  return { body: { positions: new Float32Array(positions), parts: Uint16Array.from(parts), partNames: names }, bounds };
}

/** A walk in place on a floor: sole vertices of the left boot, optionally sliding while planted. */
function sole(slide: number, tick: number) {
  const x0 = .1 + slide * tick, pos: number[] = [];
  for (let i = 0; i < 6; i++) for (let j = 0; j < 3; j++) pos.push(x0 + i * .04, .001, j * .03);
  return { positions: new Float32Array(pos), parts: new Uint8Array(pos.length / 3), partNames: ["driver.sole.left"] };
}
/** A boot box travelling from beside the seat to the pedal at height y (over the left bolster's front corner). */
function boot(y: number, tick: number) {
  const z = -.05 + tick * .05, pos: number[] = [];
  for (let i = 0; i < 4; i++) for (let j = 0; j < 4; j++) pos.push(.21 + i * .02, y, z + j * .03);
  for (let i = 0; i < 4; i++) for (let j = 0; j < 4; j++) pos.push(.21 + i * .02, y + .08, z + j * .03);
  return { positions: new Float32Array(pos), parts: Uint8Array.from(pos.map((_, k) => k < 48 ? 0 : 1).filter((_, k) => k % 3 === 0)), partNames: ["driver.sole.left", "driver.foot.left"] };
}

const layersFor = (names: ContactPresetName[]) => createContactLayers({
  objects: [...seat.objects("world"), ...selfContactObjects(), { id: "ground", bound: planeBound([0, 0, 0], [0, 1, 0], { depth: .3 }) }, { id: "footwell", bound: planeBound([0, -1, 0], [0, 1, 0], { depth: .1 }) }],
  rules: contactPresetRules(names),
});

function run(names: ContactPresetName[], frame: (tick: number) => { body: ReturnType<typeof driver>["body"] | ReturnType<typeof sole>; bounds?: Record<string, ContactBound> }, ticks = 6, phases = ["seated"]) {
  const layers = layersFor(names), log = createContactLog();
  for (let tick = 0; tick < ticks; tick++) { const f = frame(tick); log.add(layers.check({ tick, phases, body: f.body, bounds: f.bounds ?? {} })); }
  return log.failures();
}
const only = (fails: ReturnType<typeof run>, preset: ContactPresetName) => fails.filter(f => presetOf(f.rule) === preset);

/* ------------------------------------------------------------------- tests */

test("seatFromTriangles: one surface for the rig and the gate (cushion and both bolsters), back + headrest as foam", () => {
  assert.equal(seat.height(0, 0)?.toFixed(2), "0.40");
  assert.equal(seat.height(.23, 0)?.toFixed(2), "0.45");
  assert.equal(seat.height(-.23, .1)?.toFixed(2), "0.45");
  assert.equal(seat.height(0, .5), undefined);
  assert.ok(seat.back, "seat back found");
  assert.deepEqual(seat.objects().map(o => o.id), ["seat.upholstery", "seat.back"]);
});

test("head-into-seat: head pushed 3 cm into the headrest fails on driver.head at those ticks; restored it passes", () => {
  const broken = only(run(["head-into-seat"], t => driver({ headZ: t >= 2 && t <= 3 ? -.30 + .085 - .03 : -.20 })), "head-into-seat");
  assert.equal(broken.length, 1, broken.map(formatContactHit).join("\n"));
  assert.equal(broken[0]!.part, "driver.head");
  assert.deepEqual(broken[0]!.spans.map(s => [s[0], s[1]]), [[2, 3]]);
  assert.ok(Math.abs(broken[0]!.depth - .03) < .004, formatContactHit(broken[0]!));
  assert.deepEqual(only(run(["head-into-seat"], () => driver()), "head-into-seat"), []);
});

test("arm-into-body: upper arm rotated into the ribs fails on the upper arm, depth past the skin; the shoulder root is excused", () => {
  const broken = only(run(["arm-into-body"], t => driver({ elbow: t === 4 ? [.03, .80, -.18] : undefined })), "arm-into-body");
  const torso = broken.filter(f => f.rule === "arm-into-body:left-torso");
  assert.ok(torso.length >= 1, broken.map(formatContactHit).join("\n"));
  assert.ok(torso.some(f => f.part === "driver.upperarm.left"), torso.map(formatContactHit).join("\n"));
  assert.ok(torso.every(f => f.tick === 4 && f.depth > .01), torso.map(formatContactHit).join("\n"));
  // The sleeve head always overlaps the torso skin at the shoulder: excused, so the rest pose is clean.
  assert.deepEqual(only(run(["arm-into-body"], () => driver()), "arm-into-body"), []);
});

test("leg-into-leg: thighs crossed in the walk fail on the crossing leg at those ticks; apart they pass", () => {
  const broken = only(run(["leg-into-leg"], t => driver({ leftKnee: t >= 1 && t <= 2 ? [-.06, .50, .33] : undefined })), "leg-into-leg");
  assert.ok(broken.some(f => f.rule === "leg-into-leg:left" && f.part === "driver.thigh.left"), broken.map(formatContactHit).join("\n"));
  assert.ok(broken.every(f => f.firstFailTick === 1 && f.lastFailTick === 2), broken.map(formatContactHit).join("\n"));
  assert.ok(Math.max(...broken.map(f => f.depth)) > .03);
  assert.deepEqual(only(run(["leg-into-leg"], () => driver()), "leg-into-leg"), []);
});

test("thigh-into-bolster: pelvis dropped 6 cm sinks the denim 3 cm into the cushion, past the 12 mm foam; at seat height it passes", () => {
  const broken = only(run(["thigh-into-bolster"], t => driver({ drop: t === 5 ? .06 : 0 })), "thigh-into-bolster");
  assert.ok(broken.some(f => f.part.startsWith("driver.thigh.")), broken.map(formatContactHit).join("\n"));
  assert.ok(broken.every(f => f.tick === 5), broken.map(formatContactHit).join("\n"));
  // Thigh radius .07 under hip height .50 - .06 puts the denim at .37: 3 cm under the .40 cushion top.
  assert.ok(Math.abs(Math.max(...broken.map(f => f.depth)) - .03) < .004, broken.map(formatContactHit).join("\n"));
  // Not seated (walking up to the car): the rule is gated off.
  assert.deepEqual(only(run(["thigh-into-bolster"], t => driver({ drop: t === 5 ? .06 : 0 }), 6, ["approach"]), "thigh-into-bolster"), []);
});

test("foot-through-seat: the boot travelling to the pedal through the bolster front fails on the sole; over it, it passes", () => {
  const broken = only(run(["foot-through-seat"], t => ({ body: boot(.38, t) }), 8, ["transfer"]), "foot-through-seat");
  assert.equal(broken[0]?.part, "driver.sole.left", broken.map(formatContactHit).join("\n"));
  assert.ok(Math.abs(broken[0]!.depth - .07) < .005, formatContactHit(broken[0]!));
  assert.equal(broken[0]!.firstFailTick, 0);
  assert.deepEqual(only(run(["foot-through-seat"], t => ({ body: boot(.47, t) }), 8, ["transfer"]), "foot-through-seat"), []);
});

test("planted-foot-slide: a planted sole sliding 2.5 cm fails with the slide; planted still it passes", () => {
  const broken = only(run(["planted-foot-slide"], t => ({ body: sole(.005, t) }), 6, []), "planted-foot-slide");
  assert.equal(broken.length, 1, broken.map(formatContactHit).join("\n"));
  assert.equal(broken[0]!.rule, "planted-foot-slide:ground");
  assert.equal(broken[0]!.part, "driver.sole.left");
  assert.ok(Math.abs(broken[0]!.depth - .025) < .002, formatContactHit(broken[0]!));
  assert.equal(broken[0]!.firstFailTick, 3); // 3 x 5 mm = 15 mm > 12 mm
  assert.deepEqual(run(["planted-foot-slide"], t => ({ body: sole(0, t) }), 6, []), []);
});

test("seated-inside-seat: torso pushed into the seat back while seated fails on driver.torso; not seated it is not this rule's business", () => {
  const torsoIn = (t: number) => {
    const f = driver();
    if (t !== 1) return f;
    const P = f.body.positions, torso = f.body.partNames.indexOf("driver.torso");
    for (let v = 0; v < P.length / 3; v++) if (f.body.parts[v] === torso) P[v * 3 + 2] = P[v * 3 + 2]! - .035; // back of the torso (z -.295) to 3 cm behind the seat face (z -.30)
    return f;
  };
  const broken = only(run(["seated-inside-seat"], torsoIn, 3), "seated-inside-seat");
  assert.equal(broken[0]?.part, "driver.torso", broken.map(formatContactHit).join("\n"));
  assert.ok(Math.abs(broken[0]!.depth - .03) < .004, formatContactHit(broken[0]!));
  assert.equal(broken[0]!.tick, 1);
  assert.deepEqual(only(run(["seated-inside-seat"], torsoIn, 3, ["transfer"]), "seated-inside-seat"), []);
  assert.deepEqual(only(run(["seated-inside-seat"], () => driver(), 3), "seated-inside-seat"), []);
});

test("seat back is solid: a torso and head buried 10 cm behind the seat face (through a 4 cm foam skin) still fail, at their real depth", () => {
  // Critic round 2 on c1: during the transfer her torso and head were entirely inside the seat back. A thin foam skin
  // only sees the first few cm behind the face; a body further in (or right through) was clean. The back is solid.
  const buried = (t: number) => {
    const f = driver();
    if (t !== 1) return f;
    const P = f.body.positions;
    for (const name of ["driver.torso", "driver.head", "driver.neck"]) {
      const i = f.body.partNames.indexOf(name);
      for (let v = 0; v < P.length / 3; v++) if (f.body.parts[v] === i) P[v * 3 + 2] = P[v * 3 + 2]! - .10; // torso back z -.295 -> -.395
    }
    return f;
  };
  const broken = only(run(["seated-inside-seat"], buried, 3), "seated-inside-seat");
  const torso = broken.find(h => h.part === "driver.torso"), head = broken.find(h => h.part === "driver.head");
  assert.ok(torso && head, broken.map(formatContactHit).join("\n") || "clean: the burial was missed");
  // Depth inside a solid is the distance to its nearest face: deep in a 15 cm back that is ~7 cm (the old 4 cm foam
  // skin read 2.9 cm here, and nothing at all once the body was past the skin).
  assert.ok(torso!.depth > .06, formatContactHit(torso!));
  assert.equal(torso!.tick, 1);
  assert.deepEqual(only(run(["seated-inside-seat"], () => driver(), 3), "seated-inside-seat"), []);
});

test("hair-into-body: a ponytail swung into the far arm fails on driver.hair; hanging behind it passes", () => {
  const arm = limb([.17, 1.02, -.20], [.18, .76, -.14], .035);
  const frame = (t: number) => {
    const tail = t === 2 ? limb([.10, 1.20, -.20], [.18, .95, -.17], .012) : limb([0, 1.20, -.30], [0, 1.00, -.36], .012);
    const positions = new Float32Array([...arm.verts, ...tail.verts]);
    const parts = new Uint8Array(positions.length / 3).map((_, v) => v < arm.verts.length / 3 ? 0 : 1);
    return { body: { positions, parts, partNames: ["driver.upperarm.left", "driver.hair"] }, bounds: selfContactBounds({ arms: { left: { triangles: arm.tris, axis: [[.17, 1.02, -.20], [.18, .76, -.14]] } }, neck: [0, 1.10, -.20] }) };
  };
  const broken = only(run(["hair-into-body"], frame, 4), "hair-into-body");
  assert.equal(broken.length, 1, broken.map(formatContactHit).join("\n"));
  assert.equal(broken[0]!.rule, "hair-into-body:arm.left");
  assert.equal(broken[0]!.part, "driver.hair");
  assert.equal(broken[0]!.tick, 2);
  assert.ok(broken[0]!.depth > .01, formatContactHit(broken[0]!));
});

test("hand-through-prop: a hand sinking 2 cm into an armrest top fails on the hand for the hold; resting on it passes", () => {
  const armrest = { id: "prop.armrest", bound: planeBound([.3, .65, 0], [0, 1, 0], { tangent: [1, 0, 0], halfExtent: [.04, .25], depth: .08 }) };
  const hand = (y: number) => { const pos: number[] = []; for (let i = 0; i < 5; i++) for (let j = 0; j < 5; j++) pos.push(.28 + i * .01, y, -.05 + j * .02); return { positions: new Float32Array(pos), parts: new Uint8Array(pos.length / 3), partNames: ["driver.hand.right"] }; };
  const layers = createContactLayers({ objects: [armrest], rules: contactPresetRules(["hand-through-prop"], { props: ["prop.armrest"] }) });
  const go = (y: (t: number) => number) => { const log = createContactLog(); for (let t = 0; t < 5; t++) log.add(layers.check({ tick: t, body: hand(y(t)) })); return log.failures(); };
  const broken = go(t => t >= 2 ? .63 : .652);
  assert.equal(broken.length, 1, broken.map(formatContactHit).join("\n"));
  assert.equal(broken[0]!.rule, "hand-through-prop:prop.armrest");
  assert.deepEqual(broken[0]!.spans.map(s => [s[0], s[1]]), [[2, 4]]);
  assert.ok(Math.abs(broken[0]!.depth - .02) < .002, formatContactHit(broken[0]!));
  assert.deepEqual(go(() => .652), []);
});

test("self skins take the inside from the mesh winding: a hand resting over a lap that rises toward the knee is outside", () => {
  // Torso wrap about a vertical pelvis -> neck axis, plus a lap plate in front of it rising 10 cm per metre toward the
  // knee. Outward-from-the-axis is horizontal there, so the plate's up normal (tilted back) was flipped down and a hand
  // 4 cm above the lap read as saturated (5 cm) inside: the arm-into-body red on every frame of the terminal take.
  const torso = limb([0, .55, -.20], [0, 1.05, -.20], .095);
  const t = torso.tris, o0: V3 = [t[0]!, t[1]!, t[2]!];
  const n0 = cross([t[3]! - t[0]!, t[4]! - t[1]!, t[5]! - t[2]!], [t[6]! - t[0]!, t[7]! - t[1]!, t[8]! - t[2]!]);
  const inward = n0[0] * o0[0] + n0[2] * (o0[2] + .20) < 0;
  const lapY = (z: number) => .55 + .1 * (z + .10);
  const plate: number[] = [];
  for (let i = 0; i < 8; i++) for (let j = 0; j < 7; j++) {
    const x0 = -.16 + i * .04, x1 = x0 + .04, z0 = -.10 + j * .05, z1 = z0 + .05;
    const a = [x0, lapY(z0), z0], b = [x1, lapY(z0), z0], c = [x1, lapY(z1), z1], d = [x0, lapY(z1), z1];
    plate.push(...a, ...d, ...c, ...a, ...c, ...b);   // wound up (+y)
  }
  const flip = (tris: number[]) => { const out: number[] = []; for (let k = 0; k < tris.length; k += 9) out.push(...tris.slice(k, k + 3), ...tris.slice(k + 6, k + 9), ...tris.slice(k + 3, k + 6)); return out; };
  // One skin, wound consistently (both pieces the same way as the torso wrap, whichever way that is).
  const skin = [...torso.tris, ...(inward ? flip(plate) : plate)];
  const axis: V3[] = [[0, .45, -.20], [0, 1.10, -.20]];
  const at = (sign: "winding" | "axis", z: number, dy: number) => boundDistance(selfContactBounds({ torso: { triangles: skin, axis }, sign })["self.torso"]!, .02, lapY(z) + dy, z);
  assert.ok(at("axis", .12, .04) < -.03, "the old axis reading: a hand 4 cm over the lap is 'inside'");
  assert.ok(at("winding", .12, .04) > .03, "winding: 4 cm over the lap is outside");
  // A skin wound inside-out as a whole (mirrored or back-face drawn) is turned round by the vote.
  assert.ok(boundDistance(selfContactBounds({ torso: { triangles: flip(skin), axis } })["self.torso"]!, 0, .85, -.20 + .095 - .03) < -.02, "inverted skin: 3 cm into the wrap still inside");
  // Torso wrap itself: 3 cm inside the wrap is inside, 3 cm outside is outside.
  const wrap = selfContactBounds({ torso: { triangles: skin, axis } })["self.torso"]!;
  assert.ok(boundDistance(wrap, 0, .85, -.20 + .095 - .03) < -.02, "3 cm inside the torso wrap is inside");
  assert.ok(boundDistance(wrap, 0, .85, -.20 + .095 + .03) > .02, "3 cm in front of the torso wrap is outside");
});

test("self skins: a point past an open rim (a cuff, a hem, a cut piece's border) is outside, whatever the rim face's normal says", () => {
  // Open sleeve along +y, radius 4 cm. 3 cm past its end on the axis, the nearest feature is the rim ring and the
  // face normal (radial, outward) points away from the point: without rims that read as 3+ cm inside.
  const sleeve = limb([0, .80, 0], [0, 1.00, 0], .04);
  const axis: V3[] = [[0, .80, 0], [0, 1.00, 0]];
  const bound = selfContactBounds({ arms: { left: { triangles: sleeve.tris, axis } }, thickness: .05 })["self.arm.left"]!;
  assert.ok(boundDistance(bound, 0, 1.03, 0) > .04, "past the cuff: outside");
  assert.ok(boundDistance(bound, .025, .90, 0) < -.01, "1.5 cm in from the sleeve wall (arm skins count 3 cm): inside");
  assert.ok(boundDistance(bound, .06, .90, 0) > .015, "beside the sleeve: outside");
});

test("self skins in layers: a point between a jacket and the shirt under it is inside (each layer decides for itself)", () => {
  // Shirt r 9.5 cm, jacket r 11.5 cm over it, one skin with groups. 1 cm under the jacket the nearest face is the
  // shirt's outside (outside); the jacket's own nearest face says inside.
  const shirt = limb([0, .55, -.20], [0, 1.05, -.20], .095), jacket = limb([0, .55, -.20], [0, 1.05, -.20], .115);
  const axis: V3[] = [[0, .45, -.20], [0, 1.10, -.20]];
  const skin = { triangles: [...shirt.tris, ...jacket.tris], axis, groups: [shirt.tris.length / 9, jacket.tris.length / 9] };
  const q: V3 = [0, .80, -.20 + .102];
  assert.ok(boundDistance(selfContactBounds({ torso: skin })["self.torso"]!, ...q) < -.005, "between the layers: inside");
  assert.ok(boundDistance(selfContactBounds({ torso: { ...skin, groups: undefined } })["self.torso"]!, ...q) > 0, "one layer set: the shirt's outside wins (the miss this fixes)");
  assert.ok(boundDistance(selfContactBounds({ torso: skin })["self.torso"]!, 0, .80, -.20 + .14) > .02, "2.5 cm over the jacket: outside");
});

test("self skins confirm inside by parity across the bone: behind a stray inward-wound sheet (a lining, a flap) outside the body is outside", () => {
  // Pelvis band r 9.5 cm (open top and bottom) plus a lining flap at r 11.5 cm wound to face the body, all one mesh.
  // A point at r 12.5 cm is behind the flap by its winding (nearest face, 1 cm) but outside the body.
  const band = limb([0, .55, -.20], [0, .80, -.20], .095);
  const flap: number[] = [];
  for (let i = 0; i < 6; i++) for (let j = 0; j < 4; j++) {
    const a0 = -.3 + i * .1, a1 = a0 + .1, y0 = .70 + j * .02, y1 = y0 + .02, r = .115;
    const P = (a: number, y: number) => [Math.sin(a) * r, y, -.20 + Math.cos(a) * r];
    flap.push(...P(a0, y0), ...P(a1, y0), ...P(a1, y1), ...P(a0, y0), ...P(a1, y1), ...P(a0, y1));
  }
  const axis: V3[] = [[0, .45, -.20], [0, 1.10, -.20]];
  const t = band.tris, n0 = cross([t[3]! - t[0]!, t[4]! - t[1]!, t[5]! - t[2]!], [t[6]! - t[0]!, t[7]! - t[1]!, t[8]! - t[2]!]);
  const bandOutward = n0[0] * t[0]! + n0[2] * (t[2]! + .20) > 0;
  // flap normals: P(a0,y0),P(a1,y0),P(a1,y1) winds with normal (dA x dY): pick the orientation facing the axis
  const fn = cross([flap[3]! - flap[0]!, flap[4]! - flap[1]!, flap[5]! - flap[2]!], [flap[6]! - flap[0]!, flap[7]! - flap[1]!, flap[8]! - flap[2]!]);
  const flapFacesOut = fn[0] * flap[0]! + fn[2] * (flap[2]! + .20) > 0;
  const flip = (tris: number[]) => { const o: number[] = []; for (let k = 0; k < tris.length; k += 9) o.push(...tris.slice(k, k + 3), ...tris.slice(k + 6, k + 9), ...tris.slice(k + 3, k + 6)); return o; };
  const skin = [...(bandOutward ? band.tris : flip(band.tris)), ...(flapFacesOut ? flip(flap) : flap)];
  const bound = selfContactBounds({ torso: { triangles: skin, axis } })["self.torso"]!;
  const q: V3 = [0, .75, -.20 + .125];
  assert.ok(boundDistance(selfContactBounds({ torso: { triangles: skin, axis }, groups: undefined, sign: "winding" } as any)["self.torso"]!, ...q) > 0);
  assert.ok(boundDistance(bound, ...q) > 0, "behind the flap, outside the body: outside");
  assert.ok(boundDistance(bound, 0, .70, -.20 + .075) < -.015, "2 cm into the band: inside");
});
