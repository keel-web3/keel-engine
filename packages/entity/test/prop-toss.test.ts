// `toss` a held prop: a short arc, a landing on the floor (never under it), one bounce, a skid, rest where it stopped;
// an ember that glows and goes out; the gate's sweep catches a throw through the body or an object.
import { test } from "node:test";
import assert from "node:assert/strict";
import { TOSS_PRESETS, tossClearance, tossProp, type TossPreset } from "../src/prop-toss.ts";
import { parseContactRule } from "../src/contact-layers.ts";
import type { V3 } from "../src/affordance-actions.ts";

const HAND: V3 = [0.3, 1.05, 0.2];
const standing = (preset?: TossPreset) => tossProp({ p: HAND, dir: [1, 0, 0.2], floor: 0 }, { preset, prop: "cig", body: "driver", objects: ["car"] });

test("held until the release, then a short arc that lands on the floor and never sinks into it", () => {
  const t = standing();
  assert.equal(t.at(0).phase, "held");
  assert.deepEqual(t.at(0).p, HAND);
  let apex = 0, minY = Infinity;
  for (let s = 0; s < 4; s += 1 / 240) { const q = t.at(s); apex = Math.max(apex, q.p[1]); minY = Math.min(minY, q.p[1]); }
  console.log(`air ${t.airTime.toFixed(3)} s, apex +${((apex - HAND[1]) * 100).toFixed(1)} cm, rest ${Math.hypot(t.restP[0] - HAND[0], t.restP[2] - HAND[2]).toFixed(2)} m out`);
  assert.ok(apex - HAND[1] > 0.05 && apex - HAND[1] < 0.15, "a short arc");
  assert.ok(minY >= TOSS_PRESETS.flick!.rest - 1e-9, "never under the floor");
  const r = Math.hypot(t.restP[0] - HAND[0], t.restP[2] - HAND[2]);
  assert.ok(r > 0.2 && r < 0.8, "lands near her feet, not across the room");
});

test("it stays where it landed", () => {
  const t = standing();
  const a = t.at(10), b = t.at(600);
  assert.equal(b.phase, "rest");
  for (let i = 0; i < 3; i++) assert.ok(Math.abs(a.p[i]! - t.restP[i]!) < 1e-6 && Math.abs(b.p[i]! - t.restP[i]!) < 1e-9);
});

test("the ember glows in the air and on landing, and goes out over a few seconds when the preset says so", () => {
  const film = standing();
  assert.equal(film.at(film.preset.release + film.airTime / 2).glow, 1);
  assert.ok(Math.abs(film.at(60).glow - 0.12) < 1e-9, "the film's butt keeps a faint coal");
  const out = standing({ ...TOSS_PRESETS.flick!, ember: { tau: 0.9, min: 0.12, outAfter: 3, outTau: 0.8 } });
  const land = out.preset.release + out.airTime;
  assert.ok(out.at(land + 0.2).glow > 0.6);
  assert.ok(out.at(land + 2).glow < 0.25);
  assert.ok(out.at(land + 6).glow < 0.01);
});

test("a floor heightfield: lands on the floor under the landing point", () => {
  const t = tossProp({ p: HAND, dir: [1, 0, 0], floor: (x) => 0.05 * x });
  const q = t.at(5);
  assert.ok(Math.abs(q.p[1] - (0.05 * q.hitP[0] + t.preset.rest)) < 0.01);
});

test("the gate's sweep: a throw into the car fails, the same throw away from it passes", () => {
  // a car side 45 cm out on +x (a slab), her body a capsule round the vertical through the origin
  const car = (p: V3) => 0.45 - p[0];
  const body = (p: V3) => Math.hypot(p[0], p[2]) - 0.17;
  const into = tossProp({ p: HAND, dir: [1, 0, 0], floor: 0 });
  const away = tossProp({ p: [0.25, 1.05, -0.15], dir: [0.2, 0, -1], floor: 0 });
  const a = tossClearance(into, { car, driver: body });
  const b = tossClearance(away, { car, driver: body });
  console.log(`into the car: ${JSON.stringify(a.inside)}; away: closest ${(b.closest * 100).toFixed(1)} cm to ${b.closestTo}`);
  assert.ok(!a.ok && a.inside!.obstacle === "car");
  assert.ok(b.ok, JSON.stringify(b));
});

test("the rules parse for the journey gate", () => {
  const t = standing();
  assert.deepEqual(t.rules, ["floor BELOW prop.cig", "prop.cig NOT_INSIDE driver", "prop.cig NOT_INSIDE car"]);
  for (const r of t.rules) assert.doesNotThrow(() => parseContactRule(r), r);
});
