import assert from "node:assert/strict";
import test from "node:test";
import { Color, Instances, Matrix4, box } from "../src/index.ts";

test("attribute-only instances retain their instance count without allocating transforms", () => {
  const geometry = box(2, 3, 4);
  const instance = new Instances(geometry, undefined, 5000, { instanceTransforms: false });
  assert.equal(instance.count, 5000);
  assert.equal(instance.instanceMatrix.array.byteLength, 0);
  const matrix = new Matrix4().makeTranslation(1, 2, 3);
  instance.getMatrixAt(2000, matrix);
  assert.deepEqual(matrix.elements, new Matrix4().elements);
  instance.computeBoundingBox();
  instance.computeBoundingSphere();
  assert.deepEqual(instance.boundingBox, geometry.boundingBox);
  assert.deepEqual(instance.boundingSphere, geometry.boundingSphere);
  instance.setColorAt(4000, new Color(0xffaa00));
  assert.equal(instance.instanceColor?.count, instance.count);
  assert.equal(instance.clone().instanceTransforms, false);
});
