// Neck chain: a head's turn shared down the neck's skin -- the shares run 0 (top) to 1 (base) without going back,
// the twist is given back mostly high (C1-C2), the swing evenly; the split into swing and twist recomposes the turn,
// and a pure yaw's chain rotation stays a yaw.
import { test } from "node:test";
import assert from "node:assert/strict";
import { cervicalShare, neckChainRotation, quatFromCols, colsFromQuat, swingTwist, quatPow, type Quat, type V3 } from "../src/character-face/neck-chain.ts";

const near = (a: number, b: number, e = 1e-6) => assert.ok(Math.abs(a - b) <= e, `${a} vs ${b}`);
const axisAngle = (ax: V3, a: number): Quat => { const l = Math.hypot(...ax), s = Math.sin(a / 2) / l; return [ax[0] * s, ax[1] * s, ax[2] * s, Math.cos(a / 2)]; };
const mul = (a: Quat, b: Quat): Quat => [
  a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1],
  a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0],
  a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3],
  a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2],
];
const same = (a: Quat, b: Quat) => { const d = Math.abs(a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3]); near(d, 1, 1e-9); };

test("shares: 0 at the top, 1 at the base, never going back", () => {
  for (const kind of ["twist", "swing"] as const) {
    near(cervicalShare(0, kind), 0); near(cervicalShare(1, kind), 1);
    let prev = 0;
    for (let i = 1; i <= 100; i++) { const v = cervicalShare(i / 100, kind, { twistFollow: 1, swingFollow: 1 }); assert.ok(v >= prev - 1e-12); prev = v; }
  }
});

test("twist is front-loaded (C1-C2 about half), swing even by default", () => {
  const full = cervicalShare(0.15, "twist", { twistFollow: 1 });
  assert.ok(full > 0.45 && full < 0.6, `C1-C2 share ${full}`);
  assert.ok(cervicalShare(0.15, "twist") > 0.15 + 0.2);
  near(cervicalShare(0.4, "swing"), 0.4);
});

test("swing-twist recomposes the turn; a pure yaw stays a yaw", () => {
  const q = mul(axisAngle([1, 0, 0], 0.4), axisAngle([0, 1, 0], 0.785));
  const { swing, twist } = swingTwist(q, [0, 1, 0]);
  same(mul(swing, twist), q);
  near(twist[0], 0, 1e-12); near(twist[2], 0, 1e-12);
  const yaw = axisAngle([0, 1, 0], 0.785), r = neckChainRotation(yaw, [0, 1, 0], 0.5);
  near(r[0], 0, 1e-12); near(r[2], 0, 1e-12);
  near(2 * Math.acos(r[3]), 0.785 * cervicalShare(0.5, "twist"), 1e-9);
  same(neckChainRotation(q, [0, 1, 0], 1), q);
  same(neckChainRotation(q, [0, 1, 0], 0), [0, 0, 0, 1]);
});

test("matrix round trip and fractional powers", () => {
  const q = mul(axisAngle([0.3, 1, -0.2], 1.1), axisAngle([1, 0, 0], -0.5));
  same(quatFromCols(colsFromQuat(q)), q);
  same(mul(quatPow(q, 0.3), quatPow(q, 0.7)), q);
});
