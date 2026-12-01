// Shared, dependency-tracked recipe/object cache with automatic invalidation on source/file updates.
//
// Keeps built objects (geometries, fitted layers, hair snapshots, compiled recipes) in memory so
// multiple views and systems share the same built data without rebuilding or duplicating it.
// Each entry may declare the source identifiers (file paths, recipe ids, asset digests) it depends
// on; calling `setSourceVersion(sourceId, version)` invalidates only the affected entries so edited
// recipes reload automatically while untouched objects remain warm.

export interface BackingStore<T = unknown> {
  get(key: string): T | undefined | Promise<T | undefined>;
  set(key: string, value: T): void | Promise<void>;
  delete?(key: string): void | Promise<void>;
}

export interface ObjectCacheStats {
  hits: number;
  misses: number;
  invalidations: number;
  savedMs: number;
  readonly entries: number;
}

export interface ObjectCacheOptions<T> {
  /** Optional persistent backing store (IndexedDB, filesystem, etc.). */
  readonly store?: BackingStore<{ readonly value: T; readonly deps: Readonly<Record<string, string>>; readonly buildMs: number }>;
  /** Maximum in-memory entries before LRU eviction (0 = unlimited). */
  readonly maxEntries?: number;
}

export interface ObjectCache<T = unknown> {
  /** Synchronous lookup (hits in-memory shared object; bumps LRU). */
  get<V extends T = T>(key: string): V | undefined;
  /** Store an entry with its source dependencies and measured build cost. */
  set<V extends T = T>(key: string, value: V, deps?: readonly string[], buildMs?: number): V;
  /** Get or build synchronously; shares the exact reference across callers until invalidated. */
  getOrBuild<V extends T = T>(key: string, build: () => V, deps?: readonly string[]): V;
  /** Get or build asynchronously (checks backing store before running `build`). */
  getOrBuildAsync<V extends T = T>(key: string, build: () => V | Promise<V>, deps?: readonly string[]): Promise<V>;
  /**
   * Update a source's version/mtime/sha256. If it differs from the previous version, every cached
   * entry depending on `sourceId` is immediately invalidated and its key returned.
   */
  setSourceVersion(sourceId: string, version: string): readonly string[];
  /** Read the current recorded version of a source (or "0" if untracked). */
  sourceVersion(sourceId: string): string;
  /** Invalidate a single key or all entries. */
  invalidate(key?: string): void;
  readonly stats: ObjectCacheStats;
}

interface Entry<T> {
  value: T;
  deps: Record<string, string>;
  buildMs: number;
}

export function createObjectCache<T = unknown>(options: ObjectCacheOptions<T> = {}): ObjectCache<T> {
  const maxEntries = options.maxEntries ?? 0;
  const store = options.store;
  const entries = new Map<string, Entry<T>>();
  const sources = new Map<string, string>();
  const reverseDeps = new Map<string, Set<string>>();
  const inflight = new Map<string, Promise<T>>();
  let hits = 0, misses = 0, invalidations = 0, savedMs = 0;

  const versionOf = (id: string): string => sources.get(id) ?? "0";

  const unlinkDeps = (key: string, deps: Record<string, string>): void => {
    for (const src of Object.keys(deps)) {
      const set = reverseDeps.get(src);
      if (set) { set.delete(key); if (set.size === 0) reverseDeps.delete(src); }
    }
  };

  const linkDeps = (key: string, deps: Record<string, string>): void => {
    for (const src of Object.keys(deps)) {
      let set = reverseDeps.get(src);
      if (!set) { set = new Set(); reverseDeps.set(src, set); }
      set.add(key);
    }
  };

  const depsValid = (deps: Record<string, string>): boolean => {
    for (const [src, ver] of Object.entries(deps)) {
      if (versionOf(src) !== ver) return false;
    }
    return true;
  };

  const evictIfNeeded = (): void => {
    if (maxEntries <= 0) return;
    while (entries.size > maxEntries) {
      const oldest = entries.keys().next().value;
      if (oldest === undefined) break;
      const e = entries.get(oldest)!;
      unlinkDeps(oldest, e.deps);
      entries.delete(oldest);
    }
  };

  const putEntry = <V extends T>(key: string, value: V, depList: readonly string[] = [], buildMs = 0): V => {
    const prev = entries.get(key);
    if (prev) unlinkDeps(key, prev.deps);
    const deps: Record<string, string> = {};
    for (const src of depList) deps[src] = versionOf(src);
    entries.set(key, { value, deps, buildMs });
    linkDeps(key, deps);
    evictIfNeeded();
    if (store) void store.set(key, { value, deps, buildMs });
    return value;
  };

  const getSync = <V extends T>(key: string): V | undefined => {
    const e = entries.get(key);
    if (!e) { misses++; return undefined; }
    if (!depsValid(e.deps)) {
      unlinkDeps(key, e.deps);
      entries.delete(key);
      invalidations++;
      misses++;
      return undefined;
    }
    // Refresh LRU order
    entries.delete(key);
    entries.set(key, e);
    hits++;
    savedMs += e.buildMs;
    return e.value as V;
  };

  return {
    get: getSync,
    set: putEntry,
    getOrBuild<V extends T>(key: string, build: () => V, deps: readonly string[] = []): V {
      const hit = getSync<V>(key);
      if (hit !== undefined) return hit;
      const t0 = typeof performance !== "undefined" ? performance.now() : Date.now();
      const value = build();
      const dt = (typeof performance !== "undefined" ? performance.now() : Date.now()) - t0;
      return putEntry(key, value, deps, dt);
    },
    async getOrBuildAsync<V extends T>(key: string, build: () => V | Promise<V>, deps: readonly string[] = []): Promise<V> {
      const hit = getSync<V>(key);
      if (hit !== undefined) return hit;
      const pending = inflight.get(key);
      if (pending) return pending as Promise<V>;
      const job = (async () => {
        if (store) {
          const persisted = await store.get(key);
          if (persisted && depsValid(persisted.deps as Record<string, string>)) {
            entries.set(key, { value: persisted.value, deps: { ...persisted.deps }, buildMs: persisted.buildMs });
            linkDeps(key, persisted.deps as Record<string, string>);
            evictIfNeeded();
            hits++;
            savedMs += persisted.buildMs;
            return persisted.value;
          }
        }
        const t0 = typeof performance !== "undefined" ? performance.now() : Date.now();
        const value = await build();
        const dt = (typeof performance !== "undefined" ? performance.now() : Date.now()) - t0;
        return putEntry(key, value, deps, dt);
      })().finally(() => inflight.delete(key));
      inflight.set(key, job);
      return job as Promise<V>;
    },
    setSourceVersion(sourceId: string, version: string): readonly string[] {
      const prev = sources.get(sourceId);
      sources.set(sourceId, version);
      if (prev === version) return [];
      const affected = reverseDeps.get(sourceId);
      if (!affected || affected.size === 0) return [];
      const dropped = [...affected];
      for (const k of dropped) {
        const e = entries.get(k);
        if (e) { unlinkDeps(k, e.deps); entries.delete(k); invalidations++; }
        if (store?.delete) void store.delete(k);
      }
      return dropped;
    },
    sourceVersion: versionOf,
    invalidate(key?: string): void {
      if (key === undefined) {
        invalidations += entries.size;
        entries.clear();
        reverseDeps.clear();
        return;
      }
      const e = entries.get(key);
      if (e) { unlinkDeps(key, e.deps); entries.delete(key); invalidations++; }
      if (store?.delete) void store.delete(key);
    },
    get stats(): ObjectCacheStats {
      return { hits, misses, invalidations, savedMs, entries: entries.size };
    },
  };
}

export type TypedBundleArray = Float32Array | Uint32Array | Uint16Array | Int32Array | Uint8Array;

const TAG_F32 = 1, TAG_U32 = 2, TAG_U16 = 3, TAG_I32 = 4, TAG_U8 = 5;
const BUNDLE_MAGIC = 0x4b45454c; // "KEEL"

/**
 * Pack named typed arrays (geometry buffers, SDF tables, skin weights) into one aligned
 * ArrayBuffer for fast zero-JSON IndexedDB / OPFS / Worker transfer.
 */
export function packTypedBundle(fields: Readonly<Record<string, TypedBundleArray>>): Uint8Array {
  const enc = new TextEncoder();
  const entries = Object.entries(fields).map(([name, arr]) => {
    const tag = arr instanceof Float32Array ? TAG_F32
      : arr instanceof Uint32Array ? TAG_U32
      : arr instanceof Uint16Array ? TAG_U16
      : arr instanceof Int32Array ? TAG_I32
      : TAG_U8;
    const nameBytes = enc.encode(name);
    const raw = new Uint8Array(arr.buffer, arr.byteOffset, arr.byteLength);
    return { nameBytes, tag, raw };
  });
  let total = 8;
  for (const e of entries) {
    total += 8 + e.nameBytes.length;
    total = (total + 3) & ~3;
    total += e.raw.byteLength;
    total = (total + 3) & ~3;
  }
  const out = new Uint8Array(total);
  const dv = new DataView(out.buffer);
  dv.setUint32(0, BUNDLE_MAGIC, true);
  dv.setUint32(4, entries.length, true);
  let off = 8;
  for (const e of entries) {
    dv.setUint32(off, (e.tag & 0xff) | ((e.nameBytes.length & 0xffffff) << 8), true);
    dv.setUint32(off + 4, e.raw.byteLength, true);
    off += 8;
    out.set(e.nameBytes, off);
    off = (off + e.nameBytes.length + 3) & ~3;
    out.set(e.raw, off);
    off = (off + e.raw.byteLength + 3) & ~3;
  }
  return out;
}

/** Unpack a binary bundle produced by `packTypedBundle` into freshly aligned typed arrays. */
export function unpackTypedBundle(bytes: Uint8Array): Record<string, TypedBundleArray> {
  if (bytes.byteLength < 8) throw new RangeError("packTypedBundle: truncated header");
  const dv = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  if (dv.getUint32(0, true) !== BUNDLE_MAGIC) throw new RangeError("packTypedBundle: bad magic");
  const count = dv.getUint32(4, true);
  const dec = new TextDecoder();
  const out: Record<string, TypedBundleArray> = {};
  let off = 8;
  for (let i = 0; i < count; i++) {
    const meta = dv.getUint32(off, true);
    const tag = meta & 0xff;
    const nameLen = meta >>> 8;
    const byteLen = dv.getUint32(off + 4, true);
    off += 8;
    const name = dec.decode(bytes.subarray(off, off + nameLen));
    off = (off + nameLen + 3) & ~3;
    const copy = bytes.slice(off, off + byteLen);
    off = (off + byteLen + 3) & ~3;
    out[name] = tag === TAG_F32 ? new Float32Array(copy.buffer)
      : tag === TAG_U32 ? new Uint32Array(copy.buffer)
      : tag === TAG_U16 ? new Uint16Array(copy.buffer)
      : tag === TAG_I32 ? new Int32Array(copy.buffer)
      : copy;
  }
  return out;
}
