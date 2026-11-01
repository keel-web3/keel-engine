// evalExpr on a program's formula at the checker's limit of 32 nodes, eight variables. check() compares seeded trees, hand-built odd ones and unchecked ones.
const rng = (seed) => () => { seed = (Math.imul(seed, 1664525) + 1013904223) >>> 0; return seed / 4294967296; };
const OPS = [["add", 2, 6], ["sub", 2, 2], ["mul", 2, 6], ["div", 2, 2], ["min", 2, 6], ["max", 2, 6], ["clamp", 3, 3], ["neg", 1, 1], ["abs", 1, 1], ["floor", 1, 1], ["step", 2, 2]];
const NAMES = ["a", "b", "c", "d", "e", "f", "g", "h"];
const EDGE = [0, -0, 1, -1, 0.5, 1e6, -1e6, 1e7, -1e7, 1e300, -1e300, 5e-324];
const leaf = (r) => { const u = r(); return u < 0.45 ? ["var", NAMES[Math.floor(r() * 8)]] : u < 0.7 ? EDGE[Math.floor(r() * EDGE.length)] : Math.round((r() - 0.5) * 2e4) / 1e4; };
const tree = (r, depth) => {
  if (depth <= 0 || r() < 0.2) return leaf(r);
  const [op, lo, hi] = OPS[Math.floor(r() * OPS.length)];
  return [op, ...Array.from({ length: lo + Math.floor(r() * (hi - lo + 1)) }, () => tree(r, depth - 1))];
};
const FORMULA = ["add", ["mul", 0.2, ["var", "a"], ["var", "b"]], ["clamp", ["sub", ["var", "c"], 3], 0, 40], ["max", ["floor", ["div", ["var", "d"], 7]], ["var", "e"], 1],
  ["min", ["abs", ["neg", ["var", "f"]]], ["mul", ["var", "g"], 1.5]], ["step", ["var", "h"], 2], ["sub", ["var", "a"], 0.25]];
const VARS = { a: 3, b: 12.5, c: 9, d: 101, e: 2.25, f: -4, g: 8, h: 5 };

export default {
  id: "keel/alchemy",
  suites: [],
  port: true,
  kernels: [{
    name: "evalExpr",
    workload: "one 32 node formula over eight variables",
    make(js, glue, kp) {
      let ready = false;
      return {
        runJs: () => js.evalExpr(FORMULA, VARS),
        runWasm: () => glue.evalExpr(FORMULA, VARS),
        inner(m) {
          if (!ready) { glue.evalExpr.hold(FORMULA, VARS); ready = true; }
          return kp.x.kp_expr_repeat(m);
        },
        check() {
          const r = rng(31);
          let n = 0;
          const one = (e, vars) => {
            const see = (t) => { try { return t.evalExpr(e, vars); } catch (x) { return `threw ${x.message}`; } };
            const a = see(js), b = see(glue);
            if (!Object.is(a, b)) throw new Error(`evalExpr differs on ${JSON.stringify(e)}: ${a} / ${b}`);
            n += 1;
          };
          for (let i = 0; i < 600; i += 1) {
            const vars = {};
            for (const k of NAMES) { const u = r(); if (u < 0.9) vars[k] = u < 0.3 ? EDGE[Math.floor(r() * EDGE.length)] : (r() - 0.5) * 2000; }
            if (i % 11 === 0) vars.a = Number.NaN;
            if (i % 13 === 0) vars.b = Infinity;
            one(tree(r, 1 + (i % 6)), vars);
          }
          const odd = [["min", 0, -0], ["min", -0, 0], ["max", 0, -0], ["max", -0, 0], ["neg", 0], ["add", -0, -0], ["mul", -1, 0], ["abs", -0], ["floor", -0.5], ["floor", 1e300], ["div", 1, 0], ["div", 1, -0], ["div", 0, 0], ["div", 1e300, 1e-300],
            ["clamp", ["var", "nan"], 0, 1], ["min", 1, ["var", "nan"]], ["max", ["var", "nan"], 1], ["step", ["var", "nan"], 0], ["step", 0, 0], ["sub", 1e300, -1e300], ["add", 1e6, 1], ["add", -1e6, -1],
            [], ["var"], ["var", 3], ["var", "toString"], ["var", "text"], ["var", "missing"], ["nope", 1, 2], ["add"], ["add", 1], ["add", 1, 2, 3, 4, 5, 6, 7], ["sub", 1], ["sub", 1, 2, 3], ["clamp", 1, 2], ["neg"], ["neg", 1, 2], ["div", 5], ["min", 1], ["max"],
            ["add", ["var", "text"], 1], ["add", "1", 2], ["add", null, 2], ["constructor", 1], 7, -0, Number.NaN];
          for (const e of odd) one(e, { nan: Number.NaN, text: "3" });
          let deep = 1;
          for (let i = 0; i < 800; i += 1) deep = ["add", deep, 1];
          one(deep, {});
          // (Past the part's code block: more nodes than it holds, so this one goes back to JavaScript.)
          const wide = (d) => (d === 0 ? 1 : ["add", wide(d - 1), wide(d - 1)]);
          one(wide(13), {});
          return n;
        },
      };
    },
  }],
};
