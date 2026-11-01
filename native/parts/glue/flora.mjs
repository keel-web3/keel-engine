// keel/flora: plantGeometry and the motion field over the part. A plant a project defined is a callback, so it stays in JavaScript. The motion
// object is the JavaScript one with its springs moved: its uniforms and texture are still the real ones, and the part's bytes land in them.
const SIX = new Float64Array(6);
export const overrides = (kp, js) => {
  const x = kp.x;
  const own = new Map(js.PLANT_KINDS.map((k) => [k, js.PLANTS[k]]));
  const gone = new FinalizationRegistry((h) => x.kp_motion_free(h));
  const made = {};
  const kinds = () => {
    if (made.Geometry) return made;
    const t = js.crossCards(1);
    t.computeBoundingSphere();
    made.Geometry = t.constructor; made.Attribute = t.getAttribute("position").constructor; made.Sphere = t.boundingSphere.constructor; made.Vector3 = t.boundingSphere.center.constructor;
    return made;
  };
  return {
    plantGeometry(kind, options = {}) {
      const def = js.PLANTS[kind];
      if (def === undefined || def !== own.get(kind)) return js.plantGeometry(kind, options);
      const { seed = 1, detail = 1 } = options;
      const [at, n] = kp.text(kind);
      kp.check(x.kp_plant(at, n, seed, detail));
      x.kp_free(at);
      const T = x.kp_plant_table(), b = x.memory.buffer, t = new Uint32Array(b, T, 9), s = new Float64Array(b, (T + 36 + 7) & ~7, 4), v = t[1] / 3, ni = t[7];
      const { Geometry, Attribute, Sphere, Vector3 } = kinds();
      const f = (p, size) => new Float32Array(b.slice(p, p + v * size * 4));
      const g = new Geometry();
      g.setAttribute("position", new Attribute(f(t[0], 3), 3));
      g.setAttribute("normal", new Attribute(f(t[2], 3), 3));
      g.setAttribute("aPart", new Attribute(f(t[3], 4), 4));
      g.setAttribute("aShade", new Attribute(f(t[4], 2), 2));
      g.setAttribute("aOwn", new Attribute(f(t[5], 3), 3));
      g.setIndex(new Attribute(t[8] === 1 ? new Uint32Array(b.slice(t[6], t[6] + ni * 4)) : new Uint16Array(b.slice(t[6], t[6] + ni * 2)), 1));
      g.boundingSphere = new Sphere(new Vector3(s[0], s[1], s[2]), s[3]);
      return g;
    },
    createFloraMotion(spec) {
      const base = js.createFloraMotion(spec), n = spec.cells ?? 96, [x0, z0, x1, z1] = spec.bounds;
      kp.check(x.kp_motion_new(x0, z0, x1, z1, n, spec.stiffness ?? 34, spec.damping ?? 3.2, spec.coupling ?? 48, spec.recovery ?? 3.5));
      const h = x.kp_motion_last(), tex = base.uniforms.uFloraMotion.value, data = tex.image.data;
      let bodies = [];
      const send = () => {
        const count = bodies.length, a = new Float64Array(count * 6);
        for (let i = 0; i < count; i += 1) { const b = bodies[i]; SIX[0] = b.x; SIX[1] = b.z; SIX[2] = b.radius; SIX[3] = b.strength ?? 1; SIX[4] = b.vx ?? 0; SIX[5] = b.vz ?? 0; a.set(SIX, i * 6); }
        const at = kp.put(a);
        x.kp_motion_bodies(h, at, count);
        x.kp_free(at);
      };
      const m = {
        uniforms: base.uniforms,
        setWind: base.setWind,
        setTime: base.setTime,
        setBodies(list) { bodies = list; send(); },
        impact(blow) { x.kp_motion_impact(h, blow.x, blow.z, blow.radius, blow.strength ?? 1, blow.direction === undefined ? 0 : 1, blow.direction ?? 0); },
        step(dt) {
          // The TypeScript reads the list live, so a body that moved in place counts.
          if (bodies.length > 0) send();
          const at = x.kp_motion_step(h, dt);
          if (at !== 0) { data.set(new Uint8Array(x.memory.buffer, at, n * n * 4)); tex.needsUpdate = true; }
        },
        at(px, pz) { const o = new Float64Array(x.memory.buffer, x.kp_motion_at(h, px, pz), 3); return [o[0], o[1], o[2]]; },
        dispose: base.dispose,
      };
      gone.register(m, h);
      return m;
    },
  };
};
