const SIGNS = ["speed", "stop", "yield", "no-entry", "one-way", "crossing", "bend", "parking", "no-parking", "merge", "chevron"];
const CLASSES = ["highway", "arterial", "street", "alley", "ramp", "freeway"];
const LOT = { obb: { x: 10, z: -4, hw: 22, hd: 18, yaw: 0.3 }, height: [14, 60], use: "tower", frontage: 0, block: 0, key: "0:0:0", district: 0, left: null, right: null, fronts: [{ edge: 0, face: 3, cls: "street" }, { edge: 1, face: 1, cls: "arterial" }] };
function fuzz(js, glue) {
  let u = 3, n = 0;
  const r = () => { u = (Math.imul(u, 1664525) + 1013904223) >>> 0; return u / 4294967296; };
  for (let i = 0; i < 2200; i += 1) {
    const a = r(), b = r(), c = r(), kind = SIGNS[i % SIGNS.length], args = [kind, 30 + Math.floor(a * 9) * 10, a * 100, b * 4, c * 100, c * 6, i % 3 ? { variant: Math.floor(b * 30) - 3, direction: a < 0.5 ? 1 : -1 } : {}];
    const A = js.trafficSignSolids(...args), B = glue.trafficSignSolids(...args);
    if (JSON.stringify(A) !== JSON.stringify(B)) throw new Error(`trafficSignSolids differs at ${i}: ${JSON.stringify(args)}`);
    const fronts = Array.from({ length: i % 5 }, (_, k) => ({ edge: k, face: Math.floor(r() * 4), cls: CLASSES[Math.floor(r() * 6)] }));
    const lot = { ...LOT, obb: { ...LOT.obb, hw: 5 + a * 30, yaw: c * 6 }, fronts };
    if (JSON.stringify(js.frameOf(lot)) !== JSON.stringify(glue.frameOf(lot))) throw new Error(`frameOf differs at ${i}`);
    n += 1;
  }
  return n;
}
export default {
  id: "keel/architecture",
  suites: ["architecture"],
  kernels: [
    {
      name: "frameOf",
      workload: "one lot with two fronts",
      make(js, glue, kp) {
        glue.frameOf(LOT);
        return { runJs: () => js.frameOf(LOT), runWasm: () => glue.frameOf(LOT), inner: (m) => kp.x.kp_frame_repeat(m) };
      },
    },
    {
      name: "trafficSignSolids",
      workload: "one 'speed' sign, its pole, plate and digits",
      make(js, glue, kp) {
        const a = ["speed", 50, 12, 0, 8, 1.2];
        return { runJs: () => js.trafficSignSolids(...a), runWasm: () => glue.trafficSignSolids(...a), inner: (m) => kp.x.kp_sign_repeat(m, 0, 50, 12, 0, 8, 1.2), check: () => fuzz(js, glue) };
      },
    },
  ],
};
