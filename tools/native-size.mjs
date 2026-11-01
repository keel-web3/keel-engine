// What one object costs alone: node tools/native-size.mjs <build-dir> [--json]
// Native size of keel_one_object beside the whole vector runner, and which keel libraries it pulls in.

import { execFileSync } from "node:child_process";
import { existsSync, statSync } from "node:fs";
import { join } from "node:path";

const build = process.argv[2];
if (!build) { console.error("KS001 no build dir. Fix: pass the cmake build dir."); process.exit(2); }
const test = join(build, "keel/test");
const pick = (name) => [name, `${name}.wasm`, `${name}.exe`].map((f) => join(test, f)).find(existsSync);
const one = pick("keel_one_object"), all = pick("keel_vectors");
if (!one) { console.error("KS002 keel_one_object isn't built. Fix: build that target."); process.exit(2); }
const rsp = execFileSync("cmake", ["--build", build, "--target", "keel_one_object", "--", "-t", "commands", "keel_one_object"], { encoding: "utf8" });
const libs = [...new Set([...rsp.matchAll(/libkeel_(\w+)\.a/g)].map((m) => m[1]))].sort();
const report = { object: statSync(one).size, runner: all ? statSync(all).size : null, libs };
console.log(JSON.stringify(report));
