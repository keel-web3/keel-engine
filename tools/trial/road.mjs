const LINE = { xs: Array.from({ length: 24 }, (_, i) => Math.cos(i * 0.26) * (300 + i * 14)), zs: Array.from({ length: 24 }, (_, i) => Math.sin(i * 0.26) * (300 + i * 14)) };

/** A block grid of streets, each a bent path, with an arterial across. */
function city(js) {
  const nodes = [], edges = [], N = 6, GAP = 88;
  for (let j = 0; j < N; j += 1) for (let i = 0; i < N; i += 1) nodes.push({ id: j * N + i, x: i * GAP, z: j * GAP });
  const road = (a, b, cls) => {
    const p = nodes[a], q = nodes[b], mx = (p.x + q.x) / 2 + (a % 3) * 4, mz = (p.z + q.z) / 2 - (b % 3) * 4;
    edges.push({ a, b, cls, path: js.pathThrough([p.x, mx, q.x], [p.z, mz, q.z]) });
  };
  for (let j = 0; j < N; j += 1) for (let i = 0; i < N; i += 1) {
    const k = j * N + i;
    if (i + 1 < N) road(k, k + 1, j === 2 ? "arterial" : "street");
    if (j + 1 < N) road(k, k + N, "street");
  }
  return js.roadGraph(nodes, edges);
}

export default {
  id: "keel/road",
  suites: ["road"],
  kernels: [{
    name: "fieldWindow",
    workload: "512 by 512 texels over a city of 60 roads",
    make(js, glue, kp) {
      const g = city(js);
      glue.fieldWindow(g, -20, -20, 512, 512);
      kp.x.kp_window_prepare(-20, -20, 512, 512, 1, js.REACH);
      return {
        runJs: () => { const w = js.fieldWindow(g, -20, -20, 512, 512); return [w.x0, w.z0, w.width, w.height, w.tpm, w.data, w.edge]; },
        runWasm: () => { const w = glue.fieldWindow(g, -20, -20, 512, 512); return [w.x0, w.z0, w.width, w.height, w.tpm, w.data, w.edge]; },
        inner: (m) => kp.x.kp_window_repeat(m),
      };
    },
  }, {
    name: "pathThrough",
    workload: "a closed 24 point circuit, about 2.5 km of samples",
    make(js, glue, kp) {
      const x = kp.x, o = { closed: true }, a = kp.put(new Float64Array(LINE.xs)), b = kp.put(new Float64Array(LINE.zs));
      x.kp_path_prepare(a, b, 24, 1, 40, 4);
      x.kp_free(a); x.kp_free(b);
      const flat = (p) => [p.x, p.z, p.yaw, p.curve, p.length, p.closed];
      return { runJs: () => flat(js.pathThrough(LINE.xs, LINE.zs, o)), runWasm: () => flat(glue.pathThrough(LINE.xs, LINE.zs, o)), inner: (m) => x.kp_path_repeat(m) };
    },
  }, {
    name: "locate",
    workload: "one point near a 2.5 km path, with a hint",
    make(js, glue, kp) {
      const p = js.pathThrough(LINE.xs, LINE.zs, { closed: true }), hint = 400, px = p.x[hint] + 2.5, pz = p.z[hint] - 1.5;
      glue.locate(p, px, pz, hint);
      kp.x.kp_locate_prepare(px, pz, hint);
      return { runJs: () => js.locate(p, px, pz, hint), runWasm: () => glue.locate(p, px, pz, hint), inner: (m) => kp.x.kp_locate_repeat(m) };
    },
  }],
};
