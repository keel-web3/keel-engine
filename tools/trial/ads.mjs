// pickSlot is the module's one numeric kernel. safeHref is the WHATWG URL parser, so it stays the host's.
const rng = (seed) => () => { seed = (seed + 0x6d2b79f5) | 0; let t = Math.imul(seed ^ (seed >>> 15), 1 | seed); t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t; return ((t ^ (t >>> 14)) >>> 0) / 4294967296; };
const slotsOf = (n, r) => Array.from({ length: n }, (_, i) => {
  const a = r() * Math.PI * 2;
  return { id: `s${i}`, kind: "billboard", size: [4 + r() * 12, 2 + r() * 6], pos: [(r() - 0.5) * 300, 4 + r() * 40, (r() - 0.5) * 300], normal: [Math.cos(a), Math.sin(a)] };
});
const toward = (from, to) => { const d = [to[0] - from[0], to[1] - from[1], to[2] - from[2]], l = Math.hypot(...d); return { origin: from, dir: d.map((v) => v / l) }; };
const same = (a, b) => (a === null || b === null ? a === b : a.slot === b.slot && Object.is(a.t, b.t));
const EDGE = [0, -0, 1, -1, 1e-300, 1e300, Infinity, -Infinity, NaN];

export default {
  id: "keel/ads",
  suites: [],
  port: true,
  kernels: [{
    name: "pickSlot",
    workload: "one ray against 64 slots",
    make(js, glue, kp) {
      const r = rng(11), slots = slotsOf(64, r), ray = toward([0, 2, 0], [...slots[7].pos]);
      const f = new Float64Array(64 * 7);
      slots.forEach((s, i) => f.set([...s.normal, ...s.pos, ...s.size], i * 7));
      kp.x.kp_pick_prepare(kp.put?.(f) ?? 0, 64, ...ray.origin, ...ray.dir, 400);
      return {
        runJs: () => { const p = js.pickSlot(slots, ray); return p && [p.slot.id, p.t]; },
        runWasm: () => { const p = glue.pickSlot(slots, ray); return p && [p.slot.id, p.t]; },
        inner: (m) => kp.x.kp_pick_repeat(m),
        check() {
          const g = rng(4242);
          let count = 0;
          for (let i = 0; i < 4000; i += 1) {
            const list = slotsOf(1 + Math.floor(g() * 20), g);
            // Slots with degenerate normals, sizes and places, and rays from anywhere.
            if (i % 3 === 0) for (const s of list) {
              if (g() < 0.2) s.normal = [EDGE[Math.floor(g() * 9)], EDGE[Math.floor(g() * 9)]];
              if (g() < 0.2) s.size = [EDGE[Math.floor(g() * 9)], EDGE[Math.floor(g() * 9)]];
              if (g() < 0.2) s.pos = [EDGE[Math.floor(g() * 9)], s.pos[1], EDGE[Math.floor(g() * 9)]];
            }
            const aim = list[Math.floor(g() * list.length)].pos;
            const q = i % 5 === 4 ? { origin: [g() * 10, g() * 10, g() * 10], dir: [EDGE[Math.floor(g() * 9)], EDGE[Math.floor(g() * 9)], EDGE[Math.floor(g() * 9)]] } : toward([(g() - 0.5) * 300, 2 + g() * 30, (g() - 0.5) * 300], aim);
            const reach = i % 7 === 0 ? [0, -1, 1e-9, Infinity, NaN, 30][i % 6] : undefined;
            const a = js.pickSlot(list, q, reach), b = glue.pickSlot(list, q, reach);
            if (!same(a, b)) throw new Error(`pickSlot differs at ${i}: ${a?.t} ${b?.t}`);
            count += 1;
          }
          if (glue.pickSlot([], ray) !== null) throw new Error("no slots should pick nothing");
          return count;
        },
      };
    },
  }],
};
