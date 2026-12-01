import test from "node:test";
import assert from "node:assert/strict";
import { createObjectCache, packTypedBundle, unpackTypedBundle } from "../src/index.ts";

test("packTypedBundle / unpackTypedBundle round-trips aligned typed arrays losslessly", () => {
  const pos = new Float32Array([1.5, -2.25, 3.75, 0, 1, -1]);
  const idx = new Uint32Array([0, 1, 2, 2, 1, 0]);
  const bones = new Uint16Array([1, 2, 3, 4]);
  const flags = new Uint8Array([7, 42, 255]);
  const packed = packTypedBundle({ pos, idx, bones, flags });
  const out = unpackTypedBundle(packed);
  assert.deepEqual(Array.from(out.pos as Float32Array), Array.from(pos));
  assert.deepEqual(Array.from(out.idx as Uint32Array), Array.from(idx));
  assert.deepEqual(Array.from(out.bones as Uint16Array), Array.from(bones));
  assert.deepEqual(Array.from(out.flags as Uint8Array), Array.from(flags));
});

test("createObjectCache shares built objects and invalidates dependents when a source file updates", async () => {
  const backing = new Map<string, any>();
  const cache = createObjectCache<{ id: string; n: number }>({
    maxEntries: 8,
    store: {
      get: (k) => backing.get(k),
      set: (k, v) => { backing.set(k, v); },
      delete: (k) => { backing.delete(k); },
    },
  });

  let builds = 0;
  cache.setSourceVersion("src/car.ts", "v1");
  cache.setSourceVersion("src/driver.ts", "v1");

  const a = cache.getOrBuild("car:redline", () => ({ id: "redline", n: ++builds }), ["src/car.ts"]);
  const a2 = cache.getOrBuild("car:redline", () => ({ id: "redline", n: ++builds }), ["src/car.ts"]);
  assert.strictEqual(a, a2);
  assert.equal(builds, 1);

  const d = await cache.getOrBuildAsync("driver:her", () => ({ id: "her", n: ++builds }), ["src/driver.ts"]);
  assert.equal(d.n, 2);

  // Updating car.ts invalidates car:redline only; driver:her stays cached
  const dropped = cache.setSourceVersion("src/car.ts", "v2");
  assert.deepEqual(dropped, ["car:redline"]);
  assert.equal(cache.get("car:redline"), undefined);
  assert.strictEqual(cache.get("driver:her"), d);

  const a3 = cache.getOrBuild("car:redline", () => ({ id: "redline", n: ++builds }), ["src/car.ts"]);
  assert.equal(a3.n, 3);
  assert.equal(cache.stats.invalidations, 1);
  assert.ok(cache.stats.hits >= 2);
});
