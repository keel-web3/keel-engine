// keel/tree-mechanics: the tree lives in the part. Each step copies the frame's arrays in and the moved pose out; a frame is known by its
// object, as the TypeScript knows it. The part holds poses as float32, which is what treeFrame gives.
const IN = ["grow", "radius", "dead", "fall", "rot", "x", "y", "z", "baseX", "baseY", "baseZ"];
const MOVED = ["x", "y", "z", "baseX", "baseY", "baseZ", "fall", "rot"];
const CAUSES = ["wind", "snow", "load"];

export const overrides = (kp) => {
  const x = kp.x;
  const gone = new FinalizationRegistry((h) => x.kp_tm_free(h));
  const doubles = () => kp.out(Float64Array);
  const breakAt = (o, i) => ({ node: o[i], at: o[i + 1], cause: CAUSES[o[i + 2]], radius: o[i + 3], p: [o[i + 4], o[i + 5], o[i + 6]], pieces: o[i + 7] });
  const breaksOf = (o) => Array.from({ length: o.length / 8 }, (_, k) => breakAt(o, k * 8));
  const words = (at, n) => new Uint32Array(x.memory.buffer, at, n);

  return {
    gustAt: (elapsed, along) => x.kp_gust_at(elapsed, along),

    createTreeMechanics(shape, options = {}) {
      const n = shape.count, b = options.breaks === false ? null : (options.breaks ?? {}), w = options.wood ?? {}, band = options.band ?? [0.28, 3.2];
      const o = Float64Array.of(
        w.density ?? 850, w.stiffness ?? 8e9, w.strength ?? 2.6e6, w.deadStrength ?? 0.15,
        options.gale ?? 18, options.drag ?? 0.35, options.leafArea ?? 0.012, options.leafMass ?? 0.004, options.leafPerTip ?? 8, band[0], band[1],
        options.damping ?? 0.07, options.maxBend ?? 0.6, options.pliancy ?? 1, options.sail ?? 1, options.woodSail ?? 1, options.limp ?? 0.5, options.creep ?? 0,
        options.snowDepth ?? 0.06, options.snowDensity ?? 160, options.ground ?? 0, options.groundRadius ?? Infinity,
        b ? 1 : 0, b?.protect ?? 0.45, b?.cooldown ?? 3, b?.most ?? 16, b?.lieFor ?? 120, b?.rotFor ?? 30, (b?.live ?? true) ? 1 : 0, (options.seed ?? 1) >>> 0,
      );
      const parent = Int32Array.from(shape.parent), order = Int32Array.from(shape.order);
      const lv = shape.leaves, node = lv ? Int32Array.from({ length: lv.count }, (_, i) => lv.node[i] ?? 0) : null, size = lv?.size ? Float64Array.from({ length: lv.count }, (_, i) => lv.size[i] ?? 0) : null;
      const pp = kp.put(parent), po = kp.put(order), pn = node ? kp.put(node) : 0, ps = size ? kp.put(size) : 0, pO = kp.put(o);
      kp.check(x.kp_tm_new(n, pp, po, lv ? lv.count : -1, pn, ps, pO));
      for (const at of [pp, po, pn, ps, pO]) if (at) x.kp_free(at);
      const h = x.kp_tm_last();

      let frameNow = null, out = null, inputs = null, had = 0;
      const breaks = [];
      const syncBreaks = () => {
        const c = x.kp_tm_break_count(h);
        if (c === had) return;
        x.kp_tm_breaks(h);
        const o2 = doubles();
        for (let i = had; i < c; i += 1) breaks.push(breakAt(o2, i * 8));
        had = c;
      };
      const send = (frame) => {
        if (frame !== frameNow) { frameNow = frame; inputs = Array.from(words(x.kp_tm_frame(h), 11)); out = null; }
        const heap = new Float32Array(x.memory.buffer);
        for (let i = 0; i < 11; i += 1) heap.set(frame[IN[i]], inputs[i] >>> 2);
      };
      const call = (f, forces, ...rest) => {
        const loads = forces.loads ?? [];
        let at = 0;
        if (loads.length > 0) { const l = new Float64Array(loads.length * 2); loads.forEach((v, i) => { l[i * 2] = v.node; l[i * 2 + 1] = v.mass; }); at = kp.put(l); }
        kp.check(f(h, forces.elapsed, forces.dt, forces.wind, forces.dir ?? 0, forces.snow ?? 0, forces.foliage ?? 1, loads.length, at, ...rest));
        if (at) x.kp_free(at);
      };
      const m = {
        update(frame, forces) {
          send(frame);
          call(x.kp_tm_update, forces);
          const t = words(x.kp_tm_moved(h), 8), heap = x.memory.buffer;
          out ??= { ...frame, x: new Float32Array(n), y: new Float32Array(n), z: new Float32Array(n), baseX: new Float32Array(n), baseY: new Float32Array(n), baseZ: new Float32Array(n), fall: new Float32Array(n), rot: new Float32Array(n) };
          for (let i = 0; i < 8; i += 1) out[MOVED[i]].set(new Float32Array(heap, t[i], n));
          return out;
        },
        get breaks() { syncBreaks(); return breaks; },
        capsules(minRadius = 0.03) {
          x.kp_tm_capsules(h, minRadius);
          const v = doubles();
          return Array.from({ length: v.length / 11 }, (_, k) => { const i = k * 11; return { node: v[i], parent: v[i + 1], order: v[i + 2], a: [v[i + 3], v[i + 4], v[i + 5]], b: [v[i + 6], v[i + 7], v[i + 8]], r: v[i + 9], carry: v[i + 10] }; });
        },
        woodPath(node) {
          x.kp_tm_wood_path(h, node);
          const v = doubles();
          return Array.from({ length: v.length / 4 }, (_, k) => ({ p: [v[k * 4], v[k * 4 + 1], v[k * 4 + 2]], r: v[k * 4 + 3] }));
        },
        carry: (node) => x.kp_tm_carry(h, node),
        limbOf: (node) => x.kp_tm_limb_of(h, node),
        frequency: (node) => x.kp_tm_frequency(h, node),
        strain: (node) => x.kp_tm_strain(h, node),
        storm(frame, forces, how = {}) {
          send(frame);
          call(x.kp_tm_storm, forces, how.gust ?? 1.3, (how.seed ?? 0) | 0);
          const struck = breaksOf(doubles());
          syncBreaks();
          const k = breaks.length - struck.length;
          return struck.map((_, i) => breaks[k + i]);
        },
        heal() { x.kp_tm_heal(h); breaks.length = 0; had = 0; out = null; },
      };
      gone.register(m, h);
      return m;
    },
  };
};
