import assert from "node:assert/strict";
import { test } from "node:test";
import { createAttributes } from "../src/gl/attributes.ts";
import { createBindingStates } from "../src/gl/binding-states.ts";
import { standIn } from "./gl-stand-in.ts";

test("cached draws restore generic attributes for the current material", () => {
  const { gl, calls } = standIn();
  const bindings = createBindingStates(gl, createAttributes(gl));
  const program = {
    id: 1,
    getAttributes: () => ({ hl: { type: gl.FLOAT, location: 1, locationSize: 1 } }),
  };
  const hand = { id: 1, attributes: {} };
  const other = { id: 2, attributes: {} };
  const draws = [[hand, -1], [other, 0], [hand, -1], [hand, 0.75]] as const;
  for (const [geometry, fallback] of draws) {
    const material = { isMaterial: true, defaultAttributeValues: { hl: [fallback] } };
    bindings.setup({ isObject3D: true }, material, program, geometry, null);
  }
  const values = calls.filter(([name]) => name === "vertexAttrib1fv").map(call => call[2]);
  assert.deepEqual(values, [[-1], [0], [-1], [0.75]]);
});
