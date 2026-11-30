// Render keel/crisp's worked example (tools/signs-demo.ts) in headless Chrome and write its frames, the
// before/after sheet across the quality ladder and a JSON report.
//
//   node packages/crisp/tools/crisp-sheet.mjs --out=/absolute/dir [--w=1280 --h=720 --seed=7] [--chrome=path]
//   [--bundle=demo.js: write the bundle and stop] [--js=demo.js: render a bundle made earlier, e.g. on another machine]
//
// Bundles the demo with esbuild (the repository's own), opens it from a file URL in a fresh, private Chrome
// profile over the DevTools protocol, waits for window.__crisp, and closes that Chrome (Browser.close: only
// the browser it started). Run `uptime` first: it is a GPU render.

import { spawn } from "node:child_process";
import { mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync, existsSync } from "node:fs";
import { join, resolve } from "node:path";
import { tmpdir } from "node:os";
import { pathToFileURL, fileURLToPath } from "node:url";

const arg = (k, d) => { const a = process.argv.find((s) => s.startsWith(`--${k}=`)); return a ? a.slice(k.length + 3) : d; };
const out = resolve(arg("out", "crisp-sheet"));
const W = Number(arg("w", 1280)), H = Number(arg("h", 720)), seed = Number(arg("seed", 7));
const chrome = arg("chrome", "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome");
const here = fileURLToPath(new URL(".", import.meta.url));
mkdirSync(out, { recursive: true });

const work = mkdtempSync(join(tmpdir(), "keel-crisp-"));
const prebuilt = arg("js", "");
if (prebuilt) writeFileSync(join(work, "demo.js"), readFileSync(prebuilt));
else {
  const { build } = await import("esbuild");
  const res = await build({ entryPoints: [join(here, "signs-demo.ts")], bundle: true, format: "iife", target: "es2022", write: false, logLevel: "warning" });
  writeFileSync(join(work, "demo.js"), res.outputFiles[0].text);
  const only = arg("bundle", "");
  if (only) { writeFileSync(only, res.outputFiles[0].text); rmSync(work, { recursive: true, force: true }); console.log(only); process.exit(0); }
}
writeFileSync(join(work, "index.html"), `<!doctype html><meta charset="utf-8"><title>keel/crisp sheet</title><body style="background:#111"><script src="demo.js"></script>`);

const profile = join(work, "profile");
const proc = spawn(chrome, ["--headless=new", "--remote-debugging-port=0", `--user-data-dir=${profile}`, "--no-first-run", "--no-default-browser-check",
  "--allow-file-access-from-files", "--enable-webgl", "--ignore-gpu-blocklist", `--window-size=${W},${H}`, "about:blank"], { stdio: ["ignore", "ignore", "pipe"] });
let stderr = "";
proc.stderr.on("data", (d) => { stderr += d; });

const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
let port = 0;
for (let i = 0; i < 600 && !port; i += 1) { // (up to a minute: a busy machine starts Chrome slowly)
  const f = join(profile, "DevToolsActivePort");
  if (existsSync(f)) port = Number(readFileSync(f, "utf8").split("\n")[0]);
  else await sleep(100);
}
if (!port) { proc.kill(); rmSync(work, { recursive: true, force: true }); throw new Error(`Chrome did not start: ${stderr.slice(-2000)}`); }

const list = await (await fetch(`http://127.0.0.1:${port}/json/list`)).json();
const page = list.find((t) => t.type === "page");
const ws = new WebSocket(page.webSocketDebuggerUrl);
await new Promise((r, j) => { ws.onopen = r; ws.onerror = j; });
let id = 0;
const pending = new Map();
ws.onmessage = (m) => { const msg = JSON.parse(m.data); if (msg.id && pending.has(msg.id)) { pending.get(msg.id)(msg); pending.delete(msg.id); } };
const send = (method, params = {}) => new Promise((r) => { id += 1; pending.set(id, r); ws.send(JSON.stringify({ id, method, params })); });
const evaluate = async (expression) => (await send("Runtime.evaluate", { expression, returnByValue: true, awaitPromise: true })).result?.result?.value;

try {
  await send("Page.enable");
  await send("Page.navigate", { url: `${pathToFileURL(join(work, "index.html"))}?w=${W}&h=${H}&seed=${seed}` });
  let done = false;
  for (let i = 0; i < 600 && !done; i += 1) { await sleep(200); done = await evaluate("!!(window.__crisp && window.__crisp.done)"); }
  if (!done) throw new Error("the demo did not finish");
  const r = await evaluate("window.__crisp");
  if (r.error) throw new Error(r.error);
  const gl = await evaluate("(() => { const g = document.createElement('canvas').getContext('webgl2'); const d = g && g.getExtension('WEBGL_debug_renderer_info'); return d ? g.getParameter(d.UNMASKED_RENDERER_WEBGL) : null; })()");
  for (const [name, url] of Object.entries(r.frames)) writeFileSync(join(out, `${name}.png`), Buffer.from(url.split(",")[1], "base64"));
  const report = { tool: "packages/crisp/tools/crisp-sheet.mjs", size: r.size, seed: r.seed, gpu: gl, frames: Object.keys(r.frames).map((n) => `${n}.png`), shots: r.report };
  writeFileSync(join(out, "report.json"), JSON.stringify(report, null, 2) + "\n");
  console.log(JSON.stringify({ out, frames: report.frames.length, gpu: gl }));
} finally {
  await send("Browser.close").catch(() => {});
  ws.close();
  // (wait for that Chrome to exit before removing its profile: it writes on the way out)
  if (proc.exitCode === null) await Promise.race([new Promise((r) => proc.once("exit", r)), sleep(10000)]);
  rmSync(work, { recursive: true, force: true, maxRetries: 5, retryDelay: 200 });
}
