// keel/city: groundAt, generateCity and generateCityWorld over the part. Everything past those stays JavaScript, and reads the same plain data.
const TRAITS = ["ocean", "mountain", "river", "desert", "forest"];
const BIOMES = ["city", ...TRAITS];
const DISTRICTS = ["core", "midtown", "oldtown", "industrial", "docks", "strip", "suburb"];
export const overrides = (kp, js) => {
  const x = kp.x, dec = new TextDecoder();
  let site = null;
  const pathOf = (d, at, n, closed) => ({ x: d.subarray(at, at + n), z: d.subarray(at + n, at + n * 2), yaw: d.subarray(at + n * 2, at + n * 3), curve: d.subarray(at + n * 3, at + n * 4), length: n, closed });
  const read = () => {
    const q = kp.out(), len = new DataView(q.buffer).getUint32(0, true), from = (4 + len + 7) & ~7;
    return { t: JSON.parse(dec.decode(q.subarray(4, 4 + len))), d: new Float64Array(q.buffer, from, (q.length - from) >> 3) };
  };
  // Flat numbers and NUL-separated text for a call's cell, options and wants. Null: something the part can't take.
  function argsOf(cell, wants, options) {
    const n = [], s = [];
    if (cell) { if (typeof cell.world !== "string") return null; n.push(1, cell.x, cell.z); s.push(cell.world); } else n.push(0);
    n.push(options.bridges ?? -1);
    if (options.edges) {
      n.push(options.edges.length);
      for (const e of options.edges) { const t = TRAITS.indexOf(e.trait); if (t < 0) return null; n.push(t, e.bearing); }
    } else n.push(-1);
    if (options.links) { n.push(options.links.length); for (const l of options.links) n.push(l.bearing, l.bridge ? 1 : 0); } else n.push(-1);
    n.push(wants.length);
    for (const w of wants) {
      s.push(w.kind, w.name);
      n.push(w.halfL, w.halfD);
      if (w.districts) { n.push(w.districts.length); for (const k of w.districts) { const i = DISTRICTS.indexOf(k); if (i < 0) return null; n.push(i); } } else n.push(-1);
      if (w.road) { n.push(1); s.push(w.road); } else n.push(0);
    }
    for (const t of s) if (t.includes("\0")) return null;
    return { n: new Float64Array(n), s: s.join("\0") };
  }
  return {
    groundAt(s, px, pz) {
      if (s !== site) {
        const f = new Float64Array(s.edges.length * 2);
        s.edges.forEach((e, i) => { f[i * 2] = TRAITS.indexOf(e.trait); f[i * 2 + 1] = e.bearing; });
        const at = kp.put(f);
        x.kp_ground_site(s.core, at, s.edges.length);
        x.kp_free(at);
        site = s;
      }
      const q = new Float64Array(x.memory.buffer, x.kp_ground_at(px, pz), 2);
      return { height: q[0], biome: BIOMES[q[1]] };
    },
    generateCity(seed, size = 1500, cell = null, wants = [], options = {}) {
      const a = typeof seed === "string" ? argsOf(cell, wants, options) : null;
      if (!a) return js.generateCity(seed, size, cell, wants, options);
      const [sa, sn] = kp.text(seed), nums = kp.put(a.n), [ta, tn] = kp.text(a.s);
      const ok = x.kp_generate_city(sa, sn, size, nums, ta, tn);
      x.kp_free(sa); x.kp_free(nums); x.kp_free(ta);
      kp.check(ok);
      const { t, d } = read();
      let at = 0;
      const edges = t.edges.map((e) => {
        const path = pathOf(d, at, e.n, e.closed);
        at += e.n * 4;
        return { id: e.id, a: e.a, b: e.b, cls: e.cls, path, half: e.half, lanes: e.lanes, oneWay: e.oneWay, ...(e.bridge ? { bridge: true } : {}) };
      });
      const lattice = new Map();
      for (let i = 0; i < t.lattice.length; i += 2) lattice.set(t.lattice[i], t.lattice[i + 1]);
      return { site: t.site, graph: { nodes: t.nodes, edges, at: t.at, bounds: t.bounds }, lattice, blocks: t.blocks, lots: t.lots, districts: t.districts, landmarks: t.landmarks, portals: t.portals };
    },
    generateCityWorld(seed, options = {}) {
      if (typeof seed !== "string" || (options.places !== undefined && !Number.isInteger(options.places))) return js.generateCityWorld(seed, options);
      const [sa, sn] = kp.text(seed);
      const ok = x.kp_generate_world(sa, sn, options.places ?? -1);
      x.kp_free(sa);
      kp.check(ok);
      const { t, d } = read();
      let at = 0;
      const links = t.links.map((l) => {
        const path = pathOf(d, at, l.n, l.closed), y = d.subarray(at + l.n * 4, at + l.n * 5);
        at += l.n * 5;
        return { id: l.id, kind: l.kind, a: l.a, b: l.b, at: l.at, path, y, seam: l.seam, clearance: l.clearance };
      });
      return { seed: t.seed, places: t.places, links };
    },
  };
};
