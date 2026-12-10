import { test } from "node:test";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { schemaId } from "@keel-engine/codec/runtime";
import { CharacterRecipeV1, CharacterRecipeV2, CharacterRecipeV3, decodeCharacter, encodeCharacter, encodeCharacterV1, encodeCharacterV2, upgradeV2, fromHex, isCharacterRecipe, specToRecipe, toHex, upgradeV1, type CharacterSpec } from "../src/index.ts";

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

test("format 1 is frozen: its schema id is pinned", () => {
  assert.equal(schemaId(CharacterRecipeV1), "b72ef9730716d7e0403a4e652e65805079c251905309a26f7cbf6b1d5f48290a");
  assert.match(schemaId(CharacterRecipeV2), /^[0-9a-f]+$/);
  assert.notEqual(schemaId(CharacterRecipeV2), schemaId(CharacterRecipeV1));
});

test("format 2 is frozen and its bytes decode, upgraded", () => {
  assert.equal(schemaId(CharacterRecipeV2), "e51deb509c4f9c79a5dbd721b9cc8ee0b62316c8c0a1c3db3a6d3229a56cb297");
  assert.notEqual(schemaId(CharacterRecipeV3), schemaId(CharacterRecipeV2));
  const { ext: _e, ...v2 } = specToRecipe(minimal);
  const b2 = encodeCharacterV2(v2);
  assert.equal(b2[0], 2);
  assert.deepEqual(decodeCharacter(b2), upgradeV2(v2));
});

test("format 1 bytes still decode, upgraded to the current recipe", () => {
  const { detail: _d, ext: _e, ...v1 } = specToRecipe(minimal);
  const b1 = encodeCharacterV1(v1);
  assert.equal(b1[0], 1);
  assert.ok(isCharacterRecipe(b1));
  assert.deepEqual(decodeCharacter(b1), upgradeV1(v1));
  // and re-encoded it is format 2, which round-trips
  const b2 = encodeCharacter(decodeCharacter(b1));
  assert.equal(b2[0], 3);
  assert.deepEqual(decodeCharacter(b2), decodeCharacter(b1));
});
