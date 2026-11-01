// keel-modules' tree-growth over the part. A tree the part grew keeps its C++ model; any other model takes the JavaScript road.
export const overrides = (kp, js) => {
  const x = kp.x;
  const held = new WeakMap();
  const gone = new FinalizationRegistry((h) => x.kp_tree_free(h));
  const LAYOUT = ["parent", "x", "y", "z", "order", "birth", "span", "deadAt", "shedAt", "phase"];
  const FRAME = ["grow", "radius", "dead", "fall", "rot", "tips", "x", "y", "z", "baseX", "baseY", "baseZ"];
  const f32 = (b, at, n) => new Float32Array(b.slice(at, at + n * 4));
  const slots = (b, t, o) => {
    const count = t[o], p = t.subarray(o + 1, o + 8);
    return { count, node: new Int32Array(b.slice(p[0], p[0] + count * 4)), dx: f32(b, p[1], count), dy: f32(b, p[2], count), dz: f32(b, p[3], count), rank: f32(b, p[4], count), size: f32(b, p[5], count), tone: new Uint8Array(b.slice(p[6], p[6] + count)) };
  };
  return {
    growTree(input) {
      const species = input.mix ? js.blendSpecies(input.mix) : js.speciesOf(input.species);
      const [sa, sn] = kp.text(String(input.species ?? ""));
      let ma = 0, mn = 0, wa = 0, shares = -1;
      if (input.mix) {
        const keys = Object.keys(input.mix);
        if (keys.some((k) => k.includes("\n"))) { x.kp_free(sa); return js.growTree(input); }
        [ma, mn] = kp.text(keys.join("\n"));
        wa = kp.put(Float64Array.from(keys, (k) => input.mix[k]));
        shares = keys.length;
      }
      kp.check(x.kp_grow(sa, sn, input.seed, input.maxNodes === undefined ? -1 : input.maxNodes, ma, mn, wa, shares));
      for (const at of [sa, ma, wa]) if (at) x.kp_free(at);
      const h = x.kp_grown(), b = x.memory.buffer, t = new Uint32Array(b, x.kp_grown_table(), 37), count = t[0];
      const array = {};
      LAYOUT.forEach((k, i) => {
        const at = t[1 + i];
        array[k] = k === "parent" ? new Int32Array(b.slice(at, at + count * 4)) : k === "order" ? new Uint8Array(b.slice(at, at + count)) : f32(b, at, count);
      });
      const leaves = slots(b, t, 11), blossoms = slots(b, t, 19), fruit = slots(b, t, 27), rootCount = t[35], r = new Float64Array(b, t[36], rootCount * 2);
      const roots = Array.from({ length: rootCount }, (_, i) => ({ angle: r[i * 2], reach: r[i * 2 + 1] }));
      const model = { species, seed: x.kp_grown_seed(h), cycles: x.kp_grown_cycles(h), matureAt: x.kp_grown_mature(h), count, parent: array.parent, x: array.x, y: array.y, z: array.z, order: array.order, birth: array.birth, span: array.span, deadAt: array.deadAt, shedAt: array.shedAt, phase: array.phase, leaves, blossoms, fruit, roots };
      held.set(model, h);
      gone.register(model, h);
      return model;
    },
    treeFrame(model, cycle, options = {}) {
      const h = held.get(model);
      if (h === undefined) return js.treeFrame(model, cycle, options);
      const grand = options.grand === undefined || options.grand === false ? -1 : options.grand === true ? 1 : options.grand;
      if (grand !== -1 && !(grand >= 0)) return js.treeFrame(model, cycle, options);
      const b = x.memory.buffer, n = model.count, t = new Uint32Array(b, x.kp_tree_frame(h, cycle, options.ground ?? 0, grand), 12), o = new Float64Array(x.memory.buffer, x.kp_tree_frame_numbers(), 4);
      const out = { cycle: o[0] };
      FRAME.forEach((k, i) => { out[k] = f32(b, t[i], n); });
      out.visible = o[3]; out.height = o[1]; out.scale = o[2];
      return out;
    },
    cycleAt(model, age, lifespan) {
      const h = held.get(model);
      return h === undefined ? js.cycleAt(model, age, lifespan) : x.kp_cycle_at(h, age, lifespan);
    },
  };
};
