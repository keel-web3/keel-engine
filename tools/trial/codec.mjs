import { readFileSync } from "node:fs";

const held = (seed, n) => {
  const out = new Uint8Array(n);
  let st = seed, v = 0;
  const r = () => { st = (Math.imul(st, 1664525) + 1013904223) >>> 0; return st / 2 ** 32; };
  for (let i = 0; i < n; i += 1) { if (r() < 0.15) v = Math.floor(r() * 256); out[i] = r() < 0.08 ? Math.floor(r() * 256) : v; }
  return out;
};
function retroFrames(count) {
  const r = held(9, count * 40), out = [held(3, 256)];
  while (out.length < count) {
    const f = out[out.length - 1].slice();
    for (let k = 0; k < 24; k += 1) f[r[(out.length * 24 + k) % r.length]] = k;
    out.push(f);
  }
  return out;
}

export default {
  id: "keel/codec",
  suites: ["codec", "specimen", "retro"],
  kernels: [{
    name: "sha256",
    workload: "1 MiB",
    make(js, glue, kp) {
      const data = held(1, 1 << 20), at = kp.put(data);
      kp.x.kp_sha_prepare(at, data.length);
      kp.x.kp_free(at);
      return { runJs: () => js.sha256(data), runWasm: () => glue.sha256(data), inner: (m) => kp.x.kp_sha_repeat(m) };
    },
  }, {
    name: "decode",
    workload: "one specimen program document, the old-main golden",
    make(js, glue, kp) {
      const program = JSON.parse(readFileSync(new URL("../../packages/codec/test/old-main-specimen.golden.json", import.meta.url), "utf8"));
      const value = program.program ?? program, bytes = js.encode(js.SPECIMEN_PROGRAM, value);
      glue.decode(js.SPECIMEN_PROGRAM, bytes);
      const at = kp.put(bytes);
      kp.x.kp_decode_prepare(at, bytes.length);
      kp.x.kp_free(at);
      return {
        runJs: () => js.decode(js.SPECIMEN_PROGRAM, bytes),
        runWasm: () => glue.decode(js.SPECIMEN_PROGRAM, bytes),
        inner: (m) => kp.x.kp_decode_repeat(m),
        // The refusal paths: a cut document, and one written with another schema.
        check() {
          const other = js.struct({ n: js.uint(8) }), says = (f) => { try { return JSON.stringify(f()); } catch (e) { return `threw: ${e.constructor.name} ${e.message}`; } };
          const cases = [[js.SPECIMEN_PROGRAM, bytes.subarray(0, 40)], [other, bytes], [js.SPECIMEN_PROGRAM, js.encode(other, { n: 3 })]];
          for (const [schema, input] of cases) if (says(() => js.decode(schema, input)) !== says(() => glue.decode(schema, input))) throw new Error("a refusal differs");
          return cases.length;
        },
      };
    },
  }, {
    name: "encodeRetroClip",
    workload: "64 frames of 256 bytes, 4 views",
    make(js, glue, kp) {
      const frames = retroFrames(64), flat = new Uint8Array(64 * 256);
      frames.forEach((f, i) => flat.set(f, i * 256));
      const at = kp.put(flat);
      kp.x.kp_retro_prepare(at, 64, 256, 4, 4);
      kp.x.kp_free(at);
      return { runJs: () => js.encodeRetroClip(frames, 4), runWasm: () => glue.encodeRetroClip(frames, 4), inner: (m) => kp.x.kp_retro_repeat(m) };
    },
  }],
};
