import test from "node:test";
import assert from "node:assert/strict";
import { compileRecipe, createRecipeLibrary, packRecipeDesigns, shapes, unpackRecipeDesigns } from "../src/index.ts";
import type { RecipeDesignArchive } from "../src/index.ts";
import { brotliCompressSync } from "node:zlib";

test("archives share exact geometry across recipes and preserve ordered paint, sockets and precision", () => {
  const library = createRecipeLibrary();
  library.register({ id: "rail", shapes: [
    shapes.box("paint", [0, 0, 0], [1.0000001, 1, 1], 0, { collide: false, styles: ["pixel"] }),
    shapes.capsule("pipe", [0, 0, 0], [0, 0.7, 0], 0.05, { name: "pipe" }),
  ], sockets: { hook: { kind: "anchor", pos: [1, 2, 3], yaw: 0 } } });
  const recipes = Array.from({ length: 80 }, (_, i) => compileRecipe({
    id: `floor-${i}`,
    uses: [{ recipe: "rail", pos: [i, i / 3, i * 19], asGroup: "safety" }],
    custom: [shapes.box("paint", [0, i, 0], [1.0000002, 1, 1], 0, { collide: false, styles: ["pixel"] })],
    meta: { level: i, depth: 1.23456789012345 },
  }, library)).map(({ id, design }) => ({ id, design }));
  const archive = packRecipeDesigns(recipes);
  const serialized = JSON.stringify(archive);
  assert.equal(archive.templates.length, 3);
  if (archive.version === 1) assert.deepEqual(archive.strings, ["safety", "pipe"]);
  assert.ok(serialized.length < JSON.stringify(recipes).length * 0.7);
  assert.deepEqual(unpackRecipeDesigns(JSON.parse(serialized)), recipes);
});

test("archives retain singleton designs and report invalid template references", () => {
  const recipes = [{ id: "cone", design: { solids: [shapes.cone("sign", [0, 0, 0], 1, 2, 1, { steps: 4 })] } }];
  assert.deepEqual(unpackRecipeDesigns(packRecipeDesigns(recipes)), recipes);
  const invalid: RecipeDesignArchive = { version: 1, templates: [], strings: [], designs: [["missing", {}, [[0, [0, 0, 0]]]]] };
  assert.throws(() => unpackRecipeDesigns(invalid), /Missing solid template/);
});


test("the build shares equivalent shapes across looks and yaw and interns repeated ordered layouts", () => {
  const library = createRecipeLibrary();
  for (let i = 0; i < 512; i++) {
    const role = i % 2 ? "signal" : "paint";
    library.register({ id: `panel-${i}`, shapes: [
      ...Array.from({ length: 16 }, (_, j) => shapes.box(role, [j / 7, 0, 5], [0.3, 0.7, 0.125], (i % 4) / 2,
        { name: "panel", group: "front", collide: role === "paint", styles: ["pixel", "voxel"] })),
      shapes.box("glass", [0, 0, 2], [0.30000000000001, 0.7, 0.125]),
      shapes.capsule("stand", [0, 0, 0], [0, 2, 0], 0.125),
    ], meta: { position: i / 7 } });
  }
  const archive = library.archiveDesigns((serialized) => brotliCompressSync(serialized).length);
  assert.equal(archive.version, 2);
  assert.equal(archive.templates.length, 3);
  assert.equal(archive.layouts.length, 4);
  assert.equal(archive.finishes.length, 4);
  const restored = unpackRecipeDesigns(JSON.parse(JSON.stringify(archive)));
  assert.equal(restored.length, 512);
  for (const { id, design } of restored) assert.deepEqual(design, library.compile(id)?.design);
});
