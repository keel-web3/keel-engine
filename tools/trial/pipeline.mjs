// canonicalJson names every stage's identity. The rest of pipeline is a graph walk over callbacks and an injected digest.
const rng = (seed) => () => { seed = (seed + 0x6d2b79f5) | 0; let t = Math.imul(seed ^ (seed >>> 15), 1 | seed); t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t; return ((t ^ (t >>> 14)) >>> 0) / 4294967296; };
const HASH = "ab12cd34".repeat(8);
// The identity runPipeline builds for one stage of a real recipe's shape.
const STAGE = {
  schema: "keel-pipeline@1",
  modules: Array.from({ length: 6 }, (_, i) => ({ id: `keel/stage-${i}`, version: `0.${i}.0`, sha256: HASH })),
  inputs: Array.from({ length: 3 }, () => ({ sha256: HASH, mediaType: "application/octet-stream" })),
  options: { seed: "crucible", profile: { particles: 0, detail: 1, views: 8, phases: 4 }, target: "game-boy-color", scale: 1.5, tags: ["city", "night"], dither: null, on: true },
};
const outcome = (f, ...a) => { try { return { v: f(...a) }; } catch (e) { return { e: `${e.name}: ${e.message}` }; } };
const STRINGS = ["", "a", "é", "\u{1F600}", "\ud83d", "\ude00", "😀", "￿", "｡", " ", "\"", "\\", "\n", "\t", "\b", "\f", "\r", "\u0001", "\u007f", "__proto__", "1", "10", "2", "constructor", "toJSONx", "z,", ":{", "}]"];
const NUMBERS = [0, -0, 1, -1, 1.5, 1e21, 1e-7, 1.7976931348623157e308, 5e-324, 123456789012345680000, 0.1, 2 ** 53];

function value(g, depth) {
  const k = g();
  const s = () => STRINGS[Math.floor(g() * STRINGS.length)] + (g() < 0.3 ? STRINGS[Math.floor(g() * STRINGS.length)] : "");
  if (depth > 4 || k < 0.45) {
    const p = g();
    return p < 0.15 ? null : p < 0.3 ? g() < 0.5 : p < 0.65 ? NUMBERS[Math.floor(g() * NUMBERS.length)] : s();
  }
  if (k < 0.7) return Array.from({ length: Math.floor(g() * 5) }, () => value(g, depth + 1));
  const o = {};
  for (let i = Math.floor(g() * 6); i > 0; i -= 1) Object.defineProperty(o, s(), { value: value(g, depth + 1), enumerable: true, writable: true, configurable: true });
  return o;
}

export default {
  id: "keel/pipeline",
  suites: [],
  port: true,
  kernels: [{
    name: "canonicalJson",
    workload: "one stage identity: six modules, three inputs, options",
    make(js, glue, kp) {
      const x = kp.x, [at, n] = kp.text(JSON.stringify(STAGE));
      x.kp_canonical_prepare(at, n);
      x.kp_free(at);
      return {
        runJs: () => js.canonicalJson(STAGE),
        runWasm: () => glue.canonicalJson(STAGE),
        inner: (m) => x.kp_canonical_repeat(m),
        check() {
          const g = rng(90210);
          let count = 0;
          const one = (v) => {
            const a = outcome(js.canonicalJson, v), b = outcome(glue.canonicalJson, v);
            if (a.v !== b.v || a.e !== b.e) throw new Error(`canonicalJson differs: ${JSON.stringify(a)} / ${JSON.stringify(b)}`);
            count += 1;
          };
          for (let i = 0; i < 20000; i += 1) one(value(g, 0));
          class C { a = 1; }
          let deep = 1;
          for (let i = 0; i < 1000; i += 1) deep = [deep];
          let wide = {};
          for (let i = 0; i < 1000; i += 1) wide = { [`k${i}`]: wide };
          const holed = [1, , 3];
          const nested = { a: undefined };
          for (const v of [NaN, Infinity, -Infinity, undefined, () => 0, Symbol.for("x"), 1n, new C(), new Date(0), new Map(), Object.create(null), holed, nested, [undefined], [NaN], { a: [Infinity] }, { toJSON: () => 1 }, { toJSON: 1 }, new Uint8Array(2), new String("s"), new Number(1), deep, wide]) one(v);
          return count;
        },
      };
    },
  }],
};
