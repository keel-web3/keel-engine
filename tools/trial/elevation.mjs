export default {
  id: "keel/elevation",
  suites: ["elevation"],
  kernels: [{
    name: "addHills",
    workload: "256 by 256 grid, 4 octaves",
    make(js, glue, kp) {
      const fresh = () => js.createGrid(0, 0, 2, 256, 256);
      const args = ["trial", { amplitude: 30 }];
      const x = kp.x;
      const [at, n] = kp.text("trial"); const seed = x.kp_seed_int(at, n); x.kp_free(at);
      x.kp_hills_prepare(0, 0, 2, 256, 256, seed, 30, 300, 4);
      return {
        runJs: () => js.addHills(fresh(), ...args).data,
        runWasm: () => glue.addHills(fresh(), ...args).data,
        inner: (m) => x.kp_hills_repeat(m),
      };
    },
  }],
};
