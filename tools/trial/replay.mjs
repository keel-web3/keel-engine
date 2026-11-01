// Three kernels: a checkpoint's transcript link, a long tape's decoding, a tick's state checksum.
const rng = (seed) => () => { seed = (Math.imul(seed, 1664525) + 1013904223) >>> 0; return seed / 4294967296; };
const bits = new BigUint64Array(1), f64 = new Float64Array(bits.buffer);
const seal = (v) => JSON.stringify(v, (_, x) => { if (ArrayBuffer.isView(x)) return Array.from(x); if (typeof x === "number") { f64[0] = x; return bits[0].toString(16); } return x; });
const outcome = (f) => { try { return f(); } catch (e) { return `threw ${e.constructor.name}: ${e.message}`; } };
const tapeOf = (js, r, runs) => { const t = js.createTape(); for (let i = 0; i < runs; i += 1) { const w = Math.floor(r() * 16), n = 1 + Math.floor(r() * 40); for (let k = 0; k < n; k += 1) t.push(w); } return t; };
const shape = (t) => ({ ticks: t.ticks, runs: t.runs, words: t.ticks < 5000 ? t.words() : [] });

export default {
  id: "keel/replay",
  suites: [],
  port: true,
  kernels: [{
    name: "transcriptNext",
    workload: "one link over 120 input words",
    make(js, glue, kp) {
      const prev = new Uint8Array(32).fill(9), r = rng(5), words = Array.from({ length: 120 }, () => Math.floor(r() * 4294967296));
      let ready = false;
      return {
        runJs: () => js.transcriptNext(prev, 840, 123456789, words),
        runWasm: () => glue.transcriptNext(prev, 840, 123456789, words),
        inner(m) {
          if (!ready) {
            const p = kp.put(prev), w = kp.x.kp_alloc(480);
            new Uint32Array(kp.x.memory.buffer, w, 120).set(words);
            kp.x.kp_transcript_prepare(p, 32, w, 120);
            kp.x.kp_free(p); kp.x.kp_free(w);
            ready = true;
          }
          return kp.x.kp_transcript_repeat(m);
        },
        check() {
          const q = rng(11);
          let n = 0;
          for (let i = 0; i < 260; i += 1) {
            const len = i % 7 === 0 ? 0 : Math.floor(q() * 300);
            const list = Array.from({ length: len }, () => { const u = q(); return u < 0.1 ? 0 : u < 0.2 ? -1 : u < 0.3 ? 4294967295 : u < 0.35 ? 4294967296 + 5 : u < 0.4 ? 1.5 : Math.floor(q() * 4294967296); });
            const p = new Uint8Array(i % 5 === 0 ? 0 : 32).fill(i & 255);
            const tick = i % 3 === 0 ? 0 : i % 11 === 0 ? -5 : Math.floor(q() * 1e10), sum = i % 4 === 0 ? 4294967295 : Math.floor(q() * 4294967296);
            if (seal(js.transcriptNext(p, tick, sum, list)) !== seal(glue.transcriptNext(p, tick, sum, list))) throw new Error(`transcriptNext differs at ${i}`);
            n += 1;
          }
          return n;
        },
      };
    },
  }, {
    name: "decodeTape",
    workload: "a tape of 2000 runs, as base64url",
    make(js, glue, kp) {
      const tape = tapeOf(js, rng(3), 2000), text = js.encodeTape(tape), raw = js.tapeBytes(tape);
      let ready = false;
      return {
        runJs: () => js.decodeTape(text).runs,
        runWasm: () => glue.decodeTape(text).runs,
        inner(m) {
          if (!ready) { const at = kp.put(raw); kp.x.kp_tape_prepare(at, raw.length); kp.x.kp_free(at); ready = true; }
          return kp.x.kp_tape_repeat(m);
        },
        check() {
          const q = rng(17);
          let n = 0;
          const same = (input) => {
            const a = outcome(() => shape(js.decodeTape(input))), b = outcome(() => shape(glue.decodeTape(input)));
            if (seal(a) !== seal(b)) throw new Error(`decodeTape differs on ${String(input).slice(0, 60)}\n${seal(a).slice(0, 200)}\n${seal(b).slice(0, 200)}`);
            n += 1;
          };
          for (const bad of ["", "A", "AQ", "AQE", "!!", "é", "\ud83d", "AAAA", "AQ=", "gICAgICAgICAgAE", "_____________w", "__________8B"]) same(bad);
          same(new Uint8Array(0)); same(new Uint8Array([0x80])); same(new Uint8Array([1, 0])); same(new Uint8Array([255, 255, 255, 255, 255, 255, 255, 255, 255, 1]));
          same(new Uint8Array([255, 255, 255, 255, 16, 1])); same(new Uint8Array([255, 255, 255, 255, 15, 255, 255, 255, 255, 255, 255, 255, 127]));
          same([1, 2]);
          for (let i = 0; i < 200; i += 1) {
            const t = tapeOf(js, q, 1 + Math.floor(q() * 30));
            same(js.encodeTape(t)); same(js.tapeBytes(t));
            const damaged = js.tapeBytes(t).slice();
            damaged[Math.floor(q() * damaged.length)] = Math.floor(q() * 256);
            same(damaged); same(js.toBase64url(damaged));
          }
          return n;
        },
      };
    },
  }, {
    name: "createHasher f64s",
    workload: "a checksum over 256 doubles",
    make(js, glue, kp) {
      const r = rng(23), list = Array.from({ length: 256 }, () => (r() - 0.5) * 1000);
      let ready = false;
      return {
        runJs: () => js.createHasher().f64s(list).value,
        runWasm: () => glue.createHasher().f64s(list).value,
        inner(m) {
          if (!ready) {
            const at = kp.x.kp_alloc(list.length * 8);
            new Float64Array(kp.x.memory.buffer, at, list.length).set(list);
            kp.x.kp_hash_prepare(at, list.length);
            kp.x.kp_free(at);
            ready = true;
          }
          return kp.x.kp_hash_repeat(m);
        },
        check() {
          const q = rng(29);
          let n = 0;
          const edge = [0, -0, 1, -1, NaN, Infinity, -Infinity, 5e-324, 1.7976931348623157e308, 2 ** 53];
          for (let i = 0; i < 260; i += 1) {
            const a = i % 4 === 0 ? js.createHasher() : js.createHasher(i * 77), b = i % 4 === 0 ? glue.createHasher() : glue.createHasher(i * 77);
            const list = Array.from({ length: i % 9 === 0 ? 0 : Math.floor(q() * 40) }, () => (q() < 0.3 ? edge[Math.floor(q() * edge.length)] : (q() - 0.5) * 1e6));
            const v = (q() - 0.5) * 1e12, big = -Math.floor(q() * 2 ** 52);
            for (const h of [a, b]) h.u32(i).f64s(list).int(big).f64(v).f64(NaN).bool(i % 2 === 0).str("héllo\ud83d").f64s(new Float64Array(list)).int(i);
            if (a.value !== b.value) throw new Error(`hasher differs at ${i}`);
            n += 1;
          }
          return n;
        },
      };
    },
  }],
};
