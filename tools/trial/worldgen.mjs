const flat = (D) => ({ ...D, cells: Array.from(D.cells) });
function fuzz(js, glue) {
  let n = 0;
  const same = (a, b, what) => { if (JSON.stringify(a) !== JSON.stringify(b)) throw new Error(`${what} differs`); n += 1; };
  for (const alg of ["rooms", "bsp", "cave", "drunkard", "wfc"]) for (let i = 0; i < 4; i += 1) {
    const p = { algorithm: alg, ...(i === 1 ? { boss: false } : i === 2 ? { tries: 1 } : {}) };
    same(flat(js.generateDungeon(`f-${alg}-${i}`, 48 + i * 6, 40, p)), flat(glue.generateDungeon(`f-${alg}-${i}`, 48 + i * 6, 40, p)), `dungeon ${alg} ${i}`);
  }
  for (const [seed, o] of [["a", {}], ["b", { params: { only: "forest" } }], ["c", { params: { caves: false, ramps: false, scale: 1.5 } }]]) {
    const A = js.createOverworld(seed, o), B = glue.createOverworld(seed, o);
    for (const [i, j, w, d] of [[-40, 10, 32, 32], [900, -300, 17, 41]]) {
      const p = A.block(i, j, w, d), q = B.block(i, j, w, d);
      if (Object.keys(p).join() !== Object.keys(q).join()) throw new Error("layer keys differ");
      for (const k of Object.keys(p)) if (ArrayBuffer.isView(p[k]) ? (p[k].constructor !== q[k].constructor || Buffer.compare(Buffer.from(p[k].buffer, p[k].byteOffset, p[k].byteLength), Buffer.from(q[k].buffer, q[k].byteOffset, q[k].byteLength))) : p[k] !== q[k]) throw new Error(`block ${seed} ${k} differs`);
      n += 1;
    }
  }
  return n;
}
export default {
  id: "keel/worldgen",
  suites: ["worldgen"],
  kernels: [
    {
      name: "simplex2",
      workload: "one point",
      make(js, glue, kp) {
        return { runJs: () => js.simplex2(10.25, -4, 9), runWasm: () => glue.simplex2(10.25, -4, 9), inner: (m) => kp.x.kp_simplex_repeat(m, 10.25, -4, 9) };
      },
    },
    {
      name: "overworld.block",
      workload: "one 64 by 64 block, all stages, default params",
      make(js, glue, kp) {
        const A = js.createOverworld("trial"), B = glue.createOverworld("trial");
        const [a, n] = kp.text("trial"); kp.x.kp_block_prepare(a, n, 96, -64, 64, 64); kp.x.kp_free(a);
        return { runJs: () => A.block(96, -64, 64, 64), runWasm: () => B.block(96, -64, 64, 64), inner: (m) => kp.x.kp_block_repeat(m), check: () => fuzz(js, glue) };
      },
    },
    {
      name: "generateDungeon",
      workload: "one 84 by 64 rooms dungeon",
      make(js, glue, kp) {
        const [a, n] = kp.text("trial-d"), [b, m] = kp.text("{}"); kp.x.kp_dungeon_prepare(a, n, 84, 64, b, m); kp.x.kp_free(a); kp.x.kp_free(b);
        return { runJs: () => flat(js.generateDungeon("trial-d", 84, 64)), runWasm: () => flat(glue.generateDungeon("trial-d", 84, 64)), inner: (r) => kp.x.kp_dungeon_repeat(r) };
      },
    },
  ],
};
