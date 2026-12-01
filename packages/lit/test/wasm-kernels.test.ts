import test from "node:test";
import assert from "node:assert/strict";
import {
  wasmKernelsReady,
  batchFrustumCullSpheres,
  batchGuideCatmullRom,
  batchComputeNormals,
  PerspectiveCamera,
  Frustum,
  Matrix4,
} from "../src/index.ts";

test("WASM bulk kernels compile and match exact frustum + distance + px culling", () => {
  assert.equal(wasmKernelsReady(), true);
  const cam = new PerspectiveCamera(60, 16 / 9, 0.5, 500);
  cam.position.set(0, 0, 0);
  cam.lookAt(0, 0, -10);
  cam.updateProjectionMatrix();
  cam.updateMatrixWorld();

  const frustum = new Frustum();
  const pv = new Matrix4().multiplyMatrices(cam.projectionMatrix, cam.matrixWorldInverse);
  frustum.setFromProjectionMatrix(pv, "webgl", false);
  const planes = new Float32Array(24);
  for (let i = 0; i < 6; i++) {
    const p = frustum.planes[i]!;
    planes[i * 4] = p.normal.x;
    planes[i * 4 + 1] = p.normal.y;
    planes[i * 4 + 2] = p.normal.z;
    planes[i * 4 + 3] = p.constant;
  }

  const count = 64;
  const spheres = new Float32Array(count * 4);
  // 0: right in front, 1: behind camera, 2: too far, 3: too tiny (subpixel), 4..63: visible ahead
  spheres.set([0, 0, -20, 2], 0);
  spheres.set([0, 0, 20, 2], 4);
  spheres.set([0, 0, -450, 2], 8);
  spheres.set([0, 0, -200, 0.01], 12);
  for (let i = 4; i < count; i++) spheres.set([(i % 5 - 2) * 2, 0, -30 - i * 2, 2], i * 4);

  const mask = new Uint8Array(count);
  const focalPx = Math.abs(cam.projectionMatrix.elements[5]!) * 540 * 0.5;
  const vis = batchFrustumCullSpheres(spheres, count, planes, [0, 0, 0], 300, 1.5, focalPx, mask);
  assert.equal(mask[0], 1);
  assert.equal(mask[1], 0);
  assert.equal(mask[2], 0);
  assert.equal(mask[3], 0);
  assert.equal(vis, count - 3);
});

test("WASM batchGuideCatmullRom matches reference frame transform and Catmull-Rom derivatives", () => {
  const n = 16, m = 6;
  const guides = new Float32Array(n * m * 3);
  for (let i = 0; i < guides.length; i++) guides[i] = Math.sin(i * 0.37) * 2.5;
  const frame = {
    o: [0.3, 1.1, -0.2] as const,
    x: [0, 0, 1] as const,
    y: [0, 1, 0] as const,
    z: [-1, 0, 0] as const,
  };
  const out = new Float32Array(n * m * 8);
  batchGuideCatmullRom(guides, n, m, frame, out);

  // Check guide 3, point 2 & its derivative against direct reference
  const g = 3, k = 2;
  const row = g * 2 * m * 4, drow = row + m * 4;
  const refPt = (kk: number): [number, number, number] => {
    const idx = (g * m + kk) * 3;
    const dx = guides[idx]! - frame.o[0], dy = guides[idx + 1]! - frame.o[1], dz = guides[idx + 2]! - frame.o[2];
    return [dz, dy, -dx];
  };
  const p = refPt(k);
  assert.ok(Math.abs(out[row + k * 4]! - p[0]) < 1e-5);
  assert.ok(Math.abs(out[row + k * 4 + 1]! - p[1]) < 1e-5);
  assert.ok(Math.abs(out[row + k * 4 + 2]! - p[2]) < 1e-5);
  assert.equal(out[row + k * 4 + 3], 1);

  const prev = refPt(k - 1), next = refPt(k + 1);
  assert.ok(Math.abs(out[drow + k * 4]! - (next[0] - prev[0]) * 0.5) < 1e-5);
  assert.ok(Math.abs(out[drow + k * 4 + 1]! - (next[1] - prev[1]) * 0.5) < 1e-5);
  assert.ok(Math.abs(out[drow + k * 4 + 2]! - (next[2] - prev[2]) * 0.5) < 1e-5);
  assert.equal(out[drow + k * 4 + 3], 0);
});

test("WASM batchComputeNormals computes unit smooth normals", () => {
  // 8x8 flat grid in XZ plane -> all normals should be (0, 1, 0)
  const S = 9;
  const pos = new Float32Array(S * S * 3);
  for (let z = 0; z < S; z++) for (let x = 0; x < S; x++) {
    const i = (z * S + x) * 3;
    pos[i] = x; pos[i + 1] = 0; pos[i + 2] = -z;
  }
  const idx: number[] = [];
  for (let z = 0; z < S - 1; z++) for (let x = 0; x < S - 1; x++) {
    const a = z * S + x, b = a + 1, c = a + S, d = c + 1;
    idx.push(a, b, d, a, d, c);
  }
  const nor = new Float32Array(pos.length);
  batchComputeNormals(pos, new Uint32Array(idx), nor);
  for (let i = 0; i < S * S; i++) {
    assert.ok(Math.abs(nor[i * 3]!) < 1e-5);
    assert.ok(Math.abs(nor[i * 3 + 1]! - 1) < 1e-5);
    assert.ok(Math.abs(nor[i * 3 + 2]!) < 1e-5);
  }
});
