// A star polygon with holes, drawn here, the shape a text glyph or a footprint hands earcut.
function polygon(points, holes) {
  let s = 777;
  const r = () => { s = (s * 1664525 + 1013904223) >>> 0; return s / 4294967296; };
  const data = [], index = [];
  for (let i = 0; i < points; i += 1) { const a = (i / points) * Math.PI * 2, d = 60 + r() * 30; data.push(Math.cos(a) * d, Math.sin(a) * d); }
  for (let h = 0; h < holes; h += 1) {
    index.push(data.length / 2);
    const a = (h / holes) * Math.PI * 2, cx = Math.cos(a) * 35, cy = Math.sin(a) * 35;
    for (let i = 0; i < 12; i += 1) { const b = (-i / 12) * Math.PI * 2, d = 4 + r() * 3; data.push(cx + Math.cos(b) * d, cy + Math.sin(b) * d); }
  }
  return { data, index };
}
const P = polygon(800, 12);
const buffers = (g) => ({ position: g.getAttribute("position").array, normal: g.getAttribute("normal").array, uv: g.getAttribute("uv").array, index: g.getIndex().array, type: g.type, parameters: g.parameters });

export default {
  id: "keel/lit",
  suites: ["lit-geometry", "lit-math"],
  kernels: [
    {
      name: "torus",
      workload: "1 by 0.4, 64 radial by 256 tubular segments, 65 thousand floats",
      make(js, glue, kp) {
        let ready = false;
        return {
          runJs: () => buffers(js.torus(1, 0.4, 64, 256)),
          runWasm: () => buffers(glue.torus(1, 0.4, 64, 256)),
          inner: (m) => { if (!ready) { kp.x.kp_torus_prepare(1, 0.4, 64, 256, Math.PI * 2); ready = true; } return kp.x.kp_torus_repeat(m); },
        };
      },
    },
    {
      name: "earcut",
      workload: `a polygon of ${P.data.length / 2} points with 12 holes`,
      make(js, glue, kp) {
        let ready = false;
        return {
          runJs: () => js.earcut(P.data, P.index),
          runWasm: () => glue.earcut(P.data, P.index),
          inner: (m) => {
            if (!ready) {
              const d = kp.put(Float64Array.from(P.data)), h = kp.put(Float64Array.from(P.index));
              kp.x.kp_earcut_prepare(d, P.data.length, h, P.index.length, 2);
              kp.x.kp_free(d); kp.x.kp_free(h);
              ready = true;
            }
            return kp.x.kp_earcut_repeat(m);
          },
        };
      },
    },
    {
      name: "Matrix4.multiplyMatrices",
      workload: "one product of two affine matrices",
      make(js, glue, kp) {
        const E = [0.56, 0, -1.92, 0, 0, 2, 0, 0, 1.92, 0, 0.56, 0, 1, 2, 3, 1], F = [1, 0.5, 0, 0, -0.5, 1, 0, 0, 0, 0, 1, 0, 4, -2, 0.25, 1];
        const Mine = (T) => { const a = new T(), b = new T(), o = new T(); a.elements = E.slice(); b.elements = F.slice(); return { a, b, o }; };
        const J = Mine(js.Matrix4), W = Mine(glue.Matrix4);
        let ready = false;
        return {
          runJs: () => J.o.multiplyMatrices(J.a, J.b).elements,
          runWasm: () => W.o.multiplyMatrices(W.a, W.b).elements,
          inner: (m) => {
            if (!ready) { const s = new Float64Array(kp.x.memory.buffer, kp.x.kp_m4_scratch(), 32); s.set(E); s.set(F, 16); ready = true; }
            return kp.x.kp_m4_repeat(m);
          },
        };
      },
    },
  ],
};
