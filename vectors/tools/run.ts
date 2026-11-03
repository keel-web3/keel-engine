// The TypeScript half of the gate: runs every suite in vectors/manifest.json through ops.ts, case by case, on this host.
//
//   node vectors/tools/run.ts
//
// A suite pinned to another host's Math (`ts` in the manifest) is reported as skipped, never as passed.

import "./pin-math.ts";
import { createHash } from "node:crypto";
import { readFileSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";
import { SOURCE_STATE } from "./keel-modules.ts";
import { OPS } from "./ops.ts";

const ROOT = join(dirname(fileURLToPath(import.meta.url)), "..");
const manifest = JSON.parse(readFileSync(join(ROOT, "manifest.json"), "utf8")) as { suites: Array<{ name: string; file: string; sha256: string; cases: number; ts: string; source?: string }> };
const host = `${process.platform}-${process.arch}`;
let failed = 0, cases = 0;
for (const suite of manifest.suites) {
  const text = readFileSync(join(ROOT, suite.file), "utf8");
  if (createHash("sha256").update(text).digest("hex") !== suite.sha256) throw new Error(`${suite.name}: file isn't the manifest's`);
  if (suite.ts !== "any" && suite.ts !== host) { console.log(`${suite.name}: skipped, pins ${suite.ts}`); continue; }
  if (suite.source && SOURCE_STATE !== "here") { console.log(`${suite.name}: skipped, ${suite.source} source ${SOURCE_STATE}`); continue; }
  let passed = 0, count = 0;
  for (const row of text.split("\n")) {
    if (!row || row.startsWith("#")) continue;
    const [left, want] = row.split(" = ") as [string, string];
    const [op, ...input] = left.split(" ");
    count += 1;
    const got = OPS[op!]!(input).join(" ");
    if (got === want) passed += 1;
    else if (count - passed <= 20) console.error(`${suite.name}: ${left}\n  got  ${got}\n  want ${want}`);
  }
  if (count !== suite.cases) throw new Error(`${suite.name}: ${count} cases, manifest says ${suite.cases}`);
  console.log(`${suite.name}: ${count} cases, ${passed} pass, ${count - passed} fail`);
  cases += count;
  failed += count - passed;
}
console.log(`typescript ${host}: ${cases} cases, ${failed} failed`);
process.exit(failed === 0 && cases > 0 ? 0 : 1);
