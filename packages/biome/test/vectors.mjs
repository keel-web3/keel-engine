// Test vectors for keel/biome, run by `keel module test` against the readable build and
// the shipped bytes, each in a clean process (see packages/keel/src/vectors.ts).
import { engineVectors, surface, digest, dataDigest } from "../../keel/src/vectors.ts";

export default await engineVectors(import.meta.url, [
  {
    name: "the export surface is intact",
    run: async (api) => { const names = surface(api); return { count: names.length, digest: await digest(names) }; },
    expect: {"count":10,"digest":"01078db80db466171e2f1b43e7f1d0e808a73aa0f94144c1139fe8c23fa01a2b"},
  },
  {
    name: "its tables and constants are intact",
    run: (api) => dataDigest(api),
    expect: "1286f6929beae4ba056cbf0e9cf8bb56363d08bf1d33e54ee4f689453d77fd4c",
  },
  {
    name: "climates find the same biomes",
    run: ({ biomeForClimate }) => [biomeForClimate(26, 3100).id, biomeForClimate(29, 30).id, biomeForClimate(-24, 150).id, biomeForClimate(12, 800).id],
    expect: ["rainforest","erg","glacier","prairie"],
  },
  {
    name: "every biome names the same ground and plants",
    run: async ({ BIOMES, BIOME_IDS }) => ({ count: BIOME_IDS.length, digest: await digest(BIOME_IDS.map((id) => [id, BIOMES[id].ground.map((l) => l.name), BIOMES[id].plants.map((r) => r.kind)])) }),
    expect: {"count":30,"digest":"e21e9525f65e9f7584e6d1ee15e82d9a30f6376b23fe2ae62396709a6c561814"},
  },
  {
    name: "a seed builds the same biome",
    run: ({ createBiome }) => createBiome("rainforest", { size: 16, seed: 2, detail: 0.3, thick: 0.3, layers: 2 }).stats,
    expect: {"plants":37,"cards":0,"triangles":5816,"draws":9,"levels":[0,0,17]},
  },
]);
