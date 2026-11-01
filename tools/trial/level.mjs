const OPTS = { seed: "trial", width: 128, depth: 128, players: 2 };
const docOf = (r) => ({ doc: r.level.toDocument(), warnings: r.report.warnings, stages: Object.keys(r.report.ms), things: [...r.level.things.keys()], name: r.level.name, id: r.level.id });
function fuzz(js, glue) {
  let n = 0;
  const same = (a, b, what) => { if (JSON.stringify(a) !== JSON.stringify(b)) throw new Error(`${what} differs`); n += 1; };
  const cases = [{ seed: "a", width: 64, depth: 64 }, { seed: "b", width: 96, depth: 64, players: 2, tileSize: 3, stepHeight: 0.5 }, { seed: "c", width: 96, depth: 96, players: 4, chunk: 16 }, { seed: "d", width: 64, depth: 96, players: 1, id: "x", name: "named", attempt: 2 }, { seed: "e", width: 80, depth: 80, settings: "scene/level.biome=desert" }, { seed: "f", width: 80, depth: 80, players: 3, teamSize: 1 }];
  for (const o of cases) {
    const a = docOf(js.generateLevel(o)), b = docOf(glue.generateLevel(o));
    same(a, b, `generateLevel ${o.seed}`);
    for (const header of ["id", "self", "none"]) {
      const p = js.encodeLevel(a.doc, { header }), q = glue.encodeLevel(a.doc, { header });
      if (Buffer.compare(p, q)) throw new Error(`encodeLevel ${o.seed} ${header} differs`);
      n += 1;
    }
  }
  let u = 9;
  const r = () => { u = (Math.imul(u, 1664525) + 1013904223) >>> 0; return u / 4294967296; };
  for (let i = 0; i < 5000; i += 1) {
    const sym = js.SYMMETRIES[i % js.SYMMETRIES.length], a = [r() * 64, r() * 64, 32, 32, sym, 2 + (i % 5)];
    same(js.canonical(...a), glue.canonical(...a), `canonical ${a}`);
  }
  return n;
}
export default {
  id: "keel/level",
  suites: ["level"],
  kernels: [
    {
      name: "canonical",
      workload: "one point under wedges of 5",
      make(js, glue, kp) {
        const a = [10, 3, 32, 32, "wedges", 5], s = js.SYMMETRIES.indexOf("wedges");
        return { runJs: () => js.canonical(...a), runWasm: () => glue.canonical(...a), inner: (m) => kp.x.kp_canonical_repeat(m, 10, 3, 32, 32, s, 5) };
      },
    },
    {
      name: "generateLevel",
      workload: "one 128 by 128 two-player level; both sides then take toDocument",
      make(js, glue, kp) {
        const [a, n] = kp.text(OPTS.seed);
        kp.x.kp_generate_prepare(a, n, OPTS.width, OPTS.depth, 2, 1, 2, 1, 32, 0, 0, 0, 0, 0, 0, 0, 0);
        kp.x.kp_free(a);
        return { runJs: () => docOf(js.generateLevel(OPTS)), runWasm: () => docOf(glue.generateLevel(OPTS)), inner: (m) => kp.x.kp_generate_repeat(m), check: () => fuzz(js, glue) };
      },
    },
    {
      name: "encodeLevel",
      workload: "one 128 by 128 level's document, packed",
      make(js, glue, kp) {
        const doc = js.generateLevel(OPTS).level.toDocument();
        const [a, n] = kp.text(JSON.stringify(doc)); kp.x.kp_encode_prepare(a, n, 0); kp.x.kp_free(a);
        return { runJs: () => js.encodeLevel(doc), runWasm: () => glue.encodeLevel(doc), inner: (m) => kp.x.kp_encode_repeat(m) };
      },
    },
  ],
};
