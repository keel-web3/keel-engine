// Test vectors for keel/flora, run by `keel module test` against the readable build and
// the shipped bytes, each in a clean process (see packages/keel/src/vectors.ts).
import { engineVectors, surface, digest, dataDigest } from "../../keel/src/vectors.ts";

export default await engineVectors(import.meta.url, [
  {
    name: "the export surface is intact",
    run: async (api) => { const names = surface(api); return { count: names.length, digest: await digest(names) }; },
    expect: {"count":31,"digest":"fecb5783170372c145f7ac229916101f74ae43e0936192a6652c974589a83d0b"},
  },
  {
    name: "its tables and constants are intact",
    run: (api) => dataDigest(api),
    expect: "68d998bfd4caaee755226ad581baca6633d4beabec2033eaca74ca906c51165f",
  },
  {
    name: "scatter lands on the same points",
    run: async ({ hash3, scatter }) => ({ hash: hash3(1, 2, 3), digest: await digest(scatter({ bounds: [0, 0, 32, 32], spacing: 2, seed: 9 }).map((p) => [p.x, p.z])) }),
    expect: {"hash":0.3797727196943015,"digest":"4bc45636ee81623a15485f3ad14ea0671a20e39eeee5775d9f60a406174b88f5"},
  },
  {
    name: "every plant kind is the same size at both details",
    run: async ({ PLANT_KINDS, plantGeometry }) => {
      const sizes = PLANT_KINDS.map((kind) => [1, 0.3].map((detail) => { const g = plantGeometry(kind, { seed: 1, detail }); return [g.getAttribute("position").count, g.getIndex()?.count ?? 0]; }));
      return { kinds: PLANT_KINDS.length, digest: await digest(sizes) };
    },
    expect: {"kinds":93,"digest":"ad0a44134366297ea8ea0aef9a3bef06f9a9fd01cb1f82f8295bcf76c255fb7c"},
  },
]);
