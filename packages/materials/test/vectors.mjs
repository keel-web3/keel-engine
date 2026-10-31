// Test vectors for keel/materials, run by `keel module test` against the readable build and
// the shipped bytes, each in a clean process (see packages/keel/src/vectors.ts).
import { engineVectors, surface, digest, dataDigest } from "../../keel/src/vectors.ts";

export default await engineVectors(import.meta.url, [
  {
    name: "the export surface is intact",
    run: async (api) => { const names = surface(api); return { count: names.length, digest: await digest(names) }; },
    expect: {"count":28,"digest":"05d55aa5cfd93e23695b484f88012bcd90804381b758f629fd46419e3b70d67f"},
  },
  {
    name: "its tables and constants are intact",
    run: (api) => dataDigest(api),
    expect: "ea408a0b9eaa1676307df71c6b4c254aae5d5e39db5c0be5148843ea2dee1551",
  },
  {
    name: "a seed paints the same atlas",
    run: async ({ paintMaterialAtlas }) => {
      const a = paintMaterialAtlas({ size: 96, pixels: 16, seed: 7 });
      return { bytes: a.rgba.length, digest: await digest(Array.from(a.rgba)) };
    },
    expect: {"bytes":36864,"digest":"ae34e848282797ca0d10fbfede75ca561b3ac87b99532389db0f85ba15151641"},
  },
  {
    name: "pixel art scaled up is read at its own resolution",
    run: ({ analyzeMaterialSheet, paintMaterialAtlas, resampleNearest }) => {
      const sheet = resampleNearest(paintMaterialAtlas({ size: 384, pixels: 16, seed: 7 }).art, 384, 384);
      const { rule, blocks, columns, plan } = analyzeMaterialSheet(sheet);
      return { rule, blocks, columns, pixels: plan.pixels, sample: plan.sample };
    },
    expect: {"rule":"pixel-art-source","blocks":{"x":2,"y":2},"columns":6,"pixels":16,"sample":"mode"},
  },
]);
