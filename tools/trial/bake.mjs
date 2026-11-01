// A design drawn here as bake's own vectors draw one: boxes, wedges and capsules from one stream.
function world(seed, boxes, wedges, capsules) {
  let s = seed;
  const r = () => { s = (s * 1664525 + 1013904223) >>> 0; return s / 4294967296; };
  const far = 8;
  const box = (wedge) => {
    const b = { c: [r() * far * 2 - far, r() * far, r() * far * 2 - far], h: [0.1 + r() * 3, 0.1 + r() * 3, 0.1 + r() * 3], yaw: r() < 0.3 ? 0 : r() * 6.3 - 3.1, mat: Math.floor(r() * 8), lo: r() < 0.5 ? 0 : r() * 0.5 };
    if (!wedge && r() < 0.3) b.grid = [1 + r() * 2, 2 + r(), 0, 0];
    if (wedge && r() < 0.5) b.top = [-0.5 - r() * 0.5, 0.5 + r() * 0.5];
    if (r() < 0.1) b.skin = 0.05;
    return b;
  };
  return {
    boxes: Array.from({ length: boxes }, () => box(false)), wedges: Array.from({ length: wedges }, () => box(true)),
    capsules: Array.from({ length: capsules }, () => { const a = [r() * far * 2 - far, r() * far, r() * far * 2 - far]; return { a, b: [a[0] + r() * 2 - 1, a[1] + r() * 2 - 1, a[2] + r() * 2 - 1], r: 0.02 + r() * 0.6, mat: Math.floor(r() * 8) }; }),
  };
}
const W = world(11, 30, 8, 60), Posed = world(23, 30, 8, 60);

function compare(js, glue) {
  let checked = 0;
  const same = (p, q, what) => { checked += 1; if (JSON.stringify(p, (_, x) => (ArrayBuffer.isView(x) ? Array.from(x) : x)) !== JSON.stringify(q, (_, x) => (ArrayBuffer.isView(x) ? Array.from(x) : x))) throw new Error(`bake glue differs on ${what}`); };
  for (let seed = 1; seed < 40; seed += 1) {
    const w = world(seed, seed % 9, seed % 4, seed % 13);
    for (const o of [{}, { shaderLod: false }, { around: 6, rings: 1 }, { chordError: 0.02 }, { bounds: [-9, -1, -9, 9, 12, 9] }]) same(js.lookMesh(w, o), glue.lookMesh(w, o), `world ${seed} ${JSON.stringify(o)}`);
    same(js.poseMatrices(w, world(seed + 100, seed % 9, seed % 4, seed % 13)), glue.poseMatrices(w, world(seed + 100, seed % 9, seed % 4, seed % 13)), `pose ${seed}`);
  }
  same(js.lookMesh({}), glue.lookMesh({}), "empty");
  return checked;
}

export default {
  id: "keel/bake",
  suites: ["bake-mesh"],
  kernels: [
    {
      name: "lookMesh",
      workload: "30 boxes, 8 wedges, 60 capsules, around 12, rings 3, with its automatic shader detail",
      make(js, glue, kp) {
        let ready = false;
        return {
          runJs: () => js.lookMesh(W),
          runWasm: () => glue.lookMesh(W),
          check: () => compare(js, glue),
          inner: (m) => {
            if (!ready) { const at = kp.put(flatten(W)); kp.x.kp_look_prepare(at, 12, 3); kp.x.kp_free(at); ready = true; }
            return kp.x.kp_look_repeat(m);
          },
        };
      },
    },
    {
      name: "poseMatrices",
      workload: "the same 98 solids to a second pose",
      make(js, glue, kp) {
        let ready = false;
        return {
          runJs: () => js.poseMatrices(W, Posed),
          runWasm: () => glue.poseMatrices(W, Posed),
          inner: (m) => {
            if (!ready) { const a = kp.put(flatten(W)), b = kp.put(flatten(Posed)); kp.x.kp_pose_prepare(a, b); kp.x.kp_free(a); kp.x.kp_free(b); ready = true; }
            return kp.x.kp_pose_repeat(m);
          },
        };
      },
    },
    {
      name: "mulMatrix",
      workload: "one float32 product, a draw's per-object call",
      make(js, glue, kp) {
        const a = js.meshMatrix({ x: 1, y: 2, z: 3, yaw: 0.4, scale: 2 }), b = js.meshMatrix({ x: -1, pitch: 0.2 });
        let ready = false;
        return {
          runJs: () => js.mulMatrix(a, b),
          runWasm: () => glue.mulMatrix(a, b),
          inner: (m) => {
            if (!ready) { new Float32Array(kp.x.memory.buffer, kp.x.kp_mul_a(), 16).set(a); new Float32Array(kp.x.memory.buffer, kp.x.kp_mul_b(), 16).set(b); ready = true; }
            return kp.x.kp_mul_repeat(m);
          },
        };
      },
    },
  ],
};

/** The glue's own layout, for the repeat entries. */
function flatten(w) {
  const put = [w.boxes.length, w.wedges.length, w.capsules.length];
  for (const b of [...w.boxes, ...w.wedges]) put.push(...b.c, ...b.h, b.yaw, b.mat, 0, b.lo, b.skin ?? 0, b.top ? 1 : 0, ...(b.top ?? [0, 0]), b.grid ? 1 : 0, ...(b.grid ?? [0, 0, 0, 0]));
  for (const c of w.capsules) put.push(...c.a, ...c.b, c.r, c.mat);
  return Float64Array.from(put);
}
