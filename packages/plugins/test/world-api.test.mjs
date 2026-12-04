import assert from "node:assert/strict";
import { createServer } from "node:http";
import { mkdtemp, rm } from "node:fs/promises";
import { tmpdir } from "node:os";
import { join } from "node:path";
import test from "node:test";
import { openWorldApi } from "../src/world-api.mjs";
import { applyWorldUpdate, registerShapeCalls, worldClient, worldShape } from "../src/world-client.mjs";

async function host(stateFile, databaseFile) {
  const api = await openWorldApi({ stateFile, databaseFile, allowedOrigins: ["https://game.example"], authorize(req, op) {
    const role = req.headers.authorization;
    return role === "owner" || (role === "reader" && op.kind === "read");
  } });
  const server = createServer(api.handle);
  await new Promise((resolve) => server.listen(0, "127.0.0.1", resolve));
  const url = "http://127.0.0.1:" + server.address().port + "/keel";
  const client = (role) => worldClient(url, { headers: { authorization: role } });
  return { api, url, owner: client("owner"), reader: client("reader"), async close() {
    await api.close();
    await new Promise((resolve) => server.close(resolve));
  } };
}

test("an outside call updates two games and a restarted world serves the last revision", async (t) => {
  const dir = await mkdtemp(join(tmpdir(), "keel-world-api-"));
  const file = join(dir, "state.json");
  let h = await host(file);
  t.after(async () => { await h.close(); await rm(dir, { recursive: true, force: true }); });
  const identify = (node) => {
    if (!node?.shape) throw new Error("Missing shape");
    return "id-" + node.shape;
  };
  let generations = 0;
  registerShapeCalls(h.api, { identify, generate: async () => { generations++; return { shape: "gear" }; } });
  assert.deepEqual((await h.owner.calls()).calls.map((m) => m.name), ["shape.define", "shape.generate"]);
  const input = { slot: "gate", prompt: "Make a gear" };
  const refuses = (status) => (e) => e.status === status;
  await assert.rejects(h.reader.call("shape.generate", input, 0), refuses(403));
  await assert.rejects(h.owner.call("shape.generate", { ...input, slot: "/" }, 0), refuses(422));
  await assert.rejects(h.owner.call("shape.define", { slot: "gate", node: {} }, 0), refuses(422));
  assert.equal(generations, 0);
  const watching = Promise.all([h.reader.updates(0), h.owner.updates(0)]);
  const writers = await Promise.allSettled([h.owner.call("shape.generate", input, 0), h.owner.call("shape.generate", input, 0)]);
  assert.equal(writers.filter((w) => w.status === "fulfilled").length, 1);
  assert.equal(writers.find((w) => w.status === "rejected").reason.status, 409);
  assert.equal(generations, 1);
  const [a, b] = await watching;
  assert.deepEqual(a, b);
  const world = new Map();
  applyWorldUpdate(world, a);
  assert.equal(worldShape({ addShape: identify }, world, "gate"), "id-gear");
  const next = h.reader.updates(a.revision);
  await h.owner.call("shape.define", { slot: "wheel", node: { shape: "gear" } }, 1);
  assert.deepEqual((await next).changes[0].set, { "assets/wheel": "id-gear" });
  const expected = await h.reader.state();
  await h.close();
  h = await host(file);
  assert.deepEqual(await h.reader.updates(0), expected);
});

test("explicit browser origins, custom calls, removals and old cursors", async (t) => {
  const h = await host();
  t.after(h.close);
  const preflight = (origin) => fetch(h.url + "/calls/sample.set", { method: "OPTIONS", headers: { origin } });
  assert.equal((await preflight("https://game.example")).headers.get("access-control-allow-origin"), "https://game.example");
  assert.equal((await preflight("https://other.example")).status, 403);
  const remove = h.api.register("sample.set", "Set or clear a counter", async (n) =>
    n === null ? { remove: ["counter"] } : { set: { counter: n } });
  for (let i = 0; i < 65; i++) await h.owner.call("sample.set", i, i);
  assert.deepEqual(await h.reader.updates(0), { revision: 65, values: { counter: 64 } });
  const world = new Map([["counter", 64]]);
  const stream = h.reader.watch({ after: 65 });
  const waiting = stream.next();
  await h.owner.call("sample.set", null, 65);
  applyWorldUpdate(world, (await waiting).value);
  await stream.return();
  assert.equal(world.size, 0);
  remove();
  await assert.rejects(h.owner.call("sample.set", 1, 66), (e) => e.status === 404);
});

test("readers with different cursors see the right edits through the history boundary", async (t) => {
  const h = await host();
  t.after(h.close);
  h.api.register("edit", "Set the value", async (value) => ({ set: { value } }));
  const change = (revision) => ({ revision, set: { value: revision }, remove: [] });
  for (let i = 1; i <= 66; ++i) await h.owner.call("edit", i, i - 1);
  assert.deepEqual(await h.reader.updates(1), { revision: 66, values: { value: 66 } });
  assert.deepEqual((await h.reader.updates(2)).changes, Array.from({ length: 64 }, (_, i) => change(i + 3)));
  for (const after of [65, 64, 65]) {
    const changes = after === 65 ? [change(66)] : [change(65), change(66)];
    assert.deepEqual(await h.reader.updates(after), { revision: 66, changes });
  }
  await h.owner.call("edit", 67, 66);
  assert.deepEqual(await h.reader.updates(66), { revision: 67, changes: [change(67)] });
});

test("shutdown releases an update request still awaiting authorization", async (t) => {
  const entered = Promise.withResolvers(), permit = Promise.withResolvers();
  const api = await openWorldApi({ authorize() { entered.resolve(); return permit.promise; } });
  const server = createServer(api.handle);
  await new Promise((resolve) => server.listen(0, "127.0.0.1", resolve));
  t.after(() => { server.closeAllConnections(); return new Promise((resolve) => server.close(resolve)); });
  const reading = fetch("http://127.0.0.1:" + server.address().port + "/keel/updates?after=0",
    { signal: AbortSignal.timeout(5000) });
  await entered.promise;
  await api.close();
  permit.resolve(true);
  assert.equal((await reading).status, 503);
});

test("SQLite commits changed keys and the revision together, then restores them on restart", async (t) => {
  const dir = await mkdtemp(join(tmpdir(), "keel-world-db-"));
  const db = join(dir, "world.sqlite");
  let h = await host(undefined, db);
  t.after(async () => { await h.close(); await rm(dir, { recursive: true, force: true }); });
  h.api.register("edit", "Write a patch", async (patch) => patch);
  await h.owner.call("edit", { set: { constructor: "old", gate: { mesh: "gear" } } }, 0);
  await h.owner.call("edit", { remove: ["constructor"], set: { ["__proto__"]: 1, gate: { mesh: "arch" } } }, 1);
  await assert.rejects(h.owner.call("edit", { remove: ["gate"] }, 1), (e) => e.status === 409);
  const expected = { revision: 2, values: { ["__proto__"]: 1, gate: { mesh: "arch" } } };
  assert.deepEqual(await h.reader.state(), expected);
  await h.close();
  h = await host(undefined, db);
  assert.deepEqual(await h.reader.state(), expected);
});
