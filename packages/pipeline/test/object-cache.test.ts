import test from "node:test";
import assert from "node:assert/strict";
import { createObjectCache } from "../src/index.ts";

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
