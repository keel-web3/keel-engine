#!/usr/bin/env node
// One browser, one job, then it closes. node tools/web-parts/measure.mjs <bench|scene|fallback|all> <engine> <out.json> [rounds]
// Folders come from WEB_PARTS_DIR: scene-on, scene-off, all-on, all-off, bench. Scene rounds take turns, so a busy machine hits both pages alike.
import { cpus, hostname, loadavg, totalmem } from "node:os";
import { join } from "node:path";
import { writeFileSync } from "node:fs";
import { launch, open, serve } from "./browser.mjs";

const [job, engine, out, roundsText] = process.argv.slice(2);
const base = process.env.WEB_PARTS_DIR ?? ".", rounds = Number(roundsText ?? 7);
const browser = await launch(engine, { executablePath: process.env.CHROME_PATH });
const report = { job, engine, browser: browser.version(), host: hostname(), cpu: cpus()[0]?.model, cores: cpus().length, memoryGB: Math.round(totalmem() / 2 ** 30), startedLoad: loadavg(), started: new Date().toISOString() };

async function page(dir, name, options) {
  const server = await serve(join(base, dir));
  const t0 = Date.now();
  try { const got = await open(browser, server.url + (options?.query ?? ""), name, options); return { ...got, t0 }; } finally { server.close(); }
}
const scene = async (dir, options) => {
  const ungate = process.env.WEB_PARTS_UNGATE ? { before: (p) => p.addInitScript(() => Object.defineProperty(navigator, "userAgent", { get: () => "Chrome/0" })) } : {};
  const { result: r, logs, t0 } = await page(dir, "__SCENE__", { ...ungate, ...options });
  const forms = Object.values(r.parts?.modules ?? {});
  return { dir, firstFrameMs: r.firstFrameEpoch - t0, levelMs: r.levelMs, stages: r.stages, sim: r.sim, work: r.work, interval: r.interval, hash: r.hash, marks: r.marks, still: r.still, ended: r.ended, trail: r.trail, renderer: r.renderer, wasm: forms.filter((m) => m.form === "wasm").length, js: forms.filter((m) => m.form === "js").length, slowestStartMs: Math.max(0, ...forms.map((m) => m.startMs)), why: [...new Set(forms.map((m) => m.why).filter(Boolean))], logs };
};

try {
  if (job === "bench") report.bench = (await page("bench", "__BENCH__", { timeoutMs: 1_500_000, query: `?ms=${process.env.BENCH_MS ?? 60}` })).result;
  if (job === "scene") {
    report.rounds = [];
    // (The first of each is dropped when reading: it warms the disk and the browser's own caches.)
    for (let i = 0; i < rounds + 1; i += 1) for (const dir of i % 2 ? ["scene-on", "scene-off"] : ["scene-off", "scene-on"]) report.rounds.push({ i, ...await scene(dir) });
  }
  if (job === "fallback") {
    const sabotage = { none: null, "no WebAssembly": "delete globalThis.WebAssembly", "compile refused": "WebAssembly.compile = () => Promise.reject(new Error('refused here'))", "instantiate refused": "WebAssembly.instantiate = () => Promise.reject(new Error('refused here'))" };
    report.fallback = [];
    for (const [name, code] of Object.entries(sabotage)) report.fallback.push({ name, ...await scene("scene-on", code ? { before: (p) => p.addInitScript(code) } : {}) });
  }
  if (job === "all") {
    report.all = [];
    for (let i = 0; i < rounds; i += 1) for (const dir of ["all-off", "all-on"]) {
      const { result, parts, t0, logs } = await page(dir, "__ALL__");
      report.all.push({ dir, i, loadMs: result.startedEpoch - t0, partsMs: parts ? Math.max(...Object.values(parts.modules).map((m) => m.startMs), 0) : 0, modules: parts?.modules ?? {}, logs });
    }
  }
} catch (error) { report.error = String(error?.stack ?? error).slice(0, 2500); }
report.endedLoad = loadavg();
await browser.close();
writeFileSync(out, JSON.stringify(report));
console.log(report.error ?? "ok");
