import { vnoise2 as noise } from "../../packages/core/src/index.ts";

/** A 256 by 256 map with hills, types, ramps and a few blocked tiles, as a real-time game's. */
function map(js) {
  const t = js.createTerrain({ width: 256, depth: 256, chunk: 32, id: "trial" });
  for (let j = 0; j < t.depth; j += 1) for (let i = 0; i < t.width; i += 1) {
    t.setHeight(i, j, Math.floor(noise(i * 0.13, j * 0.13, 4) * 7));
    t.setType(i, j, Math.floor(noise(i * 0.09 + 9, j * 0.09, 5) * 20));
  }
  for (const r of js.rampSites(t)) if ((r.i * 7 + r.j * 13) % 3 === 0) js.layRamp(t, r.i, r.j, r.dir, 1 + (r.i & 1) * 2);
  for (let k = 0; k < t.height.length; k += 97) t.setFlag(k % t.width, Math.floor(k / t.width), js.FLAG.BLOCKED);
  return t;
}
const firstOpen = (g, k) => { while (g.cost[k] === 0) k += 1; return k; };
const flat = (f) => [f.width, f.depth, f.dist, f.dir, f.goals, f.reached];

export default {
  id: "keel/terrain",
  suites: ["terrain"],
  kernels: [{
    name: "flowField",
    workload: "256 by 256 map, one goal",
    make(js, glue, kp) {
      const g = js.buildPathGrid(map(js)), goals = [firstOpen(g, 128 * 256 + 128)], at = kp.put(new Int32Array(goals));
      glue.flowField(g, goals);
      kp.x.kp_flow_prepare(at, 1);
      kp.x.kp_free(at);
      return { runJs: () => flat(js.flowField(g, goals)), runWasm: () => flat(glue.flowField(g, goals)), inner: (m) => kp.x.kp_flow_repeat(m) };
    },
  }, {
    name: "autoTile",
    workload: "256 by 256 map, the default rules",
    make(js, glue, kp) {
      const t = map(js), flatten = (a) => [...a.masks, ...a.applies, a.overlay, a.variant];
      glue.autoTile(t);
      return {
        runJs: () => flatten(js.autoTile(t)),
        runWasm: () => flatten(glue.autoTile(t)),
        inner: (m) => kp.x.kp_auto_repeat(m),
        check() {
          const a = js.autoTile(t, { seed: 3, rect: [10, 20, 90, 70] }), b = glue.autoTile(t, { seed: 3, rect: [10, 20, 90, 70] });
          const same = (p, q) => p.length === q.length && p.every((v, i) => v === q[i]);
          if (!a.masks.every((m, r) => same(m, b.masks[r])) || !a.rules.every((r) => JSON.stringify(a.at(40, 40, r.name)) === JSON.stringify(b.at(40, 40, r.name)))) throw new Error("autoTile rect differs");
          return a.rules.length;
        },
      };
    },
  }, {
    name: "steer",
    workload: "one unit's heading on the 256 by 256 field",
    make(js, glue, kp) {
      const g = js.buildPathGrid(map(js)), goals = [firstOpen(g, 128 * 256 + 128)], fJs = js.flowField(g, goals), fWasm = glue.flowField(g, goals), px = 123.4, pz = 98.7;
      kp.x.kp_steer_prepare(px, pz, 2);
      return { runJs: () => js.steer(fJs, px, pz, 2), runWasm: () => glue.steer(fWasm, px, pz, 2), inner: (m) => kp.x.kp_steer_repeat(m) };
    },
  }],
};
