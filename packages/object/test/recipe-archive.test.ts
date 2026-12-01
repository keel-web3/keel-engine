import test from "node:test";
import assert from "node:assert/strict";
import { compileRecipe, createRecipeLibrary, packRecipeDesigns, shapes, unpackRecipeDesigns } from "../src/index.ts";
import type { RecipeDesignArchive } from "../src/index.ts";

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
  assert.deepEqual(archive.strings, ["safety", "pipe"]);
  assert.ok(serialized.length < JSON.stringify(recipes).length * 0.7);
  assert.deepEqual(unpackRecipeDesigns(JSON.parse(serialized)), recipes);
});

test("archives retain singleton designs and report invalid template references", () => {
  const recipes = [{ id: "cone", design: { solids: [shapes.cone("sign", [0, 0, 0], 1, 2, 1, { steps: 4 })] } }];
  assert.deepEqual(unpackRecipeDesigns(packRecipeDesigns(recipes)), recipes);
  const invalid: RecipeDesignArchive = { version: 1, templates: [], strings: [], designs: [["missing", {}, [[0, [0, 0, 0]]]]] };
  assert.throws(() => unpackRecipeDesigns(invalid), /Missing solid template/);
});
