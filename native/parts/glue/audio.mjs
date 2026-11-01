// keel/audio: partials and pluck over the part. An array that isn't a Float32Array, or a length JavaScript would refuse, stays in JavaScript.
export const overrides = (kp, js) => ({
  partials(out, rate, list, vel = 1) {
    if (!(out instanceof Float32Array)) return js.partials(out, rate, list, vel);
    const x = kp.x, flat = new Float64Array(list.length * 5);
    list.forEach(([f, a, tau, phase = 0, attack = 0.002], i) => { flat[i * 5] = f; flat[i * 5 + 1] = a; flat[i * 5 + 2] = tau; flat[i * 5 + 3] = phase; flat[i * 5 + 4] = attack; });
    const at = kp.put(out), to = kp.put(flat);
    x.kp_partials(at, out.length, rate, to, list.length, vel);
    out.set(new Float32Array(x.memory.buffer, at, out.length));
    x.kp_free(at); x.kp_free(to);
    return out;
  },
  pluck(f, v, sec, bright, decay, rate, seed) {
    const len = Math.round(rate * sec), n = Math.max(2, Math.round(rate / f));
    if (!(rate > 0) || !(len >= 0 && len < 2 ** 28) || !(n < 2 ** 28)) return js.pluck(f, v, sec, bright, decay, rate, seed);
    kp.check(kp.x.kp_pluck(len, n, v, bright, decay, rate, (seed ^ Math.round(f * 97)) >>> 0));
    return kp.out(Float32Array);
  },
});
