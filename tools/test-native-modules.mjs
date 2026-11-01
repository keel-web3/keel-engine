#!/usr/bin/env node
// The module check has to fail when it should. Over copies of a built tree's libraries: plant a call into a library that its
// manifest doesn't allow, and the named problem has to appear; the same copies with nothing planted have to pass.
// Usage: node tools/test-native-modules.mjs <build dir>
import { execFileSync, spawnSync } from "node:child_process";
import { cpSync, mkdtempSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

const ROOT = join(dirname(fileURLToPath(import.meta.url)), "..");
const build = process.argv[2];
if (!build) { console.error("usage: test-native-modules.mjs <build dir>"); process.exit(2); }

const check = (dir) => spawnSync("node", [join(ROOT, "tools/check-native-modules.mjs"), dir], { encoding: "utf8" });
const PLANTS = [
  // core's exact maths isn't host maths, so a hostMath module may not take it.
  { code: "KM012", library: "tree-mechanics", source: "namespace keel { double dsin(double); } double planted(double x) { return keel::dsin(x); }\n" },
];

function copy() {
  const dir = mkdtempSync(join(tmpdir(), "keel-modules-"));
  cpSync(join(build, "keel"), join(dir, "keel"), { recursive: true, filter: (f) => !/\/(test|CMakeFiles)(\/|$)/.test(f) });
  return dir;
}

let failed = 0;
const clean = copy();
const base = check(clean);
rmSync(clean, { recursive: true, force: true });
if (base.status !== 0) { console.error(`the unplanted copy should pass:\n${base.stdout}${base.stderr}`); failed += 1; }

for (const plant of PLANTS) {
  const dir = copy();
  const cpp = join(dir, "plant.cpp"), object = join(dir, "plant.o");
  writeFileSync(cpp, plant.source);
  execFileSync("c++", ["-std=c++20", "-c", cpp, "-o", object]);
  execFileSync("ar", ["r", join(dir, "keel", `libkeel_${plant.library}.a`), object], { stdio: "ignore" });
  const run = check(dir);
  rmSync(dir, { recursive: true, force: true });
  if (run.status === 0 || !run.stderr.includes(`${plant.code} ${plant.library}`)) { console.error(`planted ${plant.code} wasn't caught:\n${run.stdout}${run.stderr}`); failed += 1; }
  else console.log(`caught: ${run.stderr.split("\n").find((l) => l.startsWith(plant.code))}`);
}
console.log(failed ? `${failed} failed` : "module check fails when it should");
process.exit(failed ? 1 : 0);
