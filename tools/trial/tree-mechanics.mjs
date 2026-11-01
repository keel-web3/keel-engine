// A tree drawn here, the same on both sides: a trunk, limbs from each joint, twigs from each limb joint. Plain arithmetic over one stream of draws.
function grow(trunk, limbs, twigs) {
  let s = 12345;
  const r = () => { s = (s * 1664525 + 1013904223) >>> 0; return s / 4294967296; };
  const parent = [], order = [], bx = [], by = [], bz = [], ex = [], ey = [], ez = [], rad = [], dead = [];
  const add = (p, o, x, y, z, thick, gone) => {
    const k = parent.length, fx = p >= 0 ? ex[p] : 0, fy = p >= 0 ? ey[p] : 0, fz = p >= 0 ? ez[p] : 0;
    parent.push(p); order.push(o); bx.push(fx); by.push(fy); bz.push(fz); ex.push(fx + x); ey.push(fy + y); ez.push(fz + z); rad.push(thick); dead.push(gone);
    return k;
  };
  let t = -1;
  for (let i = 0; i < trunk; i += 1) {
    t = add(t, 0, (r() - 0.5) * 0.3, 1 + r() * 0.3, (r() - 0.5) * 0.3, 0.3 * (1 - i / (trunk + 2)), 0);
    for (let l = 0; l < limbs && i > 0; l += 1) {
      const ax = (r() - 0.5) * 2.4, az = (r() - 0.5) * 2.4, up = r() * 0.5, gone = r() < 0.15 ? r() : 0;
      let at = t;
      for (let j = 0; j < 3; j += 1) {
        at = add(at, 1, ax * (1 - j * 0.2), up, az * (1 - j * 0.2), 0.05 * (1 - j * 0.25), gone);
        for (let w = 0; w < twigs; w += 1) add(at, 2, (r() - 0.5) * 0.9, r() * 0.4, (r() - 0.5) * 0.9, 0.009 + r() * 0.006, gone);
      }
    }
  }
  const n = parent.length, f = (a) => Float32Array.from(a);
  const grown = Float32Array.from(parent, () => 0.6 + r() * 0.8), rots = Float32Array.from(parent, () => (r() < 0.1 ? r() * 0.6 : 0));
  const leaves = { count: n * 2, node: Int32Array.from({ length: n * 2 }, () => Math.floor(r() * n)), size: Float32Array.from({ length: n * 2 }, () => 0.5 + r()) };
  return { shape: { count: n, parent: Int32Array.from(parent), order: Uint8Array.from(order), leaves }, frame: () => ({ grow: grown, radius: f(rad), dead: f(dead), fall: new Float32Array(n), rot: rots, x: f(ex), y: f(ey), z: f(ez), baseX: f(bx), baseY: f(by), baseZ: f(bz) }) };
}

const { shape, frame } = grow(14, 6, 6);
const forcesAt = (i) => ({ elapsed: i / 60, dt: 1 / 60, wind: 0.5 + 0.3 * Math.sin(i * 0.01), dir: 1.2, snow: 0.2, foliage: 0.8, loads: [{ node: 40, mass: 3 }] });

/** Every method on one scripted scene, breaks included: both forms must say the same to the bit. */
function compare(js, glue) {
  const options = { breaks: { cooldown: 0.2, most: 6 }, gale: 40, wood: { strength: 3e5 } };
  const a = js.createTreeMechanics(shape, options), b = glue.createTreeMechanics(shape, options), pa = frame(), pb = frame();
  let checked = 0;
  const same = (p, q, what) => {
    checked += 1;
    const t = (v) => JSON.stringify(v, (_, x) => (ArrayBuffer.isView(x) ? Array.from(x) : typeof x === "number" && !Number.isFinite(x) ? String(x) : Object.is(x, -0) ? "-0" : x));
    if (t(p) !== t(q)) throw new Error(`tree-mechanics glue differs on ${what}`);
  };
  const ask = (at) => {
    for (let k = -1; k <= shape.count; k += 37) same([a.carry(k), a.limbOf(k), a.frequency(k), a.strain(k)], [b.carry(k), b.limbOf(k), b.frequency(k), b.strain(k)], `${at} node ${k}`);
    same(a.capsules(), b.capsules(), `${at} capsules`);
    same(a.capsules(0.012), b.capsules(0.012), `${at} thin capsules`);
    same(a.woodPath(shape.count - 1), b.woodPath(shape.count - 1), `${at} woodPath`);
    same(a.breaks, b.breaks, `${at} breaks`);
  };
  ask("before");
  for (let i = 0; i < 240; i += 1) {
    const f = { elapsed: i / 60, dt: 1 / 60, wind: 1.4, dir: 0.7, snow: i < 120 ? 0 : 0.6, foliage: i < 120 ? 1 : 0.4, loads: [{ node: 30, mass: 12 }] };
    const oa = a.update(pa, f), ob = b.update(pb, f);
    same(oa, ob, `update ${i}`);
  }
  ask("after wind");
  const f = { elapsed: 5, dt: 1 / 60, wind: 2, dir: 1 };
  same(a.storm(pa, f, { seed: 3 }), b.storm(pb, f, { seed: 3 }), "storm");
  ask("after storm");
  a.heal(); b.heal();
  ask("after heal");
  same(a.update(pa, f), b.update(pb, f), "update after heal");
  return checked;
}

export default {
  id: "keel/tree-mechanics",
  suites: ["tree-mechanics"],
  kernels: [
    {
      name: "update",
      workload: `one step of a tree of ${shape.count} internodes with ${shape.count * 2} leaves, wind, snow and a load, no breaks`,
      make(js, glue, kp) {
        const options = { breaks: false }, pa = frame(), pb = frame(), pi = frame();
        const a = js.createTreeMechanics(shape, options), b = glue.createTreeMechanics(shape, options);
        let ia = 0, ib = 0, ready = false;
        const c = glue.createTreeMechanics(shape, options), held = kp.x.kp_tm_last();
        return {
          runJs: () => a.update(pa, forcesAt(ia++)).x,
          runWasm: () => b.update(pb, forcesAt(ib++)).x,
          check: () => compare(js, glue),
          inner: (m) => {
            if (!ready) { c.update(pi, forcesAt(0)); ready = true; }
            return kp.x.kp_tm_repeat(held, m);
          },
        };
      },
    },
    {
      name: "gustAt",
      workload: "one call",
      make(js, glue, kp) {
        let ready = false;
        return {
          runJs: () => js.gustAt(3.25, 1.5),
          runWasm: () => glue.gustAt(3.25, 1.5),
          inner: (m) => { if (!ready) { kp.x.kp_gust_prepare(3.25, 1.5); ready = true; } return kp.x.kp_gust_repeat(m); },
        };
      },
    },
  ],
};
