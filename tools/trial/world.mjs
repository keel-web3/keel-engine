const LOCKS = "scene/level.biome=desert;id:lake-0/radius=6;tag:animal/speed=~1.5;scene/level.relief=[1,2,3];project/render.palette={\"a\":1,\"b\":[true,null]};runtime/note=~a=b";
function fuzz(js, glue) {
  let n = 0;
  for (const t of [LOCKS, "", null, undefined, " ; ;", "a/b=", "a/b=~", "a/b==", "a/b=1e3", "a/b=-0", "a/b=0.1", "a/b=\"x\"", "a/b=tru", " a / b = 1 ;c/d=2", "a/b/c=1", "x/y=é", "x/y=\"é\\n\"", "x/y=1\n2", "x/y={\"z\":-0.5e-7}"]) {
    const tryIt = (f) => { try { return f(t); } catch (e) { return `${e.name}: ${e.message}`; } };
    const A = tryIt(js.parseLocks), B = tryIt(glue.parseLocks);
    if (JSON.stringify(A) !== JSON.stringify(B) || (A[0] && !Object.is(A[0].value, B[0].value) && typeof A[0].value !== "object")) throw new Error(`parseLocks differs on ${JSON.stringify(t)}: ${JSON.stringify(A)} / ${JSON.stringify(B)}`);
    n += 1;
  }
  for (const s of ["1", 42, "garden", "0x" + "Ab".repeat(32), "0x12", null, undefined, 1.5, "é", ""]) {
    if (js.worldSeed(s) !== glue.worldSeed(s)) throw new Error(`worldSeed differs on ${String(s)}`);
    const a = js.namedStream(js.worldSeed(s), "x", 3), b = glue.namedStream(js.worldSeed(s), "x", 3);
    for (let i = 0; i < 400; i += 1) {
      const p = [a.f(), a.between(2, 9), a.int(-4, 40), a.chance(0.3)], q = [b.f(), b.between(2, 9), b.int(-4, 40), b.chance(0.3)];
      if (JSON.stringify(p) !== JSON.stringify(q)) throw new Error(`namedStream differs at ${i}`);
      n += 1;
    }
    if (a.cursor !== b.cursor) throw new Error("cursors differ");
  }
  return n;
}
export default {
  id: "keel/world",
  suites: ["world-settings"],
  kernels: [
    {
      name: "namedStream.f",
      workload: "one draw from a stream made once",
      make(js, glue, kp) {
        const seed = js.worldSeed("trial"), A = js.namedStream(seed, "x"), B = glue.namedStream(seed, "x");
        const [a, an] = kp.text(seed), [b, bn] = kp.text("x");
        kp.x.kp_stream_prepare(a, an, b, bn); kp.x.kp_free(a); kp.x.kp_free(b);
        return { runJs: () => A.f(), runWasm: () => B.f(), inner: (m) => kp.x.kp_stream_repeat(m), check: () => fuzz(js, glue) };
      },
    },
    {
      name: "worldSeed",
      workload: "one text seed to bytes32",
      make(js, glue, kp) {
        const [at, n] = kp.text("garden-seed"); kp.x.kp_seed_prepare(at, n); kp.x.kp_free(at);
        return { runJs: () => js.worldSeed("garden-seed"), runWasm: () => glue.worldSeed("garden-seed"), inner: (m) => kp.x.kp_seed_repeat(m) };
      },
    },
    {
      name: "parseLocks",
      workload: "six locks of lock text, ~150 characters",
      make(js, glue, kp) {
        const [at, n] = kp.text(LOCKS); kp.x.kp_locks_prepare(at, n); kp.x.kp_free(at);
        return { runJs: () => js.parseLocks(LOCKS), runWasm: () => glue.parseLocks(LOCKS), inner: (m) => kp.x.kp_locks_repeat(m) };
      },
    },
  ],
};
