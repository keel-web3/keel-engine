// keel/studio: loft, slab, triangulate and transformMesh over the part. A capUV callback, a malformed ring and anything but Float32Array stays in JavaScript.
export const overrides = (kp, js) => {
  const x = kp.x;
  const flat = (pts) => { const f = new Float64Array(pts.length * 2); for (let i = 0; i < pts.length; i += 1) { f[i * 2] = pts[i][0]; f[i * 2 + 1] = pts[i][1]; } return f; };
  const mesh = () => {
    const b = kp.out(Uint8Array).buffer, [p, t, a, i] = new Uint32Array(b, 0, 4);
    let at = 16;
    const take = (Type, n) => { const v = new Type(b.slice(at, at + n * 4)); at += n * 4; return v; };
    return { positions: take(Float32Array, p), normals: take(Float32Array, p), uvs: take(Float32Array, t), ao: take(Float32Array, a), indices: take(Uint32Array, i) };
  };
  const loft = (rings, o = {}) => {
    const n = rings[0]?.pts.length ?? 0;
    if (o.capUV || rings.length < 2 || n < 3 || rings.some((r) => r.pts.length !== n)) return js.loft(rings, o);
    const all = new Float64Array(rings.length * n * 2), z = new Float64Array(rings.length), hard = new Uint8Array(rings.length);
    rings.forEach((r, k) => { z[k] = r.z; hard[k] = r.hard ? 1 : 0; for (let i = 0; i < n; i += 1) { const p = r.pts[i], at = (k * n + i) * 2; all[at] = p[0]; all[at + 1] = p[1]; } });
    const a = kp.put(all), b = kp.put(z), c = kp.put(hard);
    const ok = x.kp_loft(a, b, c, rings.length, n, o.capStart ? 1 : 0, o.capEnd ? 1 : 0);
    x.kp_free(a); x.kp_free(b); x.kp_free(c);
    kp.check(ok);
    return mesh();
  };
  return {
    loft,
    slab(poly, z0, z1, back, front, o = {}) {
      if (o.capUV) return js.slab(poly, z0, z1, back, front, o);
      return loft(js.slabRings(poly, z0, z1, back, front, o.seg ?? 8), { capStart: o.capStart ?? true, capEnd: o.capEnd ?? true });
    },
    triangulate(pts) {
      const at = kp.put(flat(pts)), ok = x.kp_triangulate(at, pts.length);
      x.kp_free(at);
      kp.check(ok);
      return Array.from(kp.out(Int32Array));
    },
    transformMesh(m, mat) {
      const n = m.positions.length;
      if (!(mat instanceof Float32Array) || mat.length !== 16 || !(m.positions instanceof Float32Array) || !(m.normals instanceof Float32Array) || m.normals.length !== n || n % 3) return js.transformMesh(m, mat);
      const a = kp.put(m.positions), b = kp.put(m.normals), c = kp.put(mat);
      const ok = x.kp_transform(a, b, n, c);
      x.kp_free(a); x.kp_free(b); x.kp_free(c);
      kp.check(ok);
      const all = kp.out(Float32Array);
      const det = mat[0] * (mat[5] * mat[10] - mat[9] * mat[6]) - mat[4] * (mat[1] * mat[10] - mat[9] * mat[2]) + mat[8] * (mat[1] * mat[6] - mat[5] * mat[2]);
      let indices = m.indices;
      if (det < 0) { indices = new Uint32Array(m.indices); for (let k = 0; k < indices.length; k += 3) { const s = indices[k + 1]; indices[k + 1] = indices[k + 2]; indices[k + 2] = s; } }
      return { positions: all.slice(0, n), normals: all.slice(n), uvs: m.uvs, ao: m.ao, indices };
    },
  };
};
