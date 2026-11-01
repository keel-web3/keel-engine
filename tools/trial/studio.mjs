// Lofted parts with bevels and caps, and moving a mesh by a matrix, through the module's own exports. slabRings stays JavaScript on both sides.
const bits = (a, b) => a.length === b.length && Buffer.compare(Buffer.from(a.buffer, a.byteOffset, a.byteLength), Buffer.from(b.buffer, b.byteOffset, b.byteLength)) === 0;
const lcg = (s) => () => { s = (Math.imul(s, 1103515245) + 12345) >>> 0; return s / 4294967296; };
const same = (a, b, what) => { for (const k of ["positions", "normals", "uvs", "ao", "indices"]) if (!bits(a[k], b[k])) throw new Error(`mesh ${k} differs: ${what}`); };
const body = (js) => js.roundedRect(0, 0, 76, 131.7, [3.2, 10, 3.2, 3.2]);
const star = (r, n, spike, k) => Array.from({ length: n * 2 }, (_, i) => { const a = (i / (n * 2)) * Math.PI * 2 * k, q = i % 2 ? spike : 1; return [Math.cos(a) * q * (1 + r() * 0.2), Math.sin(a) * q * (1 + r() * 0.2)]; });
const put = (kp, rings) => {
  const n = rings[0].pts.length, f = new Float64Array(rings.length * n * 2), z = Float64Array.from(rings, (r) => r.z), h = Uint8Array.from(rings, (r) => (r.hard ? 1 : 0));
  rings.forEach((r, k) => r.pts.forEach((p, i) => f.set(p, (k * n + i) * 2)));
  return [kp.put(f), kp.put(z), kp.put(h), rings.length, n];
};
export default {
  id: "keel/studio",
  suites: [],
  port: true,
  kernels: [{
    name: "loft",
    workload: "a shell half: 4 cornered body at 14 steps a corner, 7 step round bevels, both caps",
    make(js, glue, kp) {
      const bevel = { size: 1.5, steps: 7 }, rings = js.slabRings(body(js), -10.6, 0, bevel, bevel, 14), o = { capStart: true, capEnd: true };
      const a = put(kp, rings);
      kp.x.kp_loft_prepare(...a, 1, 1);
      for (const at of a.slice(0, 3)) kp.x.kp_free(at);
      return {
        runJs: () => js.loft(rings, o).normals,
        runWasm: () => glue.loft(rings, o).normals,
        inner: (m) => kp.x.kp_loft_repeat(m),
        check() {
          const r = lcg(17);
          let count = 0;
          for (let i = 0; i < 120; i += 1) {
            const poly = i % 3 === 0 ? js.crossOutline(10 + r() * 20, 3 + r() * 5, r(), r()) : i % 3 === 1 ? js.stadium(5 + r() * 20, 1 + r() * 4) : js.roundedRect(r() * 9, -r() * 9, 3 + r() * 30, 3 + r() * 30, i % 2 ? r() * 2 : [r(), 0, r() * 3, 0]);
            const back = i % 4 ? { size: 0.2 + r() * 0.4, kind: i % 8 === 1 ? "chamfer" : "round", steps: 1 + ((r() * 5) | 0) } : null, front = i % 5 ? { size: 0.2 + r() * 0.4, depth: 0.1 + r(), kind: i % 7 === 2 ? "chamfer" : "round" } : null;
            const o = { capStart: i % 3 !== 2, capEnd: i % 2 === 0, seg: 1 + ((r() * 9) | 0) };
            const zs = [-2 - i, 3 + i];
            same(js.slab(poly, ...zs, back, front, o), glue.slab(poly, ...zs, back, front, o), `slab ${i}`);
            const rings = js.slabRings(poly, zs[0], zs[1], back, front, o.seg);
            same(js.loft(rings.slice().map((q) => ({ ...q, pts: [...q.pts].reverse() })), o), glue.loft(rings.slice().map((q) => ({ ...q, pts: [...q.pts].reverse() })), o), `clockwise ${i}`);
            count += 2;
          }
          const tri = [[0, 0], [1, 0], [0, 1]], flatPts = [[0, 0], [1, 0], [2, 0]], point = [[1, 1], [1, 1], [1, 1], [1, 1]];
          for (const rings of [[{ pts: tri, z: 0 }, { pts: tri, z: 0 }], [{ pts: flatPts, z: 0 }, { pts: flatPts, z: 1 }], [{ pts: point, z: 0 }, { pts: point, z: 1, hard: true }, { pts: point, z: 2 }]]) { same(js.loft(rings, { capStart: true, capEnd: true }), glue.loft(rings, { capStart: true, capEnd: true }), "degenerate"); count += 1; }
          same(js.slab(body(js), 0, 1, null, null, { capUV: (x, y) => [x * 2, y] }), glue.slab(body(js), 0, 1, null, null, { capUV: (x, y) => [x * 2, y] }), "capUV");
          for (const bad of [[], [{ pts: tri, z: 0 }], [{ pts: tri, z: 0 }, { pts: flatPts.slice(1), z: 1 }]]) { let a = "", b = ""; try { js.loft(bad); } catch (e) { a = e.message; } try { glue.loft(bad); } catch (e) { b = e.message; } if (!a || a !== b) throw new Error("loft refusal differs"); count += 1; }
          const sameIdx = (p, what) => { if (JSON.stringify(js.triangulate(p)) !== JSON.stringify(glue.triangulate(p))) throw new Error(`triangulate differs: ${what}`); count += 1; };
          for (const p of [[], tri, flatPts, point, [[0, 0], [1, 0]], [[0, 0], [0, 0], [1, 0], [1, 0], [1, 1], [0, 0]]]) sameIdx(p, "edge");
          for (let i = 0; i < 90; i += 1) { const p = star(r, 3 + (i % 20), 0.2 + r() * 0.7, i % 3 === 2 ? -1 : 1); sameIdx(p, `star ${i}`); sameIdx(js.outline(js.crossOutline(9, 3, 0.5, 0.25), 1 + (i % 6)).concat(), `cross ${i}`); }
          return count;
        },
      };
    },
  }, {
    name: "transformMesh",
    workload: "the same shell moved by a turn and a shift",
    make(js, glue, kp) {
      const m = js.slab(body(js), -10.6, 0, { size: 1.5, steps: 7 }, { size: 1.5, steps: 7 }, { seg: 14 });
      const mat = js.compose(js.translation(3, -2, 1), js.rotationY(0.7), js.rotationAbout([0, 0.6, 0.8], 1.1, [1, 2, 3]));
      const [a, b, c] = [m.positions, m.normals, mat].map((v) => kp.put(v));
      kp.x.kp_transform_prepare(a, b, m.positions.length, c);
      for (const at of [a, b, c]) kp.x.kp_free(at);
      return {
        runJs: () => js.transformMesh(m, mat).normals,
        runWasm: () => glue.transformMesh(m, mat).normals,
        inner: (n) => kp.x.kp_transform_repeat(n),
        check() {
          const r = lcg(27), meshes = [js.lathe([[0, 0], [1, 0], [1, 2], [0, 2]], 12, [1, 2]), js.box([1, 2, 3], [1, 1, 1]), js.quad(0, 0, 2, 2), js.slab(body(js), 0, 1, null, null)];
          const empty = { positions: new Float32Array(0), normals: new Float32Array(0), uvs: new Float32Array(0), ao: new Float32Array(0), indices: new Uint32Array(0) };
          const mats = [js.identity(), new Float32Array(16), js.scaling(-1, 1, 1), js.scaling(0, 1, 1), js.scaling(1e20, 1e-20, 1), new Float32Array(16).fill(NaN), new Float32Array(16).fill(Infinity), js.perspective({ fovy: 1, aspect: 1.5, near: 0.1, far: 90 })];
          for (let i = 0; i < 230; i += 1) mats.push(js.compose(js.translation(r() * 9, r() * 9, -r() * 9), js.rotationAbout(js.normalize([r() - 0.5, r() - 0.5, r() - 0.5]), r() * 7, [r(), r(), r()]), js.scaling(r() * 3 - 1.5, r() + 0.1, 1 + r())));
          let count = 0;
          for (const mat of mats) for (const m of [meshes[count % 4], empty]) {
            const a = js.transformMesh(m, mat), b = glue.transformMesh(m, mat);
            same(a, b, `transform ${count}`);
            if (a.indices === m.indices !== (b.indices === m.indices)) throw new Error("transform index identity differs");
            count += 1;
          }
          const f64 = new Float64Array(mats[9]);
          same(js.transformMesh(meshes[0], f64), glue.transformMesh(meshes[0], f64), "a Float64Array matrix");
          return count + 1;
        },
      };
    },
  }],
};
