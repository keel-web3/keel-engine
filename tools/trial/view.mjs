// A terrain chunk as triangles, through the module's own exports. Terrain itself comes from its own package, to make the map.
import { pathToFileURL } from "node:url";
const bits = (a, b) => a.length === b.length && Buffer.compare(Buffer.from(a.buffer, a.byteOffset, a.byteLength), Buffer.from(b.buffer, b.byteOffset, b.byteLength)) === 0;
const MATS = { material: (type, part) => (part === "top" ? 10 + type : 40 + type), water: 4 };
let terrain = null;
// The module's own test map.
function bumpy(width, depth, chunk, seed, tileSize = 2, stepHeight = 1) {
  const t = terrain.createTerrain({ width, depth, chunk, tileSize, stepHeight });
  let s = seed;
  const r = () => { s = (Math.imul(s, 1103515245) + 12345) >>> 0; return s / 4294967296; };
  for (let j = 0; j < t.depth; j += 1) for (let i = 0; i < t.width; i += 1) t.setHeight(i, j, Math.floor(3 * Math.sin(i * 0.21) + 2 * Math.cos(j * 0.17) + r() * 1.4));
  for (let j = 0; j < t.depth; j += 1) for (let i = 1; i < t.width - 1; i += 1) {
    const k = t.index(i, j);
    if (r() < 0.05 && t.height[t.index(i + 1, j)] === t.height[k] + 1 && t.height[t.index(i - 1, j)] === t.height[k]) t.setRamp(i, j, 1);
    if (r() < 0.03) t.setWater(i, j, t.height[k] + 1);
  }
  return t;
}
const same = (a, b, what) => {
  if (!bits(a.positions, b.positions) || !bits(a.normals, b.normals) || !bits(a.looks, b.looks)) throw new Error(`terrain mesh differs: ${what}`);
  const rest = (m) => JSON.stringify([m.triangles, m.bounds.map((v) => (Object.is(v, -0) ? "-0" : v)), m.counts]);
  if (rest(a) !== rest(b)) throw new Error(`terrain mesh differs: ${what}: ${rest(a)} / ${rest(b)}`);
};
export default {
  id: "keel/view",
  suites: [],
  port: true,
  async load(root) {
    terrain = await import(pathToFileURL(`${root}/packages/terrain/src/index.ts`).href);
    return import(pathToFileURL(`${root}/packages/view/src/index.ts`).href);
  },
  kernels: [{
    name: "terrainChunkMesh",
    workload: "one 32 by 32 chunk of a 64 by 64 bumpy map",
    make(js, glue, kp) {
      const t = bumpy(64, 64, 32, 7);
      kp.x.kp_view_hold();
      glue.terrainChunkMesh(t, 0, MATS);
      return {
        runJs: () => { const m = js.terrainChunkMesh(t, 0, MATS); return [m.positions, m.normals, m.looks]; },
        runWasm: () => { const m = glue.terrainChunkMesh(t, 0, MATS); return [m.positions, m.normals, m.looks]; },
        inner: (m) => kp.x.kp_terrain_repeat(m),
        check() {
          let count = 0;
          for (let i = 0; i < 230; i += 1) {
            const w = 1 + (i * 7) % 23, d = 1 + (i * 5) % 19, map = bumpy(w, d, 8, i + 1, i % 4 === 0 ? 0.37 : 2, i % 3 === 0 ? 0.125 : 1);
            const opts = [MATS, { ...MATS, floor: null }, { ...MATS, floor: -9.5 }, { ...MATS, waterDrop: 0, water: 2.5 }, { material: MATS.material }, { ...MATS, floor: Infinity }, { ...MATS, floor: -Infinity }][i % 7];
            const rect = i % 2 ? [0, 0, w, d] : [i % w, i % d, w, d];
            same(js.terrainRectMesh(map, rect, opts), glue.terrainRectMesh(map, rect, opts), `map ${i}`);
            count += 1;
          }
          const m = bumpy(8, 8, 4, 3);
          for (const [rect, o] of [[[0, 0, 0, 0], MATS], [[4, 4, 2, 2], MATS], [[0, 0, 8, 8], { ...MATS, shade: (i, j) => i * 0.01 - j * 0.02 }]]) { same(js.terrainRectMesh(m, rect, o), glue.terrainRectMesh(m, rect, o), "edge"); count += 1; }
          for (let c = 0; c < 4; c += 1) { same(js.terrainChunkMesh(m, c, MATS), glue.terrainChunkMesh(m, c, MATS), "chunk"); count += 1; }
          const low = terrain.createTerrain({ width: 4, depth: 4, chunk: 4, level: -30000 }), high = terrain.createTerrain({ width: 4, depth: 4, chunk: 4, level: 30000 });
          for (const map of [low, high]) { same(js.terrainRectMesh(map, [0, 0, 4, 4], MATS), glue.terrainRectMesh(map, [0, 0, 4, 4], MATS), "extreme level"); count += 1; }
          return count;
        },
      };
    },
  }],
};
