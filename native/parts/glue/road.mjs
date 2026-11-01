// keel/road: pathThrough, fieldWindow and locate over the part. A graph crosses once, by its object. So does the one path locate last read, as a
// path's arrays are not meant to change once made. A generator, a workspace and a refusal stay in JavaScript.
const whole = Number.isInteger;
const CLASSES = ["highway", "arterial", "street", "alley", "ramp", "freeway"];

export const overrides = (kp, js) => {
  const x = kp.x;
  const gone = new FinalizationRegistry((id) => x.kp_graph_free(id));
  const handles = new WeakMap();
  const handleOf = (g) => {
    let id = handles.get(g);
    if (id !== undefined) return id;
    const nodes = new Float64Array(g.nodes.length * 3);
    g.nodes.forEach((n, i) => nodes.set([n.id, n.x, n.z], i * 3));
    const edges = new Float64Array(g.edges.length * 10), total = g.edges.reduce((s, e) => s + e.path.length, 0), samples = new Float64Array(total * 4);
    let k = 0;
    g.edges.forEach((e, i) => {
      const p = e.path, L = p.length;
      edges.set([e.id, e.a, e.b, CLASSES.indexOf(e.cls), e.half, e.lanes, e.oneWay ? 1 : 0, e.bridge ? 1 : 0, L, p.closed ? 1 : 0], i * 10);
      samples.set(p.x, k); samples.set(p.z, k + L); samples.set(p.yaw, k + L * 2); samples.set(p.curve, k + L * 3);
      k += L * 4;
    });
    const list = [nodes, edges, samples, new Int32Array(g.at.map((a) => a.length)), new Int32Array(g.at.flat()), new Float64Array(g.bounds)].map((v) => kp.put(v));
    id = x.kp_graph_new(list[0], g.nodes.length, list[1], g.edges.length, list[2], list[3], list[4], list[5]);
    for (const a of list) x.kp_free(a);
    handles.set(g, id);
    gone.register(g, id);
    return id;
  };
  let slot = null, located = null;
  const copied = (ptr, n) => new Float64Array(x.memory.buffer, ptr, n).slice();
  return {
    pathThrough(px, pz, options = {}) {
      const { closed = false, per = 40, smooth = 4 } = options, n = px.length;
      if (n < 2 || pz.length !== n || typeof closed !== "boolean" || !whole(per) || !whole(smooth)) return js.pathThrough(px, pz, options);
      const a = kp.put(new Float64Array(px)), b = kp.put(new Float64Array(pz));
      const ok = x.kp_path_through(a, b, n, closed ? 1 : 0, per, smooth);
      x.kp_free(a); x.kp_free(b);
      if (!ok) return js.pathThrough(px, pz, options);
      const L = x.kp_path_length();
      return { x: copied(x.kp_path_x(), L), z: copied(x.kp_path_z(), L), yaw: copied(x.kp_path_yaw(), L), curve: copied(x.kp_path_curve(), L), length: L, closed };
    },

    fieldWindow(graph, x0, z0, width, height, tpm = 1, reach = js.REACH) {
      if (!whole(width) || !whole(height) || width < 1 || height < 1) return js.fieldWindow(graph, x0, z0, width, height, tpm, reach);
      if (!x.kp_field_window(handleOf(graph), x0, z0, width, height, tpm, reach)) return js.fieldWindow(graph, x0, z0, width, height, tpm, reach);
      const n = width * height;
      return { x0, z0, width, height, tpm, data: new Float32Array(x.memory.buffer, x.kp_window_data(), n * 4).slice(), edge: new Int32Array(x.memory.buffer, x.kp_window_edge(), n).slice() };
    },

    locate(p, px, pz, hint = -1) {
      if ((hint | 0) !== hint || p.length < 1) return js.locate(p, px, pz, hint);
      if (p !== slot) {
        const list = [p.x, p.z, p.yaw, p.curve].map((v) => kp.put(v));
        x.kp_slot_set(list[0], list[1], list[2], list[3], p.length, p.closed ? 1 : 0);
        for (const a of list) x.kp_free(a);
        slot = p;
      }
      x.kp_locate(px, pz, hint);
      if (located === null || located.buffer !== x.memory.buffer) located = new Float64Array(x.memory.buffer, x.kp_located(), 3);
      return { s: located[0], d: located[1], i: located[2] };
    },
  };
};
