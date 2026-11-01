// The TypeScript side of native/keel/test/vectors/generate_ops.cpp. Keys and envelopes are computed by packages/keel, and a .glb by
// packages/import. A generated plant is held to flora's own op: whatever mode made it, it has to be those bits.
//
// Envelope code hashes with WebCrypto, which is asynchronous, and an op isn't, so every fixed input is worked out once at load.

import { createHash } from "node:crypto";
import { canonical, decodeEnvelope, envelopeDigest, allParts } from "../../packages/keel/src/envelope.ts";
import type { EngineError } from "../../packages/keel/src/engine-errors.ts";
import { generateKey } from "../../packages/keel/src/generate-key.ts";
import { parseGltf } from "../../packages/import/src/gltf.ts";
import { applyPoint } from "../../packages/import/src/math.ts";
import { FLORA_OPS } from "./flora-ops.ts";
import { s, sOf, u, type Op, type Tokens } from "./tokens.ts";

const sha = (b: Uint8Array | string) => `0x${createHash("sha256").update(b).digest("hex")}`;
const hex = (b: Uint8Array) => Buffer.from(b).toString("hex");

interface Part { form: string; name: string; bytes: Uint8Array }

function kenv(id: string, parts: readonly Part[]): Uint8Array {
  const list: Record<string, Array<{ name: string; digest: string; bytes: number }>> = {};
  const sources: Record<string, string> = {};
  const body: Uint8Array[] = [];
  for (const p of parts) {
    const digest = sha(p.bytes);
    (list[p.form] ??= []).push({ name: p.name, digest, bytes: p.bytes.length });
    if (!sources[digest]) body.push(p.bytes);
    sources[digest] = sha("source");
  }
  const manifest = new TextEncoder().encode(canonical({ schema: "keel-envelope@1", id, version: "1.0.0", contract: { exports: ["a"], vectors: sha("vectors") }, parts: list, sources }));
  const head = new Uint8Array(8);
  head.set([0x4b, 0x45, 0x4e, 0x56]);
  new DataView(head.buffer).setUint32(4, manifest.length, true);
  return Buffer.concat([head, manifest, ...body]);
}

const js = new TextEncoder().encode("export const a = 1;\n"), wasm = Uint8Array.of(0, 0x61, 0x73, 0x6d, 1, 0, 0, 0), art = Uint8Array.of(9, 8, 7), rom = Uint8Array.of(1, 2, 3, 4);
const tampered = kenv("keel/tampered", [{ form: "wasm", name: "main", bytes: wasm }]);
tampered[tampered.length - 1]! ^= 1;

export const ENVELOPE_FILES: readonly string[] = [
  kenv("keel/dual", [{ form: "js", name: "main", bytes: js }, { form: "wasm", name: "main", bytes: wasm }]),
  kenv("keel/js", [{ form: "js", name: "main", bytes: js }]),
  kenv("keel/wasm", [{ form: "wasm", name: "main", bytes: wasm }]),
  kenv("keel/assets", [{ form: "assets", name: "pack", bytes: art }, { form: "assets", name: "palette", bytes: rom }]),
  kenv("keel/native", [{ form: "native", name: "gbc", bytes: rom }, { form: "native", name: "n64", bytes: art }]),
  kenv("keel/shared", [{ form: "assets", name: "a", bytes: art }, { form: "assets", name: "b", bytes: art }]),
  kenv("keel/kernels", [{ form: "js", name: "main", bytes: js }, { form: "js", name: "wasm-glue", bytes: art }, { form: "wasm", name: "kernels", bytes: wasm }]),
  kenv("keel/kernels-alone", [{ form: "wasm", name: "kernels", bytes: wasm }]),
  tampered,
  new Uint8Array(3),
].map(hex);

const envelopeAnswers = new Map<string, Tokens>();
for (const file of ENVELOPE_FILES) {
  try {
    const { envelope } = await decodeEnvelope(new Uint8Array(Buffer.from(file, "hex")));
    envelopeAnswers.set(file, [s("ok"), s(envelope.id), s(await envelopeDigest(envelope)), s(allParts(envelope).map(({ form, part }) => `${form}/${part.name}:${part.digest}`).join(";"))]);
  } catch (e) {
    envelopeAnswers.set(file, [s((e as EngineError).code)]);
  }
}

export const KEY_CASES: ReadonlyArray<readonly [string, Record<string, string>, string]> = [
  ["plant", { detail: "1", seed: "3", type: "boxwood" }, "engine-a"],
  ["plant", { detail: "1", seed: "3", type: "boxwood" }, "engine-b"],
  ["plant.leaf[2].art.level[low]", { detail: "1", seed: "3", type: "boxwood" }, "engine-a"],
  ["foliage.art.texture", { seed: "7", size: "16", variants: "4" }, "engine-a"],
  ["hills", { $source: "my.hills", seed: "7" }, "é \" engine"],
];
const keyAnswers = new Map<string, string>();
for (const [path, args, engine] of KEY_CASES) keyAnswers.set(`${path}|${canonical(args)}|${engine}`, await generateKey(path, args, engine));

/** Two named nodes, a child under a turned, scaled parent, and an unnamed mesh. */
export function glbFixture(): Uint8Array {
  const f = (list: number[]) => new Uint8Array(Float32Array.from(list).buffer);
  const cube = (a: number) => f([-a, -a, -a, a, -a, -a, a, a, -a, -a, a, -a, -a, -a, a, a, -a, a, a, a, a, -a, a, a]);
  const indices = new Uint8Array(Uint16Array.from([0, 2, 1, 0, 3, 2, 4, 5, 6, 4, 6, 7]).buffer);
  const bin = Buffer.concat([cube(0.5), cube(0.125), indices]);
  const padded = Buffer.concat([bin, Buffer.alloc((4 - (bin.length % 4)) % 4)]);
  const json = JSON.stringify({
    asset: { version: "2.0" }, scene: 0, scenes: [{ nodes: [0, 2] }],
    nodes: [{ name: "seat", mesh: 0, children: [1], translation: [0, 1.5, 0], rotation: [0, 0.3826834323650898, 0, 0.9238795325112867], scale: [1, 2, 3] }, { name: "legs", mesh: 1, translation: [0.25, -2, 0.1] }, { mesh: 1, matrix: [2, 0, 0, 0, 0, 2, 0, 0, 0, 0, 2, 0, 3, 0, 0, 1] }],
    meshes: [{ primitives: [{ attributes: { POSITION: 0 }, indices: 2 }] }, { primitives: [{ attributes: { POSITION: 1 } }] }],
    accessors: [{ bufferView: 0, componentType: 5126, count: 8, type: "VEC3" }, { bufferView: 1, componentType: 5126, count: 8, type: "VEC3" }, { bufferView: 2, componentType: 5123, count: 12, type: "SCALAR" }],
    bufferViews: [{ buffer: 0, byteLength: 96 }, { buffer: 0, byteOffset: 96, byteLength: 96 }, { buffer: 0, byteOffset: 192, byteLength: 24 }],
    buffers: [{ byteLength: padded.length }],
  });
  const text = Buffer.from(json + " ".repeat((4 - (json.length % 4)) % 4));
  const head = Buffer.alloc(12), a = Buffer.alloc(8), b = Buffer.alloc(8);
  head.write("glTF", 0, "latin1"); head.writeUInt32LE(2, 4); head.writeUInt32LE(12 + 8 + text.length + 8 + padded.length, 8);
  a.writeUInt32LE(text.length, 0); a.write("JSON", 4, "latin1");
  b.writeUInt32LE(padded.length, 0); b.write("BIN\0", 4, "latin1");
  return Buffer.concat([head, a, text, b, padded]);
}

function glbTokens(file: Uint8Array): Tokens {
  const scene = parseGltf(file);
  const raw = JSON.parse(new TextDecoder().decode(file.subarray(20, 20 + Buffer.from(file).readUInt32LE(12)))) as { nodes: Array<{ name?: string }> };
  const parts = new Map<string, { positions: number[]; indices: number[] }>();
  scene.nodes.forEach((node, at) => {
    if (node.mesh === undefined) return;
    const name = raw.nodes[at]!.name || "part";
    const part = parts.get(name) ?? { positions: [], indices: [] };
    parts.set(name, part);
    for (const p of scene.meshes[node.mesh]!.primitives) {
      const base = part.positions.length / 3;
      for (let i = 0; i < p.positions.length; i += 3) part.positions.push(...applyPoint(node.world, [p.positions[i]!, p.positions[i + 1]!, p.positions[i + 2]!]).map(Math.fround));
      for (const v of p.indices) part.indices.push(v + base);
    }
  });
  const out: Tokens = [u(parts.size)];
  for (const [name, p] of parts) out.push(s(name), s(sha(new Uint8Array(Float32Array.from(p.positions).buffer))), s(sha(new Uint8Array(Uint32Array.from(p.indices).buffer))));
  return out;
}

export const GENERATE_OPS: Record<string, Op> = {
  "generate.key": ([path, args, engine]) => [s(keyAnswers.get(`${sOf(path!)}|${sOf(args!)}|${sOf(engine!)}`)!)],
  "generate.plant": ([kind, seed, detail]) => FLORA_OPS["flora.plant"]!([kind!, seed!, detail!]),
  "generate.atlas": ([options]) => FLORA_OPS["flora.atlas"]!([options!]),
  "envelope.read": ([file]) => envelopeAnswers.get(file!.slice(2))!,
  "levels.glb": ([file]) => glbTokens(new Uint8Array(Buffer.from(file!.slice(2), "hex"))),
};
