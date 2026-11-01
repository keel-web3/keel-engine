// keel/elevation: addHills over the part. A callback amplitude and a generator stay in JavaScript.
export const overrides = (kp, js) => ({
  addHills(g, seed, o) {
    if (o.amplitudeAt) return js.addHills(g, seed, o);
    const x = kp.x;
    let s = seed;
    if (typeof s !== "number") { const [at, n] = kp.text(String(s)); s = x.kp_seed_int(at, n); x.kp_free(at); }
    const at = kp.put(g.data);
    kp.check(x.kp_add_hills(at, g.x0, g.z0, g.cell, g.w, g.h, s, o.amplitude ?? 0, o.scale ?? 300, o.octaves ?? 4));
    g.data.set(new Float32Array(x.memory.buffer, at, g.data.length));
    x.kp_free(at);
    return g;
  },
});
