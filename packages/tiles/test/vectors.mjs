// Test vectors for keel/tiles, run by `keel module test` against the readable build and
// the shipped bytes, each in a clean process (see packages/keel/src/vectors.ts).
import { engineVectors, surface, digest, dataDigest } from "../../keel/src/vectors.ts";

export default await engineVectors(import.meta.url, [
  {
    name: "the export surface is intact",
    run: async (api) => { const names = surface(api); return { count: names.length, digest: await digest(names) }; },
    expect: {"count":21,"digest":"9f6d9de587b695de5644cba9634de4db4608eb01d1705add3f4e26be6bbb47f7"},
  },
  {
    name: "its tables and constants are intact",
    run: (api) => dataDigest(api),
    expect: "33576741d38aa38f6dbe2290e2de507a34ea2faa79a0202902ae20353c4eb3dd",
  },
  {
    name: "every neighbour mask lands on the same tile in each system",
    run: async ({ blobIndex, cardinalIndex, wangIndex }) => {
      const masks = Array.from({ length: 256 }, (_, m) => m);
      return digest([masks.map(blobIndex), masks.map(cardinalIndex), masks.map(wangIndex)]);
    },
    expect: "97f051a5d3fc481b1991195390f59ffbaa0c25d9687bd89a4ec30abbcd8a3102",
  },
  {
    name: "a higher material counts as every lower one",
    run: ({ createTileGrid }) => {
      const g = createTileGrid({ width: 5, depth: 5, materials: ["sand", "dirt", "grass"] });
      g.set(2, 2, "grass");
      g.set(2, 3, "dirt");
      return [g.has(2, 2, 1), g.has(2, 3, 2), g.mask(2, 2, 1), g.tile("cardinal16", 2, 2, 1), g.tile("blob47", 2, 2, 2)];
    },
    expect: [true,false,1,1,0],
  },
]);
