// Writes test/fixtures/seed-legacy-5fe12403.json: the legacy guard's goldens. Run it ONLY on a checkout of 5fe12403
// (the last commit before the stable seed scheme; its seed-legacy-cases.ts calls the plain choiceStream, which was
// the v1 stream then).
//   node --experimental-transform-types packages/entity/tools/seed-legacy-goldens.ts       every case, on the repo's
//                                                                                         .node-version major (22)
//   node packages/entity/tools/seed-legacy-goldens.ts --variant                            add the cases that differ on
//                                                                                         this Node major (footwear and
//                                                                                         polish colours use Math
//                                                                                         functions whose last bits
//                                                                                         changed between V8 versions)
import { existsSync, readFileSync, writeFileSync } from "node:fs";
import { legacyCases } from "../test/seed-legacy-cases.ts";

const file = new URL("../test/fixtures/seed-legacy-5fe12403.json", import.meta.url);
const major = process.versions.node.split(".")[0]!;
const { cases, skipped } = await legacyCases();
if (process.argv.includes("--variant")) {
  const g = JSON.parse(readFileSync(file, "utf8"));
  const diff = Object.fromEntries(Object.entries(cases).filter(([k, v]) => g.cases[k] !== v));
  g.runtimeVariants = { ...g.runtimeVariants, [`node${major}`]: diff };
  writeFileSync(file, JSON.stringify(g, null, 1) + "\n");
} else {
  if (skipped.length) throw new Error(`run with --experimental-transform-types: ${skipped.join(", ")} did not load`);
  const old = existsSync(file) ? JSON.parse(readFileSync(file, "utf8")) : {};
  writeFileSync(file, JSON.stringify({ schema: "keel.seed-legacy@1", commit: "5fe12403", runtime: `node${major}`, cases, runtimeVariants: old.runtimeVariants ?? {} }, null, 1) + "\n");
}
