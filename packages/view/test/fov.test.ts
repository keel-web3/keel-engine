import test from "node:test";
import assert from "node:assert/strict";
import { boundsSphere, fovForAspect, fovToFitBounds, sphereScreenPx, testRecipeVisibility } from "../src/index.ts";

test("fovForAspect preserves authored 16:9 and widens smoothly on portrait", () => {
  assert.equal(fovForAspect(50, 16 / 9), 50);
  assert.equal(fovForAspect(50, 21 / 9), 50);
  const portrait = fovForAspect(50, 9 / 16);
  assert.ok(portrait > 50 && portrait <= 105);
});

test("boundsSphere and fovToFitBounds compute exact spherical bounds", () => {
  const s = boundsSphere([-1, -2, -3, 1, 2, 3]);
  assert.equal(s.cx, 0);
  assert.equal(s.cy, 0);
  assert.equal(s.cz, 0);
  assert.ok(Math.abs(s.radius - Math.hypot(1, 2, 3)) < 1e-12);
  const fov = fovToFitBounds([-1, -1, -1, 1, 1, 1], 10, 16 / 9, 0.5);
  assert.ok(fov > 20 && fov < 90);
});

test("testRecipeVisibility culls behind-camera, out-of-cone, distant, and subpixel recipes", () => {
  const box = [-1, -1, -1, 1, 1, 1] as const;
  const ok = testRecipeVisibility(box, [0, 0, -20], [0, 0, 0], [0, 0, -1], 60, 16 / 9, 540);
  assert.equal(ok.visible, true);
  assert.ok(ok.screenPx > 20);
  assert.equal(testRecipeVisibility(box, [0, 0, 20], [0, 0, 0], [0, 0, -1], 60, 16 / 9, 540).reason, "behind");
  assert.equal(testRecipeVisibility(box, [100, 0, -5], [0, 0, 0], [0, 0, -1], 60, 16 / 9, 540).reason, "cone");
  assert.equal(testRecipeVisibility(box, [0, 0, -500], [0, 0, 0], [0, 0, -1], 60, 16 / 9, 540, { maxDistance: 200 }).reason, "distance");
  assert.equal(testRecipeVisibility(box, [0, 0, -5000], [0, 0, 0], [0, 0, -1], 60, 16 / 9, 540, { minScreenPx: 2 }).reason, "subpixel");
  assert.ok(sphereScreenPx(1, 10, 60, 540) > 50);
});
