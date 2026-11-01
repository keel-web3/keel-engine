// The rasteriser and its crisp pass, through the module's own exports.
const bits = (a, b) => a.length === b.length && Buffer.compare(Buffer.from(a.buffer, a.byteOffset, a.byteLength), Buffer.from(b.buffer, b.byteOffset, b.byteLength)) === 0;
const lcg = (s) => () => { s = (Math.imul(s, 1103515245) + 12345) >>> 0; return s / 4294967296; };
// An icon at 64 pixels: a ring, a star, bars, each a nonzero outline.
function icon(js) {
  const out = [js.ellipse(32, 32, 30, 28, 64), js.ellipse(32, 32, 24, 22, 64).reverse().flatMap((_, i, a) => (i % 2 ? [] : [a[a.length - 2 - i], a[a.length - 1 - i]]))];
  const star = [];
  for (let i = 0; i < 16; i += 1) { const a = (i / 16) * Math.PI * 2, r = i % 2 ? 7 : 18; star.push(32 + Math.cos(a) * r, 32 + Math.sin(a) * r); }
  out.push(star);
  for (let k = 0; k < 6; k += 1) out.push([8 + k * 9, 50, 12 + k * 9, 50, 12 + k * 9, 58, 8 + k * 9, 58]);
  return out;
}
const put = (kp, c) => { const coords = Float64Array.from(c.flat()), lens = Int32Array.from(c, (p) => p.length); return [kp.put(coords), coords.length, kp.put(lens)]; };
export default {
  id: "keel/ui",
  suites: [],
  port: true,
  kernels: [{
    name: "rasterize",
    workload: "a 64 pixel icon of 9 contours, 5 sub-scanlines",
    make(js, glue, kp) {
      const c = icon(js);
      const [at, n, to] = put(kp, c);
      kp.x.kp_raster_prepare(at, n, to, c.length, 64, 64, 0, 5);
      kp.x.kp_free(at); kp.x.kp_free(to);
      return {
        runJs: () => js.rasterize(c, 64, 64),
        runWasm: () => glue.rasterize(c, 64, 64),
        inner: (m) => kp.x.kp_raster_repeat(m),
        check() {
          const r = lcg(21), cases = [[[], 8, 8], [[[0, 0, 4, 0, 4, 4]], 0, 0], [[[0, 0, 4, 0, 4, 4]], 8, 0], [[[1, 1, 1, 1, 1, 1]], 8, 8], [[[2, 2]], 8, 8], [[[]], 8, 8], [[[0, 0, 4, 0, 4, 4, 9]], 8, 8], [[[-5, -5, 100, -5, 100, 100, -5, 100]], 8, 8], [[[-5e8, 2, 5e8, 3, 0, 6]], 8, 8], [[[0, 0, Infinity, 1, 2, NaN]], 8, 8]];
          for (let i = 0; i < 260; i += 1) {
            const c = [];
            for (let k = 1 + ((r() * 4) | 0); k > 0; k -= 1) { const p = []; for (let j = 3 + ((r() * 9) | 0); j > 0; j -= 1) p.push(i % 5 === 0 ? (r() * 16) | 0 : r() * 40 - 8, i % 5 === 0 ? (r() * 16) | 0 : r() * 40 - 8); c.push(p); }
            cases.push([c, 1 + ((r() * 24) | 0), 1 + ((r() * 24) | 0), i % 3 === 0 ? { rule: "evenodd" } : i % 3 === 1 ? { sub: 1 + ((r() * 8) | 0) } : undefined]);
          }
          cases.push([[[0, 0, 8, 0, 8, 8]], 8, 8, { sub: 2.5 }], [[[0, 0, 8, 0, 8, 8]], 8, 8, { sub: 0.5 }]);
          for (const a of cases) if (!bits(js.rasterize(...a), glue.rasterize(...a))) throw new Error(`rasterize differs: ${JSON.stringify(a)}`);
          return cases.length;
        },
      };
    },
  }, {
    name: "crisp",
    workload: "the same icon's 64 by 64 coverage, with dropout control",
    make(js, glue, kp) {
      const cov = js.rasterize(icon(js), 64, 64), at = kp.put(cov);
      kp.x.kp_crisp_prepare(at, 64, 64);
      kp.x.kp_free(at);
      return {
        runJs: () => js.crisp(cov, 64, 64),
        runWasm: () => glue.crisp(cov, 64, 64),
        inner: (m) => kp.x.kp_crisp_repeat(m),
        check() {
          const r = lcg(33), cases = [[new Float32Array(0), 0, 0], [new Float32Array(0), 5, 0], [new Float32Array(4).fill(-1), 2, 2], [new Float32Array(9).fill(0.5), 3, 3, { threshold: 0.5 }], [new Float32Array(9).fill(0.1), 3, 3, { keep: 0 }]];
          for (let i = 0; i < 260; i += 1) {
            const w = 1 + ((r() * 20) | 0), h = 1 + ((r() * 20) | 0), sparse = r();
            cases.push([new Float32Array(w * h).map(() => (r() < sparse ? r() : 0)), w, h, i % 2 ? { threshold: r(), touch: r() * 0.2, keep: r() * 0.5 } : undefined]);
          }
          for (const a of cases) if (!bits(js.crisp(...a), glue.crisp(...a))) throw new Error(`crisp differs: ${a[1]}x${a[2]}`);
          return cases.length;
        },
      };
    },
  }],
};
