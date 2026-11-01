// satisfies is the semver range check every module resolve runs. The rest of runtime is the registry: callbacks, maps and objects.
const rng = (seed) => () => { seed = (seed + 0x6d2b79f5) | 0; let t = Math.imul(seed ^ (seed >>> 15), 1 | seed); t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t; return ((t ^ (t >>> 14)) >>> 0) / 4294967296; };
// The range forms the repository's own manifests use, with the operators the file's header names.
const PAIRS = [["0.1.0", "^0.1"], ["1.4.2", "^1.2"], ["2.0.0", "^1"], ["1.2.3", "~1.2.0"], ["1.5.0", ">=1.2 <2"], ["1.2.9", "1.2.x"], ["3.0.0", "^1 || ^2 || ^3"], ["1.0.0", "*"]];

const outcome = (f, ...a) => { try { return { v: f(...a) }; } catch (e) { return { e: `${e.name}: ${e.message}` }; } };
const TOKENS = ["*", "x", "X", "", " ", "  ", "\t", "\n", " ", " ", "||", "|", "|||", "^", "~", ">", "<", "=", ">=", "<=", "==", "1", "0", "2", "10", "01", "1.2", "0.1", "0.0.3", "0.0", "1.2.3", "1.2.3.4", "1.x", "1.*", "1.2.x", "x.1", "*.2.3", "1.x.3", "v1", "v1.2.3", "V1", "1.", ".1", "1..2", "a", "é", "-1", "1e3", "99999999999999999999", "9".repeat(400), "1.2.3-beta"];

export default {
  id: "keel/runtime",
  suites: [],
  port: true,
  kernels: [{
    name: "satisfies",
    workload: "eight version and range pairs of the repository's forms",
    make(js, glue, kp) {
      const x = kp.x;
      x.kp_satisfies_clear();
      for (const [v, r] of PAIRS) { const [a, n] = kp.text(v), [b, m] = kp.text(r); x.kp_satisfies_hold(a, n, b, m); x.kp_free(a); x.kp_free(b); }
      return {
        runJs: () => PAIRS.map(([v, r]) => js.satisfies(v, r)),
        runWasm: () => PAIRS.map(([v, r]) => glue.satisfies(v, r)),
        inner: (m) => x.kp_satisfies_repeat(m),
        check() {
          const g = rng(2026), tok = () => TOKENS[Math.floor(g() * TOKENS.length)];
          const versions = ["0.0.0", "0.0.3", "0.1.0", "0.1.9", "0.2.0", "1.0.0", "1.2.0", "1.2.3", "1.2.4", "1.3.0", "2.0.0", "v1.2.3", " 1.2.3 ", "1", "1.2", "1.2.3.4", "", "x", "é", "9".repeat(400), "1.2.3\n"];
          const tuples = [[1, 2, 3], [0, 0, 3], [Infinity, 0, 0], [NaN, 1, 2], [-0, 0, 0], [1.5, 2, 3], [1, 2, undefined], ["1", 2, 3], [1, 2]];
          let count = 0;
          const one = (v, r) => {
            const a = outcome(js.satisfies, v, r), b = outcome(glue.satisfies, v, r);
            if (a.v !== b.v || a.e !== b.e) throw new Error(`satisfies differs for ${JSON.stringify(v)} ${JSON.stringify(r)}: ${JSON.stringify(a)} / ${JSON.stringify(b)}`);
            count += 1;
          };
          for (const v of versions) for (const t of TOKENS) one(v, t);
          for (const [v, r] of PAIRS) one(v, r);
          for (let i = 0; i < 60000; i += 1) {
            const n = 1 + Math.floor(g() * 6);
            let r = "";
            for (let k = 0; k < n; k += 1) r += tok() + (g() < 0.4 ? " " : "");
            const v = i % 4 === 3 ? tuples[Math.floor(g() * tuples.length)] : versions[Math.floor(g() * versions.length)];
            one(v, r);
          }
          one("1.0.0", undefined); one(undefined, "^1"); one(null, "^1"); one("1.0.0", 1);
          return count;
        },
      };
    },
  }],
};
