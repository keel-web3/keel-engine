import assert from "node:assert/strict";
import { execFileSync } from "node:child_process";
import { existsSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { dirname, join, resolve } from "node:path";
import { test } from "node:test";
import { fileURLToPath } from "node:url";
import { run } from "../src/cli.ts";
import { EngineError } from "../src/engine-errors.ts";
import { decodeEnvelope, envelopeForm } from "../src/envelope.ts";
import { buildForTarget, reachesOf } from "../src/target-build.ts";
import type { TargetReport } from "../src/target-build.ts";
import { loadTarget } from "../src/target.ts";
import { readWorkspace } from "../src/workspace.ts";

const here = dirname(fileURLToPath(import.meta.url));
const root = resolve(here, "..", "..", "..");
const fixture = join(here, "fixtures", "hello");
const blocker = join(here, "fixtures", "no-network.mjs");
const refuses = async (code: string, work: () => unknown) => assert.rejects(async () => work(), (e: unknown) => e instanceof EngineError && e.code === code);
const scratch = () => mkdtempSync(join(tmpdir(), "keel-target-"));
const quiet = async (work: () => Promise<unknown>) => { const log = console.log; console.log = () => {}; try { await work(); } finally { console.log = log; } };

test("web.build_reports_size_and_envelopes_and_is_never_publishable", async () => {
  const out = scratch();
  try {
    await quiet(() => run(["build", "fixtures/hello", "--target", "web", "--project", fixture, "--out", out, "--dev"], { engineRoot: root, cwd: root }));
    const dir = join(out, "targets", "web", "fixtures-hello");
    const report = JSON.parse(readFileSync(join(dir, "target-report.json"), "utf8")) as TargetReport;
    assert.equal(report.route, "offchain");
    assert.equal(report.publishable, false);
    assert.ok(report.totals.bytes > 1000 && report.totals.brotli < report.totals.bytes);
    assert.ok(report.files.some((f) => f.path === "index.html"));
    assert.ok(report.envelopes.length >= 2);
    for (const e of report.envelopes) {
      assert.equal(e.form, "js-only");
      assert.equal(e.runs, "js");
      const { envelope } = await decodeEnvelope(new Uint8Array(readFileSync(join(dir, e.file))));
      assert.equal(envelopeForm(envelope), "js-only");
    }
  } finally { rmSync(out, { recursive: true }); }
});

test("web.build_needs_no_wallet_contract_or_rpc", async () => {
  // A separate process with the network blocked and no chain settings at all, from verified module bytes. Any socket, DNS lookup or fetch throws.
  const out = scratch();
  try {
    const env = Object.fromEntries(Object.entries(process.env).filter(([k]) => !/RPC|PRIVATE_KEY|WALLET|MNEMONIC|ALCHEMY|INFURA|ETH/i.test(k)));
    execFileSync(process.execPath, ["--import", blocker, join(root, "packages/keel/src/cli.ts"), "build", "fixtures/hello", "--target", "web", "--project", fixture, "--out", out], { cwd: root, env, stdio: "pipe" });
    const report = JSON.parse(readFileSync(join(out, "targets", "web", "fixtures-hello", "target-report.json"), "utf8")) as TargetReport;
    assert.deepEqual(report.reaches, { wallet: [], contract: [], rpc: [] });
    const html = readFileSync(join(out, "targets", "web", "fixtures-hello", "index.html"), "utf8");
    assert.deepEqual(reachesOf([html]), { wallet: [], contract: [], rpc: [] });
  } finally { rmSync(out, { recursive: true }); }
});

test("web.the_scan_can_fail", () => {
  assert.deepEqual(reachesOf(["window.ethereum.request({method:'eth_call'}) new JsonRpcProvider(x)"]), { wallet: ["window.ethereum"], contract: ["eth_call"], rpc: ["JsonRpcProvider"] });
});

test("web.no_network_blocker_works", () => {
  assert.throws(() => execFileSync(process.execPath, ["--import", blocker, "-e", "await fetch('http://127.0.0.1:9/')", "--input-type=module"], { stdio: "pipe" }), /network blocked/);
  assert.throws(() => execFileSync(process.execPath, ["--import", blocker, "-e", "import('node:net').then((n) => n.connect(9, '127.0.0.1'))", "--input-type=module"], { stdio: "pipe" }), /network blocked/);
});

test("target.offchain_refused_on_the_publish_path", async () => {
  for (const target of ["web", "steam", "server", "gbc"]) {
    await refuses("TGT303", () => run(["plan", "--target", target], { engineRoot: root, cwd: root }));
    await refuses("TGT303", () => run(["index", "--target", target], { engineRoot: root, cwd: root }));
    await refuses("TGT303", () => run(["verify-origin", "--target", target], { engineRoot: root, cwd: root }));
  }
});

test("target.a_form_that_cant_run_is_refused_at_build_time", async () => {
  const out = scratch();
  try {
    const workspace = await readWorkspace(root, { projects: [fixture] });
    const js = { ...loadTarget(root, "web"), forms: ["native" as const] };
    await refuses("ENV104", () => buildForTarget({ engineRoot: root, target: js, workspace, out, game: "fixtures/hello", dev: true }));
  } finally { rmSync(out, { recursive: true }); }
});

test("target.no_builder_yet_is_a_stable_refusal", async () => {
  await refuses("TGT304", () => run(["build", "fixtures/hello", "--target", "gbc", "--project", fixture], { engineRoot: root, cwd: root }));
  await refuses("TGT304", () => run(["build", "--target", "web"], { engineRoot: root, cwd: root }));
});

test("target.unknown_is_refused_before_anything_builds", async () => {
  await refuses("TGT301", () => run(["build", "--target", "dreamcast"], { engineRoot: root, cwd: root }));
});

test("onchain.target_flag_changes_no_bytes", async () => {
  const a = scratch(), b = scratch();
  try {
    await quiet(() => run(["document", "fixtures/hello", "--project", fixture, "--out", a, "--dev"], { engineRoot: root, cwd: root }));
    await quiet(() => run(["document", "fixtures/hello", "--target", "onchain", "--project", fixture, "--out", b, "--dev"], { engineRoot: root, cwd: root }));
    const at = (d: string) => readFileSync(join(d, "documents", "fixtures", "hello", "index.html"));
    assert.ok(at(a).equals(at(b)));
  } finally { rmSync(a, { recursive: true }); rmSync(b, { recursive: true }); }
});

test("target.overlay_adds_a_games_own_lines_to_one_target", async () => {
  const out = scratch();
  try {
    const overlay = join(out, "fix.json");
    writeFileSync(overlay, JSON.stringify({ prepare: ["hills(seed: 7) generate: build"], fix: ["foliage.art.texture size: 8"] }));
    await quiet(() => run(["build", "fixtures/hello", "--target", "web", "--project", fixture, "--out", out, "--dev", "--overlay", overlay], { engineRoot: root, cwd: root }));
    const saved = JSON.parse(readFileSync(join(out, "targets", "web", "fixtures-hello", "target.json"), "utf8")) as { fix: string[] };
    assert.deepEqual(saved.fix, ["foliage.art.texture size: 8"]);
    assert.equal(loadTarget(root, "web").fix, undefined);
  } finally { rmSync(out, { recursive: true }); }
});

test("target.generate_pack_is_built_ahead_and_ships_in_an_envelope", async (t) => {
  const tool = ["engine", "env"].map((d) => join(root, "native/build", d, "generate/keel_generate_tool")).find((f) => existsSync(f));
  if (!tool) return t.skip("no native tool built");
  const out = scratch();
  try {
    const overlay = join(out, "prepare.json");
    writeFileSync(overlay, JSON.stringify({ prepare: ["plant(type: each, seed: 1) generate: build", "hills(seed: 1..3) generate: build"] }));
    await quiet(() => run(["build", "fixtures/hello", "--target", "web", "--project", fixture, "--out", out, "--dev", "--overlay", overlay, "--generate-tool", tool], { engineRoot: root, cwd: root }));
    const dir = join(out, "targets", "web", "fixtures-hello");
    const report = JSON.parse(readFileSync(join(dir, "target-report.json"), "utf8")) as TargetReport;
    const pack = report.envelopes.find((e) => e.id === "generated/web")!;
    assert.equal(pack.form, "asset-only");
    const first = execFileSync(tool, ["pack", "--target", join(dir, "target.json"), "--out", join(out, "again.pack")], { encoding: "utf8" });
    assert.ok(JSON.parse(first).entries.length > 3);
    assert.ok(readFileSync(join(out, "again.pack")).equals(readFileSync(join(dir, "generated.pack"))));
    const got = JSON.parse(execFileSync(tool, ["get", "--target", join(dir, "target.json"), "--pack", join(dir, "generated.pack"), "hills(seed: 2)"], { encoding: "utf8" })) as { results: Array<{ from: string }> };
    assert.equal(got.results[0]!.from, "pack");
  } finally { rmSync(out, { recursive: true }); }
});

test("target.release_refuses_a_pack_missing_build_paths_and_dev_warns", async (t) => {
  const tool = ["engine", "env"].map((d) => join(root, "native/build", d, "generate/keel_generate_tool")).find((f) => existsSync(f));
  if (!tool) return t.skip("no native tool built");
  const out = scratch();
  try {
    const small = join(out, "small.json"), wide = join(out, "wide.json"), base = JSON.parse(readFileSync(join(root, "recipes/targets/web.json"), "utf8")) as Record<string, unknown>;
    writeFileSync(small, JSON.stringify({ ...base, prepare: ["hills(seed: 1) generate: build"] }));
    writeFileSync(wide, JSON.stringify({ prepare: ["hills(seed: 1..3) generate: build"] }));
    const pack = join(out, "small.pack");
    execFileSync(tool, ["pack", "--target", small, "--out", pack], { stdio: "pipe" });
    const build = (extra: string[]) => run(["build", "fixtures/hello", "--target", "web", "--project", fixture, "--out", out, "--overlay", wide, "--generate-tool", tool, "--pack", pack, ...extra], { engineRoot: root, cwd: root });
    await refuses("TGT305", () => quiet(() => build([])));
    await quiet(() => build(["--dev"]));
    assert.ok(existsSync(join(out, "targets", "web", "fixtures-hello", "generated.pack")));
    await refuses("TGT305", () => quiet(() => run(["build", "fixtures/hello", "--target", "web", "--project", fixture, "--out", out, "--overlay", wide], { engineRoot: root, cwd: root })));
  } finally { rmSync(out, { recursive: true }); }
});

// KEEL_BASELINE_DIR is a checkout of an earlier commit, run by hand before a release of the format: it's what proves "byte-identical", and a later module change will rightly differ from a pin.
test("onchain.plan_document_and_catalog_match_a_baseline_checkout", async (t) => {
  const base = process.env.KEEL_BASELINE_DIR;
  if (!base) return t.skip("set KEEL_BASELINE_DIR");
  const a = scratch(), b = scratch();
  try {
    const cli = (cwd: string, out: string) => {
      const project = join(cwd, "packages/keel/test/fixtures/hello");
      for (const args of [["document", "fixtures/hello", "--project", project, "--out", out], ["document", "fixtures/hello", "--project", project, "--out", join(out, "dev"), "--dev"], ["plan", "--out", join(out, "plan")]])
        execFileSync(process.execPath, [join(cwd, "packages/keel/src/cli.ts"), ...args], { cwd, stdio: "pipe" });
    };
    cli(base, a);
    cli(root, b);
    for (const file of ["documents/fixtures/hello/index.html", "documents/fixtures/hello/report.json", "dev/documents/fixtures/hello/index.html", "dev/documents/fixtures/hello/report.json", "plan/publish-plan.json"])
      assert.ok(readFileSync(join(a, file)).equals(readFileSync(join(b, file))), file);
    assert.ok(readFileSync(join(base, "catalog/catalog.json")).equals(readFileSync(join(root, "catalog/catalog.json"))));
  } finally { rmSync(a, { recursive: true }); rmSync(b, { recursive: true }); }
});
