// keel/worldgen: simplex2, an overworld's block and generateDungeon over the part. An overworld with a table, types or structures of its own stays in JavaScript, and everything else on an overworld does too.
export const overrides = (kp, js) => {
  const x = kp.x, dec = new TextDecoder();
  const free = typeof FinalizationRegistry === "function" ? new FinalizationRegistry((h) => x.kp_overworld_free(h)) : null;
  return {
    simplex2: (px, py, s) => x.kp_simplex2(px, py, s),
    createOverworld(seed, o = {}) {
      const world = js.createOverworld(seed, o);
      if (typeof seed !== "string" || o.table || o.types || o.structures) return world;
      const [a, an] = kp.text(seed), [b, bn] = kp.text(JSON.stringify(o.params ?? {}));
      const h = x.kp_overworld_new(a, an, b, bn);
      x.kp_free(a); x.kp_free(b);
      kp.check(h !== 0);
      free?.register(world, h);
      const block = world.block;
      world.block = (i0, j0, w, d) => {
        if (!Number.isInteger(i0) || !Number.isInteger(j0) || !Number.isInteger(w) || !Number.isInteger(d)) return block(i0, j0, w, d);
        kp.check(x.kp_overworld_block(h, i0, j0, w, d));
        const q = kp.out(), n = w * d, buf = q.buffer;
        const at = (k) => q.subarray(n * 4 + n * k, n * 4 + n * (k + 1));
        return { i0, j0, w, d, height: new Int16Array(buf, 0, n), type: at(0), water: new Int16Array(buf, n * 2, n), flags: at(1), dir: at(2), biome: at(3), light: at(4), under: at(5), ore: at(6), zone: at(7) };
      };
      return world;
    },
    generateDungeon(seed, w, d, params = {}) {
      if (typeof seed !== "string") return js.generateDungeon(seed, w, d, params);
      const [a, an] = kp.text(seed), [b, bn] = kp.text(JSON.stringify(params));
      const ok = x.kp_dungeon(a, an, w, d, b, bn);
      x.kp_free(a); x.kp_free(b);
      kp.check(ok);
      const q = kp.out(), n = new DataView(q.buffer).getUint32(0, true);
      const t = JSON.parse(dec.decode(q.subarray(4, 4 + n)));
      return { w, d, cells: q.slice(4 + n), ...t };
    },
  };
};
