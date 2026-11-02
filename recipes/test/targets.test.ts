import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { dirname, join } from "node:path";
import { test } from "node:test";
import { fileURLToPath } from "node:url";
import { ENGINE_ERRORS, EngineError } from "../../packages/keel/src/engine-errors.ts";
import { DEFAULT_TARGET, checkTarget, loadTarget, requireOnchainRoute, targetIds } from "../../packages/keel/src/target.ts";

const root = join(dirname(fileURLToPath(import.meta.url)), "..", "..");
const refuses = (code: string, work: () => unknown) => assert.throws(work, (e: unknown) => e instanceof EngineError && e.code === code);

test("target.every_profile_in_the_plan_exists_and_reads", () => {
  assert.deepEqual(targetIds(root), ["3ds", "android", "browser", "dreamcast", "ds", "gamecube", "gb", "gba", "gbc", "gg", "ios", "md", "n64", "nes", "new3ds", "onchain", "ps1", "ps2", "ps3", "ps4", "ps5", "psp", "saturn", "server", "sms", "snes", "steam", "steam-linux", "steam-mac", "steam-windows", "switch", "switch2", "web", "wii", "wiiu", "windows", "xbox", "xbox-one", "xbox-series", "xbox360"]);
  for (const id of targetIds(root)) assert.equal(loadTarget(root, id).id, id);
});

test("target.defaults_to_onchain_with_its_ceiling", () => {
  assert.equal(DEFAULT_TARGET, "onchain");
  const t = loadTarget(root);
  assert.equal(t.id, "onchain");
  assert.equal(t.route, "onchain");
  assert.equal(t.maxBytes, 2_000_000);
  assert.deepEqual(t.forms, ["js"]); // WASM on chain waits for Sprint 5.
});

test("target.only_onchain_takes_the_onchain_route", () => {
  const web = loadTarget(root, "web");
  refuses("TGT302", () => checkTarget({ ...web, route: "onchain" }));
  refuses("TGT302", () => checkTarget({ ...loadTarget(root), maxBytes: 3_000_000 }));
  refuses("TGT302", () => checkTarget({ ...loadTarget(root), route: "offchain" }));
  requireOnchainRoute(loadTarget(root));
  for (const id of targetIds(root).filter((t) => t !== "onchain")) refuses("TGT303", () => requireOnchainRoute(loadTarget(root, id)));
});

test("target.refuses_unknown_and_malformed", () => {
  refuses("TGT301", () => loadTarget(root, "no-such-target"));
  refuses("TGT301", () => loadTarget(root, "../package"));
  refuses("TGT302", () => checkTarget({ format: "other" }));
  refuses("TGT302", () => checkTarget({ ...loadTarget(root, "web"), forms: ["exe"] }));
  refuses("TGT302", () => checkTarget({ ...loadTarget(root, "web"), generate: "on_load" }));
});

test("engine.errors_are_one_catalog_across_ts_and_cpp", () => {
  const text = readFileSync(join(root, "native/generate/src/errors.inc"), "utf8");
  const cpp = [...text.matchAll(/^E\((\w+), "(.*)", "(.*)"\)$/gm)].map((m) => ({ code: m[1]!, why: m[2]!, fix: m[3]! }));
  assert.ok(cpp.length > 20);
  assert.deepEqual(cpp, [...ENGINE_ERRORS]);
  for (const row of ENGINE_ERRORS) { assert.ok(row.why.length > 0); assert.ok(row.fix.length > 0); }
});

test("target.tools_are_pinned_or_say_why", () => {
  const seen = new Map<string, string>();
  for (const id of targetIds(root)) {
    for (const tool of loadTarget(root, id).tools ?? []) {
      // A tool pinned in two profiles is pinned the same in both, so one install serves them.
      const key = `${tool.id}@${tool.version}`;
      const pins = JSON.stringify(tool.assets ?? null);
      if (seen.has(key)) assert.equal(pins, seen.get(key), `${id}: ${key}`);
      seen.set(key, pins);
    }
  }
  assert.ok(seen.has("gbdk-2020@4.5.0") && seen.has("sameboy-tester@1.0.4"));
  const gbc = loadTarget(root, "gbc");
  refuses("TGT302", () => checkTarget({ ...gbc, tools: [{ id: "x", role: "tester", version: "1" }] }));
  refuses("TGT302", () => checkTarget({ ...gbc, tools: [{ id: "x", role: "tester", version: "1", assets: { unix: [{ url: "https://example.org/x.zip", sha256: "abc" }] } }] }));
  refuses("TGT302", () => checkTarget({ ...gbc, tools: [{ id: "x", role: "tester", version: "1", assets: { unix: [{ url: "http://example.org/x.zip", sha256: "0".repeat(64) }] } }] }));
});
