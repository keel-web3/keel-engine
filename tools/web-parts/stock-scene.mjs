#!/usr/bin/env node
// The scene in stock Firefox, which Playwright can't drive: over WebDriver BiDi, the browser's own protocol, in the turns measure.mjs takes.
//   node tools/web-parts/stock-scene.mjs <firefox> <out.json> [rounds]
import { spawn } from "node:child_process";
import { mkdtempSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { serve } from "./browser.mjs";

const [exe, out, roundsText = "5"] = process.argv.slice(2), rounds = Number(roundsText);
const base = process.env.WEB_PARTS_DIR ?? ".", PORT = 9317;
const profile = mkdtempSync(join(tmpdir(), "web-parts-"));
const child = spawn(exe, ["-no-remote", "-profile", profile, `--remote-debugging-port=${PORT}`, "about:blank"], { stdio: "ignore" });
const wait = (ms) => new Promise((r) => setTimeout(r, ms));
let socket;
for (let i = 0; i < 60 && !socket; i += 1) {
  await wait(500);
  socket = await new Promise((done) => { const ws = new WebSocket(`ws://127.0.0.1:${PORT}/session`); ws.onopen = () => done(ws); ws.onerror = () => done(null); });
}
let id = 0;
const pending = new Map();
socket.onmessage = (e) => { const m = JSON.parse(e.data); if (m.id && pending.has(m.id)) { pending.get(m.id)(m); pending.delete(m.id); } };
const send = (method, params = {}) => new Promise((done) => { id += 1; pending.set(id, done); socket.send(JSON.stringify({ id, method, params })); });
await send("session.new", { capabilities: {} });
const top = (await send("browsingContext.getTree")).result.contexts[0].context;
// WEB_PARTS_UNGATE=1 runs the parts anyway, to measure what the Chromium-only gate gives up.
if (process.env.WEB_PARTS_UNGATE) await send("script.addPreloadScript", { functionDeclaration: `() => Object.defineProperty(navigator, "userAgent", { get: () => "Chrome/0" })` });
const flatten = (list) => list.flatMap((c) => [c.context, ...flatten(c.children ?? [])]);
const report = { job: "scene", engine: "stock firefox", exe, rounds: [] };
async function run(dir, i) {
  const server = await serve(join(base, dir));
  const t0 = Date.now();
  await send("browsingContext.navigate", { context: top, url: server.url, wait: "none" });
  try {
    for (const deadline = t0 + 180000; Date.now() < deadline; await wait(250)) {
      const tree = await send("browsingContext.getTree", { root: top });
      for (const context of flatten(tree.result?.contexts ?? [])) {
        const got = await send("script.evaluate", { target: { context }, expression: "globalThis.__SCENE__ ? JSON.stringify(globalThis.__SCENE__) : ''", awaitPromise: false });
        const text = got.result?.result?.value;
        if (text) {
          const r = JSON.parse(text), forms = Object.values(r.parts?.modules ?? {});
          report.rounds.push({ i, dir, firstFrameMs: r.firstFrameEpoch - t0, levelMs: r.levelMs, stages: r.stages, sim: r.sim, work: r.work, interval: r.interval, hash: r.hash, renderer: r.renderer, wasm: forms.filter((m) => m.form === "wasm").length, js: forms.filter((m) => m.form === "js").length, slowestStartMs: Math.max(0, ...forms.map((m) => m.startMs)), why: [], logs: [] });
          return;
        }
      }
    }
    report.error = `${dir} never finished`;
  } finally { server.close(); }
}
for (let i = 0; i < rounds + 1; i += 1) for (const dir of i % 2 ? ["scene-on", "scene-off"] : ["scene-off", "scene-on"]) await run(dir, i);
writeFileSync(out, JSON.stringify(report));
await send("browser.close").catch(() => {});
await wait(4000);
child.kill();
await wait(2000);
try { rmSync(profile, { recursive: true, force: true, maxRetries: 5 }); } catch { /* Firefox may still hold a file */ }
console.log(report.error ?? "ok");
process.exit(0);
