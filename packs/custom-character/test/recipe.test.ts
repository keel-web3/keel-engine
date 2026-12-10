import { test } from "node:test";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { schemaId } from "@keel-engine/codec/runtime";
import {
  CharacterPinsV4, CharacterRecipeV1, CharacterRecipeV2, CharacterRecipeV3, DEFAULT_RECIPE, SLOTS, decodeCharacter, decodePins, encodeCharacter, encodeCharacterV1, encodeCharacterV2, encodeCharacterV3,
  fromHex, isCharacterRecipe, pinsOf, recipeOfPins, specToRecipe, toHex, upgradeV1, upgradeV2, upgradeV3, type CharacterRecipe, type CharacterRecipeV3Data, type CharacterSpec,
} from "../src/index.ts";

const SPEC = process.env.CHARACTER_SPEC;
const minimal: CharacterSpec = {
  slug: "plain", name: "Plain", base: "her", face: { age: 30 }, skin: { albedo: [0.5, 0.35, 0.25] },
  hair: { cut: "bob", length: { top: 0.2, front: 0.15, sides: 0.2, back: 0.22 }, beard: { kind: "none" } },
  look: { facial: { eu: 0.5, pheo: 0.5, grey: 0 }, brows: [0.05, 0.04, 0.03], iris: [0.1, 0.12, 0.15], lip: [0.4, 0.1, 0.1] },
  wardrobe: { top: "him-tee-crew" },
};
const specs = (): CharacterSpec[] => [minimal, ...(SPEC ? [JSON.parse(readFileSync(SPEC, "utf8")) as CharacterSpec] : [])];
/** the view back as format 3 (the frozen ext grid), to write old-format fixtures */
function asV3(r: CharacterRecipe): CharacterRecipeV3Data {
  const { body, ...rest } = r;
  const ext: [string, number][] = ([["skullLength", r.face.skull.length], ["skullBreadth", r.face.skull.breadth], ["skullHeight", r.face.skull.height], ["crownRound", r.face.skull.round],
    ["smirk", r.mint.expression.smirk], ["lidRaise", r.mint.expression.lidRaise], ["browLift", r.mint.expression.browLift], ["browHair", r.look.browGroom.strands], ["neckLength", body.neckLength],
    ["belly", body.belly], ["hatPerch", r.look.headwear.perch], ["hatDiameter", r.look.headwear.diameter], ["chestSoft", body.chestSoft]] as [string, number][]).filter(([, v]) => v !== 0);
  const { crown, top, perch: _p, diameter: _d, ...hw } = r.look.headwear;
  const { beardZones: bz, browGroom: bg, ...look } = r.look;
  const { cling: _c, scoop: _s, ...wardrobe } = r.wardrobe;
  const { smirk: _a, lidRaise: _b, browLift: _e, browLower: _x1, browRaise: _x2, noseWrinkle: _x3, mouthSquare: _x4, mouthO: _x5, teeth: _x6, ...expression } = r.mint.expression;
  const { skull: _k, philtrum: _ph, iris: _ir, caricature: _ca, ...face } = r.face;
  const { weathered: _w, ...skin } = r.skin;
  return { ...rest, face, skin, look: { ...look, headwear: hw }, wardrobe, mint: { ...r.mint, expression }, detail: { headwear: { crown, top }, beard: { grey: bz.grey, edge: bz.edge }, brows: { density: bg.density, hair: bg.hair } }, ext } as never;
}

test("format 4: spec -> view -> pins -> bytes -> view is exact and deterministic", () => {
  for (const s of specs()) {
    const r = specToRecipe(s);
    const b = encodeCharacter(r);
    assert.equal(b[0], 4);
    assert.deepEqual(decodeCharacter(b), r);
    assert.equal(toHex(encodeCharacter(decodeCharacter(b))), toHex(b));
    assert.equal(toHex(encodeCharacter(specToRecipe(s))), toHex(b), "the same spec gives the same bytes");
    assert.equal(toHex(encodeCharacter(decodeCharacter(fromHex(toHex(b))))), toHex(b));
    assert.ok(b.length < 256, `${s.slug}: ${b.length} bytes`);
    assert.ok(isCharacterRecipe(b));
  }
});

test("format 4 stores only the pins: the default view is empty, one changed slot is one pin", () => {
  const empty = encodeCharacter({ ...DEFAULT_RECIPE, slug: "x", name: "X" });
  assert.equal(decodePins(empty).pins.size, 0);
  const r = recipeOfPins(new Map([["look.headwear.kind", "fez"]]), { slug: "x", name: "X" });
  const p = decodePins(encodeCharacter(r)).pins;
  assert.deepEqual([...p], [["look.headwear.kind", "fez"]]);
  assert.equal(r.look.headwear.kind, "fez");
});

test("the slot table is append-only: numbers, paths and grids are pinned", () => {
  const defined = SLOTS.flatMap((s, i) => (s ? [`${i}:${s.path}:${JSON.stringify(s.q)}`] : []));
  // the first slots of each group never move
  assert.equal(SLOTS[0]!.path, "body.rig");
  assert.equal(SLOTS[42]!.path, "look.headwear.kind");
  assert.equal(SLOTS[64]!.path, "face.var.eyeSize");
  assert.equal(SLOTS[128]!.path, "body.neck.width");
  assert.equal(SLOTS[144]!.path, "performance.signature.hair");
  assert.equal(SLOTS[208]!.path, "presentation.pose");
  assert.equal(SLOTS[223]!.path, "body.neck.forward");
  assert.equal(new Set(defined.map((d) => d.split(":")[1])).size, defined.length, "every slot path is unique");
  assert.equal(schemaId(CharacterPinsV4), "0e344c0a0ec3f6f3a44769fd3dd8c5713ff2bbf1c9cec96b9d4b53e1cf51300a");
  assert.equal(JSON.stringify(DEFAULT_RECIPE).length > 0, true);
});

test("the sniff refuses foreign bytes and unknown formats", () => {
  assert.equal(isCharacterRecipe(new Uint8Array([0x89, 0x50, 0x4e, 0x47])), false);
  const b = encodeCharacter(specToRecipe(minimal));
  b[0] = 99;
  assert.equal(isCharacterRecipe(b), false);
  assert.throws(() => decodeCharacter(b), /format/);
});

test("formats 1-3 are frozen: schema ids pinned", () => {
  assert.equal(schemaId(CharacterRecipeV1), "b72ef9730716d7e0403a4e652e65805079c251905309a26f7cbf6b1d5f48290a");
  assert.equal(schemaId(CharacterRecipeV2), "e51deb509c4f9c79a5dbd721b9cc8ee0b62316c8c0a1c3db3a6d3229a56cb297");
  assert.notEqual(schemaId(CharacterRecipeV3), schemaId(CharacterRecipeV2));
});

test("format 3 bytes decode into the view and re-encode as the same pins", () => {
  for (const s of specs()) {
    // (format 3 had no cling, scoop, head-forward, a-shirt, philtrum, iris size, caricature or the bread-wavy knife: those are format 4 pins)
    const r0 = specToRecipe(s), r = { ...r0, face: { ...r0.face, philtrum: 0, iris: 1, caricature: 1 }, body: { ...r0.body, neckForward: 0, shoulderWidth: 0, armLength: 0, armMuscle: 0 }, skin: { ...r0.skin, weathered: 0 }, prop: { ...r0.prop, variant: (r0.prop.variant === "bread-wavy" ? "bread" : r0.prop.variant) as never }, wardrobe: { ...r0.wardrobe, top: (r0.wardrobe.top === "a-shirt" ? "him-tank" : r0.wardrobe.top) as never, cling: 0, scoop: 0 } };
    const b3 = encodeCharacterV3(asV3(r));
    assert.equal(b3[0], 3);
    assert.deepEqual(decodeCharacter(b3), r);
    assert.deepEqual([...pinsOf(decodeCharacter(b3))], [...pinsOf(r)]);
  }
});

test("format 2 and format 1 bytes still decode, upgraded into the view", () => {
  const v3 = asV3(specToRecipe(minimal));
  const { ext: _e, ...v2 } = v3;
  const b2 = encodeCharacterV2(v2);
  assert.deepEqual(decodeCharacter(b2), upgradeV3(upgradeV2(v2)));
  const { detail: _d, ...v1 } = v2;
  const b1 = encodeCharacterV1(v1);
  assert.equal(b1[0], 1);
  assert.ok(isCharacterRecipe(b1));
  assert.deepEqual(decodeCharacter(b1), upgradeV3(upgradeV2(upgradeV1(v1))));
  const b4 = encodeCharacter(decodeCharacter(b1));
  assert.equal(b4[0], 4);
  assert.deepEqual(decodeCharacter(b4), decodeCharacter(b1));
});
