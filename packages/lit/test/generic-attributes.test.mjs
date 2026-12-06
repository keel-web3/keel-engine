import assert from "node:assert/strict";
import { test } from "node:test";
import { createBindingStates } from "../src/gl/binding-states.ts";

test("a warm VAO restores the material fallback across draws", () => {
  // Generic attributes belong to the context. Switching VAOs does not restore them.
  let current;
  const gl = {
    MAX_VERTEX_ATTRIBS: 34921,
    getParameter: () => 16,
    createVertexArray: () => ({}),
    bindVertexArray() {},
    vertexAttrib1fv(location, values) { current = values[0]; },
  };
  const bindings = createBindingStates(gl, {});
  const program = {id: 1, getAttributes: () => ({hl: {location: 1, locationSize: 1}})};
  const object = {isObject3D: true};
  const hand = {id: 1, attributes: {}};
  const other = {id: 2, attributes: {}};
  for (const [geometry, expected] of [[hand,-1], [other,0], [hand,-1]]) {
    bindings.setup(object, {isMaterial:true, defaultAttributeValues:{hl:[expected]}}, program, geometry, null);
    assert.equal(current, expected);
  }
});
