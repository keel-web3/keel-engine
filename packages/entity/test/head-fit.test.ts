// Head fit: an ellipsoid head (with a hair cap) measured from its vertices, and a hat fitted to it -- the opening
// clears the band by its margin, small heads clamp up (still covered), big heads clamp down with a warning, and the
// hat is seated with the inside of its crown on the crown.
import { test } from "node:test";
import assert from "node:assert/strict";
import { HAT_LAYER, fitHat, headAnchorFromBones, measureHead } from "../src/head-fit.ts";
import type { HatFit } from "../src/head-fit.ts";

/** An ellipsoid head (half-axes a across, b up, c front to back) centred at (0, cy, cz), as vertices. */
function head(a: number, b: number, c: number, cy = 1.6, cz = 0.02): number[] {
  const out: number[] = [];
  for (let i = 0; i <= 40; i += 1) for (let j = 0; j < 48; j += 1) {
    const th = (i / 40) * Math.PI, ph = (j / 48) * Math.PI * 2;
    out.push(a * Math.sin(th) * Math.cos(ph), cy + b * Math.cos(th), cz + c * Math.sin(th) * Math.sin(ph));
  }
  return out;
}
const HAT: HatFit = { opening: { halfWidth: 0.08, halfDepth: 0.1 }, crownInner: 0.068, rimFront: 0.02, tilt: { rest: -0.5, min: -0.8, max: 0.3 }, scale: { min: 0.7, max: 1.6 }, margin: 0.004 };

test("measureHead finds the crown, the band and the brow of an ellipsoid head", () => {
  const h = measureHead(head(0.09, 0.12, 0.1), { pivot: [0, 1.6, 0.02], neckY: 1.5 });
  assert.ok(Math.abs(h.crown[1] - 1.72) < 0.003, `crown ${h.crown[1]}`);
  assert.ok(h.halfWidth > 0.08 && h.halfWidth <= 0.09, `halfWidth ${h.halfWidth}`);
  assert.ok(h.halfDepth > 0.09 && h.halfDepth <= 0.1, `halfDepth ${h.halfDepth}`);
  assert.ok(Math.abs(h.center[2] - 0.02) < 0.004, `centred front to back ${h.center[2]}`);
  assert.ok(h.browY < h.crown[1] && h.browY > 1.5);
  assert.equal(h.source, "mesh");
});

test("fitHat: the opening clears the head by the margin, seated on the crown", () => {
  const h = measureHead(head(0.09, 0.12, 0.1), { pivot: [0, 1.6, 0.02], neckY: 1.5 });
  const f = fitHat(h, HAT);
  assert.equal(f.clamped, 0); assert.deepEqual(f.warnings, []);
  assert.ok(Math.abs(f.clearance.min - 0.004) < 1e-9, `min clearance ${f.clearance.min}`);
  assert.ok(f.clearance.side >= 0.004 - 1e-9 && f.clearance.front >= 0.004 - 1e-9);
  assert.ok(Math.abs(f.origin[1] + HAT.crownInner * f.scale - h.crown[1]) < 1e-9, "the crown's inside on the crown");
  assert.equal(f.tilt, -0.5); assert.equal(f.layer, HAT_LAYER);
});

test("fitHat keeps the ratio in range: a small head still covered, a big head clamped and warned", () => {
  const small = fitHat(measureHead(head(0.04, 0.06, 0.05), { pivot: [0, 1.6, 0.02], neckY: 1.55 }), HAT);
  assert.equal(small.clamped, -1); assert.equal(small.scale, 0.7); assert.ok(small.clearance.min > 0.004);
  const big = fitHat(headAnchorFromBones({ neck: [0, 1.5, 0], crown: [0, 1.8, 0], halfWidth: 0.16, halfDepth: 0.17 }), HAT);
  assert.equal(big.clamped, 1); assert.equal(big.scale, 1.6); assert.ok(big.wanted > 1.6);
  assert.ok(big.warnings.length >= 1 && big.clearance.min < 0);
});

test("soft hair gives under the opening, but a declared shell still covers all of it", () => {
  const pts = head(0.12, 0.14, 0.12);
  const bare = fitHat(measureHead(pts, { pivot: [0, 1.6, 0.02], neckY: 1.5 }), HAT);
  const hair = fitHat(measureHead(pts, { pivot: [0, 1.6, 0.02], neckY: 1.5, soft: 0.4 }), HAT);
  assert.ok(hair.scale < bare.scale, `${hair.scale} < ${bare.scale}`);
  assert.ok(Math.abs(hair.clearance.min - 0.004) < 1e-9);
  const shelled = fitHat(measureHead(pts, { pivot: [0, 1.6, 0.02], neckY: 1.5, soft: 0.4 }), { ...HAT, cover: { halfWidth: 0.14, halfDepth: 0.16 } });
  assert.ok(shelled.cover && shelled.cover.min >= 0.004 - 1e-9, `shell cover ${shelled.cover?.min}`);
  assert.ok(shelled.clearance.min >= 0.004 - 1e-9);
});

test("fitHat clamps a requested tilt into the recipe's range", () => {
  const f = fitHat(headAnchorFromBones({ neck: [0, 1.5, 0], crown: [0, 1.75, 0], halfWidth: 0.08, halfDepth: 0.09 }), HAT, { tilt: -1.2 });
  assert.equal(f.tilt, -0.8); assert.ok(f.warnings.some((w) => w.includes("tilt")));
});

test("measureHead drops stray strands (percentile band) and ignores what is under the neck", () => {
  const pts = head(0.09, 0.12, 0.1);
  pts.push(0.2, 1.65, 0.02, 0.0, 1.0, 0.0);   // one flyaway strand, and a hip far below
  const h = measureHead(pts, { pivot: [0, 1.6, 0.02], neckY: 1.5 });
  assert.ok(h.halfWidth < 0.095, `halfWidth ${h.halfWidth}`);
});
