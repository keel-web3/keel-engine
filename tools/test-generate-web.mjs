#!/usr/bin/env node
// Proves first_run in real browser storage, and the fallback. Runs a local page in headless Chrome twice on one profile folder:
//   gen.web.first_run_fills_storage      first visit generates and stores
//   gen.web.second_run_reads_storage     second visit, same profile, reads every entry back
//   gen.web.bits_equal_native            digests equal keel_generate_tool's
//   gen.web.modes_equal                  live, first_run and build give the same bits
//   gen.web.no_storage_falls_back_live   a sandboxed frame with no storage still loads
//   gen.web.tampered_entry_regenerates   a bad stored entry is thrown out, not used
// It also measures IndexedDB against the origin file store, which decides what "best" means in keel-loader.mjs.
//
//   node tools/test-generate-web.mjs <wasm build dir> <native tool> [--chrome path]
import { execFileSync, spawn } from "node:child_process";
import { mkdtempSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { createServer } from "node:http";
import { tmpdir } from "node:os";
import { join, resolve } from "node:path";

const [wasmDir, tool] = process.argv.slice(2).map((p) => resolve(p));
const chrome = process.env.CHROME ?? "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome";
const root = resolve(import.meta.dirname, "..");
const PATHS = ["hills(seed: 1)", "hills(seed: 2)", "plant(type: boxwood, seed: 3)", "plant(type: boxwood, seed: 3).art.level[low]", "foliage(seed: 7).art.texture"];
const web = readFileSync(join(root, "recipes/targets/web.json"), "utf8");

const PAGE = `<!doctype html><meta charset="utf-8"><script type="module">
import create from "/keel_generate_web.mjs";
import { createLoader, indexedDbStore, fileStore } from "/keel-loader.mjs";
const q = new URLSearchParams(location.search), step = q.get("step");
const post = (body) => fetch("/result", { method: "POST", body: JSON.stringify(body) });
const hex = async (b) => [...new Uint8Array(await crypto.subtle.digest("SHA-256", b))].map((x) => x.toString(16).padStart(2, "0")).join("");
const load = async (storage, generate, paths) => {
  const profile = JSON.stringify({ ...JSON.parse(${JSON.stringify(web)}), generate });
  const module = await create();
  const pack = q.get("pack") ? new Uint8Array(await (await fetch("/generated.pack")).arrayBuffer()) : null;
  const loader = await createLoader({ module, profile, pack, storage });
  const t = performance.now();
  const results = await loader.load(paths);
  const ms = performance.now() - t;
  return { store: loader.store, engine: loader.engine, ms, results: await Promise.all(results.map(async (r) => ({ path: r.path, key: r.key, from: r.from, bytes: r.bytes.length, sha256: await hex(r.bytes) }))) };
};
const measure = async () => {
  const out = {};
  for (const size of [4096, 262144, 2097152]) for (const [name, open] of [["indexeddb", indexedDbStore], ["opfs", fileStore]]) {
    const store = await open(); await store.clear();
    const bytes = new Uint8Array(size); crypto.getRandomValues(bytes.subarray(0, Math.min(size, 65536)));
    const n = size > 1e6 ? 8 : 64;
    const t0 = performance.now();
    for (let i = 0; i < n; i += 1) await store.put("k" + i, bytes);
    const t1 = performance.now();
    for (let i = 0; i < n; i += 1) await store.get("k" + i);
    const t2 = performance.now();
    await store.clear();
    out[name + "." + size] = { entries: n, writeMs: (t1 - t0) / n, readMs: (t2 - t1) / n };
  }
  return out;
};
const paths = ${JSON.stringify(PATHS)};
try {
  if (step === "measure") await post({ step, ...(await measure()) });
  else if (step === "tamper") {
    const a = await indexedDbStore(); const { results } = await load("indexeddb", "first_run", paths.slice(0, 1));
    const bad = await a.get(results[0].key); bad[bad.length - 1] ^= 1; await a.put(results[0].key, bad);
    const after = await load("indexeddb", "first_run", paths.slice(0, 1));
    const again = await load("indexeddb", "first_run", paths.slice(0, 1));
    await post({ step, before: results[0], after: after.results[0], again: again.results[0] });
  } else {
    const [storage, generate] = step.split("-");
    await post({ step, ...(await load(storage, generate, paths)) });
  }
} catch (e) { await post({ step, error: String(e?.stack ?? e) }); }
</script>`;
// No allow-same-origin: this frame has an opaque origin, where both stores throw, as in a sandboxed viewer.
const SANDBOX = `<!doctype html><iframe sandbox="allow-scripts" src="/page?step=best-first_run"></iframe>`;

const types = { ".mjs": "text/javascript", ".wasm": "application/wasm", ".html": "text/html" };
let deliver = null;
const server = createServer((req, res) => {
  const url = new URL(req.url, "http://x");
  const cors = { "access-control-allow-origin": "*", "cross-origin-resource-policy": "cross-origin" };
  if (url.pathname === "/result") {
    let body = "";
    req.on("data", (d) => { body += d; });
    req.on("end", () => { res.writeHead(200, cors).end(); deliver?.(JSON.parse(body)); });
    return;
  }
  if (req.method === "OPTIONS") return void res.writeHead(204, { ...cors, "access-control-allow-headers": "*" }).end();
  if (url.pathname === "/page") return void res.writeHead(200, { "content-type": "text/html", ...cors }).end(PAGE);
  if (url.pathname === "/generated.pack") return void res.writeHead(200, cors).end(readFileSync(packFile));
  if (url.pathname === "/sandbox") return void res.writeHead(200, { "content-type": "text/html", ...cors }).end(SANDBOX);
  const file = url.pathname === "/keel-loader.mjs" ? join(root, "native/generate/web/keel-loader.mjs") : join(wasmDir, url.pathname.replace(/^\/+/, "").replaceAll("..", ""));
  try {
    const body = readFileSync(file);
    res.writeHead(200, { "content-type": types[file.slice(file.lastIndexOf("."))] ?? "application/octet-stream", ...cors }).end(body);
  } catch { res.writeHead(404, cors).end(); }
});
await new Promise((r) => server.listen(0, "127.0.0.1", r));
const port = server.address().port;
const profile = mkdtempSync(join(tmpdir(), "keel-chrome-"));
const packFile = join(profile, "generated.pack"), packTarget = join(profile, "pack-target.json");

/** One Chrome process, one page, one result. Only this PID is ever killed. */
async function visit(path, wait = 150_000) {
  const proc = spawn(chrome, ["--headless=new", `--user-data-dir=${profile}`, "--no-first-run", "--no-default-browser-check", "--disable-background-networking", "--disable-component-update", "--disable-sync", "--disable-gpu", `http://127.0.0.1:${port}${path}`], { stdio: "ignore" });
  const closed = new Promise((r) => proc.once("exit", r));
  try {
    return await new Promise((ok, no) => {
      const timer = setTimeout(() => no(new Error(`timed out on ${path}`)), wait);
      deliver = (v) => { clearTimeout(timer); ok(v); };
    });
  } finally { proc.kill("SIGTERM"); await closed; deliver = null; }
}

let failed = 0;
const check = (name, ok, detail = "") => { console.log(`${ok ? "ok    " : "FAILED"} ${name} ${detail}`); if (!ok) failed += 1; };
const bits = (run) => run.results.map((r) => r.sha256);
try {
  const native = JSON.parse(execFileSync(tool, ["get", "--target", join(root, "recipes/targets/web.json"), ...PATHS], { encoding: "utf8" }));
  const engine = JSON.parse(execFileSync(tool, ["engine"], { encoding: "utf8" })).engine;
  const nativeBits = native.results.map((r) => r.sha256);
  writeFileSync(packTarget, JSON.stringify({ ...JSON.parse(web), generate: "build", prepare: PATHS.map((p) => `${p} generate: build`) }));
  execFileSync(tool, ["pack", "--target", packTarget, "--out", packFile]);

  for (const storage of ["indexeddb", "opfs"]) {
    const first = await visit(`/page?step=${storage}-first_run`);
    if (first.error) throw new Error(first.error);
    const second = await visit(`/page?step=${storage}-first_run`);
    if (second.error) throw new Error(second.error);
    check(`gen.web.first_run_fills_storage.${storage}`, first.store === storage && first.results.every((r) => r.from === "generated"), `first ${first.ms.toFixed(0)} ms`);
    check(`gen.web.second_run_reads_storage.${storage}`, second.results.every((r) => r.from === "cache"), `second ${second.ms.toFixed(0)} ms, ${second.results.map((r) => r.from).join(" ")}`);
    check(`gen.web.bits_equal_native.${storage}`, JSON.stringify(bits(first)) === JSON.stringify(nativeBits) && JSON.stringify(bits(second)) === JSON.stringify(nativeBits));
    check(`gen.web.engine_digest_equal.${storage}`, first.engine === engine, first.engine);
  }
  const live = await visit("/page?step=none-live");
  check("gen.web.modes_equal.live", JSON.stringify(bits(live)) === JSON.stringify(nativeBits) && live.results.every((r) => r.from === "generated"));
  const build = await visit("/page?step=none-build&pack=1");
  check("gen.web.modes_equal.build_reads_the_pack", !build.error && JSON.stringify(bits(build)) === JSON.stringify(nativeBits) && build.results.every((r) => r.from === "pack"), build.error ?? build.results.map((r) => r.from).join(" "));
  const nopack = await visit("/page?step=none-build");
  check("gen.web.build_with_no_pack_still_loads", !nopack.error && JSON.stringify(bits(nopack)) === JSON.stringify(nativeBits), nopack.error ?? nopack.results.map((r) => r.from).join(" "));

  const bare = await visit("/sandbox");
  check("gen.web.no_storage_falls_back_live", !bare.error && bare.store === "none" && JSON.stringify(bits(bare)) === JSON.stringify(nativeBits), bare.error ?? `store ${bare.store}`);

  const bad = await visit("/page?step=tamper");
  check("gen.web.tampered_entry_regenerates", !bad.error && bad.after?.from === "generated" && bad.after.sha256 === bad.before.sha256 && bad.again.from === "cache", bad.error ?? `${bad.after.from} then ${bad.again.from}`);

  const sizes = await visit("/page?step=measure");
  console.log("storage measurement, ms per entry:");
  console.log(JSON.stringify(sizes));
} finally {
  server.close();
  server.closeAllConnections();
  rmSync(profile, { recursive: true, force: true });
}
process.exit(failed ? 1 : 0);
