// keel/terrain: flowField, autoTile and steer over the part. The tile arrays are copied in on each call. steer reads the part's field, which is the
// last one flowField made here: any other field stays in JavaScript. Custom rules or types, `into` on autoTile and refusals stay in JavaScript too.
const whole = Number.isInteger;

export const overrides = (kp, js) => {
  const x = kp.x;
  let last = null, steered = null, defaults = null;
  const defaultTypes = (t) => JSON.stringify(t.types.list) === (defaults ??= JSON.stringify(js.terrainTypes().list));
  const bytes = (ptr, n) => new Uint8Array(x.memory.buffer, ptr, n).slice();
  return {
    flowField(g, goalsIn, options = {}) {
      const { into, within = null, maxDist = js.UNREACHED - 1 } = options, { width, depth, cost, links } = g, n = width * depth;
      if ((within !== null && !(within instanceof Uint8Array && within.length === n)) || !(cost instanceof Uint8Array) || !(links instanceof Uint8Array)) { last = null; return js.flowField(g, goalsIn, options); }
      const goals = goalsIn.map((v) => (typeof v === "number" ? v : v[1] * width + v[0])).filter((k) => k >= 0 && k < n && cost[k] > 0 && (!within || within[k] === 1));
      const list = [cost, links, new Int32Array(goals)].map((v) => kp.put(v)), wAt = within ? kp.put(within) : 0;
      const ok = x.kp_flow(list[0], list[1], width, depth, list[2], goals.length, wAt, maxDist);
      for (const a of list) x.kp_free(a);
      if (wAt) x.kp_free(wAt);
      kp.check(ok);
      const dist = into && into.dist.length === n ? into.dist : new Uint32Array(n), dir = into && into.dir.length === n ? into.dir : new Uint8Array(n);
      dist.set(new Uint32Array(x.memory.buffer, x.kp_flow_dist(), n));
      dir.set(new Uint8Array(x.memory.buffer, x.kp_flow_dir(), n));
      last = { width, depth, dist, dir, goals, reached: x.kp_flow_reached() };
      return last;
    },

    steer(f, px, pz, tileSize, out = [0, 0]) {
      if (f !== last) return js.steer(f, px, pz, tileSize, out);
      x.kp_steer(px, pz, tileSize);
      if (steered === null || steered.buffer !== x.memory.buffer) steered = new Float64Array(x.memory.buffer, x.kp_steered(), 2);
      out[0] = steered[0]; out[1] = steered[1];
      return out;
    },

    autoTile(t, options = {}) {
      const { rules = js.AUTOTILE_RULES, rect, into, seed = 0 } = options;
      if (into || rules !== js.AUTOTILE_RULES || (seed | 0) !== seed || (rect && !rect.every(whole)) || !defaultTypes(t)) return js.autoTile(t, options);
      const n = t.width * t.depth;
      const list = [t.height, t.type, t.flags, t.dir, t.water, t.deck].map((v) => kp.put(v)), rAt = rect ? kp.put(new Int32Array(rect)) : 0;
      const ok = x.kp_auto_tile(t.width, t.depth, t.tileSize, t.stepHeight, t.chunk, list[0], list[1], list[2], list[3], list[4], list[5], rAt, seed);
      for (const a of list) x.kp_free(a);
      if (rAt) x.kp_free(rAt);
      if (!ok) return js.autoTile(t, options);
      const out = {
        rules,
        masks: rules.map((_, r) => bytes(x.kp_auto_mask(r), n)),
        applies: rules.map((_, r) => bytes(x.kp_auto_applies(r), n)),
        overlay: bytes(x.kp_auto_overlay(), n),
        variant: bytes(x.kp_auto_variant(), n),
        rule: (name) => rules.findIndex((r) => r.name === name),
        at(i, j, r) {
          const ri = typeof r === "number" ? r : rules.findIndex((v) => v.name === r);
          if (ri < 0) throw new RangeError(`No auto-tile rule "${String(r)}".`);
          const k = t.index(i, j), mask = out.masks[ri][k];
          return { mask, index: rules[ri].shape === "blob47" ? js.blobIndex(mask) : js.cardinalIndex(mask), variant: out.variant[k], applies: out.applies[ri][k] === 1 };
        },
      };
      return out;
    },
  };
};
