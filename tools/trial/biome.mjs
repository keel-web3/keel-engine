const SIDE = 129, CELL = 0.5, FROM = -32;
const land = (f, relief, seed) => {
  const out = new Float64Array(SIDE * SIDE);
  for (let j = 0; j < SIDE; j += 1) for (let i = 0; i < SIDE; i += 1) out[j * SIDE + i] = f(relief, FROM + i * CELL, FROM + j * CELL, seed);
  return out;
};
const pass = (name, kind, amp, scale) => ({
  name,
  workload: `reliefHeight per cell over a ${SIDE} by ${SIDE} land, ${kind}, one call a cell in both forms`,
  make(js, glue, kp) {
    const relief = { kind, amp, scale }, x = kp.x;
    let ready = false;
    return {
      runJs: () => land(js.reliefHeight, relief, 7),
      runWasm: () => land(glue.reliefHeight, relief, 7),
      inner: (m) => {
        if (!ready) { x.kp_relief_prepare(["plain", "hills", "ridges", "dunes", "hummocks", "terraces", "crags"].indexOf(kind), amp, scale, 7, FROM, CELL, SIDE); ready = true; }
        return x.kp_relief_repeat(m);
      },
    };
  },
});
export default {
  id: "keel/biome",
  suites: ["biome"],
  kernels: [
    pass("reliefHeight land hills", "hills", 6, 40),
    pass("reliefHeight land crags", "crags", 14, 60),
    {
      name: "fbm",
      workload: "one 4 octave call",
      make(js, glue, kp) {
        let ready = false;
        return {
          runJs: () => js.fbm(3.25, -1.5, 9, 4),
          runWasm: () => glue.fbm(3.25, -1.5, 9, 4),
          inner: (m) => { if (!ready) { kp.x.kp_fbm_prepare(3.25, -1.5, 9, 4); ready = true; } return kp.x.kp_fbm_repeat(m); },
        };
      },
    },
  ],
};
