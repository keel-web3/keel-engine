export default {
  id: "keel/lod",
  suites: ["lod"],
  kernels: [{
    name: "boxDistance",
    workload: "one point to one box",
    make(js, glue, kp) {
      const a = [[3, 4, 5], [-5, 0, 95], [5, 40, 105]];
      kp.x.kp_box_prepare(...a.flat());
      return { runJs: () => js.boxDistance(...a), runWasm: () => glue.boxDistance(...a), inner: (m) => kp.x.kp_box_repeat(m) };
    },
  }],
};
