// keel/ui: rasterize and crisp over the part. A non-finite outline, an odd size or a sub-scanline count that isn't a plain positive whole number stays in JavaScript.
const size = (v) => Number.isInteger(v) && v >= 0 && v < 2 ** 15;

export const overrides = (kp, js) => {
  const x = kp.x;
  return {
    rasterize(contours, w, h, o = {}) {
      const { rule = "nonzero", sub = 5 } = o;
      if (!size(w) || !size(h) || !Number.isInteger(sub) || sub < 1) return js.rasterize(contours, w, h, o);
      let total = 0;
      for (const c of contours) total += c.length;
      const coords = new Float64Array(total), lens = new Int32Array(contours.length);
      let n = 0;
      for (let q = 0; q < contours.length; q += 1) {
        const c = contours[q];
        lens[q] = c.length;
        for (let i = 0; i < c.length; i += 1) { const v = c[i]; if (!Number.isFinite(v)) return js.rasterize(contours, w, h, o); coords[n++] = v; }
      }
      const at = kp.put(coords), to = kp.put(lens);
      const ok = x.kp_rasterize(at, to, contours.length, w, h, rule === "evenodd" ? 1 : 0, sub);
      x.kp_free(at); x.kp_free(to);
      kp.check(ok);
      return kp.out(Float32Array);
    },
    crisp(cov, w, h, o = {}) {
      const { threshold = 0.5, touch = 0.08, keep = 0.22 } = o;
      if (!(cov instanceof Float32Array) || !size(w) || !size(h) || cov.length !== w * h) return js.crisp(cov, w, h, o);
      const at = kp.put(cov);
      const ok = x.kp_crisp(at, w, h, threshold, touch, keep);
      x.kp_free(at);
      kp.check(ok);
      return kp.out(Uint8Array);
    },
  };
};
