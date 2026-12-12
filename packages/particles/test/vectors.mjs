// Test vectors for keel/particles, run by `keel module test` against the readable build and
// the shipped bytes, each in a clean process (see packages/keel/src/vectors.ts).
import { engineVectors, surface, digest, dataDigest } from "../../keel/src/vectors.ts";

export default await engineVectors(import.meta.url, [
  {
    name: "the export surface is intact",
    run: async (api) => { const names = surface(api); return { count: names.length, digest: await digest(names) }; },
    expect: {"count":40,"digest":"10d9c6bf759feb746f92bbe92b542cbad38950a9681dc27056d99f9b6caf783e"},
  },
  {
    name: "its tables and constants are intact",
    run: (api) => dataDigest(api),
    expect: "881702c69ca8b42ad9f46b756a70292cd7fc57059280e688d80b1ddaae44b98a",
  },
  {
    name: "curves and hashing",
    run: ({ sampleCurve, mix32 }) => [sampleCurve(undefined, 0.5), sampleCurve([0, 1, 0.5], 0.25), mix32(1), mix32(123456789)],
    expect: [1,0.5,1753845952,2834422664],
  },
  {
    name: "sprite indices",
    run: ({ spriteIndex, PARTICLE_SPRITES }) => PARTICLE_SPRITES.map((s) => spriteIndex(s)),
    expect: [0,1,2,3,4,5],
  },
]);
