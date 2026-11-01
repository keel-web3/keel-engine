import { pinned } from "./tree-growth.mjs";

const here = new URL("../..", import.meta.url).pathname;
const CYCLE = 90;
export default {
  id: "keel-modules/tree-render",
  suites: ["tree-render"],
  load: (root) => pinned(root, "tree-render"),
  kernels: [
    {
      name: "crownShade",
      workload: "every leaf slot of a 3000 internode oak, grown by the JavaScript tree-growth",
      async make(js, glue, kp) {
        const growth = await pinned(here, "tree-growth"), model = growth.growTree({ species: "oak", seed: 42, maxNodes: 3000 }), frame = growth.treeFrame(model, CYCLE);
        let ready = false;
        return {
          runJs: () => js.crownShade(frame, model.leaves),
          runWasm: () => glue.crownShade(frame, model.leaves),
          inner: (m) => { if (!ready) { glue.crownShade(frame, model.leaves); ready = true; } return kp.x.kp_crown_repeat(m); },
        };
      },
    },
    {
      name: "writeSegment",
      workload: "one wood instance",
      make(js, glue, kp) {
        const oj = new Float32Array(64).fill(7), ow = new Float32Array(64).fill(7), a = [0.1, 1, 0.2], b = [0.4, 1.8, -0.1];
        let ready = false;
        return {
          runJs: () => { js.writeSegment(oj, 2, a, b, 0.08); return oj; },
          runWasm: () => { glue.writeSegment(ow, 2, a, b, 0.08); return ow; },
          inner: (m) => { if (!ready) { kp.x.kp_segment_prepare(...a, ...b, 0.08); ready = true; } return kp.x.kp_segment_repeat(m); },
        };
      },
    },
    {
      name: "sway",
      workload: "one joint's wind offset",
      make(js, glue, kp) {
        const args = [1.2, 3.4, -0.7, 5.5, 0.6, 9, 0.4], oj = { x: 0, z: 0 }, ow = { x: 0, z: 0 };
        let ready = false;
        return {
          runJs: () => js.sway(oj, ...args),
          runWasm: () => glue.sway(ow, ...args),
          inner: (m) => { if (!ready) { kp.x.kp_sway_prepare(...args); ready = true; } return kp.x.kp_sway_repeat(m); },
        };
      },
    },
  ],
};
