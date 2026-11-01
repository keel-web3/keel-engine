// A module's own contract vectors through its dual form: node tools/trial/contract.mjs <package dir> <wasm> <glue.mjs>
// The shipped JavaScript bytes run, and the part's overrides replace their exports, exactly as a host loading the dual envelope does. Every
// vector `keel module test` runs against the JavaScript has to give the same answer here. Prints one JSON line.
import { readFileSync, readdirSync } from "node:fs";
import { join, resolve } from "node:path";
import { pathToFileURL } from "node:url";
import vm from "node:vm";
import { startPart } from "../../native/parts/glue/kp.mjs";

const [dir, wasmPath, gluePath] = process.argv.slice(2);
const pkg = resolve(dir);
const shipped = readdirSync(join(pkg, "dist")).find((f) => f.endsWith(".min.js"));
const bytes = readFileSync(join(pkg, "dist", shipped), "utf8");
const { overrides } = await import(pathToFileURL(gluePath).href);
const vectors = (await import(pathToFileURL(join(pkg, "test/vectors.mjs")).href)).default;
const canon = (await import(pathToFileURL(resolve("packages/keel/src/vectors.ts")).href)).canonical;
let replaced = [];
const wrap = async (api) => {
  const made = overrides(await startPart(readFileSync(wasmPath)), api);
  replaced = Object.keys(made);
  return { ...api, ...made };
};
const engine = globalThis.KEEL_ENGINE;
if (engine) {
  const define = engine.define.bind(engine);
  engine.define = (manifest, factory) => define(manifest, async (ctx) => wrap(await factory(ctx)));
  vm.runInThisContext(bytes);
} else {
  // keel/runtime is the engine itself: its bytes put the engine on the page, and vectors read the api from there.
  vm.runInThisContext(bytes);
  const page = globalThis.KEEL_ENGINE, get = page.get.bind(page), self = "keel/runtime";
  await page.start?.();
  const api = await wrap(get(self));
  page.get = (id) => (id === self ? api : get(id));
}
const failures = [];
for (const v of vectors) {
  let got;
  try { got = await v.run(); } catch (e) { got = `threw: ${e.message}`; }
  if (canon(got) !== canon(JSON.parse(JSON.stringify(v.expect)))) failures.push(v.name);
}
console.log(JSON.stringify({ vectors: vectors.length, failures, replaced }));
process.exit(0);
