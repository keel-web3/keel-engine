// packs/animals proportion bands: the proportion system is not human-only (a cat, adult and kitten).
import { test } from "node:test";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { checkPopulation, solveProportions, validateProportions } from "@keel-engine/entity";
import { BODY_PACK, TAXONOMY, createCatalogue, packIndexText } from "@keel-engine/entity/character-catalogue";
import { ANIMALS_CATALOGUE, CAT_ADULT, CAT_KITTEN_12WK, CAT_POPULATIONS } from "../src/index.ts";

test("cat bands are sound and registered", () => {
  for (const p of CAT_POPULATIONS) assert.deepEqual(checkPopulation(p), [], p.id);
  assert.equal(readFileSync(new URL("../keel/catalogue.json", import.meta.url), "utf8"), packIndexText(ANIMALS_CATALOGUE));
  const cat = createCatalogue([TAXONOMY, BODY_PACK, ANIMALS_CATALOGUE]);
  assert.ok(cat.population("cat.any.kitten-12wk"));
});

test("a cat solves from withers height; a kitten's head is big for its size", () => {
  const a = solveProportions({ withersHeight: 0.26 }, CAT_ADULT, 3), k = solveProportions({}, CAT_KITTEN_12WK, 3);
  assert.equal(a.size, 0.26);
  assert.deepEqual(validateProportions(a, CAT_ADULT).red, []);
  assert.ok(k.seg.headLength! / k.size > a.seg.headLength! / a.size);
  assert.equal(solveProportions({}, CAT_ADULT, 3).hash, solveProportions({}, CAT_ADULT, "3").hash);
  // a kitten's proportions on an adult band read red (head, paws)
  const v = validateProportions({ population: CAT_ADULT.id, seg: { withersHeight: 0.25, headLength: 0.25 * 0.45, manus: 0.25 * 0.26 } }, CAT_ADULT);
  assert.ok(v.red.includes("headLength"));
});

test("a human driver on a cat is skipped by the catalogue, not guessed", () => {
  const cat = createCatalogue([TAXONOMY, BODY_PACK, ANIMALS_CATALOGUE]);
  const r = cat.resolve({ schema: "keel.character@1", engine: "", catalogue: cat.hash, frame: "f", seed: "5", picks: { population: "population/cat-any-adult", "body.proportion": "body.proportion/long-legs" }, overrides: {} });
  const { record, skipped } = cat.proportionOf(r);
  assert.equal(record.population, "cat.any.adult");
  assert.deepEqual(skipped, ["hipJointHeight"]);
});
