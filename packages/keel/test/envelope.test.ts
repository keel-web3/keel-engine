import assert from "node:assert/strict";
import { execFileSync } from "node:child_process";
import { createHash } from "node:crypto";
import { existsSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { dirname, join, resolve } from "node:path";
import { test } from "node:test";
import { fileURLToPath } from "node:url";
import { ENGINE_CATALOG_V2_FILE, ENGINE_CATALOG_V2_SCHEMA, catalogV2Text, envelopeOfEntry, upgradeCatalog } from "../src/catalog-v2.ts";
import type { EngineCatalog } from "../src/catalog.ts";
import { EngineError } from "../src/engine-errors.ts";
import { checkEnvelope, checkStripped, decodeEnvelope, encodeEnvelope, envelopeDigest, envelopeForm, makeEnvelope, pickForm, stripEnvelope, verifyParts } from "../src/envelope.ts";
import type { EnvelopeContract, EnvelopeForm, PartInput } from "../src/envelope.ts";
import { compareToRelease, envelopeOf, parseEngineRelease, readableSource, releaseClosure, resolveEngineModules, resolveEnvelopePart, sha256 } from "../src/resolver.ts";

const root = resolve(dirname(fileURLToPath(import.meta.url)), "..", "..", "..");
const refuses = async (code: string, work: () => unknown) => assert.rejects(async () => work(), (e: unknown) => e instanceof EngineError && e.code === code);
const bytes = (text: string) => new TextEncoder().encode(text);
const contract: EnvelopeContract = { exports: ["height"], vectors: `0x${"ab".repeat(32)}` };
const part = (form: EnvelopeForm, text: string, name = "main"): PartInput => ({ form, name, bytes: bytes(text), source: `0x${"cd".repeat(32)}` });
const FORMS: ReadonlyArray<[string, PartInput[]]> = [
  ["dual", [part("js", "js code"), part("wasm", "\0asm code")]],
  ["js-only", [part("js", "js code")]],
  ["wasm-only", [part("wasm", "\0asm code")]],
  ["asset-only", [part("assets", "recipe"), part("assets", "palette", "palette")]],
  ["native-only", [part("native", "rom", "gbc"), part("native", "n64 rom", "n64")]],
];
const catalog1 = () => JSON.parse(readFileSync(join(root, "catalog/catalog.json"), "utf8")) as EngineCatalog;

for (const [name, parts] of FORMS) {
  test(`env.round_trip.${name}`, async () => {
    const { envelope, blobs } = await makeEnvelope({ id: "keel/x", version: "1.2.3", contract, parts });
    assert.equal(envelopeForm(envelope), name);
    const file = await encodeEnvelope(envelope, blobs);
    const back = await decodeEnvelope(file);
    assert.deepEqual(back.envelope, envelope);
    assert.equal(await envelopeDigest(back.envelope), await envelopeDigest(envelope));
    for (const [digest, b] of blobs) assert.deepEqual([...back.blobs.get(digest)!], [...b]);
    assert.deepEqual(await encodeEnvelope(back.envelope, back.blobs), file);
  });
}

test("env.round_trip.same_input_same_bytes", async () => {
  const a = await makeEnvelope({ id: "keel/x", version: "1.0.0", contract, parts: [part("wasm", "w"), part("js", "j")] });
  const b = await makeEnvelope({ id: "keel/x", version: "1.0.0", contract, parts: [part("js", "j"), part("wasm", "w")] });
  assert.deepEqual(await encodeEnvelope(a.envelope, a.blobs), await encodeEnvelope(b.envelope, b.blobs));
});

test("env.round_trip.a_part_shared_between_envelopes", async () => {
  const shared = part("assets", "shared palette", "palette");
  const a = await makeEnvelope({ id: "keel/a", version: "1.0.0", contract, parts: [part("js", "a"), shared] });
  const b = await makeEnvelope({ id: "keel/b", version: "1.0.0", contract, parts: [part("js", "b"), shared] });
  assert.equal(a.envelope.parts.assets![0]!.digest, b.envelope.parts.assets![0]!.digest);
  const one = new Map([...a.blobs, ...b.blobs]);
  await verifyParts(a.envelope, one);
  await verifyParts(b.envelope, one);
});

test("env.tampered_part_refused.every_form", async () => {
  for (const [, parts] of FORMS) {
    const { envelope, blobs } = await makeEnvelope({ id: "keel/x", version: "1.0.0", contract, parts });
    const file = await encodeEnvelope(envelope, blobs);
    file[file.length - 1]! ^= 1;
    await refuses("ENV103", () => decodeEnvelope(file));
    const first = [...blobs.keys()][0]!;
    await refuses("ENV103", () => verifyParts(envelope, new Map([...blobs, [first, bytes("other")]])));
    await refuses("ENV103", () => encodeEnvelope(envelope, new Map([...blobs, [first, bytes("other")]])));
    await refuses("ENV107", () => verifyParts(envelope, new Map()));
  }
});

test("env.tampered_part_refused.by_the_resolver", async () => {
  const entry = catalog1().modules.find((m) => m.id === "keel/core")!;
  await refuses("ENV103", () => resolveEnvelopePart(entry, ["wasm", "js"], async () => bytes("not the module")));
});

test("env.malformed_refused", async () => {
  await refuses("ENV101", () => checkEnvelope({ schema: "other" }));
  await refuses("ENV102", () => checkEnvelope({ schema: "keel-envelope@1", id: "a", version: "1", contract, parts: {}, sources: {} }));
  await refuses("ENV108", () => checkEnvelope({ schema: "keel-envelope@1", id: "a", version: "1", contract, parts: { js: [{ name: "main", digest: `0x${"0".repeat(64)}`, bytes: 1 }] }, sources: {} }));
  await refuses("ENV105", () => decodeEnvelope(Uint8Array.of(1, 2, 3)));
  const { envelope, blobs } = await makeEnvelope({ id: "keel/x", version: "1.0.0", contract, parts: [part("js", "j")] });
  const file = await encodeEnvelope(envelope, blobs);
  await refuses("ENV105", () => decodeEnvelope(Uint8Array.from([...file, 0])));
});

test("env.load_order_is_wasm_then_js_and_a_target_can_force_either", async () => {
  const { envelope } = await makeEnvelope({ id: "keel/x", version: "1.0.0", contract, parts: [part("js", "j"), part("wasm", "w")] });
  assert.equal(pickForm(envelope, ["wasm", "js"]), "wasm");
  assert.equal(pickForm(envelope, ["js"]), "js");
  await refuses("ENV104", () => pickForm(envelope, ["native"]));
});

test("env.strip_keeps_the_contract", async () => {
  const { envelope, blobs } = await makeEnvelope({ id: "keel/x", version: "1.0.0", contract, parts: [part("js", "j"), part("wasm", "w")] });
  const js = stripEnvelope(envelope, ["js"]);
  assert.equal(envelopeForm(js), "js-only");
  assert.deepEqual(js.contract, envelope.contract);
  checkStripped(envelope, js);
  await refuses("ENV106", () => checkStripped(envelope, { ...js, contract: { ...contract, exports: [] } }));
  const stripped = await decodeEnvelope(await encodeEnvelope(js, blobs));
  assert.equal(stripped.blobs.size, 1);
  await refuses("ENV102", () => stripEnvelope(envelope, ["native"]));
});

test("env.cpp_reads_what_ts_writes", async (t) => {
  const tool = ["engine", "env"].map((d) => join(root, "native/build", d, "generate/keel_generate_tool")).find((f) => existsSync(f));
  if (!tool) return t.skip("no native tool built");
  const dir = mkdtempSync(join(tmpdir(), "keel-kenv-"));
  try {
    const { envelope, blobs } = await makeEnvelope({ id: "keel/x", version: "1.0.0", contract, parts: [part("js", "j"), part("wasm", "w"), part("assets", "a", "pack")] });
    const file = join(dir, "x.kenv");
    const written = await encodeEnvelope(envelope, blobs);
    writeFileSync(file, written);
    const got = JSON.parse(execFileSync(tool, ["envelope", file], { encoding: "utf8" })) as { digest: string; parts: unknown[] };
    assert.equal(got.digest, await envelopeDigest(envelope));
    assert.equal(got.parts.length, 3);
    written[written.length - 1]! ^= 1;
    writeFileSync(file, written);
    assert.throws(() => execFileSync(tool, ["envelope", file], { stdio: "pipe" }), /ENV103/);
  } finally { rmSync(dir, { recursive: true }); }
});

// ---- old catalogs

test("catalog.old_catalog_is_byte_identical_to_the_baseline", () => {
  // sha256 of catalog/catalog.json at 0946b05, the branch point, with keel/render's
  // recipe and receipt digests moved by the pinned gzip. Its output digest did not move.
  const sha = createHash("sha256").update(readFileSync(join(root, "catalog/catalog.json"))).digest("hex");
  assert.equal(sha, "0259338c302ce0d1bcab22769d876243e0b7cf40e101f5a0677b6b0ded41bc0f");
});

test("catalog.old_catalog_resolves_unchanged", async () => {
  const release = catalog1();
  assert.equal(release.schema, "keel-engine-module-catalog@1");
  assert.equal(parseEngineRelease(release), release);
  assert.ok(release.modules.length >= 56);
  const closure = releaseClosure(release, ["keel/terrain"]).map((m) => m.id);
  assert.ok(closure.includes("keel/core") && closure.includes("keel/runtime"));
  const local = release.modules.map((m) => ({ id: m.id, version: m.version, outputDigest: m.output.digest }));
  assert.ok(compareToRelease(release, local).every((r) => r.status === "match"));
  const resolved = await resolveEngineModules(release, "all", { chainId: 11155111, local });
  assert.equal(resolved.length, release.modules.length);
  for (const r of resolved) { assert.equal(r.onchain, "not-deployed"); assert.equal(r.local, "match"); assert.equal(r.bytes, null); }
});

test("catalog.old_entries_resolve_through_envelopes", async () => {
  const entry = { ...catalog1().modules[0]! };
  const body = bytes("module bytes");
  const digest = await sha256(body);
  const old = { ...entry, output: { digest, byteLength: body.length } };
  const got = await resolveEnvelopePart(old, ["wasm", "js"], async (d) => { assert.equal(d, digest); return body; });
  assert.equal(got.form, "js");
  assert.deepEqual(envelopeOf(old), envelopeOfEntry(old));
});

test("catalog.v2_keeps_every_v1_field_and_adds_an_envelope", async () => {
  const v1 = catalog1(), v2 = upgradeCatalog(v1);
  assert.equal(v2.schema, ENGINE_CATALOG_V2_SCHEMA);
  assert.deepEqual(parseEngineRelease(JSON.parse(catalogV2Text(v2))), JSON.parse(catalogV2Text(v2)));
  v2.modules.forEach((m, i) => {
    const { envelope, ...rest } = m;
    assert.deepEqual(rest, v1.modules[i]);
    assert.equal(envelope.parts.js![0]!.digest, m.output.digest);
    assert.equal(envelope.sources[m.output.digest], m.sourceDigest);
    assert.equal(envelopeForm(envelope), "js-only");
  });
  assert.deepEqual(readableSource(v2 as unknown as EngineCatalog, "keel/core"), readableSource(v1, "keel/core"));
  const local = v1.modules.map((m) => ({ id: m.id, version: m.version, outputDigest: m.output.digest }));
  const [a, b] = await Promise.all([resolveEngineModules(v1, "all", { chainId: 1, local }), resolveEngineModules(v2 as unknown as EngineCatalog, "all", { chainId: 1, local })]);
  assert.deepEqual(a.map((m) => [m.id, m.digest, m.local]), b.map((m) => [m.id, m.digest, m.local]));
  // With the kernels that earned it added, which changes nothing above: dual.test.ts holds them to the bytes of @1.
  assert.equal(readFileSync(join(root, ENGINE_CATALOG_V2_FILE), "utf8"), catalogV2Text(upgradeCatalog(v1, JSON.parse(readFileSync(join(root, "catalog/parts/index.json"), "utf8")))));
});

test("catalog.v2_refuses_an_envelope_naming_other_bytes", () => {
  const v2 = upgradeCatalog(catalog1());
  const entry = { ...v2.modules[0]!, output: { digest: `0x${"1".repeat(64)}`, byteLength: 1 } };
  assert.throws(() => parseEngineRelease({ ...v2, modules: [entry] }), /other bytes/);
});
