// keel/level: canonical, generateLevel and encodeLevel over the part. A live Settings, a content resolver or a world generator stay in JavaScript.
// A level comes back through levelOf, so it's a real Level. Its report's lap times are 0: a part has no clock, and they were never the same twice.
const HEADERS = ["id", "self", "none"];
export const overrides = (kp, js) => {
  const x = kp.x, dec = new TextDecoder();
  const syms = [...js.SYMMETRIES];
  return {
    canonical(px, pz, cx, cz, sym, n) {
      const s = syms.indexOf(sym);
      if (s < 0) return js.canonical(px, pz, cx, cz, sym, n);
      const q = new Float64Array(x.memory.buffer, x.kp_canonical(px, pz, cx, cz, s, n), 2);
      return [q[0], q[1]];
    },
    generateLevel(o) {
      const locks = typeof o.settings === "string";
      if (typeof o.seed !== "string" || (o.settings && !locks) || o.content || o.world) return js.generateLevel(o);
      const [sa, sn] = kp.text(o.seed), [la, ln] = locks ? kp.text(o.settings) : [0, 0], [ia, in_] = o.id !== undefined ? kp.text(o.id) : [0, 0], [na, nn] = o.name !== undefined ? kp.text(o.name) : [0, 0];
      const have = (locks ? 1 : 0) | (o.id !== undefined ? 2 : 0) | (o.name !== undefined ? 4 : 0);
      const ok = x.kp_generate(sa, sn, o.width, o.depth, o.players ?? 2, o.teamSize ?? 1, o.tileSize ?? 2, o.stepHeight ?? 1, o.chunk ?? 32, o.attempt ?? 0, la, ln, ia, in_, na, nn, have);
      x.kp_free(sa); if (la) x.kp_free(la); if (ia) x.kp_free(ia); if (na) x.kp_free(na);
      kp.check(ok);
      const q = kp.out(), len = new DataView(q.buffer).getUint32(0, true);
      const r = JSON.parse(dec.decode(q.subarray(4, 4 + len)));
      const n = o.width * o.depth, at = 4 + len + ((4 + len) & 1), t = r.doc.terrain;
      t.height = new Int16Array(q.buffer, at, n);
      t.water = new Int16Array(q.buffer, at + n * 2, n);
      t.deck = new Int16Array(q.buffer, at + n * 4, n);
      t.type = q.subarray(at + n * 6, at + n * 7);
      t.flags = q.subarray(at + n * 7, at + n * 8);
      t.dir = q.subarray(at + n * 8, at + n * 9);
      const level = js.levelOf(r.doc);
      // Things in the order they were placed, as the generator leaves them.
      const things = new Map(level.things);
      level.things.clear();
      for (const id of r.placed) level.things.set(id, things.get(id));
      const ms = {};
      for (const s of r.stages) ms[s] = 0;
      return { level, report: { ms, warnings: r.warnings } };
    },
    encodeLevel(doc, { header = "id" } = {}) {
      const h = HEADERS.indexOf(header);
      if (h < 0) return js.encodeLevel(doc, { header });
      const [at, n] = kp.text(JSON.stringify(doc));
      const ok = x.kp_encode(at, n, h);
      x.kp_free(at);
      kp.check(ok);
      return kp.out();
    },
  };
};
