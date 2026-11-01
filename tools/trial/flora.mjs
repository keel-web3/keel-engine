const SPEC = { bounds: [0, 0, 48, 48] };
const bodiesAt = (i) => [{ x: 12 + (i % 240) * 0.1, z: 24, radius: 3, strength: 1, vx: 6, vz: 0 }];
const geometry = (g) => ({ position: g.getAttribute("position").array, normal: g.getAttribute("normal").array, part: g.getAttribute("aPart").array, shade: g.getAttribute("aShade").array, own: g.getAttribute("aOwn").array, index: g.getIndex().array, sphere: [g.boundingSphere.center.x, g.boundingSphere.center.y, g.boundingSphere.center.z, g.boundingSphere.radius] });

/** Every catalogue plant at two details, and the springs through impacts, sleep and a body moved in place. */
function compare(js, glue) {
  let checked = 0;
  const same = (p, q, what) => {
    checked += 1;
    const t = (v) => JSON.stringify(v, (_, x) => (ArrayBuffer.isView(x) ? Array.from(x) : x));
    if (t(p) !== t(q)) throw new Error(`flora glue differs on ${what}`);
  };
  for (const kind of js.PLANT_KINDS) for (const detail of [1, 0.3]) same(geometry(js.plantGeometry(kind, { seed: 3, detail })), geometry(glue.plantGeometry(kind, { seed: 3, detail })), `${kind} at ${detail}`);
  const a = js.createFloraMotion({ ...SPEC, cells: 32 }), b = glue.createFloraMotion({ ...SPEC, cells: 32 });
  const list = [{ x: 8, z: 8, radius: 4 }], moving = { x: 20, z: 20, radius: 3, vx: 1 }, walkers = [moving];
  const pair = (f) => { f(a); f(b); };
  const tex = (m) => [m.uniforms.uFloraMotion.value.image.data, m.uniforms.uFloraMotion.value.version];
  pair((m) => m.impact({ x: 24, z: 24, radius: 8, strength: 0.8 }));
  for (let i = 0; i < 300; i += 1) {
    if (i === 40) pair((m) => m.setBodies(list));
    if (i === 90) pair((m) => m.setBodies(walkers));
    if (i > 90) moving.x += 0.05;
    if (i === 180) pair((m) => m.setBodies([]));
    if (i === 200) pair((m) => m.impact({ x: 5, z: 40, radius: 5, direction: 1.2 }));
    pair((m) => m.step(i % 7 === 0 ? 1 / 30 : 1 / 60));
    same(tex(a), tex(b), `field ${i}`);
    same(a.at(i * 0.15, 24), b.at(i * 0.15, 24), `at ${i}`);
  }
  for (let i = 0; i < 3000; i += 1) pair((m) => m.step(1 / 60));
  same(tex(a), tex(b), "asleep");
  same(a.at(-1, 2), b.at(-1, 2), "outside");
  return checked;
}

export default {
  id: "keel/flora",
  suites: ["flora"],
  kernels: [
    {
      name: "plantGeometry",
      workload: "the mangrove catalogue plant at detail 1",
      make(js, glue, kp) {
        const kind = "mangrove";
        let ready = false;
        return {
          runJs: () => geometry(js.plantGeometry(kind, { seed: 3 })),
          runWasm: () => geometry(glue.plantGeometry(kind, { seed: 3 })),
          check: () => compare(js, glue),
          inner: (m) => { if (!ready) { const [at, n] = kp.text(kind); kp.x.kp_plant_prepare(at, n, 3, 1); kp.x.kp_free(at); ready = true; } return kp.x.kp_plant_repeat(m); },
        };
      },
    },
    {
      name: "motion frame",
      workload: "setBodies and step(1/60) of the 96 by 96 spring field, the bytes in the real texture",
      make(js, glue, kp) {
        const a = js.createFloraMotion(SPEC), b = glue.createFloraMotion(SPEC), c = glue.createFloraMotion(SPEC), held = kp.x.kp_motion_last();
        let i = 0, k = 0;
        const data = (m) => m.uniforms.uFloraMotion.value.image.data;
        return {
          runJs: () => { a.setBodies(bodiesAt(i)); i += 1; a.step(1 / 60); return data(a); },
          runWasm: () => { b.setBodies(bodiesAt(k)); k += 1; b.step(1 / 60); return data(b); },
          inner: (m) => { void c; return kp.x.kp_motion_repeat(held, m); },
        };
      },
    },
    {
      name: "motion.at",
      workload: "one bend read, the small per-plant per-frame call",
      make(js, glue, kp) {
        const a = js.createFloraMotion(SPEC), b = glue.createFloraMotion(SPEC), held = kp.x.kp_motion_last();
        for (const m of [a, b]) { m.impact({ x: 10, z: 24, radius: 6 }); for (let i = 0; i < 20; i += 1) m.step(1 / 60); }
        return { runJs: () => a.at(10.5, 24), runWasm: () => b.at(10.5, 24), inner: (m) => kp.x.kp_motion_at_repeat(held, m) };
      },
    },
  ],
};
