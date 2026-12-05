import assert from "node:assert/strict";
import test from "node:test";
import { classifyViolation, createMotionTimeline } from "../src/motion-trace.ts";
import type { ContactHit } from "../src/contact-layers.ts";

const hit = (depth: number): ContactHit => ({ rule: "thigh-into-bolster", relation: "below", object: "seat.upholstery", part: "driver.calf.right", depth, tolerance: .012, status: "red",
  vertex: 0, point: [0, 0, 0], vertices: 10, redVertices: 3, tick: 0, phases: [] });

test("timeline: stages, a sole that slides while planted (RED), hand on, a violation span with its max", () => {
  const tl = createMotionTimeline();
  for (let t = 0; t < 30; t++) tl.tick(t, {
    stage: t < 10 ? "approach" : "transfer",
    supports: { "sole.left": { on: t >= 5 && t < 20, point: [t * .002, 0, 0], surface: "ground" }, "hand.right": { on: t >= 12, residual: .004, surface: "handle" } },
    hits: t >= 14 && t <= 18 ? [hit(.02 + t * .001)] : [],
  });
  const { events, violations } = tl.finish();
  const text = events.map(e => `${e.tick} ${e.text}`);
  assert.ok(text.includes("10 stage transfer begins"), text.join("\n"));
  assert.ok(text.some(l => /^20 sole.left OFF after 15 ticks, slid 2.8 cm while on RED/.test(l)), text.join("\n"));
  assert.ok(text.includes("12 hand.right ON handle (residual 0.4 cm)"), text.join("\n"));
  assert.ok(text.some(l => /^14 driver.calf.right thigh-into-bolster begins: 3.4 cm into seat.upholstery/.test(l)), text.join("\n"));
  assert.deepEqual(violations[0]!.ticks, [[14, 18]]);
  assert.equal(violations[0]!.worst, 18);
});

test("classifyViolation names the owner: timing, anchor, solve, pose, deformation", () => {
  const base = { redTicks: 40, onStageBoundary: false, tolerance: .012, skinDepth: .04 };
  assert.equal(classifyViolation({ ...base, redTicks: 4, onStageBoundary: true }).cause, "timing");
  assert.equal(classifyViolation({ ...base, anchorDepth: .05 }).cause, "anchor");
  assert.equal(classifyViolation({ ...base, anchorDepth: -.02, solveResidual: .05 }).cause, "solve");
  assert.equal(classifyViolation({ ...base, anchorDepth: -.02, solveResidual: .001, boneDepth: .03 }).cause, "pose");
  assert.equal(classifyViolation({ ...base, anchorDepth: -.02, solveResidual: .001, boneDepth: -.01 }).cause, "deformation");
});
