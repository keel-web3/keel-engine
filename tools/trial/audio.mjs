// The two sample makers a song leans on, through the module's own exports.
const bits = (a, b) => a.length === b.length && Buffer.compare(Buffer.from(a.buffer, a.byteOffset, a.byteLength), Buffer.from(b.buffer, b.byteOffset, b.byteLength)) === 0;
const lcg = (s) => () => { s = (Math.imul(s, 1103515245) + 12345) >>> 0; return s / 4294967296; };
// A piano note's partials, as samples.ts builds them.
const piano = (f, bright) => {
  const list = [], B = 0.00012 * (1 + f / 400);
  for (let n = 1; n <= 9; n += 1) {
    const fn = n * f * Math.sqrt(1 + B * n * n), a = (1 / n ** 1.15) * Math.exp(-(n - 1) * (0.55 - 0.35 * bright)), tau = 3.2 / (1 + 0.35 * n) * (1 - f / 3000);
    list.push([fn, a * 0.6, tau], [fn * 1.0007, a * 0.4, tau * 0.9, 1.3]);
  }
  return list;
};
export default {
  id: "keel/audio",
  suites: [],
  port: true,
  kernels: [{
    name: "partials",
    workload: "one piano note: 18 partials, 3.2 s at 44100",
    make(js, glue, kp) {
      const list = piano(261.63, 0.5), len = Math.round(44100 * 3.2);
      const flat = new Float64Array(list.length * 5);
      list.forEach(([f, a, tau, phase = 0, attack = 0.002], i) => flat.set([f, a, tau, phase, attack], i * 5));
      const to = kp.put(flat);
      kp.x.kp_partials_prepare(len, 44100, to, list.length, 0.8);
      kp.x.kp_free(to);
      return {
        runJs: () => js.partials(new Float32Array(len), 44100, list, 0.8),
        runWasm: () => glue.partials(new Float32Array(len), 44100, list, 0.8),
        inner: (m) => kp.x.kp_partials_repeat(m),
        check() {
          const r = lcg(11);
          const cases = [[0, 44100, []], [100, 44100, [[0, 0, 1]]], [100, 44100, [[440, -1, 1]]], [100, 44100, [[1e9, 1, 1]]], [50, 48000, [[-440, 1, 0.5, -3, 0]]], [50, 8000, [[100, 1e6, 1e-3, 1e4, 1e3]]], [300, 22050, [[220, 1, 0, 0, -1]]], [10, 1, [[0.1, 1, 1]]]];
          for (let i = 0; i < 240; i += 1) {
            const rate = [8000, 22050, 44100, 48000][i & 3], list = [];
            for (let k = (r() * 9) | 0; k > 0; k -= 1) list.push([r() * 9000 - 500, r() * 2 - 0.1, r() * 3 + 1e-4, ...(r() < 0.5 ? [r() * 20 - 10, r() * 0.05] : [])]);
            cases.push([(r() * 4000) | 0, rate, list, r() * 2]);
          }
          for (const [n, rate, l, vel] of cases) {
            const base = new Float32Array(n).map((_, i) => Math.sin(i) / 3);
            if (!bits(js.partials(base.slice(), rate, l, vel), glue.partials(base.slice(), rate, l, vel))) throw new Error(`partials differ: ${JSON.stringify([n, rate, l, vel])}`);
          }
          return cases.length;
        },
      };
    },
  }, {
    name: "pluck",
    workload: "one guitar note: Karplus-Strong, 2.6 s at 44100",
    make(js, glue, kp) {
      const a = [196, 0.8, 2.6, 0.6, 0.996, 44100, 1234567];
      const seed = (a[6] ^ Math.round(a[0] * 97)) >>> 0;
      kp.x.kp_pluck_prepare(Math.round(a[5] * a[2]), Math.round(a[5] / a[0]), a[1], a[3], a[4], a[5], seed);
      return {
        runJs: () => js.pluck(...a),
        runWasm: () => glue.pluck(...a),
        inner: (m) => kp.x.kp_pluck_repeat(m),
        check() {
          const r = lcg(5);
          const cases = [[440, 1, 0, 0.5, 0.99, 44100, 1], [1e6, 1, 0.01, 0.5, 0.99, 44100, 0], [0.5, 1, 0.01, 0.5, 0.99, 8000, 7], [-220, 1, 0.01, 0.5, 0.99, 44100, -9], [220, 0, 0.1, 0, 1, 44100, 2 ** 40], [220, -3, 0.1, 5, 1.5, 44100, 3.7], [97, 1e4, 0.05, -2, 0, 22050, 4294967295]];
          for (let i = 0; i < 240; i += 1) cases.push([20 + r() * 4000, r() * 2 - 1, r() * 0.2, r(), 0.9 + r() * 0.1, [8000, 22050, 44100][i % 3], (r() * 2 ** 33 - 2 ** 32) | 0]);
          for (const c of cases) if (!bits(js.pluck(...c), glue.pluck(...c))) throw new Error(`pluck differs: ${JSON.stringify(c)}`);
          let threw = 0;
          for (const c of [[0, 1, 1, 0.5, 0.99, 44100, 1], [440, 1, -1, 0.5, 0.99, 44100, 1]]) { let a = "", b = ""; try { js.pluck(...c); } catch (e) { a = e.message; } try { glue.pluck(...c); } catch (e) { b = e.message; } if (a !== b) throw new Error(`pluck refusal differs: ${a} / ${b}`); threw += 1; }
          return cases.length + threw;
        },
      };
    },
  }],
};
