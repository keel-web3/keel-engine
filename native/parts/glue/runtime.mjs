// keel/runtime: satisfies over the part. The part answers -1 for text it won't judge and for every refusal, and JavaScript then decides.
export const overrides = (kp, js) => ({
  satisfies(version, range) {
    if (typeof range !== "string") return js.satisfies(version, range);
    const x = kp.x;
    let r;
    if (typeof version === "string") {
      const [a, n] = kp.text(version), [b, m] = kp.text(range);
      r = x.kp_satisfies(a, n, b, m);
      x.kp_free(a); x.kp_free(b);
    } else {
      if (typeof version?.[0] !== "number" || typeof version[1] !== "number" || typeof version[2] !== "number") return js.satisfies(version, range);
      const [b, m] = kp.text(range);
      r = x.kp_satisfies_tuple(version[0], version[1], version[2], b, m);
      x.kp_free(b);
    }
    return r < 0 ? js.satisfies(version, range) : r === 1;
  },
});
