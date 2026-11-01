const stream = (seed) => { let s = seed; return { f() { s = (s * 1664525 + 1013904223) >>> 0; return s / 4294967296; } }; };
const frame = (ps, S) => { ps.emit("dust", [0, 1, 0], { count: 12, S, vel: [0.5, 0, -0.25] }); ps.emit("spark", [2, 0, 1], { count: 8, S, spread: 1.5, ramp: "water" }); ps.step(1 / 60); return ps.list(); };

/** Save, load, bytes, a project's own recipe and a full pool: both forms must say the same. */
function compare(js, glue) {
  const a = js.createParticles(900), b = glue.createParticles(900), sa = stream(5), sb = stream(5);
  let checked = 0;
  const same = (p, q, what) => { checked += 1; if (JSON.stringify(p) !== JSON.stringify(q)) throw new Error(`particles glue differs on ${what}`); };
  const own = { life: [1, 2], speed: [0, 1], up: [0, 1], gravity: 1, drag: 1, size: [1, 1], light: [1, 1], fade: 0.2, ramp: "stone" };
  a.recipes.own = own; b.recipes.own = own;
  for (let i = 0; i < 400; i += 1) {
    same(frame(a, sa), frame(b, sb), `frame ${i}`);
    a.emit("own", [i, 0, 0], { count: 3.5, S: sa }); b.emit("own", [i, 0, 0], { count: 3.5, S: sb });
    same(a.count, b.count, "count");
  }
  same(a.save(), b.save(), "save");
  same(Array.from(a.saveBytes()), Array.from(b.saveBytes()), "saveBytes");
  const kept = a.save();
  a.clear(); b.clear();
  same(a.list(), b.list(), "cleared");
  a.load(kept); b.load(kept);
  a.step(0.1); b.step(0.1);
  same(a.list(2), b.list(2), "after load");
  a.max = 10; b.max = 10;
  a.clear(); b.clear();
  a.emit("mote", [0, 0, 0], { count: 50, S: sa }); b.emit("mote", [0, 0, 0], { count: 50, S: sb });
  same(a.save(), b.save(), "capped");
  return checked;
}

export default {
  id: "keel/particles",
  suites: ["specimen-matter"],
  kernels: [
    {
      name: "createParticles frame",
      workload: "emit 20, step and list a pool holding about 900 live particles, the draws from one seeded stream",
      make(js, glue, kp) {
        const a = js.createParticles(2000), b = glue.createParticles(2000), sa = stream(5), sb = stream(5), sc = stream(5);
        const c = glue.createParticles(2000), held = kp.x.kp_pool_last();
        for (let i = 0; i < 60; i += 1) { frame(a, sa); frame(b, sb); frame(c, sc); }
        return {
          runJs: () => frame(a, sa),
          runWasm: () => frame(b, sb),
          check: () => compare(js, glue),
          // (Numbered as the recipes went across: dust 0, stone 1, spark 2, splash 3, water 4.)
          inner: (m) => kp.x.kp_pool_repeat(held, m, 0, 2, 4, 1 / 60),
        };
      },
    },
    {
      name: "motionAt",
      workload: "one closed form sample with drag and turn",
      make(js, glue, kp) {
        const args = [[1, 2, 3], [0.5, 2, -1], [0, -3, 0], 0.8, 1.3, 0, 1.25, 4];
        const oj = new Float64Array(6), ow = new Float64Array(6);
        let ready = false;
        return {
          runJs: () => { js.motionAt(...args, oj); return oj; },
          runWasm: () => { glue.motionAt(...args, ow); return ow; },
          inner: (m) => { if (!ready) { kp.x.kp_motion_prepare(...args.flat()); ready = true; } return kp.x.kp_motion_repeat(m); },
        };
      },
    },
  ],
};
