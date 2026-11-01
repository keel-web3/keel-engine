// A street of 64 boxes and a ramp, and a bonnet: a warped grid of triangles.
function boxes() {
  const list = [];
  for (let i = 0; i < 64; i += 1) list.push({ c: [(i % 8) * 3 - 10, 1, (i >> 3) * 3 - 10], h: [0.9, 1 + (i % 3) * 0.4, 0.9], yaw: i * 0.13 });
  list.push({ kind: "wedge", c: [0, 0.5, 14], h: [4, 0.5, 3], yaw: 0.2, lo: 0.1 });
  return list;
}
function bonnet() {
  const W = 120, D = 80, positions = new Float32Array((W + 1) * (D + 1) * 3), indices = new Uint32Array(W * D * 6);
  let p = 0, k = 0;
  for (let j = 0; j <= D; j += 1) for (let i = 0; i <= W; i += 1) {
    positions[p++] = (i / W - 0.5) * 1.7;
    positions[p++] = 0.9 + 0.1 * Math.sin(i * 0.11) * Math.cos(j * 0.07);
    positions[p++] = (j / D) * 1.4 + 0.3;
  }
  for (let j = 0; j < D; j += 1) for (let i = 0; i < W; i += 1) {
    const a = j * (W + 1) + i, b = a + 1, c = a + W + 1, d = c + 1;
    indices[k++] = a; indices[k++] = c; indices[k++] = b; indices[k++] = b; indices[k++] = c; indices[k++] = d;
  }
  return { positions, indices };
}
const flatWorld = (list) => { const f = new Float64Array(list.length * 9); list.forEach((s, i) => { f.set([...s.c, ...s.h, s.yaw ?? 0, s.kind === "wedge" ? 1 : 0, s.lo ?? 0], i * 9); }); return f; };
// Random sweeps and worlds through both.
function fuzz(js, glue) {
  let a = 77, n = 0;
  const r = () => { a = (Math.imul(a, 1664525) + 1013904223) >>> 0; return a / 4294967296; };
  const list = boxes();
  const worlds = [{ boxes: list }, { boxes: list.slice(0, -1), wedges: list.slice(-1), floorY: 0 }, { floorY: -1 }, {}, null, undefined];
  for (let i = 0; i < 6000; i += 1) {
    const w = worlds[i % worlds.length], p = [(r() - 0.5) * 24, r() * 6 - 1, (r() - 0.5) * 30], q = [(r() - 0.5) * 24, r() * 6 - 1, (r() - 0.5) * 30], rad = 0.1 + r() * 0.3;
    const A = js.armPath(w, p, q, rad), B = glue.armPath(w, p, q, rad);
    if (JSON.stringify(A) !== JSON.stringify(B)) throw new Error(`armPath differs: ${JSON.stringify({ i, p, q, rad, A, B })}`);
    const y = (r() - 0.5) * 9, t = (r() - 0.5) * 3;
    if (JSON.stringify(js.dirOf(y, t)) !== JSON.stringify(glue.dirOf(y, t))) throw new Error(`dirOf differs at ${y} ${t}`);
    n += 1;
  }
  return n;
}
export default {
  id: "keel/camera",
  suites: ["camera"],
  kernels: [
    {
      name: "dirOf",
      workload: "one yaw and pitch",
      make(js, glue, kp) {
        return { runJs: () => js.dirOf(0.5, 0.25), runWasm: () => glue.dirOf(0.5, 0.25), inner: (m) => kp.x.kp_dir_repeat(m, 0.5, 0.25) };
      },
    },
    {
      name: "armPath",
      workload: "one arm 8 m long through 65 solids and a floor, the world marshalled per call",
      make(js, glue, kp) {
        const list = boxes(), world = { boxes: list, floorY: 0 }, from = [-3.3, 1.6, -9], to = [8, 2.4, 9];
        const at = kp.put(flatWorld(list));
        kp.x.kp_arm_prepare(at, list.length, 0, 1, 0, ...from, ...to, 0.2);
        kp.x.kp_free(at);
        return { runJs: () => js.armPath(world, from, to, 0.2), runWasm: () => glue.armPath(world, from, to, 0.2), inner: (m) => kp.x.kp_arm_repeat(m), check: () => fuzz(js, glue) };
      },
    },
    {
      name: "bonnetCrest",
      workload: "one mesh of 19,200 triangles",
      make(js, glue, kp) {
        const m = bonnet(), P = kp.put(m.positions), I = kp.put(m.indices);
        kp.x.kp_crest_prepare(P, m.positions.length, I, m.indices.length, 0.5, 0.025, 0.02);
        kp.x.kp_free(P); kp.x.kp_free(I);
        return { runJs: () => js.bonnetCrest([m], 0.5), runWasm: () => glue.bonnetCrest([m], 0.5), inner: (n) => kp.x.kp_crest_repeat(n) };
      },
    },
  ],
};
