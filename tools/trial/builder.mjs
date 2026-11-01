// Greedy box merging, through the module's own exports. The dense copy and the labels are on both sides.
const lcg = (s) => () => { s = (Math.imul(s, 1103515245) + 12345) >>> 0; return s / 4294967296; };
const same = (a, b, what) => { if (JSON.stringify(a) !== JSON.stringify(b)) throw new Error(`greedy differs: ${what}`); };
// A walled yard on rough ground: long runs, some noise, four roles.
function yard(js, n, seed) {
  const m = js.createVoxels({ roles: ["primary", "secondary", "trim", "dark"] }), r = lcg(seed);
  for (let z = 0; z < n; z += 1) for (let x = 0; x < n; x += 1) {
    const h = 2 + Math.floor(2 + 1.5 * Math.sin(x * 0.3) + 1.5 * Math.cos(z * 0.2));
    for (let y = 0; y < h; y += 1) m.setIndex(x - (n >> 1), y, z - (n >> 1), y === h - 1 ? 1 : 2);
    if (x < 3 || z < 3 || x >= n - 3 || z >= n - 3) for (let y = h; y < 16; y += 1) if (r() > 0.04) m.setIndex(x - (n >> 1), y, z - (n >> 1), y % 5 === 0 ? 3 : 4);
  }
  return m;
}
export default {
  id: "keel/builder",
  suites: [],
  port: true,
  kernels: [{
    name: "greedyBoxes",
    workload: "a 64 by 16 by 64 walled yard, all six axis orders",
    make(js, glue, kp) {
      const m = yard(js, 64, 3), d = m.dense(), labels = js.labelGrid(d);
      const at = kp.put(labels);
      kp.x.kp_greedy_prepare(at, ...d.size);
      kp.x.kp_free(at);
      return {
        runJs: () => js.greedyBoxes(m),
        runWasm: () => glue.greedyBoxes(m),
        inner: (n) => kp.x.kp_greedy_repeat(n),
        check() {
          const r = lcg(9);
          let count = 0;
          for (let i = 0; i < 120; i += 1) {
            const sx = 1 + ((r() * 9) | 0), sy = 1 + ((r() * 9) | 0), sz = 1 + ((r() * 9) | 0), fill = r(), kinds = 1 + ((r() * 4) | 0);
            const g = new Int32Array(sx * sy * sz).map(() => (r() < fill ? (r() * kinds | 0) * (i % 3 === 0 ? -70000 : 1) + 1 : 0)), min = [(r() * 40 - 20) | 0, -1, 2048];
            for (const o of js.AXIS_ORDERS) same(js.greedyGrid(g, [sx, sy, sz], min, o), glue.greedyGrid(g, [sx, sy, sz], min, o), `grid ${i}`);
            count += 1;
          }
          same(js.greedyGrid(new Int32Array(0), [0, 0, 0], [0, 0, 0], [0, 1, 2]), glue.greedyGrid(new Int32Array(0), [0, 0, 0], [0, 0, 0], [0, 1, 2]), "empty grid");
          same(js.greedyGrid(new Int32Array(8).fill(1), [3, 3, 3], [0, 0, 0], [0, 0, 1]), glue.greedyGrid(new Int32Array(8).fill(1), [3, 3, 3], [0, 0, 0], [0, 0, 1]), "short labels");
          same(js.greedyGrid(new Int32Array(8).fill(1), [2, 2, 2], [0, 0, 0], [1, 1, 0]), glue.greedyGrid(new Int32Array(8).fill(1), [2, 2, 2], [0, 0, 0], [1, 1, 0]), "repeated axis");
          same(glue.greedyBoxes(js.createVoxels()), js.greedyBoxes(js.createVoxels()), "empty model");
          count += 4;
          for (let i = 0; i < 100; i += 1) {
            const v = yard(js, 3 + ((r() * 14) | 0), i + 1);
            v.groups.set("east", [{ min: [0, 0, -40], max: [40, 40, 40] }]);
            for (const o of [{}, { order: [2, 1, 0] }, { label: js.byGroupAndRole(v) }, { label: (x, y) => (y % 3 ? x & 1 ? 1 : 2 : 0) }, undefined]) same(js.greedyBoxes(v, o), glue.greedyBoxes(v, o), `model ${i}`);
            count += 1;
          }
          return count;
        },
      };
    },
  }],
};
