// keel/architecture: trafficSignSolids and frameOf over the part. A lot's plan stays in JavaScript: see src/architecture.cpp.
const SIGNS = ["speed", "stop", "yield", "no-entry", "one-way", "crossing", "bend", "parking", "no-parking", "merge", "chevron"];
const CLASSES = ["highway", "arterial", "street", "alley", "ramp", "freeway"];
export const overrides = (kp, js) => {
  const x = kp.x;
  return {
    trafficSignSolids(kind, limit = 50, px = 0, py = 0, pz = 0, yaw = 0, options = {}) {
      const k = SIGNS.indexOf(kind), v = options.variant, d = options.direction;
      if (k < 0 || (d !== undefined && d !== 1 && d !== -1)) return js.trafficSignSolids(kind, limit, px, py, pz, yaw, options);
      kp.check(x.kp_traffic_sign(k, limit, px, py, pz, yaw, v !== undefined ? 1 : 0, v ?? 0, d !== undefined ? 1 : 0, d ?? 0));
      const q = kp.out(Float64Array), out = [];
      for (let i = 0; i < q.length; i += 22) {
        if (q[i]) { out.push({ lod: q[i + 1], layer: q[i + 2], capsule: { a: [q[i + 3], q[i + 4], q[i + 5]], b: [q[i + 6], q[i + 7], q[i + 8]], r: q[i + 9], mat: q[i + 10] } }); continue; }
        out.push({ lod: q[i + 1], layer: q[i + 2], box: { c: [q[i + 3], q[i + 4], q[i + 5]], h: [q[i + 6], q[i + 7], q[i + 8]], yaw: q[i + 9], mat: q[i + 10], ...(q[i + 11] ? { kind: "wedge", lo: q[i + 12] } : {}), ...(q[i + 13] ? { grid: [q[i + 14], q[i + 15], q[i + 16], q[i + 17]] } : {}) } });
      }
      return out;
    },
    frameOf(lot) {
      const n = lot.fronts.length, f = new Float64Array(n * 3);
      for (let i = 0; i < n; i += 1) {
        const c = CLASSES.indexOf(lot.fronts[i].cls);
        if (c < 0) return js.frameOf(lot);
        f[i * 3] = lot.fronts[i].edge; f[i * 3 + 1] = lot.fronts[i].face; f[i * 3 + 2] = c;
      }
      const at = kp.put(f), o = lot.obb, r = x.kp_frame_of(o.x, o.z, o.hw, o.hd, o.yaw, at, n);
      x.kp_free(at);
      const q = new Float64Array(x.memory.buffer, r, 5);
      return { x: q[0], z: q[1], yaw: q[2], hw: q[3], hd: q[4] };
    },
  };
};
