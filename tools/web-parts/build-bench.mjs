#!/usr/bin/env node
// Builds the browser kernel bench: node tools/web-parts/build-bench.mjs <out dir>.
// It runs the module trial's own specs, so a kernel here is the workload, inputs and extra-input checks of docs/MODULE-TRIAL.md, against the shipped
// trimmed parts in catalog/parts. JavaScript comes from readable source, as in the trial. The page's CSP is the shell child's, with fetch for its own parts.
import { mkdirSync, copyFileSync, readFileSync, writeFileSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";
import { createRequire } from "node:module";

const root = resolve(dirname(fileURLToPath(import.meta.url)), "..", "..");
const out = resolve(process.argv[2]);
const require = createRequire(join(root, "packages/keel/package.json"));
const { build } = require("esbuild");
const index = JSON.parse(readFileSync(join(root, "catalog/parts/index.json"), "utf8"));
const decisions = JSON.parse(readFileSync(join(root, "docs/evidence/sprint-6/decisions.json"), "utf8"));
mkdirSync(join(out, "parts"), { recursive: true });

const slugs = index.modules.map((m) => m.id.split("/")[1]);
const kept = Object.fromEntries(decisions.rows.filter((r) => r.decision === "dual").map((r) => [r.slug, r.kept]));
for (const m of index.modules) { copyFileSync(join(root, m.wasm.file), join(out, "parts", `${m.id.split("/")[1]}.wasm`)); copyFileSync(join(root, m.glue.file), join(out, "parts", `${m.id.split("/")[1]}.glue.js`)); }
const entry = [
  ...slugs.map((s) => `import spec_${s.replace(/\W/g, "_")} from ${JSON.stringify(join(root, "tools/trial", `${s}.mjs`))};\nimport * as js_${s.replace(/\W/g, "_")} from ${JSON.stringify(join(root, "packages", s, "src/index.ts"))};`),
  `import { run } from ${JSON.stringify(join(root, "tools/web-parts/bench-page.mjs"))};`,
  `run([${slugs.map((s) => `{slug:${JSON.stringify(s)},spec:spec_${s.replace(/\W/g, "_")},js:js_${s.replace(/\W/g, "_")},kept:${JSON.stringify(kept[s])}}`).join(",")}]);`,
].join("\n");
const golden = readFileSync(join(root, "packages/codec/test/old-main-specimen.golden.json"), "utf8");
const shims = { name: "shims", setup(b) {
  b.onResolve({ filter: /^node:(fs|crypto)$/ }, (a) => ({ path: a.path, namespace: "shim" }));
  b.onLoad({ filter: /.*/, namespace: "shim" }, (a) => ({ loader: "js", contents: a.path === "node:fs"
    ? `export const readFileSync = () => ${JSON.stringify(golden)};`
    : `export const createHash = () => { let h = 0x811c9dc5; const hash = { update(v) { const b = typeof v === "string" ? new TextEncoder().encode(v) : new Uint8Array(v.buffer ?? v, v.byteOffset ?? 0, v.byteLength); for (let i = 0; i < b.length; i += 1) h = Math.imul(h ^ b[i], 0x01000193); return hash; }, digest: () => (h >>> 0).toString(16) }; return hash; };` }));
} };
await build({ stdin: { contents: entry, resolveDir: root, loader: "js" }, bundle: true, format: "esm", platform: "browser", target: "es2022", minify: true, outfile: join(out, "bench.js"), plugins: [shims], logLevel: "error", define: { "import.meta.url": JSON.stringify("https://bench.invalid/x/y/z") } });
writeFileSync(join(out, "index.html"), `<!doctype html><meta charset="utf-8"><meta http-equiv="Content-Security-Policy" content="default-src 'none'; script-src 'self' 'unsafe-inline' data: blob: 'wasm-unsafe-eval'; connect-src 'self'"><title>bench</title><body>bench<script type="module" src="bench.js"></script>`);
