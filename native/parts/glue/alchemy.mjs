// keel/alchemy: evalExpr over the part. An expression is flattened per call: the result must follow it and its variables as they are now, so nothing is cached.
// A number, a lone variable, a wrong arity, an unknown operator or a variable that isn't a number stay in JavaScript.
const OPS = { add: [1, 2, 6], sub: [2, 2, 2], mul: [3, 2, 6], div: [4, 2, 2], min: [5, 2, 6], max: [6, 2, 6], clamp: [7, 3, 3], neg: [8, 1, 1], abs: [9, 1, 1], floor: [10, 1, 1], step: [11, 2, 2] };

export const overrides = (kp, js) => {
  const x = kp.x, cap = x.kp_expr_capacity() >> 1;
  let code = null, pairs = 0;
  const view = () => {
    if (!code || code.buffer !== x.memory.buffer) code = new Float64Array(x.memory.buffer, x.kp_expr_code(), cap * 2);
    return code;
  };
  const put = (e, vars) => {
    if (pairs >= cap) return false;
    if (typeof e === "number") { code[pairs * 2] = 0; code[pairs * 2 + 1] = e; pairs += 1; return true; }
    if (!Array.isArray(e)) return false;
    const head = e[0];
    if (head === "var") {
      if (typeof e[1] !== "string") return false;
      const v = vars[e[1]] ?? 0;
      if (typeof v !== "number") return false;
      code[pairs * 2] = 0; code[pairs * 2 + 1] = v; pairs += 1;
      return true;
    }
    const spec = Object.hasOwn(OPS, head) ? OPS[head] : null, argc = e.length - 1;
    if (!spec || argc < spec[1] || argc > spec[2]) return false;
    for (let i = 1; i <= argc; i += 1) if (!put(e[i], vars)) return false;
    if (pairs >= cap) return false;
    code[pairs * 2] = spec[0]; code[pairs * 2 + 1] = argc; pairs += 1;
    return true;
  };
  function evalExpr(e, vars) {
    if (typeof e === "number" || !Array.isArray(e) || e[0] === "var") return js.evalExpr(e, vars);
    view();
    pairs = 0;
    return put(e, vars) ? x.kp_expr_run(pairs) : js.evalExpr(e, vars);
  }
  /** For the trial: leaves an expression in the part, so the repeat entry runs it with nothing crossing. */
  evalExpr.hold = (e, vars) => { view(); pairs = 0; put(e, vars); x.kp_expr_prepare(pairs); };
  return { evalExpr };
};
