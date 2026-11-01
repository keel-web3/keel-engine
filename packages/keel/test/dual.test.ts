// Dual envelopes for real: the bytes in catalog/parts, reached through catalog-v2.json as a host reaches them.
import assert from "node:assert/strict";
import { existsSync, readFileSync, readdirSync } from "node:fs";
import { dirname, join } from "node:path";
import { test } from "node:test";
import { fileURLToPath, pathToFileURL } from "node:url";
import { startKernels } from "../src/dual.ts";
import { GLUE_PART, KERNELS_PART, decodeEnvelope, encodeEnvelope, envelopeForm, sha256, stripEnvelope } from "../src/envelope.ts";
import type { EngineCatalogV2 } from "../src/catalog-v2.ts";
import { parseEngineRelease, resolveEnvelopeRun } from "../src/resolver.ts";

const root = join(dirname(fileURLToPath(import.meta.url)), "..", "..", "..");
const json = (file: string) => JSON.parse(readFileSync(join(root, file), "utf8"));
const v2 = json("catalog/catalog-v2.json") as EngineCatalogV2;
const v1 = json("catalog/catalog.json");
const index = json("catalog/parts/index.json") as { modules: Array<{ id: string; kernels: string[]; wasm: { file: string; digest: string }; glue: { file: string; digest: string } }> };
const byId = new Map(index.modules.map((d) => [d.id, d]));
const shipped = (id: string): Uint8Array => { const dir = join(root, "packages", id.split("/")[1]!, "dist"); return readFileSync(join(dir, readdirSync(dir).find((f) => f.endsWith(".min.js"))!)); };
const reader = (d: (typeof index.modules)[number]) => async (digest: string): Promise<Uint8Array> => (digest === d.wasm.digest ? readFileSync(join(root, d.wasm.file)) : digest === d.glue.digest ? readFileSync(join(root, d.glue.file)) : shipped(d.id));

test("dual.every_module_earned_it_and_only_those", () => {
  assert.ok(index.modules.length > 0);
  for (const m of v2.modules) assert.equal(envelopeForm(m.envelope), byId.has(m.id) ? "dual" : "js-only", m.id);
  parseEngineRelease(v2);
});

test("dual.js_parts_are_the_catalog_bytes", () => {
  for (const m of v2.modules) {
    const one = v1.modules.find((x: { id: string }) => x.id === m.id);
    assert.deepEqual({ ...m, envelope: undefined }, { ...one, envelope: undefined });
    assert.equal(m.envelope.parts.js![0]!.digest, one.output.digest);
  }
});

test("dual.parts_hash_to_their_digests_and_round_trip", async () => {
  for (const d of index.modules) {
    const entry = v2.modules.find((m) => m.id === d.id)!;
    const wasm = readFileSync(join(root, d.wasm.file)), glue = readFileSync(join(root, d.glue.file));
    assert.equal(await sha256(wasm), d.wasm.digest);
    assert.equal(await sha256(glue), d.glue.digest);
    const js = new Uint8Array(Buffer.from("x"));
    const fake = { ...entry.envelope, parts: { ...entry.envelope.parts, js: [{ name: "main", digest: await sha256(js), bytes: 1 }, entry.envelope.parts.js![1]!] }, sources: { ...entry.envelope.sources, [await sha256(js)]: "0x" } };
    const blobs = new Map<string, Uint8Array>([[await sha256(js), js], [d.wasm.digest, wasm], [d.glue.digest, glue]]);
    const back = await decodeEnvelope(await encodeEnvelope(fake, blobs));
    assert.equal(envelopeForm(back.envelope), "dual");
  }
});

test("dual.a_tampered_kernel_is_refused", async () => {
  const d = index.modules[0]!, entry = v2.modules.find((m) => m.id === d.id)!;
  const read = async (digest: string) => {
    const b = new Uint8Array(await reader(d)(digest));
    if (digest === d.wasm.digest) b[b.length - 1]! ^= 1;
    return b;
  };
  await assert.rejects(resolveEnvelopeRun(entry, ["wasm", "js"], read), (e: { code?: string }) => e.code === "ENV103");
});

test("dual.kernels_cannot_stand_alone", async () => {
  const entry = v2.modules.find((m) => m.id === index.modules[0]!.id)!;
  assert.throws(() => stripEnvelope(entry.envelope, ["wasm"]), (e: { code?: string }) => e.code === "ENV109");
  const js = stripEnvelope(entry.envelope, ["js"]);
  assert.deepEqual(js.parts.js!.map((p) => p.name), ["main"]);
  assert.equal(entry.envelope.parts.wasm![0]!.name, KERNELS_PART);
  assert.equal(entry.envelope.parts.js![1]!.name, GLUE_PART);
});

test("dual.a_host_gets_all_three_parts_and_the_kernels_keep_the_surface", async () => {
  for (const d of index.modules) {
    const entry = v2.modules.find((m) => m.id === d.id)!;
    const src = join(root, "packages", d.id.split("/")[1]!, "src/index.ts");
    if (!existsSync(src)) continue;
    const api = (await import(pathToFileURL(src).href)) as Record<string, unknown>;
    const run = await resolveEnvelopeRun(entry, ["wasm", "js"], reader(d));
    assert.equal(run.form, "wasm");
    const started = await startKernels(run, { ...api });
    for (const name of d.kernels) assert.notEqual(started[name], api[name], `${d.id} ${name}`);
    assert.deepEqual(Object.keys(started).sort(), Object.keys(api).sort());
    assert.equal((await resolveEnvelopeRun(entry, ["js"], reader(d))).form, "js");
  }
});
