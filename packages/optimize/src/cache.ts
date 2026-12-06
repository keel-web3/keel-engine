// Per-scene results (a covered-layer mask per outfit, a merge plan per car) kept by a key the generator gives:
// seed, outfit, pose set. Recomputed when the key changes; LRU-bounded. Live only, nothing is written to disk.
export function createSceneCache<T>(limit = 32) {
  const m = new Map<string, T>();
  let hits = 0, misses = 0;
  return {
    get(key: string, build: () => T): T {
      const v = m.get(key);
      if (v !== undefined) { hits++; m.delete(key); m.set(key, v); return v; }
      misses++;
      const b = build();
      m.set(key, b);
      if (m.size > limit) m.delete(m.keys().next().value as string);
      return b;
    },
    clear() { m.clear(); },
    get stats() { return { size: m.size, hits, misses }; },
  };
}
