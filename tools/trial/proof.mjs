// keccak256 at the size a seed grind hashes and at a larger message. check() walks lengths across the rate edges and seeded contents.
const rng = (seed) => () => { seed = (Math.imul(seed, 1664525) + 1013904223) >>> 0; return seed >>> 24; };
const filled = (n, seed = 7) => { const r = rng(seed), b = new Uint8Array(n); for (let i = 0; i < n; i += 1) b[i] = r(); return b; };
const hex = (b) => Buffer.from(b).toString("hex");
const kernel = (name, size) => ({
  name,
  workload: `one ${size} byte message`,
  make(js, glue, kp) {
    const data = filled(size);
    let ready = false;
    return {
      runJs: () => js.keccak256(data),
      runWasm: () => glue.keccak256(data),
      inner(m) {
        if (!ready) { const at = kp.put(data); kp.x.kp_keccak_prepare(at, data.length); kp.x.kp_free(at); ready = true; }
        return kp.x.kp_keccak_repeat(m);
      },
      check() {
        let n = 0;
        const one = (b) => {
          const a = js.keccak256(b), c = glue.keccak256(b);
          if (!(c instanceof Uint8Array) || hex(a) !== hex(c)) throw new Error(`keccak256 differs at length ${b.length}`);
          n += 1;
        };
        one(new Uint8Array(0));
        for (let len = 0; len <= 420; len += 1) { one(filled(len, len + 1)); one(new Uint8Array(len)); one(new Uint8Array(len).fill(255)); }
        for (const len of [135, 136, 137, 271, 272, 273, 4096, 65536]) one(filled(len, len));
        const sub = filled(300).subarray(17, 150);
        one(sub);
        const list = [1, 2, 3];
        if (hex(js.keccak256(list)) !== hex(glue.keccak256(list))) throw new Error("a plain array differs");
        return n + 1;
      },
    };
  },
});

export default { id: "keel/proof", suites: [], port: true, kernels: [kernel("keccak256 seed", 84), kernel("keccak256 4k", 4096)] };
