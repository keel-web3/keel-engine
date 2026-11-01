// keel/lit: torus and earcut over the part, and Matrix4's product through a subclass, so every other method stays JavaScript.
export const overrides = (kp, js) => {
  const x = kp.x;
  const m4At = x.kp_m4_scratch();
  let m4 = new Float64Array(x.memory.buffer, m4At, 48);
  const scratch = () => { if (m4.buffer !== x.memory.buffer) m4 = new Float64Array(x.memory.buffer, m4At, 48); return m4; };
  return {
    torus(radius = 1, tube = 0.4, radialSegments = 12, tubularSegments = 48, arc = Math.PI * 2) {
      const g = js.generated("torus", { radius, tube, radialSegments, tubularSegments, arc });
      const t = new Uint32Array(x.memory.buffer, x.kp_torus(radius, tube, radialSegments, tubularSegments, arc), 9), b = x.memory.buffer;
      const f = (i) => new Float32Array(b.slice(t[i], t[i] + t[i + 1] * 4));
      const wide = t[8] === 1, index = wide ? new Uint32Array(b.slice(t[6], t[6] + t[7] * 4)) : new Uint16Array(b.slice(t[6], t[6] + t[7] * 2));
      g.setIndex(new js.Attribute(index, 1));
      g.setAttribute("position", new js.Attribute(f(0), 3));
      g.setAttribute("normal", new js.Attribute(f(2), 3));
      g.setAttribute("uv", new js.Attribute(f(4), 2));
      return g;
    },
    earcut(data, holeIndices, dim = 2) {
      const d = Float64Array.from(data), h = holeIndices ? Float64Array.from(holeIndices) : new Float64Array(0);
      const pd = kp.put(d), ph = kp.put(h);
      kp.check(x.kp_earcut(pd, d.length, ph, h.length, dim));
      x.kp_free(pd); x.kp_free(ph);
      return Array.from(kp.out(Float64Array));
    },
    Matrix4: class Matrix4 extends js.Matrix4 {
      multiplyMatrices(a, b) {
        const s = scratch(), ae = a.elements, be = b.elements, te = this.elements;
        for (let i = 0; i < 16; i += 1) { s[i] = ae[i]; s[16 + i] = be[i]; }
        x.kp_m4_mul();
        for (let i = 0; i < 16; i += 1) te[i] = s[32 + i];
        return this;
      }
    },
  };
};
