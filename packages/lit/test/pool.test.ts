import test from "node:test";
import assert from "node:assert/strict";
import { createPool, createResourcePool, createSharedGeometryPool, shareBaseGeometry, InstanceAttribute } from "../src/index.ts";

test("createPool recycles objects without re-allocating and resets on release", () => {
  const pool = createPool(() => ({ x: 0, y: 0 }), (v) => { v.x = 0; v.y = 0; }, 4);
  const a = pool.acquire();
  a.x = 9;
  pool.release(a);
  const b = pool.acquire();
  assert.strictEqual(a, b);
  assert.equal(b.x, 0);
  pool.release(b);
  assert.equal(pool.stats.created, 1);
  assert.equal(pool.stats.reused, 1);
});

test("createResourcePool deduplicates by key and disposes only at refcount 0", () => {
  let disposed = 0;
  const rp = createResourcePool<{ id: number }>(() => { disposed++; });
  const r1 = rp.acquire("unit-box", () => ({ id: 1 }));
  const r2 = rp.acquire("unit-box", () => ({ id: 2 }));
  assert.strictEqual(r1, r2);
  assert.equal(rp.stats.hits, 1);
  assert.equal(rp.release("unit-box"), false);
  assert.equal(disposed, 0);
  assert.equal(rp.release("unit-box"), true);
  assert.equal(disposed, 1);
});

test("createSharedGeometryPool shares canonical box, rect, line, and sphere geometries", () => {
  const gp = createSharedGeometryPool();
  const b1 = gp.box(1, 2, 3);
  const b2 = gp.box(1, 2, 3);
  const r1 = gp.rect(4, 2);
  const r2 = gp.rect(4, 2);
  const l1 = gp.line(0.05);
  const l2 = gp.line(0.05);
  assert.strictEqual(b1, b2);
  assert.strictEqual(r1, r2);
  assert.strictEqual(l1, l2);
  assert.ok(b1.boundingSphere && b1.boundingSphere.radius > 0);
  assert.equal(gp.stats.unique, 3);
  assert.equal(gp.stats.hits, 3);
});

test("shareBaseGeometry shares vertex/index Attributes across instanced shells and protects base on dispose", () => {
  const gp = createSharedGeometryPool();
  const base = gp.sphere(1, 16, 12);
  const s1 = shareBaseGeometry(base);
  const s2 = gp.share(base);
  assert.strictEqual(s1.attributes.position, base.attributes.position);
  assert.strictEqual(s1.index, base.index);
  assert.strictEqual(s2.attributes.position, base.attributes.position);
  const instAttr = new InstanceAttribute(new Float32Array([1, 2, 3]), 3);
  s1.setAttribute("aCustom", instAttr);
  assert.equal(base.hasAttribute("aCustom"), false);
  assert.equal(s2.hasAttribute("aCustom"), false);
  let disposedAttrs: string[] = [];
  s1.addEventListener("dispose", () => { disposedAttrs = Object.keys(s1.attributes); });
  s1.dispose();
  assert.deepEqual(disposedAttrs, ["aCustom"]);
  assert.ok(base.attributes.position && base.index);
});
