import test from "node:test";
import assert from "node:assert/strict";
import { createVoxels, stripParts, composeVoxels } from "../src/index.ts";

test("stripParts removes specific groups, roles, or regions inside a reused voxel object", () => {
  const m = createVoxels({ unit: 0.1 });
  // body group
  for (let x = 0; x < 3; x++) m.set(x, 0, 0, "wall");
  m.groups.set("body", [{ min: [0, 0, 0], max: [2, 0, 0] }]);
  // trim group
  for (let x = 0; x < 3; x++) m.set(x, 1, 0, "accent");
  m.groups.set("trim", [{ min: [0, 1, 0], max: [2, 1, 0] }]);
  // roof group
  m.set(1, 2, 0, "roof");
  m.groups.set("roof", [{ min: [1, 2, 0], max: [1, 2, 0] }]);

  const removed = stripParts(m, { groups: ["trim"], roles: ["roof"] });
  assert.equal(removed, 4);
  assert.equal(m.roleAt(0, 0, 0), "wall");
  assert.equal(m.roleAt(0, 1, 0), null);
  assert.equal(m.roleAt(1, 2, 0), null);
  assert.equal(m.groups.has("trim"), false);
});

test("composeVoxels attaches reusable voxel sub-models with offsets and role remaps", () => {
  const base = createVoxels({ unit: 0.1 });
  base.set(0, 0, 0, "wood");
  const cap = createVoxels({ unit: 0.1 });
  cap.set(0, 0, 0, "wood");
  cap.set(1, 0, 0, "trim");

  const combined = composeVoxels(base, [{ model: cap, offset: [0, 1, 0], roles: { wood: "chrome" }, asGroup: "hat" }]);
  assert.equal(combined.roleAt(0, 0, 0), "wood");
  assert.equal(combined.roleAt(0, 1, 0), "chrome");
  assert.equal(combined.roleAt(1, 1, 0), "trim");
  assert.equal(combined.groups.has("hat"), true);
});
