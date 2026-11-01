const flat = (c) => ({ ...c, lattice: [...c.lattice] });
const plain = (v) => JSON.stringify(v, (_, x) => (ArrayBuffer.isView(x) ? { $: x.constructor.name, a: Array.from(x) } : Object.is(x, -0) ? "-0" : x));
function fuzz(js, glue) {
  let n = 0;
  const cases = [["neon"], ["harbour", 2400], ["w", 1800, { world: "earth", x: 2, z: -1 }], ["b", 1500, null, [{ kind: "stadium", name: "Bowl", halfL: 80, halfD: 60 }, { kind: "airport", name: "Field", halfL: 120, halfD: 90, districts: ["suburb", "industrial"], road: "arterial" }]], ["o", 1600, null, [], { bridges: 2 }], ["e", 1500, null, [], { edges: [{ trait: "ocean", bearing: 1.2 }], links: [{ bearing: 2.5, bridge: false }, { bearing: 4, bridge: true }] }]];
  for (const a of cases) {
    if (plain(flat(js.generateCity(...a))) !== plain(flat(glue.generateCity(...a)))) throw new Error(`generateCity differs: ${a[0]}`);
    n += 1;
  }
  for (const [s, o] of [["neon", {}], ["w2", { places: 2 }], ["w9", { places: 9 }], ["w5", { places: 5 }]]) {
    if (plain(js.generateCityWorld(s, o)) !== plain(glue.generateCityWorld(s, o))) throw new Error(`generateCityWorld differs: ${s}`);
    n += 1;
  }
  let u = 5;
  const r = () => { u = (Math.imul(u, 1664525) + 1013904223) >>> 0; return u / 4294967296; };
  for (const seed of ["neon", "harbour", "dune", "rain"]) {
    const site = js.citySite(seed, 1500);
    for (let i = 0; i < 2000; i += 1) {
      const x = (r() - 0.5) * 3000, z = (r() - 0.5) * 3000;
      if (plain(js.groundAt(site, x, z)) !== plain(glue.groundAt(site, x, z))) throw new Error(`groundAt differs: ${seed} ${x} ${z}`);
      n += 1;
    }
  }
  return n;
}
export default {
  id: "keel/city",
  suites: ["city"],
  kernels: [
    {
      name: "groundAt",
      workload: "one point past the edge of a site that stays the same",
      make(js, glue, kp) {
        const site = js.citySite("neon", 1500), a = [900, 700];
        glue.groundAt(site, ...a);
        return { runJs: () => js.groundAt(site, ...a), runWasm: () => glue.groundAt(site, ...a), inner: (m) => kp.x.kp_ground_repeat(m, ...a) };
      },
    },
    {
      name: "generateCity",
      workload: "the 1500 m city of 'neon', whole: roads, blocks, lots, districts",
      make(js, glue, kp) {
        const [a, n] = kp.text("neon"); kp.x.kp_city_prepare(a, n, 1500); kp.x.kp_free(a);
        return { runJs: () => flat(js.generateCity("neon")), runWasm: () => flat(glue.generateCity("neon")), inner: (m) => kp.x.kp_city_repeat(m), check: () => fuzz(js, glue) };
      },
    },
    {
      name: "generateCityWorld",
      workload: "the world of 'neon': its places and every link's road and deck",
      make(js, glue, kp) {
        const [a, n] = kp.text("neon"); kp.x.kp_world_prepare(a, n, -1); kp.x.kp_free(a);
        return { runJs: () => js.generateCityWorld("neon"), runWasm: () => glue.generateCityWorld("neon"), inner: (m) => kp.x.kp_world_repeat(m) };
      },
    },
  ],
};
