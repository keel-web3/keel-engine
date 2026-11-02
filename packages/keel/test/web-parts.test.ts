// A web page's WebAssembly parts: what the build puts in, what stays out of the on-chain route, and how the loader falls back to JavaScript.
import assert from "node:assert/strict";
import { mkdtempSync, readFileSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { dirname, join } from "node:path";
import { test } from "node:test";
import { fileURLToPath } from "node:url";
import { run } from "../src/cli.ts";
import type { TargetReport } from "../src/target-build.ts";
import { pagePartsFor, readWebParts, shellRefuses, webPartsLoaderScript } from "../src/web-parts.ts";
// @ts-expect-error (a plain browser file, with no types)
import { webPartsLoader } from "../src/web-parts-loader.mjs";

const here = dirname(fileURLToPath(import.meta.url)), root = join(here, "..", "..", "..");
const fixture = join(here, "fixtures", "scene");
const quiet = async (work: () => Promise<unknown>) => { const log = console.log; console.log = () => {}; try { await work(); } finally { console.log = log; } };
const report = (out: string) => JSON.parse(readFileSync(join(out, "targets", "web", "fixtures-web-parts-scene", "target-report.json"), "utf8")) as TargetReport;
const html = (out: string) => readFileSync(join(out, "targets", "web", "fixtures-web-parts-scene", "index.html"), "utf8");

test("web.page_carries_parts_and_the_catalogs_javascript", async () => {
  const on = mkdtempSync(join(tmpdir(), "keel-parts-")), off = mkdtempSync(join(tmpdir(), "keel-parts-"));
  try {
    await quiet(() => run(["build", "fixtures/web-parts-scene", "--target", "web", "--project", fixture, "--out", on], { engineRoot: root, cwd: root }));
    await quiet(() => run(["build", "fixtures/web-parts-scene", "--target", "web", "--no-parts", "--project", fixture, "--out", off], { engineRoot: root, cwd: root }));
    const a = report(on), b = report(off);
    assert.ok(a.parts && a.parts.modules.length > 10);
    assert.deepEqual(a.parts.skipped, []);
    assert.deepEqual(a.reaches, { wallet: [], contract: [], rpc: [] });
    assert.equal(a.publishable, false);
    for (const m of a.parts.modules) {
      const e = a.envelopes.find((x) => x.id === m.id)!;
      assert.deepEqual([e.form, e.runs], ["dual", "wasm"], m.id);
    }
    assert.match(html(on), /keel-parts\/core\.wasm/);
    assert.doesNotMatch(html(off), /keel-parts\/core\.wasm/);
    // The JavaScript in both is the same: only the parts' own items separate them.
    assert.deepEqual(a.envelopes.map((e) => e.id), b.envelopes.map((e) => e.id));
    assert.ok(b.envelopes.every((e) => e.form === "js-only"));
  } finally { rmSync(on, { recursive: true }); rmSync(off, { recursive: true }); }
});

test("onchain.a_document_has_no_parts_or_loader", async () => {
  const out = mkdtempSync(join(tmpdir(), "keel-parts-"));
  try {
    await quiet(() => run(["document", "fixtures/web-parts-scene", "--project", fixture, "--out", out], { engineRoot: root, cwd: root }));
    const text = readFileSync(join(out, "documents", "fixtures", "web-parts-scene", "index.html"), "utf8");
    assert.doesNotMatch(text, /keel-parts/);
  } finally { rmSync(out, { recursive: true }); }
});

test("web.a_dev_build_stays_javascript", async () => {
  const out = mkdtempSync(join(tmpdir(), "keel-parts-"));
  try {
    await quiet(() => run(["build", "fixtures/web-parts-scene", "--target", "web", "--dev", "--project", fixture, "--out", out], { engineRoot: root, cwd: root }));
    const r = report(out);
    assert.deepEqual(r.parts!.modules, []);
    assert.ok(r.parts!.skipped.length > 10);
  } finally { rmSync(out, { recursive: true }); }
});

test("web.parts_are_checked_and_the_loader_passes_the_shell", async () => {
  const parts = [...(await readWebParts(root)).values()];
  assert.ok(parts.length > 0);
  assert.equal(shellRefuses(await webPartsLoaderScript(parts, ["keel/bake"])), false);
  const none = await pagePartsFor([], [{ manifest: { id: "x" }, bytes: new TextEncoder().encode("var a=1;") }]);
  assert.deepEqual(none.fragments, []);
  const refused = await pagePartsFor([], [{ manifest: { id: "x" }, bytes: new TextEncoder().encode("a=`${b}import(c)`;") }]);
  assert.deepEqual([...refused.loaderRuns], ["x"]);
  assert.equal(refused.assets[0]!.id, "x");
});

// The loader, on a page made by hand.
type Api = Record<string, (...a: number[]) => unknown>;
function page(glue: { startPart: (b: Uint8Array) => Promise<unknown>; overrides: (kp: unknown, js: Api) => Record<string, unknown> }, agent = "Mozilla/5.0 Chrome/156.0.0.0 Safari/537.36") {
  const factories = new Map<string, (ctx: unknown) => Promise<Api>>();
  const url = `data:text/javascript;base64,${Buffer.from("export const startPart = (b) => globalThis.__glue.startPart(b); export const overrides = (k, j) => globalThis.__glue.overrides(k, j);").toString("base64")}`;
  (globalThis as { __glue?: unknown }).__glue = glue;
  const g = {
    WebAssembly,
    navigator: { userAgent: agent },
    KEEL_ENGINE: { define: (m: { id: string }, f: (ctx: unknown) => Promise<Api>) => { factories.set(m.id, f); } },
    __KEEL_CONTENT__: { bytes: () => new Uint8Array(1), url: () => url },
  } as Record<string, unknown>;
  webPartsLoader({ "keel/x": { wasm: "w", glue: "g", kernels: ["f"] } }, [], g);
  (g["KEEL_ENGINE"] as { define: (m: { id: string }, f: () => Promise<Api>) => void }).define({ id: "keel/x" }, async () => ({ f: () => "js", other: () => "other" }));
  return { start: () => factories.get("keel/x")!({}), report: g["__KEEL_PARTS__"] as { modules: Record<string, { form: string; why?: string }> } };
}

test("web.loader_puts_kernels_on_the_api", async () => {
  const p = page({ startPart: async () => 1, overrides: () => ({ f: () => "wasm" }) });
  const api = await p.start();
  assert.equal(api["f"]!(), "wasm");
  assert.equal(api["other"]!(), "other");
  assert.equal(p.report.modules["keel/x"]!.form, "wasm");
});

test("web.loader_stays_javascript_off_chromium", async () => {
  const p = page({ startPart: async () => 1, overrides: () => ({ f: () => "wasm" }) }, "Mozilla/5.0 Gecko/20100101 Firefox/153.0");
  assert.equal((await p.start())["f"]!(), "js");
  assert.match(p.report.modules["keel/x"]!.why!, /Chromium only/);
});

test("web.loader_falls_back_when_a_part_wont_start", async () => {
  const p = page({ startPart: async () => { throw new Error("no exceptions here"); }, overrides: () => ({}) });
  assert.equal((await p.start())["f"]!(), "js");
  assert.match(p.report.modules["keel/x"]!.why!, /no exceptions here/);
});

test("web.loader_refuses_a_glue_that_adds_an_export", async () => {
  const p = page({ startPart: async () => 1, overrides: () => ({ invented: () => 1 }) });
  const api = await p.start();
  assert.equal(api["f"]!(), "js");
  assert.equal(api["invented"], undefined);
  assert.match(p.report.modules["keel/x"]!.why!, /invented/);
});

test("web.loader_drops_a_part_that_traps", async () => {
  let calls = 0;
  const p = page({ startPart: async () => 1, overrides: () => ({ f: () => { calls += 1; throw new WebAssembly.RuntimeError("unreachable"); } }) });
  const api = await p.start();
  assert.equal(api["f"]!(), "js");
  assert.equal(api["f"]!(), "js");
  assert.equal(calls, 1);
  assert.equal(p.report.modules["keel/x"]!.form, "js");
});

test("web.loader_keeps_a_kernels_own_errors", async () => {
  const p = page({ startPart: async () => 1, overrides: () => ({ f: () => { throw new RangeError("bad input"); } }) });
  const api = await p.start();
  assert.throws(() => api["f"]!(), RangeError);
  assert.equal(p.report.modules["keel/x"]!.form, "wasm");
});
