// keel/ads: pickSlot over the part. A slot that isn't whole stays in JavaScript, and so does its refusal.
export const overrides = (kp, js) => ({
  pickSlot(slots, ray, reach = 400) {
    const list = Array.isArray(slots) ? slots : [...slots], n = list.length, f = new Float64Array(n * 7);
    for (let i = 0; i < n; i += 1) {
      const s = list[i];
      if (!s?.normal || !s.pos || !s.size) return js.pickSlot(slots, ray, reach);
      const at = i * 7;
      f[at] = s.normal[0]; f[at + 1] = s.normal[1];
      f[at + 2] = s.pos[0]; f[at + 3] = s.pos[1]; f[at + 4] = s.pos[2];
      f[at + 5] = s.size[0]; f[at + 6] = s.size[1];
    }
    const x = kp.x, [ox, oy, oz] = ray.origin, [dx, dy, dz] = ray.dir;
    const at = kp.put(f), i = x.kp_pick_slot(at, n, ox, oy, oz, dx, dy, dz, reach);
    x.kp_free(at);
    return i < 0 ? null : { slot: list[i], t: x.kp_pick_t() };
  },
});
