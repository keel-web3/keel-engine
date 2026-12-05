// packs/humans proportion bands: sound rows, the registration file pinned, the catalogue accepts them, Her/Him numbers.
import { test } from "node:test";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { checkPopulation, validateProportions } from "@keel-engine/entity";
import { BODY_PACK, TAXONOMY, createCatalogue, packIndexText } from "@keel-engine/entity/character-catalogue";
import { HUMANS_CATALOGUE, HUMAN_CHILD_6, HUMAN_FEMALE_ADULT, HUMAN_MALE_ADULT, HUMAN_POPULATIONS, HUMAN_SEGMENTS, solveHuman } from "../src/index.ts";

test("every band row is sound, cites a source and records its file:line", () => {
  for (const p of HUMAN_POPULATIONS) {
    assert.deepEqual(checkPopulation(p), [], p.id);
    for (const s of p.segments) { assert.match(s.at ?? "", /packs\/humans\/src\/populations\.ts:\d+/); assert.ok(s.source.split(" ")[0]! in p.sources); }
  }
  for (const p of [HUMAN_FEMALE_ADULT, HUMAN_MALE_ADULT]) assert.deepEqual(p.segments.map((s) => s.id), [...HUMAN_SEGMENTS]);
  assert.ok(HUMAN_CHILD_6.segments.length >= 18);
});

test("keel/catalogue.json is the pack's registration, current", () => {
  assert.equal(readFileSync(new URL("../keel/catalogue.json", import.meta.url), "utf8"), packIndexText(HUMANS_CATALOGUE));
});

test("the expected adult at the band's mean is in band and keeps every link", () => {
  for (const p of HUMAN_POPULATIONS) {
    const v = validateProportions(solveHuman(p === HUMAN_FEMALE_ADULT ? "female" : p === HUMAN_MALE_ADULT ? "male" : "child-6", p.segments[0]!.mean), p);
    assert.deepEqual([...v.red, ...v.amber], [], p.id);
  }
});

test("pinned records: Her 1.653 m and Him 1.78 m (expected bodies), and one seeded body", () => {
  const her = solveHuman("female", 1.653), him = solveHuman("male", 1.78), s = solveHuman("female", 1.653, 7);
  assert.equal(her.hash, "ad91f031009a5fcb");
  assert.equal(him.hash, "06cfcd7510ef4673");
  assert.equal(s.hash, "69852f49ae1fc38a");
  // the target leg chain body-B builds to (metres)
  assert.ok(Math.abs(her.seg.hipJointHeight! - 0.849) < 0.001 && Math.abs(her.seg.crotchHeight! - 0.755) < 0.001);
  assert.ok(Math.abs(him.seg.hipJointHeight! - 0.932) < 0.001 && Math.abs(him.seg.crotchHeight! - 0.844) < 0.001);
});

test("Her as she renders on 24b678c5 (diagnose 12:30): legs red, trunk short", () => {
  // measured / H from pairing/character/stills/body-b/m1d-sheet/24b678c5/her/diagnose-her-redline.json, at 1.653 m
  const S = 1.653, f = { hipJointHeight: .5711, kneeHeight: .3165, crotchHeight: .5159, thigh: .267, shank: .2798, hipToAcromion: .7942 - .5711, acromionToCrown: 1 - .7942, headHeight: .1278 };
  const seg: Record<string, number> = { stature: S };
  for (const [k, x] of Object.entries(f)) seg[k] = x * S;
  const v = validateProportions({ population: "human.female.adult", seg }, HUMAN_FEMALE_ADULT);
  for (const k of ["hipJointHeight", "kneeHeight", "crotchHeight", "shank", "thigh", "hipToAcromion", "crotch-stature", "legs-trunk"]) assert.ok(v.red.includes(k), k);
});

test("the catalogue registers the populations as recipes and solves a character's record from it", () => {
  const cat = createCatalogue([TAXONOMY, BODY_PACK, HUMANS_CATALOGUE]);
  assert.deepEqual(cat.recipesOf("population").map((r) => r.id), ["population/human-female-adult", "population/human-male-adult", "population/human-any-child-6"]);
  const doc = { schema: "keel.character@1" as const, engine: "", catalogue: cat.hash, frame: "f" as const, seed: null, picks: { "body.proportion": "body.proportion/long-legs" }, overrides: { "body.proportion.size": 1.653 } };
  const r = cat.resolve(doc), { record, skipped } = cat.proportionOf(r);
  assert.equal(record.population, "human.female.adult");
  assert.equal(record.size, 1.653);
  assert.ok(Math.abs(record.z.hipJointHeight! - 1.2) < 1e-3);
  assert.deepEqual(skipped, []);
  const child = cat.proportionOf(cat.resolve({ ...doc, picks: { population: "population/human-any-child-6" }, overrides: {} }));
  assert.equal(child.record.population, "human.any.child-6");
  assert.equal(child.record.size, HUMAN_CHILD_6.segments[0]!.mean);
});
