// keel/replay: transcriptNext, decodeTape and a hasher's f64s over the part. A bad tape goes back to JavaScript, so it throws the same words.
export const overrides = (kp, js) => {
  const x = kp.x;
  const mix32 = (v) => {
    let h = v >>> 0;
    h ^= h >>> 16;
    h = Math.imul(h, 0x85ebca6b);
    h ^= h >>> 13;
    h = Math.imul(h, 0xc2b2ae35);
    h ^= h >>> 16;
    return h >>> 0;
  };
  const F64 = new Float64Array(1), U32 = new Uint32Array(F64.buffer);
  return {
    transcriptNext(prev, tick, checksum, words) {
      if (!(prev instanceof Uint8Array) || !Array.isArray(words)) return js.transcriptNext(prev, tick, checksum, words);
      const n = words.length, p = kp.put(prev), w = x.kp_alloc(n * 4);
      const view = new Uint32Array(x.memory.buffer, w, n);
      for (let i = 0; i < n; i += 1) view[i] = words[i];
      x.kp_transcript_next(p, prev.length, tick >>> 0, checksum >>> 0, w, n);
      x.kp_free(w); x.kp_free(p);
      return kp.out();
    },
    decodeTape(text) {
      let at, n, isText;
      if (typeof text === "string") { [at, n] = kp.text(text); isText = 1; }
      else if (text instanceof Uint8Array) { at = kp.put(text); n = text.length; isText = 0; }
      else return js.decodeTape(text);
      const ok = x.kp_tape_decode(at, n, isText);
      x.kp_free(at);
      if (!ok) return js.decodeTape(text);
      const flat = kp.out(Float64Array), runs = new Array(flat.length / 2);
      for (let i = 0; i < runs.length; i += 1) runs[i] = [flat[2 * i], flat[2 * i + 1]];
      return js.createTape(runs);
    },
    createHasher(seed = 0x811c9dc5) {
      let h = seed >>> 0;
      const word = (w) => { for (let s = 0; s < 32; s += 8) h = Math.imul(h ^ ((w >>> s) & 0xff), 0x01000193) >>> 0; };
      const api = {
        u32(w) { word(w >>> 0); return api; },
        int(n) { word(n >>> 0); word(Math.floor(n / 4294967296) >>> 0); return api; },
        f64(v) { F64[0] = Number.isNaN(v) ? Number.NaN : v; word(U32[0]); word(U32[1]); return api; },
        bool(b) { word(b ? 1 : 0); return api; },
        str(t) { word(t.length); for (let i = 0; i < t.length; i += 1) word(t.charCodeAt(i)); return api; },
        f64s(list) {
          if (!Array.isArray(list)) { word(list.length); for (const v of list) api.f64(v); return api; }
          const n = list.length, at = x.kp_alloc(n * 8), view = new Float64Array(x.memory.buffer, at, n);
          for (let i = 0; i < n; i += 1) view[i] = list[i];
          h = x.kp_hash_doubles(h, at, n) >>> 0;
          x.kp_free(at);
          return api;
        },
        get value() { return mix32(h); },
      };
      return api;
    },
  };
};
