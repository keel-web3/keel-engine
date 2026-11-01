// keel/arena: settlementTree and entrantsDigest over the part. Anything that isn't whole 32-byte leaves or in-range entrants stays in JavaScript, which refuses it in its own words.
const U64 = (1n << 64n) - 1n, U128 = (1n << 128n) - 1n, U256 = (1n << 256n) - 1n;

export const overrides = (kp, js) => {
  const x = kp.x;
  const fits = (e) => typeof e.tokenId === "bigint" && e.tokenId >= 0n && e.tokenId <= U256 && typeof e.stake === "bigint" && e.stake >= 0n && e.stake <= U128
    && e.seed instanceof Uint8Array && e.seed.length === 32 && e.config instanceof Uint8Array && e.config.length === 32;
  const big = (dv, at, v, words) => { for (let i = words - 1; i >= 0; i -= 1) { dv.setBigUint64(at + i * 8, BigInt.asUintN(64, v)); v >>= 64n; } };
  return {
    settlementTree(leaves) {
      const n = leaves.length;
      if (!n || !leaves.every((l) => l instanceof Uint8Array && l.length === 32)) return js.settlementTree(leaves);
      const at = x.kp_alloc(n * 32);
      const heap = kp.heap();
      for (let i = 0; i < n; i += 1) heap.set(leaves[i], at + i * 32);
      x.kp_settlement_tree(at, n);
      x.kp_free(at);
      const flat = kp.out(), kept = leaves.slice();
      const offsets = [];
      let start = 0, w = n;
      while (w > 1) { w = (w + 1) >> 1; offsets.push([start, w]); start += w * 32; }
      const levelAt = (l, i) => (l === 0 ? kept[i] : flat.slice(offsets[l - 1][0] + i * 32, offsets[l - 1][0] + i * 32 + 32));
      const root = n === 1 ? kept[0] : levelAt(offsets.length, 0);
      return {
        root,
        proof(i) {
          if (!Number.isInteger(i) || i < 0 || i >= n) throw new RangeError("no such leaf");
          const out = [];
          for (let l = 0; l < offsets.length; l += 1) {
            const sib = i ^ 1, width = l === 0 ? n : offsets[l - 1][1];
            if (sib < width) out.push(levelAt(l, sib));
            i >>= 1;
          }
          return out;
        },
      };
    },
    entrantsDigest(matchId, entrants) {
      if (typeof matchId !== "bigint" || matchId < 0n || matchId > U64 || !entrants.every(fits)) return js.entrantsDigest(matchId, entrants);
      const n = entrants.length, m = x.kp_alloc(8 + n * 112);
      const bytes = new Uint8Array(x.memory.buffer, m, 8 + n * 112), dv = new DataView(x.memory.buffer, m, 8 + n * 112);
      dv.setBigUint64(0, matchId);
      for (let i = 0; i < n; i += 1) {
        const e = entrants[i], at = 8 + i * 112;
        big(dv, at, e.tokenId, 4);
        bytes.set(e.seed, at + 32);
        big(dv, at + 64, e.stake, 2);
        bytes.set(e.config, at + 80);
      }
      x.kp_entrants_digest(m, m + 8, n);
      x.kp_free(m);
      return kp.out();
    },
  };
};
