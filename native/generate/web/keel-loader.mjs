// The browser's half of first_run: reads browser storage, hands what it finds to the engine, runs what's left a slice at a time with real
// progress, and writes back what's new. Storage is only a speed-up. If it's empty, blocked or full, as it can be in sandboxed viewers and
// private windows, everything generates live and the page loads anyway.
//
//   const loader = await createLoader({ module, profile, pack, storage: "best", onProgress });
//   const results = await loader.load(paths);   // [{ path, from, digest, bytes }]

const DB = "keel-generate", STORE = "entries", FOLDER = "keel-generate";

/** IndexedDB. Every failure is a miss. */
export async function indexedDbStore(factory = globalThis.indexedDB) {
  if (!factory) return null;
  let db;
  try {
    db = await new Promise((resolve, reject) => {
      const open = factory.open(DB, 1);
      open.onupgradeneeded = () => open.result.createObjectStore(STORE);
      open.onsuccess = () => resolve(open.result);
      open.onerror = () => reject(open.error);
    });
  } catch {
    return null;
  }
  const run = (mode, work) => new Promise((resolve, reject) => {
    const tx = db.transaction(STORE, mode);
    const request = work(tx.objectStore(STORE));
    tx.oncomplete = () => resolve(request.result);
    tx.onerror = tx.onabort = () => reject(tx.error);
  });
  return {
    kind: "indexeddb",
    async get(key) { try { const v = await run("readonly", (s) => s.get(key)); return v ? new Uint8Array(v) : null; } catch { return null; } },
    async put(key, bytes) { try { await run("readwrite", (s) => s.put(bytes, key)); return true; } catch { return false; } },
    async clear() { try { await run("readwrite", (s) => s.clear()); } catch { /* a miss next time */ } },
  };
}

/** The browser's origin file storage. Every failure is a miss. */
export async function fileStore(storage = globalThis.navigator?.storage) {
  if (!storage?.getDirectory) return null;
  let dir;
  try {
    dir = await (await storage.getDirectory()).getDirectoryHandle(FOLDER, { create: true });
  } catch {
    return null;
  }
  return {
    kind: "opfs",
    async get(key) { try { const f = await (await dir.getFileHandle(key)).getFile(); return new Uint8Array(await f.arrayBuffer()); } catch { return null; } },
    async put(key, bytes) {
      try {
        const w = await (await dir.getFileHandle(key, { create: true })).createWritable();
        await w.write(bytes);
        await w.close();
        return true;
      } catch { return false; }
    },
    async clear() { try { for await (const name of dir.keys()) await dir.removeEntry(name); } catch { /* a miss next time */ } },
  };
}

/** Sprint 4 measured both in Chrome (docs/ENVELOPE.md). "best" is that winner first, then the other. */
export async function openStorage(choice = "best") {
  const order = choice === "indexeddb" ? [indexedDbStore] : choice === "opfs" ? [fileStore] : choice === "none" ? [] : [BEST[0], BEST[1]];
  for (const open of order) {
    const store = await open();
    if (store) return store;
  }
  return null;
}
const BEST = [indexedDbStore, fileStore];

const pause = () => new Promise((resolve) => setTimeout(resolve, 0));

export async function createLoader({ module, profile, pack = null, storage = "best", engineDigest = null, slices = 8, onProgress = () => {} }) {
  const m = module;
  const text = (at) => m.UTF8ToString(at);
  const call = (at) => { if (at === 0) throw new Error(text(m._kg_error())); return text(at); };
  const withText = (value, work) => { const at = m.stringToNewUTF8(value); try { return work(at); } finally { m._free(at); } };
  const withBytes = (bytes, work) => { const at = m._malloc(Math.max(bytes.length, 1)); try { m.HEAPU8.set(bytes, at); return work(at, bytes.length); } finally { m._free(at); } };
  const opened = (() => {
    const open = (packAt, packBytes) => withText(profile, (p) => (engineDigest ? withText(engineDigest, (e) => m._kg_open(p, packAt, packBytes, e)) : m._kg_open(p, packAt, packBytes, 0)));
    return pack ? withBytes(pack, open) : open(0, 0);
  })();
  if (opened !== 0) throw new Error(text(m._kg_error()));
  const store = await openStorage(storage);

  async function writeBack() {
    const size = m._kg_drain();
    if (size === 0) return 0;
    const all = m.HEAPU8.slice(m._kg_drained(), m._kg_drained() + size);
    const view = new DataView(all.buffer);
    const key = new TextDecoder();
    let wrote = 0;
    for (let at = 0; at < size;) {
      const name = key.decode(all.subarray(at, at + 64));
      const n = view.getUint32(at + 64, true);
      const entry = all.slice(at + 68, at + 68 + n);
      at += 68 + n;
      if (store && await store.put(name, entry)) wrote += 1;
    }
    return wrote;
  }

  return {
    store: store?.kind ?? "none",
    engine: text(m._kg_engine()),
    addShape(node) { return withText(JSON.stringify(node), (p) => call(m._kg_add_shape(p))); },
    ahead(mode) { return JSON.parse(withText(mode, (p) => call(m._kg_ahead(p)))); },
    resolve(path) { return JSON.parse(withText(path, (p) => call(m._kg_resolve(p)))); },
    report() { return JSON.parse(text(m._kg_report())); },
    newLoad() { m._kg_begin_load(); },
    async load(paths) {
      const out = [];
      for (let i = 0; i < paths.length; i += 1) {
        const path = paths[i], { key, mode } = this.resolve(path);
        if (mode === "first_run" && store) {
          const entry = await store.get(key);
          if (entry) withBytes(entry, (at, n) => withText(key, (k) => m._kg_offer(k, at, n)));
        }
        const job = withText(path, (p) => m._kg_begin(p));
        if (job < 0) throw new Error(text(m._kg_error()));
        try {
          for (;;) {
            const more = m._kg_step(job, slices);
            if (more < 0) throw new Error(text(m._kg_error()));
            onProgress({ path, done: (i + m._kg_progress(job)) / paths.length });
            if (more === 0) break;
            await pause();
          }
          const size = m._kg_finish(job);
          if (size < 0) throw new Error(text(m._kg_error()));
          const at = m._kg_bytes(job);
          out.push({ path, key, mode, from: text(m._kg_from(job)), digest: text(m._kg_digest(job)), bytes: m.HEAPU8.slice(at, at + size) });
        } finally { m._kg_release(job); }
        await writeBack();
      }
      onProgress({ path: null, done: 1 });
      return out;
    },
  };
}
