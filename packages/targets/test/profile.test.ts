import test from "node:test";
import assert from "node:assert/strict";
import { detectDeviceClass, planDevicePipeline, PIPELINE_PROFILES } from "../src/index.ts";

test("detectDeviceClass distinguishes desktop, tablet, mobile, and low-power GPUs", () => {
  assert.equal(detectDeviceClass({ viewportWidth: 1920, viewportHeight: 1080, deviceMemoryGB: 16, hardwareConcurrency: 12 }), "desktop");
  assert.equal(detectDeviceClass({ coarsePointer: true, viewportWidth: 1024, viewportHeight: 768, deviceMemoryGB: 8, hardwareConcurrency: 8 }), "tablet");
  assert.equal(detectDeviceClass({ coarsePointer: true, viewportWidth: 390, viewportHeight: 844, deviceMemoryGB: 6, hardwareConcurrency: 6 }), "mobile");
  assert.equal(detectDeviceClass({ coarsePointer: true, viewportWidth: 360, viewportHeight: 780, deviceMemoryGB: 3, hardwareConcurrency: 4 }), "low-power");
  assert.equal(detectDeviceClass({ viewportWidth: 1920, viewportHeight: 1080, rendererString: "Google SwiftShader" }), "low-power");
});

test("planDevicePipeline tunes mobile strictly lighter than desktop while keeping export at MAX", () => {
  const desktop = planDevicePipeline("desktop");
  const mobile = planDevicePipeline("mobile");
  const exp = planDevicePipeline("export");
  assert.ok(mobile.bloomLevels < desktop.bloomLevels);
  assert.ok(mobile.crispMaxRows < desktop.crispMaxRows);
  assert.ok(mobile.mirrorDiv > desktop.mirrorDiv);
  assert.ok(mobile.auxViewInterval >= 2 && desktop.auxViewInterval === 1);
  assert.equal(mobile.shaderPrecision, "mediump");
  assert.equal(desktop.shaderPrecision, "highp");
  assert.deepEqual(exp, PIPELINE_PROFILES.export);
});
