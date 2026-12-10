// Compare the native baker, a native pack, and both C++ WebAssembly entry points on a fresh shape.
import assert from "node:assert/strict";
import { execFile, execFileSync } from "node:child_process";
import { mkdtemp, readFile, rm, writeFile } from "node:fs/promises";
import { tmpdir } from "node:os";
import { join, resolve } from "node:path";
import { promisify } from "node:util";
import { pathToFileURL } from "node:url";
import { createLoader } from "../native/generate/web/keel-loader.mjs";

const [nativeDir = "native/build/engine/generate", wasmDir = "native/build/wasm/generate"] = process.argv.slice(2);
const native = (tool, ...args) => JSON.parse(execFileSync(resolve(nativeDir, tool), args, { encoding: "utf8" }));
const wasm = async (name) => (await import(pathToFileURL(resolve(wasmDir, name + ".mjs")))).default();
const dir = await mkdtemp(join(tmpdir(), "keel-shape-targets-"));
try {
  const node = { op: "cut", parts: [{ shape: "box" }, { shape: "cylinder", params: { radius: 0.2, height: 2 } }] };
  const definition = join(dir, "shape.json"), target = join(dir, "target.json"), pack = join(dir, "world.pack");
  await writeFile(definition, JSON.stringify(node));
  const { id } = native("keel_generate_tool", "shape-id", definition);
  const paths = [id + "(format:glb)", id + "(format:png,view:four,size:32)"];
  const profile = JSON.stringify({ format: "keel-target@1", id: "hybrid", route: "offchain", generate: "live", forms: ["wasm"],
    prepare: [paths[0] + " generate: build"] });
  await writeFile(target, profile);
  native("keel_generate_tool", "pack", "--target", target, "--shape", definition, "--out", pack);
  const expected = [];
  for (const ext of ["glb", "png"]) {
    const file = join(dir, "shape." + ext);
    native("keel_shape_bake", definition, file, ...(ext === "png" ? ["--view", "four", "--size", "32"] : []));
    expected.push(new Uint8Array(await readFile(file)));
  }
  // Two bakes may race for the same destination. Only one complete pair can be published.
  const bundle = join(dir, "shape.bake");
  const attempts = await Promise.allSettled(Array.from({ length: 2 }, () =>
    promisify(execFile)(resolve(nativeDir, "keel_shape_bake"), [definition, bundle, "--view", "four", "--size", "32"])));
  assert.equal(attempts.filter((attempt) => attempt.status === "rejected").length, 1);
  const receipt = JSON.parse(attempts.find((attempt) => attempt.status === "fulfilled").value.stdout);
  assert.equal(receipt.bytes, expected[0].length + expected[1].length);
  assert.deepEqual(new Uint8Array(await readFile(join(bundle, "model.glb"))), expected[0]);
  assert.deepEqual(new Uint8Array(await readFile(join(bundle, "preview.png"))), expected[1]);
  const model = await wasm("keel_shape_web");
  const mesh = model.meshShape(node, 3);
  assert.deepEqual(model.meshGlb(mesh, "cut"), expected[0]);
  assert.deepEqual(model.meshPng(mesh, "four", 32), expected[1]);
  const pair = model.bakeShape(node, 3, "four", 32);
  assert.equal(pair.triangles, mesh.indices.length / 3);
  assert.equal(receipt.triangles, pair.triangles);
  assert.deepEqual([pair.glb, pair.png], expected);
  assert.throws(() => model.bakeShape(node, 3, "four", 1.5), /invalid PNG size/);
  assert.throws(() => model.bakeShape(node, 3, "missing", 32), /view/);
  const loader = await createLoader({ module: await wasm("keel_generate_web"), profile, pack: await readFile(pack), storage: "none" });
  assert.equal(loader.addShape(node), id);
  const assets = await loader.load(paths);
  assert.deepEqual(assets.map((a) => a.from), ["pack", "generated"]);
  assert.deepEqual(assets.map((a) => a.bytes), expected);
  console.log("Native and WebAssembly GLB and turntable PNG match. The hybrid target used its native pack and live generator.");
} finally { await rm(dir, { recursive: true, force: true }); }
