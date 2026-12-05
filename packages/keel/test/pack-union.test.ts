// Scenes declare packs; the manifest resolver brings the union, once.
//
// A scene is a manifest whose `needs` names packs. closureOf walks needs (and contract providers) and keeps each
// module id once; bundleModule links every other engine module by id (ctx.use) instead of inlining it. So a module two
// packs share is bundled once in a scene that declares both, and a scene that declares one pack carries nothing of the
// other. This measures it on the engine's own packs: packs/humans (people) and packs/vehicles (generated cars).
import { test } from "node:test";
import assert from "node:assert/strict";
import vm from "node:vm";
import { dirname, resolve } from "node:path";
import { fileURLToPath } from "node:url";
import { bundleModule, closureOf, readWorkspace, resolveModules } from "@keel-engine/keel";
import type { WorkspaceModule } from "@keel-engine/keel";
import { defineManifest } from "@keel-engine/runtime";

const root = resolve(dirname(fileURLToPath(import.meta.url)), "..", "..", "..");
const engine = await readWorkspace(root);
const scene = (id: string, needs: string[]): WorkspaceModule =>
  ({ manifest: defineManifest({ id, version: "0.0.1", kind: "game", needs }), packageName: `@test/${id}`, dir: root, origin: "project" });
const PEOPLE = scene("scenes/walk-only", ["packs/humans@^1"]);
const CARS = scene("scenes/cars-only", ["packs/vehicles@^1"]);
const BAY = scene("scenes/bay07", ["packs/humans@^1", "packs/vehicles@^1"]);
const workspace = [...engine, PEOPLE, CARS, BAY];

const sizes = new Map<string, number>();
async function bytesOf(id: string) {
  if (!sizes.has(id)) sizes.set(id, (await bundleModule(workspace.find((w) => w.manifest.id === id)!, workspace)).bytes.byteLength);
  return sizes.get(id)!;
}
/** The engine modules a scene's document carries (the scene's own entry excluded), resolved and ordered. */
function modulesOf(s: WorkspaceModule) {
  const closure = closureOf(s.manifest.id, workspace);
  const r = resolveModules(closure.map((c) => c.manifest));
  assert.ok(r.ok, r.problems.map((p) => `${p.module}: ${p.detail}`).join("\n"));
  return r.order.filter((id) => id !== s.manifest.id);
}
const total = async (ids: string[]) => { let n = 0; for (const id of ids) n += await bytesOf(id); return n; };

test("a people-only scene resolves people and nothing of vehicles", async () => {
  const ids = modulesOf(PEOPLE);
  assert.ok(ids.includes("packs/humans") && ids.includes("keel/entity"));
  for (const id of ["packs/vehicles", "keel/vehicle", "keel/bake"]) assert.ok(!ids.includes(id), `walk-only scene pulls ${id}`);
  console.log(`walk-only: ${ids.length} modules, ${await total(ids)} B: ${ids.join(" ")}`);
});

test("people + vehicles resolve to the union, each shared module once, bytes = sum - shared", async () => {
  const people = modulesOf(PEOPLE), cars = modulesOf(CARS), bay = modulesOf(BAY);
  assert.equal(new Set(bay).size, bay.length, "a module appears twice");
  assert.deepEqual([...bay].sort(), [...new Set([...people, ...cars])].sort());
  const shared = people.filter((id) => cars.includes(id));
  assert.ok(shared.length > 0, "the packs share engine modules");
  const [p, c, b, s] = [await total(people), await total(cars), await total(bay), await total(shared)];
  assert.equal(b, p + c - s);
  console.log(`people ${p} B + vehicles ${c} B = ${p + c} B; bay07 (both) ${b} B; shared once: ${shared.join(" ")} (${s} B saved)`);
});

test("each pack is callable on its own: bundled singly it starts on a page", async () => {
  for (const id of ["packs/humans", "packs/vehicles"]) {
    const closure = closureOf(id, workspace);
    const r = resolveModules(closure.map((c) => c.manifest));
    assert.ok(r.ok, r.problems.map((x) => `${x.module}: ${x.detail}`).join("\n"));
    const page: Record<string, unknown> = { console, TextEncoder, TextDecoder, atob, btoa };
    page["globalThis"] = page;
    vm.createContext(page);
    for (const m of r.order) vm.runInContext((await bundleModule(closure.find((c) => c.manifest.id === m)!, workspace)).code, page);
    const keel = page["KEEL_ENGINE"] as { start(): Promise<unknown>; get(id: string): Record<string, unknown> };
    await keel.start();
    assert.ok(Object.keys(keel.get(id)).length > 0, `${id} has an API on its own`);
  }
});
