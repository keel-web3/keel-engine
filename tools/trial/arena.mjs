// A 10,000 entrant field, the size arena's own comments name, through both kernels. check() compares roots, every sampled proof and every refusal.
const rng = (seed) => () => { seed = (Math.imul(seed, 1664525) + 1013904223) >>> 0; return seed >>> 16 & 255; };
const bytes = (r, n) => Uint8Array.from({ length: n }, r);
const hex = (b) => Buffer.from(b).toString("hex");
const outcome = (f) => { try { return f(); } catch (e) { return `threw ${e.constructor.name}: ${e.message}`; } };
const bigOf = (r, n) => BigInt(`0x${hex(bytes(r, n))}`);
const entrant = (r) => ({ tokenId: bigOf(r, 32), seed: bytes(r, 32), stake: bigOf(r, 16), config: bytes(r, 32) });

export default {
  id: "keel/arena",
  suites: [],
  port: true,
  kernels: [{
    name: "settlementTree",
    workload: "10,000 leaves",
    make(js, glue, kp) {
      const r = rng(1), leaves = Array.from({ length: 10000 }, () => bytes(r, 32));
      let ready = false;
      return {
        runJs: () => js.settlementTree(leaves).root,
        runWasm: () => glue.settlementTree(leaves).root,
        inner(m) {
          if (!ready) {
            const at = kp.x.kp_alloc(320000), heap = kp.heap();
            leaves.forEach((l, i) => heap.set(l, at + i * 32));
            kp.x.kp_tree_prepare(at, 10000);
            kp.x.kp_free(at);
            ready = true;
          }
          return kp.x.kp_tree_repeat(m);
        },
        check() {
          const q = rng(7);
          let n = 0;
          const sizes = [1, 2, 3, 4, 5, 6, 7, 8, 9, 15, 16, 17, 31, 32, 33, 64, 65, 100, 127, 128, 129];
          for (let i = 0; i < 230; i += 1) {
            const size = sizes[i % sizes.length] + (i > 60 ? (i % 50) : 0), list = Array.from({ length: size }, () => bytes(q, 32));
            const a = js.settlementTree(list), b = glue.settlementTree(list);
            if (hex(a.root) !== hex(b.root)) throw new Error(`root differs at ${size}`);
            for (let k = 0; k < size; k += 1) {
              const p = a.proof(k), o = b.proof(k);
              if (p.length !== o.length || p.some((x, j) => hex(x) !== hex(o[j]))) throw new Error(`proof ${k} of ${size} differs`);
              if (!js.verifySettlement(b.root, size, k, list[k], o)) throw new Error(`proof ${k} of ${size} does not verify`);
            }
            for (const bad of [-1, size, 0.5, NaN]) if (outcome(() => a.proof(bad).length) !== outcome(() => b.proof(bad).length)) throw new Error("a refused proof differs");
            n += 1;
          }
          for (const list of [[], [new Uint8Array(5)], [new Uint8Array(32), new Uint8Array(31)], [new Uint8Array(32), new Uint8Array(32), new Uint8Array(33)]]) {
            const see = (t) => outcome(() => hex(t.settlementTree(list).root));
            if (see(js) !== see(glue)) throw new Error(`a refused tree differs: ${see(js)} / ${see(glue)}`);
            n += 1;
          }
          return n;
        },
      };
    },
  }, {
    name: "entrantsDigest",
    workload: "10,000 entrants",
    make(js, glue, kp) {
      const r = rng(2), list = Array.from({ length: 10000 }, () => entrant(r));
      let ready = false;
      return {
        runJs: () => js.entrantsDigest(77n, list),
        runWasm: () => glue.entrantsDigest(77n, list),
        inner(m) {
          if (!ready) {
            const records = js.encodeEntrants(list), at = kp.x.kp_alloc(8 + records.length), heap = kp.heap();
            heap.set(new Uint8Array(new BigUint64Array([0x4d00000000000000n]).buffer), at);
            heap.set(records, at + 8);
            kp.x.kp_entrants_prepare(at, at + 8, 10000);
            kp.x.kp_free(at);
            ready = true;
          }
          return kp.x.kp_entrants_repeat(m);
        },
        check() {
          const q = rng(9);
          let n = 0;
          const max256 = (1n << 256n) - 1n, max128 = (1n << 128n) - 1n, max64 = (1n << 64n) - 1n;
          for (let i = 0; i < 220; i += 1) {
            const list = Array.from({ length: i % 13 === 0 ? 0 : (i % 40) + 1 }, () => entrant(q));
            if (list.length) list[0] = { ...list[0], tokenId: i % 3 === 0 ? 0n : max256, stake: i % 5 === 0 ? 0n : max128 };
            const id = i % 4 === 0 ? 0n : i % 4 === 1 ? max64 : bigOf(q, 8);
            if (hex(js.entrantsDigest(id, list)) !== hex(glue.entrantsDigest(id, list))) throw new Error(`digest differs at ${i}`);
            n += 1;
          }
          const good = entrant(q);
          const cases = [[-1n, [good]], [max64 + 1n, [good]], [5, [good]], [1.5, [good]], [1n, [{ ...good, tokenId: -1n }]], [1n, [{ ...good, tokenId: max256 + 1n }]], [1n, [{ ...good, stake: max128 + 1n }]], [1n, [{ ...good, seed: new Uint8Array(31) }]], [1n, [{ ...good, config: new Uint8Array(33) }]]];
          for (const [id, list] of cases) {
            const see = (t) => outcome(() => hex(t.entrantsDigest(id, list)));
            if (see(js) !== see(glue)) throw new Error(`a refused digest differs: ${see(js)} / ${see(glue)}`);
            n += 1;
          }
          return n;
        },
      };
    },
  }],
};
