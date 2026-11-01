// One module's measurement, in its own process: node tools/trial/run.mjs <module> <wasm> <glue.mjs> [--cold js|wasm].
// Prints one JSON line. Every kernel runs through the real TypeScript export and through the glue, on the same input, and the two results
// must be equal to the bit. Speed is the median of rounds that take turns, so a noisy machine hits both forms alike.
import { readFileSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath, pathToFileURL } from "node:url";
import { createHash } from "node:crypto";
import { startPart } from "../../native/parts/glue/kp.mjs";

const root = resolve(dirname(fileURLToPath(import.meta.url)), "..", "..");
const [slug, wasmPath, gluePath, ...rest] = process.argv.slice(2);
const coldForm = rest[0] === "--cold" ? rest[1] : null, coldKernel = rest[2];
const ROUNDS = 9, MIN_MS = 60;

const spec = (await import(pathToFileURL(join(root, "tools/trial", `${slug}.mjs`)).href)).default;
const now = () => performance.now();
export function canonBytes(v) {
  if (ArrayBuffer.isView(v)) return Buffer.from(v.buffer, v.byteOffset, v.byteLength);
  return Buffer.from(JSON.stringify(v, (_, x) => (ArrayBuffer.isView(x) ? { $: x.constructor.name, h: createHash("sha256").update(Buffer.from(x.buffer, x.byteOffset, x.byteLength)).digest("hex") } : typeof x === "number" && !Number.isFinite(x) ? String(x) : Object.is(x, -0) ? "-0" : x)));
}
const hash = (v) => createHash("sha256").update(canonBytes(v)).digest("hex").slice(0, 16);

async function setup() {
  const js = await (spec.load ? spec.load(root) : import(pathToFileURL(join(root, "packages", slug, "src", "index.ts")).href));
  return js;
}

if (coldForm) {
  // A fresh process: what the first use costs, load included.
  const t0 = now();
  const js = await setup();
  const t1 = now();
  // The JavaScript form starts the part too, because a kernel's set-up may use it, but only the WebAssembly form is charged for that.
  const t = now();
  const kp = await startPart(readFileSync(wasmPath));
  const glue = (await import(pathToFileURL(gluePath).href)).overrides(kp, js);
  const t2 = now();
  const k = spec.kernels.find((x) => x.name === coldKernel);
  const made = await k.make(js, glue, kp);
  const t3 = now();
  const r = coldForm === "wasm" ? await made.runWasm() : await made.runJs();
  const t4 = now();
  console.log(JSON.stringify({ importMs: t1 - t0, startMs: coldForm === "wasm" ? t2 - t : 0, firstMs: t4 - t3, hash: hash(r) }));
  process.exit(0);
}

if (rest[0] === "--verify") {
  // A trimmed part has lost its repeat entries. A kernel's set-up may still prepare one, so those calls do nothing here.
  const names = rest[1].split("|"), js = await setup(), kp = await startPart(readFileSync(wasmPath));
  const real = kp.x;
  kp.x = new Proxy(real, { get: (t, k) => t[k] ?? (() => 0) });
  // A trimmed glue has only what earned its place. A check may also use a neighbour, which is then JavaScript, as on a host.
  const glue = { ...js, ...(await import(pathToFileURL(gluePath).href)).overrides(kp, js) };
  const out = [];
  for (const k of spec.kernels.filter((x) => names.includes(x.name))) {
    const made = await k.make(js, glue, kp);
    const a = await made.runJs(), b = await made.runWasm();
    out.push({ name: k.name, equal: canonBytes(a).equals(canonBytes(b)), checked: made.check ? await made.check() : 0 });
  }
  console.log(JSON.stringify(out));
  process.exit(0);
}

const js = await setup();
const t0 = now();
const kp = await startPart(readFileSync(wasmPath));
const startMs = now() - t0;
const glue = (await import(pathToFileURL(gluePath).href)).overrides(kp, js);

// Nothing crossing: the price of a call by itself.
const nops = 2_000_000;
let nopSum = 0;
const nopRuns = [];
for (let r = 0; r < 7; r += 1) { const a = now(); for (let i = 0; i < nops; i += 1) nopSum += kp.x.kp_nop(i); nopRuns.push((now() - a) / nops * 1e6); }
nopRuns.sort((a, b) => a - b);

const median = (l) => { const s = [...l].sort((a, b) => a - b); return s[s.length >> 1]; };
async function timed(f, n) { const a = now(); for (let i = 0; i < n; i += 1) await f(); return now() - a; }
const syncTimed = (f, n) => { const a = now(); for (let i = 0; i < n; i += 1) f(); return now() - a; };

const out = [];
for (const k of spec.kernels) {
  const made = await k.make(js, glue, kp);
  const a = await made.runJs(), b = await made.runWasm();
  const equal = canonBytes(a).equals(canonBytes(b));
  const checked = made.check ? await made.check() : 0;
  // Warm up both, then size the batch so a round takes MIN_MS on the slower form.
  let n = 1, tJs = 0, tWasm = 0;
  for (;;) { tJs = syncTimed(made.runJs, n); tWasm = syncTimed(made.runWasm, n); if (Math.max(tJs, tWasm) >= MIN_MS || n > 1 << 24) break; n *= 2; }
  const js1 = [], wasm1 = [], in1 = [];
  for (let r = 0; r < ROUNDS; r += 1) {
    js1.push(syncTimed(made.runJs, n) / n);
    wasm1.push(syncTimed(made.runWasm, n) / n);
    if (made.inner) { const c = now(); made.inner(n); in1.push((now() - c) / n); }
  }
  const jsMs = median(js1), wasmMs = median(wasm1), innerMs = made.inner ? median(in1) : null;
  out.push({ name: k.name, workload: k.workload, equal, checked, hash: hash(a), batch: n, jsUs: jsMs * 1e3, wasmUs: wasmMs * 1e3, innerUs: innerMs === null ? null : innerMs * 1e3, spreadJs: (Math.max(...js1) - Math.min(...js1)) / jsMs, spreadWasm: (Math.max(...wasm1) - Math.min(...wasm1)) / wasmMs });
}
console.log(JSON.stringify({ id: spec.id, startMs, nopNs: nopRuns[3], kernels: out, sink: nopSum > 0 }));
