// CATALOGUE.md §8.5's worked example, resolved for real: every id exists, the body record is the one the doc quotes,
// and a seeded copy resolves with no issues. Needs the generator modules (face, look, hair, footwear); skipped otherwise.
import { test } from "node:test";
import assert from "node:assert/strict";
import { createCatalogue, standardPacks, type CharacterDoc } from "@keel-engine/entity/character-catalogue";
import { HUMANS_CATALOGUE } from "../src/index.ts";

const load = async (m: string) => { try { return await import(m); } catch { return undefined; } };
const L = await load("@keel-engine/entity/character-look"), H = await load("@keel-engine/entity/character-hair"), F = await load("@keel-engine/entity/footwear"), Fc = await load("@keel-engine/entity/character-face");
const skip = L && H && F && Fc ? false : "generator modules not in this tree";

const doc = (seed: string | null, catalogue: string): CharacterDoc => ({
  schema: "keel.character@1", engine: "test", catalogue, frame: "f", seed,
  picks: {
    population: "population/human-female-adult", "face.archetype": "face.archetype/oval", "face.nose": "face.nose/broad-flat",
    "face.lips": "face.lips/full", "face.cheeks": "face.cheeks/high-prominent", "skin.tone": "skin.tone/monk-9.warm",
    "hair.style": "hair.style/coily-afro", "hair.colour": "hair.colour/blue-black", "accessories.eyewear": "accessories.eyewear/round",
    "footwear.program": "footwear.program/hightop",
  },
  overrides: { "body.proportion.size": 1.7 },
});

test("CATALOGUE.md §8.5: the worked example resolves with real ids and the quoted body", { skip }, () => {
  const cat = createCatalogue([...standardPacks({ look: L, hair: H, footwear: F, face: Fc }), HUMANS_CATALOGUE]);
  const plain = cat.resolve(doc(null, cat.hash));
  assert.deepEqual(plain.issues.filter((i) => i.level === "error"), []);
  for (const [node, id] of Object.entries(doc(null, cat.hash).picks)) assert.equal(plain.picks[node], `${id}@1`, node);
  assert.equal(plain.values.get("face.var.noseWidth"), Fc.FIELD_RANGES.noseWidth.sd * 1.5);
  const { record } = cat.proportionOf(plain);
  assert.equal(record.population, "human.female.adult");
  assert.equal(+record.seg.hipJointHeight!.toFixed(3), 0.888);
  assert.equal(+record.seg.kneeHeight!.toFixed(3), 0.459);
  // seed null leaves the hair generator's open fields unset: reported as a warning, never thrown
  assert.ok(plain.issues.every((i) => i.level === "warn"));
  const seeded = cat.resolve(doc("example-1", cat.hash));
  assert.deepEqual(seeded.issues, []);
  assert.equal(seeded.values.get("face.var.noseWidth"), Fc.FIELD_RANGES.noseWidth.sd * 1.5);
});
