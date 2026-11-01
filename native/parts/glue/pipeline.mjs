// keel/pipeline: canonicalJson over the part. Whatever JSON.stringify would pass and canonicalJson refuses stops here, and JavaScript refuses it.
const plain = (v) => {
  if (v === null || typeof v === "boolean" || typeof v === "string") return true;
  if (typeof v === "number") return Number.isFinite(v);
  if (typeof v !== "object") return false;
  const proto = Object.getPrototypeOf(v);
  if (proto === Array.prototype) {
    for (let i = 0; i < v.length; i += 1) if (!plain(v[i])) return false;
    return true;
  }
  if (proto !== Object.prototype) return false;
  for (const k of Object.keys(v)) if (!plain(v[k])) return false;
  return true;
};

export const overrides = (kp, js) => ({
  canonicalJson(value) {
    if (!plain(value)) return js.canonicalJson(value);
    const x = kp.x, [at, n] = kp.text(JSON.stringify(value)), ok = x.kp_canonical_json(at, n);
    x.kp_free(at);
    return ok ? kp.outText() : js.canonicalJson(value);
  },
});
