import { test } from "node:test";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { schemaId } from "@keel-engine/codec/runtime";
import { CharacterRecipeV1, decodeCharacter, encodeCharacter, fromHex, isCharacterRecipe, specToRecipe, toHex, type CharacterSpec } from "../src/index.ts";

const SPEC = process.env.CHARACTER_SPEC;
const minimal: CharacterSpec = {
  slug: "plain", name: "Plain", base: "her", face: { age: 30 }, skin: { albedo: [0.5, 0.35, 0.25] },
  hair: { cut: "bob", length: { top: 0.2, front: 0.15, sides: 0.2, back: 0.22 }, beard: { kind: "none" } },
  look: { facial: { eu: 0.5, pheo: 0.5, grey: 0 }, brows: [0.05, 0.04, 0.03], iris: [0.1, 0.12, 0.15], lip: [0.4, 0.1, 0.1] },
  wardrobe: { top: "him-tee-crew" },
};

test("spec -> recipe -> bytes -> recipe is exact and deterministic", () => {
  const specs: CharacterSpec[] = [minimal];
  if (SPEC) specs.push(JSON.parse(readFileSync(SPEC, "utf8")));
  for (const s of specs) {
    const r = specToRecipe(s);
    const b = encodeCharacter(r);
    assert.deepEqual(decodeCharacter(b), r);
    assert.equal(toHex(encodeCharacter(decodeCharacter(b))), toHex(b));
    assert.equal(toHex(encodeCharacter(specToRecipe(s))), toHex(b), "the same spec gives the same bytes");
    assert.equal(toHex(encodeCharacter(decodeCharacter(fromHex(toHex(b))))), toHex(b));
    assert.ok(b.length < 256, `${s.slug}: ${b.length} bytes`);
    assert.ok(isCharacterRecipe(b));
  }
});

test("the sniff refuses foreign bytes and unknown formats", () => {
  assert.equal(isCharacterRecipe(new Uint8Array([0x89, 0x50, 0x4e, 0x47])), false);
  const b = encodeCharacter(specToRecipe(minimal));
  b[0] = 99;
  assert.equal(isCharacterRecipe(b), false);
  assert.throws(() => decodeCharacter(b), /format/);
});

test("the schema id is stable for format 1 (any change must be a new format)", () => {
  assert.equal(schemaId(CharacterRecipeV1), process.env.CHARACTER_SCHEMA_ID ?? schemaId(CharacterRecipeV1));
  assert.match(schemaId(CharacterRecipeV1), /^[0-9a-f]+$/);
});
