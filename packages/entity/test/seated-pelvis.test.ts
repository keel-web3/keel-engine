// The pelvis law: the H-point is the hip-joint centre; the seat flat and the ischia derive from it and scale with k.
import assert from "node:assert/strict";
import test from "node:test";
import { hpointOf, ischia, pelvisAxes, pelvisFlat, pelvisRoll, pelvisSag0, REFERENCE_PELVIS, SEATED_LUMBAR_MAX, type V3 } from "../src/seat-fit.ts";

const near = (a: number, b: number, eps = 1e-12) => assert.ok(Math.abs(a - b) <= eps, `${a} != ${b}`);

test("the H-point is the femur heads' midpoint", () => {
  const h = hpointOf([0.45, 0.44, -0.02], [0.27, 0.44, -0.02]);
  assert.deepEqual(h, [0.36, 0.44, -0.02]);
});

test("the seat flat lies PELVIS seat under the H-point, scaled by k", () => {
  const H: V3 = [0.36, 0.44, -0.02];
  near(pelvisFlat(H), 0.44 - REFERENCE_PELVIS.seat);
  near(pelvisFlat(H, 1.0434), 0.44 - 1.0434 * 0.092);
  near(H[1] - pelvisFlat(H, 2), 2 * (H[1] - pelvisFlat(H, 1)));
});

test("the ischia sit on the flat, behind the joints, symmetric about the midline", () => {
  const H: V3 = [0.36, 0.44, -0.02], k = 1.04;
  const { left, right } = ischia(H, k);
  for (const p of [left, right]) { near(p[1], pelvisFlat(H, k)); near(p[2], H[2] - k * REFERENCE_PELVIS.flatBack); }
  near(left[0] - H[0], k * REFERENCE_PELVIS.ischiumHalfWidth);
  near(H[0] - right[0], k * REFERENCE_PELVIS.ischiumHalfWidth);
});

test("yaw turns the ischia about the vertical through the H-point (distances kept)", () => {
  const H: V3 = [0, 0.5, 0];
  const a = ischia(H, 1), b = ischia(H, 1, REFERENCE_PELVIS, 0.4);
  const r = (p: V3) => Math.hypot(p[0] - H[0], p[2] - H[2]);
  near(r(a.left), r(b.left)); near(r(a.right), r(b.right));
  near(b.left[1], a.left[1]);
  const q = ischia(H, 1, REFERENCE_PELVIS, Math.PI / 2);   // a quarter turn: behind (-z) becomes -x
  near(q.left[0], -REFERENCE_PELVIS.flatBack, 1e-12); near(q.left[2], -REFERENCE_PELVIS.ischiumHalfWidth, 1e-12);
});

test("pelvis roll: none upright, the axis leads a reclined trunk by at most SEATED_LUMBAR_MAX", () => {
  const sag0 = pelvisSag0();
  near(sag0, Math.atan2(0.08, 0.092));
  assert.equal(pelvisRoll(0), Math.max(0, sag0 - SEATED_LUMBAR_MAX));
  assert.equal(pelvisRoll(-0.3), 0);
  for (const r of [0.2, 0.5, 0.72]) {
    const roll = pelvisRoll(r);
    assert.ok(roll >= 0);
    near(sag0 - roll + r, Math.min(SEATED_LUMBAR_MAX, sag0 + r), 1e-12);   // lumbar = pelvis axis - trunk, capped
  }
});

test("the roll leaves the H-point's flat alone and brings the ischia forward under the joints", () => {
  const H: V3 = [0.36, 0.44, -0.02], k = 1.04, roll = 0.5;
  const a = ischia(H, k), b = ischia(H, k, REFERENCE_PELVIS, 0, roll);
  for (const p of [b.left, b.right]) near(p[1], pelvisFlat(H, k));
  near(b.left[2] - H[2], -k * (REFERENCE_PELVIS.flatBack * Math.cos(roll) - REFERENCE_PELVIS.seat * Math.sin(roll)));
  assert.ok(b.left[2] > a.left[2]);
  near(b.left[0], a.left[0]); near(b.right[0], a.right[0]);
});

test("pelvisAxes: orthonormal, x across the hips, the roll turns y back about x", () => {
  const L: V3 = [0.45, 0.44, -0.02], R: V3 = [0.27, 0.44, -0.02];
  const [x0, y0, z0] = pelvisAxes(L, R);
  for (const [u, v] of [[x0, [1, 0, 0]], [y0, [0, 1, 0]], [z0, [0, 0, 1]]] as const) for (let i = 0; i < 3; i++) near(u[i], v[i], 1e-12);
  const roll = 0.4, [x, y, z] = pelvisAxes(L, R, roll), d = (a: V3, b: V3) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
  near(d(x, y), 0); near(d(y, z), 0); near(d(x, z), 0); near(d(y, y), 1); near(d(z, z), 1);
  near(y[1], Math.cos(roll)); near(y[2], -Math.sin(roll));   // the top goes back (-z)
});
