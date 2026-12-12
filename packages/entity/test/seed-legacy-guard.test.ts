// [seed-schemes] The legacy guard: every generator KEEL shipped before stable seeds still gives 5fe12403's outputs
// (test/fixtures/seed-legacy-5fe12403.json), and the plain choiceStream is the stable scheme while PUBLISHED callers
// stay on v1 unless they run as a stable revision (withSeedScheme).
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import test from "node:test";
import { seedStream } from "@keel-engine/core/stable-seed";
import { createRoll, deriveSeed, stream } from "@keel-engine/core/rng";
import { PUBLISHED, choiceStream, withSeedScheme } from "../src/seed-scheme.ts";
import { hairOf } from "../src/character-hair/index.ts";
import { legacyCases } from "./seed-legacy-cases.ts";

const file = JSON.parse(readFileSync(new URL("./fixtures/seed-legacy-5fe12403.json", import.meta.url), "utf8")) as {
  commit: string; cases: Record<string, string>; runtimeVariants: Record<string, Record<string, string>>;
};
// The goldens were written at 5fe12403 on Node 22 (.node-version); footwear and polish colours use Math functions
// whose last bits differ on newer V8, so other majors carry their own 5fe12403 values for those cases.
const major = `node${process.versions.node.split(".")[0]}`;
const golden = { commit: file.commit, cases: { ...file.cases, ...(major === "node22" ? {} : file.runtimeVariants[major] ?? {}) } };

test("legacy guard: every published generator equals 5fe12403 for fixed seeds", async (t) => {
  if (major !== "node22" && !file.runtimeVariants[major]) t.diagnostic(`no 5fe12403 variant recorded for ${major}: footwear/polish may differ`);
  const { cases, skipped } = await legacyCases();
  for (const [name, hash] of Object.entries(cases)) assert.equal(hash, golden.cases[name], `${name} moved from ${golden.commit}`);
  assert.deepEqual(Object.keys(cases).sort(), Object.keys(golden.cases).filter((k) => !skipped.includes(k)).sort());
  if (skipped.length) t.diagnostic(`not loadable under strip-only TypeScript (run with --experimental-transform-types): ${skipped.join(", ")}`);
});

test("choiceStream: the plain call is stable (v2); v1 and PUBLISHED are the positional stream", () => {
  const v1 = (s: unknown, n: string) => stream(createRoll(deriveSeed(deriveSeed(String(s), "entity"), n)), 0);
  for (const s of [0, 7, "abc", "0xa11ce"]) {
    assert.equal(choiceStream(s, "hair").f(), seedStream(s, "entity").at("hair").f());
    assert.equal(choiceStream(s, "hair", { scheme: "v1" }).f(), v1(s, "hair").f());
    assert.equal(choiceStream(s, "hair", PUBLISHED).f(), v1(s, "hair").f());
    assert.equal(choiceStream(s, "hair", { epoch: 0 }).f(), choiceStream(s, "hair").f());
    assert.notEqual(choiceStream(s, "hair", { epoch: 1 }).f(), choiceStream(s, "hair").f());
  }
});

test("withSeedScheme runs a published generator as its stable revision, and only inside the call", () => {
  const was = JSON.stringify(hairOf(3, { frame: "f" }));
  const v2 = withSeedScheme("v2", () => choiceStream(3, "hair.style.length", PUBLISHED).f());
  assert.equal(v2, seedStream(3, "entity").at("hair.style.length").f());
  assert.equal(withSeedScheme("v2", () => choiceStream(3, "x", { scheme: "v1" }).f()), choiceStream(3, "x", { scheme: "v1" }).f(), "an explicit v1 stays v1");
  assert.equal(JSON.stringify(hairOf(3, { frame: "f" })), was, "outside the wrapper nothing moved");
  assert.throws(() => withSeedScheme("v2", () => { throw new Error("boom"); }));
  assert.equal(choiceStream(3, "y", PUBLISHED).f(), choiceStream(3, "y", { scheme: "v1" }).f(), "restored after a throw");
});
