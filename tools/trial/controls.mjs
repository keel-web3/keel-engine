// stickValue runs on every thumb move. classifyDevice and padFamily are regexes run once a page, so they stay JavaScript's.
const rng = (seed) => () => { seed = (seed + 0x6d2b79f5) | 0; let t = Math.imul(seed ^ (seed >>> 15), 1 | seed); t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t; return ((t ^ (t >>> 14)) >>> 0) / 4294967296; };
const EDGE = [0, -0, 1, -1, 0.12, 0.5, 1e-9, 1e-300, 1e300, -1e300, 60, Infinity, -Infinity, NaN];
const bits = new BigUint64Array(1), floats = new Float64Array(bits.buffer);
const eq = (a, b) => { if (Number.isNaN(a) && Number.isNaN(b)) return true; return Object.is(a, b); };

export default {
  id: "keel/controls",
  suites: [],
  port: true,
  kernels: [{
    name: "stickValue",
    workload: "one thumb position",
    make(js, glue, kp) {
      kp.x.kp_stick_prepare(31.5, -18.25, 60, 0.12);
      return {
        runJs: () => js.stickValue(31.5, -18.25, 60),
        runWasm: () => glue.stickValue(31.5, -18.25, 60),
        inner: (m) => kp.x.kp_stick_repeat(m),
        check() {
          const g = rng(77), pick = () => (g() < 0.25 ? EDGE[Math.floor(g() * EDGE.length)] : (g() - 0.5) * 200);
          let count = 0;
          for (let i = 0; i < 20000; i += 1) {
            const dx = pick(), dy = pick(), radius = g() < 0.3 ? pick() : g() * 100, dead = i % 4 === 0 ? undefined : g() < 0.3 ? pick() : g() * 0.9;
            const a = js.stickValue(dx, dy, radius, dead), b = glue.stickValue(dx, dy, radius, dead);
            if (!eq(a.x, b.x) || !eq(a.y, b.y) || !eq(a.knob.x, b.knob.x) || !eq(a.knob.y, b.knob.y)) throw new Error(`stickValue differs at ${dx} ${dy} ${radius} ${dead}: ${JSON.stringify([a, b])}`);
            count += 1;
          }
          return count;
        },
      };
    },
  }],
};
