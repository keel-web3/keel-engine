// keel/particles: motionAt and the createParticles pool over the part. A stream is a callback, so emit draws in JavaScript and hands the numbers
// over. The GPU pool, its recipes and sockets stay in JavaScript: the C++ has no port of them.
export const overrides = (kp, js) => {
  const x = kp.x;
  let view = new Float64Array(0), viewAt = 0;
  const gone = new FinalizationRegistry((h) => x.kp_pool_free(h));
  return {
    motionAt(p0, v0, vinf, d, c, g, tau, tStop, out, o = 0) {
      const at = x.kp_motion(p0[0], p0[1], p0[2], v0[0], v0[1], v0[2], vinf[0], vinf[1], vinf[2], d, c, g, tau, tStop);
      if (at !== viewAt || view.buffer !== x.memory.buffer) { view = new Float64Array(x.memory.buffer, at, 6); viewAt = at; }
      for (let k = 0; k < 6; k += 1) out[o + k] = view[k];
    },

    createParticles(max = 600, { recipes = js.baseRecipes(), stream } = {}) {
      const h = x.kp_pool_new(max);
      const names = [], ids = new Map();
      const nameId = (s) => {
        let i = ids.get(s);
        if (i !== undefined) return i;
        const [at, n] = kp.text(s);
        i = x.kp_pool_name(h, at, n);
        x.kp_free(at);
        ids.set(s, i); names[i] = s;
        return i;
      };
      // A recipe is read live, as the TypeScript reads it: a kind added or swapped since the last call goes across first.
      const sent = new Map();
      const sync = () => {
        const keys = Object.keys(recipes);
        let same = keys.length === sent.size;
        if (same) for (const k of keys) if (sent.get(k) !== recipes[k]) { same = false; break; }
        if (same) return;
        sent.clear();
        x.kp_pool_recipes_begin(h);
        const n = new Float64Array(13), at = x.kp_alloc(13 * 8);
        for (const k of keys) {
          const R = recipes[k];
          n[0] = R.life[0]; n[1] = R.life[1]; n[2] = R.speed[0]; n[3] = R.speed[1]; n[4] = R.up[0]; n[5] = R.up[1]; n[6] = R.gravity; n[7] = R.drag;
          n[8] = R.size[0]; n[9] = R.size[1]; n[10] = R.light[0]; n[11] = R.light[1]; n[12] = R.fade;
          new Float64Array(x.memory.buffer, at, 13).set(n);
          x.kp_pool_recipe(h, nameId(k), nameId(R.ramp), at);
          sent.set(k, R);
        }
        x.kp_free(at);
        kp.check(x.kp_pool_recipes_done(h));
      };
      const refuse = (kind) => { throw new RangeError(`No particle recipe "${kind}" (${Object.keys(recipes).join(", ")}).`); };
      let draws = new Float64Array(64), drawsAt = x.kp_alloc(64 * 8);
      let maxNow = max;
      const ps = {
        recipes,
        get max() { return maxNow; },
        set max(v) { maxNow = v; x.kp_pool_set_max(h, v); },
        get count() { return x.kp_pool_count(h); },
        emit(kind, at, { count = 4, S = stream?.(), vel = [0, 0, 0], spread = 1, ramp } = {}) {
          if (!Object.hasOwn(recipes, kind) || !recipes[kind]) refuse(kind);
          if (!S) throw new TypeError("emit needs a stream: pass { S } or createParticles(max, { stream }).");
          sync();
          const room = maxNow - x.kp_pool_count(h), n = Math.max(0, Math.ceil(Math.min(count, room))) * 6;
          if (n > draws.length) { x.kp_free(drawsAt); draws = new Float64Array(n); drawsAt = x.kp_alloc(n * 8); }
          for (let i = 0; i < n; i += 1) draws[i] = S.f();
          new Float64Array(x.memory.buffer, drawsAt, n).set(draws.subarray(0, n));
          kp.check(x.kp_pool_emit(h, nameId(kind), at[0], at[1], at[2], count, drawsAt, vel[0], vel[1], vel[2], spread, ramp === undefined ? -1 : nameId(ramp)));
        },
        step(dt) {
          sync();
          try { kp.check(x.kp_pool_step(h, dt)); } catch (e) { throw new RangeError(e.message); }
        },
        list(sizeScale = 1) {
          sync();
          try { kp.check(x.kp_pool_list(h, sizeScale)); } catch (e) { throw new RangeError(e.message); }
          const v = kp.out(Float64Array);
          return Array.from({ length: v.length / 6 }, (_, k) => { const i = k * 6; return { p: [v[i], v[i + 1], v[i + 2]], size: v[i + 3], ramp: names[v[i + 4]], light: v[i + 5] }; });
        },
        clear() { x.kp_pool_clear(h); },
        save() {
          x.kp_pool_save(h);
          const v = kp.out(Float64Array);
          return Array.from({ length: v.length / 12 }, (_, k) => { const i = k * 12; return { kind: names[v[i]], p: [v[i + 1], v[i + 2], v[i + 3]], v: [v[i + 4], v[i + 5], v[i + 6]], age: v[i + 7], life: v[i + 8], size: v[i + 9], light: v[i + 10], ramp: names[v[i + 11]] }; });
        },
        load(list) {
          for (const q of list) if (!Object.hasOwn(recipes, q.kind) || !recipes[q.kind]) refuse(q.kind);
          sync();
          const v = new Float64Array(list.length * 12);
          list.forEach((q, k) => { const i = k * 12; v[i] = nameId(q.kind); v[i + 1] = q.p[0]; v[i + 2] = q.p[1]; v[i + 3] = q.p[2]; v[i + 4] = q.v[0]; v[i + 5] = q.v[1]; v[i + 6] = q.v[2]; v[i + 7] = q.age; v[i + 8] = q.life; v[i + 9] = q.size; v[i + 10] = q.light; v[i + 11] = nameId(q.ramp); });
          const at = kp.put(v);
          kp.check(x.kp_pool_load(h, at, list.length));
          x.kp_free(at);
        },
        saveBytes() { const j = js.createParticles(maxNow, { recipes }); j.load(ps.save()); return j.saveBytes(); },
        loadBytes(bytes) { const j = js.createParticles(maxNow, { recipes }); j.loadBytes(bytes); ps.load(j.save()); },
      };
      gone.register(ps, h);
      sync();
      return ps;
    },
  };
};
