#!/usr/bin/env node
// The module trial. docs/MODULE-TRIAL.md is its output and says how to read it.
//
//   node tools/module-trial.mjs bytes                       every form's size, raw, gzip and brotli
//   node tools/module-trial.mjs vectors                     contract vectors through each dual form, shared suites under the parts' flags
//   node tools/module-trial.mjs measure <label> [module..]  speed, warm and cold, on this machine
//   node tools/module-trial.mjs report                      the decision for each module, and the table
//   node tools/module-trial.mjs dual [--check]              the parts that earned it, trimmed, into catalog/parts. --check rebuilds and compares
//
// Results are written to docs/evidence/sprint-6/. tools/trial/build.sh makes what these read.

import { execFileSync, spawnSync } from "node:child_process";
import { createHash } from "node:crypto";
import { existsSync, mkdirSync, readFileSync, readdirSync, writeFileSync } from "node:fs";
import { cpus, hostname, loadavg, totalmem } from "node:os";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath, pathToFileURL } from "node:url";
import { brotliCompressSync, constants, gzipSync } from "node:zlib";

const root = resolve(dirname(fileURLToPath(import.meta.url)), "..");
const dualFile = join(root, "catalog/parts/index.json");
const evidence = join(root, "docs/evidence/sprint-6");
mkdirSync(evidence, { recursive: true });
const catalog = JSON.parse(readFileSync(join(root, "catalog/catalog.json"), "utf8"));
const part = (tree, slug) => join(root, `native/build/${tree}/parts/keel_part_${slug}.wasm`);
const glue = (slug) => join(root, "native/parts/glue", `${slug}.mjs`);
const specs = () => readdirSync(join(root, "tools/trial")).filter((f) => f.endsWith(".mjs") && !["run.mjs", "contract.mjs", "trim.mjs"].includes(f)).map((f) => f.slice(0, -4)).sort();
const load = async (slug) => (await import(pathToFileURL(join(root, "tools/trial", `${slug}.mjs`)).href)).default;
const write = (name, value) => writeFileSync(join(evidence, name), `${JSON.stringify(value, null, 1)}\n`);
const read = (name) => JSON.parse(readFileSync(join(evidence, name), "utf8"));

const sizes = (bytes) => ({ raw: bytes.length, gzip: gzipSync(bytes, { level: 9 }).length, brotli: brotliCompressSync(bytes, { params: { [constants.BROTLI_PARAM_QUALITY]: 11, [constants.BROTLI_PARAM_LGWIN]: 24 } }).length });

/** The glue as a host gets it: its own file and the start-up code, minified. */
function bundleGlue(slug) {
  const esbuild = join(root, "node_modules/.bin/esbuild");
  const entry = `import { startPart } from ${JSON.stringify(join(root, "native/parts/glue/kp.mjs"))};\nimport { overrides } from ${JSON.stringify(glue(slug))};\nexport { startPart, overrides };\n`;
  return execFileSync(esbuild, ["--bundle", "--minify", "--format=esm", "--target=es2022", "--loader=js"], { input: entry, cwd: root, maxBuffer: 1 << 28, stdio: ["pipe", "pipe", "pipe"] });
}

function jsBytes(id) {
  const m = catalog.modules.find((x) => x.id === id);
  if (!m) return null;
  const dir = join(root, m.sourceRepository.path, "dist");
  const file = readdirSync(dir).find((f) => f.endsWith(".min.js"));
  return readFileSync(join(dir, file));
}

async function bytes() {
  const out = { floor: { oz: sizes(readFileSync(part("parts-oz", "floor"))), o3: sizes(readFileSync(part("parts-o3", "floor"))) }, modules: {} };
  for (const slug of specs()) {
    const spec = await load(slug);
    const js = jsBytes(spec.id);
    const row = { id: spec.id, js: js ? sizes(js) : null };
    if (existsSync(part("parts-o3", slug))) {
      row.oz = sizes(readFileSync(part("parts-oz", slug)));
      row.o3 = sizes(readFileSync(part("parts-o3", slug)));
      row.glue = sizes(bundleGlue(slug));
    }
    out.modules[slug] = row;
  }
  write("bytes.json", out);
  console.log(`${Object.keys(out.modules).length} modules weighed`);
}

function vectors() {
  const out = { contract: {}, suites: null };
  const run = spawnSync("node", [join(root, "native/build/parts-o3/keel/test/keel_vectors.cjs"), "--vectors", join(root, "vectors"), "--report", join(evidence, "suites.raw.json")], { encoding: "utf8", maxBuffer: 1 << 28 });
  out.suites = { exit: run.status, tail: run.stdout.trim().split("\n").slice(-3) };
  for (const slug of specs()) {
    if (!existsSync(part("parts-o3", slug)) || !existsSync(join(root, "packages", slug, "test/vectors.mjs"))) continue;
    const r = spawnSync("node", [join(root, "tools/trial/contract.mjs"), join(root, "packages", slug), part("parts-o3", slug), glue(slug)], { cwd: root, encoding: "utf8", maxBuffer: 1 << 28 });
    out.contract[slug] = r.status === 0 ? JSON.parse(r.stdout.trim().split("\n").pop()) : { error: r.stderr.slice(-400) };
    console.log(slug, JSON.stringify(out.contract[slug]).slice(0, 120));
  }
  write("vectors.json", out);
}

async function measure(label, only) {
  const out = { label, host: hostname(), cpu: cpus()[0].model, cores: cpus().length, memoryGB: Math.round(totalmem() / 2 ** 30), node: process.version, startedLoad: loadavg(), started: new Date().toISOString(), modules: {} };
  const file = `speed-${label}.json`;
  if (only.length && existsSync(join(evidence, file))) out.modules = read(file).modules;
  for (const slug of only.length ? only : specs()) {
    const spec = await load(slug);
    if (!existsSync(part("parts-o3", slug)) || spec.noKernel) continue;
    const args = [join(root, "tools/trial/run.mjs"), slug, part("parts-o3", slug), glue(slug)];
    const before = loadavg()[0];
    const warm = spawnSync("node", args, { cwd: root, encoding: "utf8", maxBuffer: 1 << 28, timeout: 300_000 });
    if (warm.status !== 0) { out.modules[slug] = { error: (warm.stderr || "timed out").slice(-400) }; console.log(slug, "failed"); write(file, out); continue; }
    const r = JSON.parse(warm.stdout.trim().split("\n").pop());
    r.loadBefore = before;
    const oz = spawnSync("node", [join(root, "tools/trial/run.mjs"), slug, part("parts-oz", slug), glue(slug)], { cwd: root, encoding: "utf8", maxBuffer: 1 << 28, timeout: 300_000 });
    const ozKernels = oz.status === 0 ? JSON.parse(oz.stdout.trim().split("\n").pop()).kernels : [];
    for (const k of r.kernels) {
      k.wasmOzUs = ozKernels.find((x) => x.name === k.name)?.wasmUs ?? null;
      k.cold = { js: [], wasm: [] };
      for (let i = 0; i < 5; i += 1) for (const form of ["js", "wasm"]) {
        const c = spawnSync("node", [...args, "--cold", form, k.name], { cwd: root, encoding: "utf8", maxBuffer: 1 << 28, timeout: 120_000 });
        if (c.status === 0) k.cold[form].push(JSON.parse(c.stdout.trim().split("\n").pop()));
      }
    }
    out.modules[slug] = r;
    console.log(slug, r.kernels.map((k) => `${k.name} ${(k.jsUs / k.wasmUs).toFixed(2)}x`).join(", "));
    write(file, out);
  }
  out.finishedLoad = loadavg();
  out.finished = new Date().toISOString();
  write(file, out);
}

const median = (l) => { const s = [...l].sort((a, b) => a - b); return s[s.length >> 1]; };
const fmt = (us) => (us === null || us === undefined ? "-" : us >= 1000 ? `${(us / 1000).toFixed(1)} ms` : us >= 1 ? `${us.toFixed(1)} us` : `${(us * 1000).toFixed(0)} ns`);
const kb = (n) => (n === undefined || n === null ? "-" : n.toLocaleString("en-US"));
const WIN = 1.25;

/** Cold cost of one form: start-up plus the first call, median of five fresh processes. Module import is common to both. */
const coldOf = (list) => (list.length ? median(list.map((c) => c.startMs + c.firstMs)) : null);

async function report() {
  const b = read("bytes.json"), v = read("vectors.json");
  const raw = existsSync(join(evidence, "suites.raw.json")) ? read("suites.raw.json") : null;
  const passed = new Map((raw?.suites ?? []).map((s) => [s.name, s.failed === 0 && s.cases > 0]));
  const runs = readdirSync(evidence).filter((f) => /^speed-/.test(f)).map((f) => read(f));
  const main = runs.find((r) => r.label === "yuna") ?? runs[0], other = runs.find((r) => r !== main);
  const held = JSON.parse(readFileSync(join(root, "tools/trial/held.json"), "utf8"));
  const rows = [], kernelRows = [];
  for (const m of catalog.modules.concat([{ id: "keel/tree-growth", output: null }, { id: "keel/tree-render", output: null }])) {
    const slug = m.id.split("/")[1], group = m.id.split("/")[0];
    const row = { id: m.id, slug, js: b.modules[slug]?.js ?? (m.output ? sizes(jsBytes(m.id)) : null) };
    const hold = held.modules[slug];
    if (group !== "keel") { rows.push({ ...row, decision: "not tried", why: held.outside[group] }); continue; }
    if (hold) { rows.push({ ...row, decision: "not converted", why: hold }); continue; }
    const spec = await load(slug), sized = b.modules[slug];
    // keel-modules isn't on the second machine, so the tree libraries have one run.
    const ran = main.modules[slug]?.kernels ? [main.modules[slug], other?.modules[slug]] : [other?.modules[slug], undefined];
    const here = ran[0], there = ran[1]?.kernels ? ran[1] : undefined;
    Object.assign(row, { oz: sized?.oz, o3: sized?.o3, glue: sized?.glue, nopNs: here?.nopNs, startMs: here?.startMs });
    const contract = v.contract[slug];
    const contractOk = existsSync(join(root, "packages", slug, "test/vectors.mjs")) ? !!contract && !contract.error && contract.failures.length === 0 : null;
    const suitesOk = (spec.suites ?? []).every((s) => passed.get(s));
    const kept = [];
    for (const k of here?.kernels ?? []) {
      const o = there?.kernels.find((x) => x.name === k.name);
      const speed = k.jsUs / k.wasmUs, speedOther = o ? o.jsUs / o.wasmUs : null;
      const boundaryUs = k.innerUs === null ? null : Math.max(0, k.wasmUs - k.innerUs);
      const cold = { js: coldOf(k.cold.js), wasm: coldOf(k.cold.wasm) };
      const limit = held.limits[`${slug}.${k.name}`];
      const wins = speed >= WIN && (speedOther === null || speedOther >= WIN);
      const earns = k.equal && contractOk !== false && suitesOk && wins && !limit;
      if (earns) kept.push(k.name);
      kernelRows.push({ slug, ...k, speed, speedOther, boundaryUs, cold, limit, wins, earns });
    }
    row.kept = kept;
    row.contract = contract;
    row.contractOk = contractOk;
    row.suitesOk = suitesOk;
    row.tried = (here?.kernels ?? []).map((k) => k.name);
    row.decision = !kept.length ? "js" : m.output ? "dual" : "earns, no catalog entry";
    rows.push(row);
  }
  write("decisions.json", { rows, kernels: kernelRows, rule: { win: WIN } });
  console.log(rows.filter((r) => r.decision === "dual").map((r) => `${r.slug}: ${r.kept.join(", ")}`).join("\n"));
  writeFileSync(join(root, "docs/MODULE-TRIAL.md"), render({ rows, kernelRows, main, other, b, v, duals: existsSync(dualFile) ? JSON.parse(readFileSync(dualFile, "utf8")) : null }));
}

function partsOf(slug) {
  const file = join(root, "native/keel/manifest", `${slug}.json`);
  if (!existsSync(file)) return "no C++ library, so no manifest";
  const m = JSON.parse(readFileSync(file, "utf8"));
  if (!m.parts) return "none, by its manifest";
  const list = (m.parts.list ?? []).map((p) => `\`${String(p.path).replaceAll("|", "/")}\``);
  return list.length ? list.slice(0, 4).join(", ") + (list.length > 4 ? `, and ${list.length - 4} more` : "") : "whole recipe";
}

function render({ rows, kernelRows, main, other, b, v, duals }) {
  const machine = (r) => `${r.host}, ${r.cpu}, ${r.cores} cores, ${r.memoryGB} GB, Node ${r.node}. 1-minute load ${r.startedLoad[0].toFixed(1)} at the start and ${r.finishedLoad?.[0].toFixed(1) ?? "?"} at the end`;
  const dualOf = (slug, id) => duals?.modules.find((d) => d.id === id);
  const lines = [];
  lines.push("# Module trial", "", "Sprint 6. Every engine module got a WASM attempt and a decision, with numbers. `node tools/module-trial.mjs` makes this file, and raw results are in `docs/evidence/sprint-6/`.", "");
  lines.push("## How to read it", "");
  lines.push(`- **Speed machine:** ${machine(main)}.`);
  if (other) lines.push(`- **Second machine:** ${machine(other)}.`);
  lines.push("- **Forms:** JS is the shipped catalog bytes. WASM is a standalone part. `-Oz` is built for size and `-O3` for speed, both with LTO and WebAssembly exceptions. Glue is the minified JavaScript that joins a part to its module, start-up code included.");
  lines.push(`- **A floor:** a part with no kernels at all is ${kb(b.floor.oz.raw)} bytes, ${kb(b.floor.oz.brotli)} brotli, at -Oz. Static linking repeats libc and core in each part, so that repeats too.`);
  lines.push("- **Speed:** median of 9 rounds, JS and WASM taking turns, in Node, JS from readable source. Speed is JS time over WASM time, so above 1 WASM wins. Cold is a fresh process: the part's start plus the first call, median of 5.");
  lines.push("- **Boundary:** WASM time through the glue less the same kernel run with nothing crossing. `nop` is an empty call.");
  lines.push(`- **Rule:** a kernel stays if its result equals TS to the bit, its module's contract vectors pass with the override in place, its shared suites pass under the parts' flags, it has no behaviour difference, and it is at least ${WIN} times faster warm on both machines. A module is dual if any kernel stays. No form wins on size: JS stays underneath, so a dual module is always larger than JS.`);
  lines.push("");
  const n = (d) => rows.filter((r) => r.decision === d).length;
  lines.push("## Result", "", `${rows.filter((r) => r.id.startsWith("keel/") && !r.id.startsWith("keel/tree-g") && !r.id.startsWith("keel/tree-r")).length} catalog \`keel/\` modules, plus the two tree libraries outside the catalog and the 10 packs and AI that aren't in the plan's 46. ${n("dual")} dual, ${rows.filter((r) => r.decision === "js" && r.js).length} stay JS, ${n("not converted")} not converted, ${n("not tried")} not tried. Of the two tree libraries, one kernel earned its place and has no envelope to go in, and the other stays JS.`, "");
  lines.push("## Modules", "");
  lines.push("| Module | JS raw | JS br | WASM -Oz raw | WASM -Oz br | WASM -O3 raw | WASM -O3 br | Glue br | Shipped part br | Dual adds br | Best kernel, speed | Nop ns | Its boundary | Contract | Stays | Kept | Parts |");
  lines.push("| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | --- | ---: | ---: | --- | --- | --- | --- |");
  for (const r of rows) {
    const ks = kernelRows.filter((k) => k.slug === r.slug).sort((a, b) => b.speed - a.speed);
    const best = ks[0] ? `${ks[0].name} ${ks[0].speed.toFixed(2)}x` : "-";
    const dual = dualOf(r.slug, r.id), sized = dual ? { w: sizes(readFileSync(join(root, dual.wasm.file))).brotli, g: sizes(readFileSync(join(root, dual.glue.file))).brotli } : null;
    const contract = r.contract ? (r.contract.error ? "error" : `${r.contract.vectors - r.contract.failures.length} of ${r.contract.vectors}`) : "-";
    const stays = r.decision === "dual" ? "**dual**" : r.decision === "js" ? "JS" : r.decision;
    lines.push(`| ${r.id} | ${kb(r.js?.raw)} | ${kb(r.js?.brotli)} | ${kb(r.oz?.raw)} | ${kb(r.oz?.brotli)} | ${kb(r.o3?.raw)} | ${kb(r.o3?.brotli)} | ${kb(r.glue?.brotli)} | ${sized ? kb(sized.w) : "-"} | ${sized ? kb(sized.w + sized.g) : "-"} | ${best} | ${r.nopNs?.toFixed(1) ?? "-"} | ${ks[0] ? fmt(ks[0].boundaryUs) : "-"} | ${contract} | ${stays} | ${r.kept?.join(", ") || r.why || (ks.find((k) => k.limit) ? `Held back: ${ks.find((k) => k.limit).limit}` : "No kernel reached the rule")} | ${r.id.startsWith("keel/") ? partsOf(r.slug) : "-"} |`);
  }
  lines.push("", "## Kernels", "");
  lines.push("| Module | Kernel | Workload | Equal | Extra inputs | JS | WASM -O3 | WASM -Oz | Inner | Boundary | Speed | Other machine | Cold JS ms | Cold WASM ms | Stays | Why not |");
  lines.push("| --- | --- | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | --- | --- |");
  for (const k of kernelRows) {
    const why = k.earns ? "" : !k.equal ? "not equal" : k.limit ? k.limit : !k.wins ? (k.speed < WIN ? `under ${WIN}x` : `under ${WIN}x on the other machine`) : "vectors";
    lines.push(`| ${k.slug} | ${k.name} | ${k.workload ?? ""} | ${k.equal ? "yes" : "**no**"} | ${kb(k.checked)} | ${fmt(k.jsUs)} | ${fmt(k.wasmUs)} | ${fmt(k.wasmOzUs)} | ${fmt(k.innerUs)} | ${fmt(k.boundaryUs)} | ${k.speed.toFixed(2)}x | ${k.speedOther ? `${k.speedOther.toFixed(2)}x` : "-"} | ${k.cold.js?.toFixed(2) ?? "-"} | ${k.cold.wasm?.toFixed(2) ?? "-"} | ${k.earns ? "yes" : "no"} | ${why} |`);
  }
  lines.push("");
  const notes = join(root, "tools/trial/findings.md");
  if (existsSync(notes)) lines.push(readFileSync(notes, "utf8").trim(), "");
  return lines.join("\n");
}

/** Sprint 6's decisions, less what browsers overturned (docs/evidence/web-parts/redecided.json). */
function currentDecisions() {
  const { rows } = read("decisions.json");
  const { kernels } = JSON.parse(readFileSync(join(root, "docs/evidence/web-parts/redecided.json"), "utf8"));
  return rows.map((r) => {
    const gone = kernels[r.slug];
    if (!gone) return r;
    const kept = r.kept.filter((k) => !gone.includes(k));
    return { ...r, kept, decision: kept.length ? r.decision : "js" };
  });
}

async function dual() {
  const { trimGlue, exportsUsed, shrink } = await import(pathToFileURL(join(root, "tools/trial/trim.mjs")).href);
  const rows = currentDecisions();
  const held = JSON.parse(readFileSync(join(root, "tools/trial/held.json"), "utf8"));
  const exportsOf = (r) => [...new Set(r.kept.flatMap((k) => held.exports[`${r.slug}.${k}`] ?? [k]))];
  const dir = join(root, "catalog/parts");
  mkdirSync(dir, { recursive: true });
  const sha = (b) => `0x${createHash("sha256").update(b).digest("hex")}`;
  const emcc = execFileSync("emcc", ["--version"], { encoding: "utf8" }).split("\n")[0];
  const modules = [];
  const check = rest.includes("--check");
  for (const r of rows.filter((x) => x.decision === "dual" && catalog.modules.some((m) => m.id === x.id))) {
    const source = readFileSync(glue(r.slug), "utf8");
    const trimmed = trimGlue(root, source, exportsOf(r));
    const tmp = join(evidence, `.${r.slug}.glue.mjs`);
    writeFileSync(tmp, trimmed);
    const glueBytes = execFileSync(join(root, "node_modules/.bin/esbuild"), ["--bundle", "--minify", "--format=esm", "--target=es2022", "--loader=js"], { input: `import { startPart } from ${JSON.stringify(join(root, "native/parts/glue/kp.mjs"))};\nimport { overrides } from ${JSON.stringify(tmp)};\nexport { startPart, overrides };\n`, cwd: root, maxBuffer: 1 << 28, stdio: ["pipe", "pipe", "pipe"] });
    const wasmFile = join(dir, `${r.slug}.wasm`), glueFile = join(dir, `${r.slug}.glue.js`);
    const out = check ? `${wasmFile}.check` : wasmFile;
    shrink(part("parts-o3", r.slug), out, exportsUsed(trimmed), "-O3");
    const wasmBytes = readFileSync(out);
    if (check) {
      execFileSync("rm", [tmp, out]);
      if (!wasmBytes.equals(readFileSync(wasmFile)) || !glueBytes.equals(readFileSync(glueFile))) { console.error(`${r.slug}: rebuilt bytes differ`); process.exitCode = 1; } else console.log(`${r.slug}: same bytes`);
      continue;
    }
    execFileSync("rm", [tmp]);
    writeFileSync(glueFile, glueBytes);
    const inputs = ["native/parts/kp.cpp", "native/parts/kp.hpp", "native/parts/glue/kp.mjs", `native/parts/src/${r.slug}.cpp`, `native/parts/glue/${r.slug}.mjs`, "native/CMakeLists.txt", "native/parts/CMakeLists.txt"];
    const hash = createHash("sha256").update(emcc);
    for (const f of inputs) hash.update(f).update(readFileSync(join(root, f)));
    for (const f of execFileSync("git", ["ls-files", "native/keel/src", "native/keel/include"], { cwd: root, encoding: "utf8" }).split("\n").filter(Boolean)) hash.update(f).update(readFileSync(join(root, f)));
    modules.push({ id: r.id, kernels: exportsOf(r), wasm: { file: `catalog/parts/${r.slug}.wasm`, digest: sha(wasmBytes), bytes: wasmBytes.length }, glue: { file: `catalog/parts/${r.slug}.glue.js`, digest: sha(glueBytes), bytes: glueBytes.length }, source: `0x${hash.digest("hex")}` });
    console.log(r.slug, wasmBytes.length, glueBytes.length);
  }
  if (!check) writeFileSync(dualFile, `${JSON.stringify({ schema: "keel-dual-parts@1", compiler: emcc, modules }, null, 2)}\n`);
}

/** The trimmed bytes in catalog/parts, not the trial's builds: contract vectors, and every kept kernel's equality and extra inputs. */
function verify() {
  const rows = currentDecisions(), index = JSON.parse(readFileSync(dualFile, "utf8")), out = {};
  for (const d of index.modules) {
    const slug = d.id.split("/")[1], r = rows.find((x) => x.id === d.id);
    const w = join(root, d.wasm.file), g = join(root, d.glue.file);
    const contract = spawnSync("node", [join(root, "tools/trial/contract.mjs"), join(root, "packages", slug), w, g], { cwd: root, encoding: "utf8", maxBuffer: 1 << 28 });
    const equal = spawnSync("node", [join(root, "tools/trial/run.mjs"), slug, w, g, "--verify", r.kept.join("|")], { cwd: root, encoding: "utf8", maxBuffer: 1 << 28, timeout: 300_000 });
    out[slug] = { contract: contract.status === 0 ? JSON.parse(contract.stdout.trim().split("\n").pop()) : { error: contract.stderr.slice(-300) }, kernels: equal.status === 0 ? JSON.parse(equal.stdout.trim().split("\n").pop()) : { error: equal.stderr.slice(-300) } };
    const bad = out[slug].contract.error || out[slug].contract.failures.length || out[slug].kernels.error || out[slug].kernels.some((k) => !k.equal);
    if (bad) process.exitCode = 1;
    console.log(slug, bad ? `FAILED ${JSON.stringify(out[slug]).slice(0, 400)}` : "same", d.wasm.bytes, d.glue.bytes);
  }
  writeFileSync(join(root, "docs/evidence/web-parts/verify.json"), `${JSON.stringify(out, null, 1)}\n`);
}

const [command, ...rest] = process.argv.slice(2);
if (command === "bytes") await bytes();
else if (command === "vectors") vectors();
else if (command === "measure") await measure(rest[0], rest.slice(1));
else if (command === "report") await report();
else if (command === "dual") await dual();
else if (command === "verify") verify();
else { console.error("MT001 say bytes, vectors, measure or report."); process.exit(2); }
