// The bench's browser side: tools/trial/run.mjs's loop, on the shipped parts. Results land on globalThis.__BENCH__ when every kernel is done.
const hex = (b) => [...b].map((x) => x.toString(16).padStart(2, "0")).join("");
const bytesOf = (v) => (typeof v === "string" ? new TextEncoder().encode(v) : ArrayBuffer.isView(v) ? new Uint8Array(v.buffer, v.byteOffset, v.byteLength) : v instanceof ArrayBuffer ? new Uint8Array(v) : Uint8Array.from(v));
class Bytes extends Uint8Array {
  toString(form) { return form === "hex" ? hex(this) : new TextDecoder().decode(this); }
  equals(o) { return Bytes.compare(this, o) === 0; }
  static from(v, form, length) {
    if (v instanceof ArrayBuffer && typeof form === "number") v = new Uint8Array(v, form, length);
    if (typeof v === "string" && form === "hex") return Bytes.of(...v.match(/../g).map((x) => parseInt(x, 16)));
    if (typeof v === "string" && form) throw new Error(`no ${form}`);
    const b = bytesOf(v), o = new Bytes(b.length); o.set(b); return o;
  }
  static compare(a, b) { if (a.length !== b.length) return a.length < b.length ? -1 : 1; for (let i = 0; i < a.length; i += 1) if (a[i] !== b[i]) return a[i] < b[i] ? -1 : 1; return 0; }
  static concat(list) { const o = new Bytes(list.reduce((n, l) => n + l.length, 0)); let at = 0; for (const l of list) { o.set(l, at); at += l.length; } return o; }
  static isView(v) { return ArrayBuffer.isView(v); }
  static isBuffer(v) { return v instanceof Uint8Array; }
}
globalThis.Buffer = Bytes;

const query = new URLSearchParams(location.search);
const ROUNDS = 9, MIN_MS = Number(query.get("ms") ?? 60), now = () => performance.now();
const median = (l) => [...l].sort((a, b) => a - b)[l.length >> 1];
const canon = (v) => (ArrayBuffer.isView(v) ? Bytes.from(v) : new TextEncoder().encode(JSON.stringify(v, (_, x) => (ArrayBuffer.isView(x) ? { $: x.constructor.name, a: hex(new Uint8Array(x.buffer, x.byteOffset, x.byteLength)) } : typeof x === "number" && !Number.isFinite(x) ? String(x) : Object.is(x, -0) ? "-0" : x))));
const same = (a, b) => Bytes.compare(canon(a), canon(b)) === 0;
const fnv = (b) => { let h = 0x811c9dc5; for (let i = 0; i < b.length; i += 1) h = Math.imul(h ^ b[i], 0x01000193); return (h >>> 0).toString(16); };
const timed = (f, n) => { const a = now(); for (let i = 0; i < n; i += 1) f(); return now() - a; };
const tick = () => new Promise((r) => setTimeout(r, 0));

// Where one overworld block's two forms differ, and each form's hash, to lay machines side by side.
function blockDiff(js, made) {
  const out = [];
  for (const [seed, o] of [["a", {}], ["b", { params: { only: "forest" } }], ["c", { params: { caves: false, ramps: false, scale: 1.5 } }]]) {
    const A = js.createOverworld(seed, o), B = made.createOverworld(seed, o);
    for (const [i, j, w, d] of [[-40, 10, 32, 32], [900, -300, 17, 41]]) {
      const p = A.block(i, j, w, d), q = B.block(i, j, w, d);
      for (const k of Object.keys(p)) {
        if (!ArrayBuffer.isView(p[k])) continue;
        let diff = 0, at = -1;
        for (let n = 0; n < p[k].length; n += 1) if (!Object.is(p[k][n], q[k][n])) { diff += 1; if (at < 0) at = n; }
        out.push({ seed, i, layer: k, js: fnv(bytesOf(p[k])), wasm: fnv(bytesOf(q[k])), diff, ...(at < 0 ? {} : { at, a: p[k][at], b: q[k][at] }) });
      }
    }
  }
  return out;
}

export async function run(list) {
  const out = { agent: navigator.userAgent, cores: navigator.hardwareConcurrency, modules: [] };
  const only = query.get("only")?.split(",");
  for (const { slug, spec, js, kept } of list) {
    if (only && !only.includes(slug)) continue;
    const row = { slug, kernels: [] };
    out.modules.push(row);
    try {
      const wasm = new Uint8Array(await (await fetch(`parts/${slug}.wasm`)).arrayBuffer());
      const t0 = now();
      const glue = await import(new URL(`parts/${slug}.glue.js`, location.href).href);
      const kp = await glue.startPart(wasm);
      row.startMs = now() - t0;
      const real = kp.x;
      // Trimmed parts have lost the trial's repeat entries, and a kernel's set-up may still prepare one.
      kp.x = new Proxy(real, { get: (t, k) => t[k] ?? (() => 0) });
      const made = { ...js, ...glue.overrides(kp, js) };
      if (slug === "worldgen") row.block = blockDiff(js, made);
      for (const k of spec.kernels.filter((x) => kept.includes(x.name))) {
        const r = { name: k.name };
        row.kernels.push(r);
        try {
          const m = await k.make(js, made, kp);
          const first = await m.runJs(), second = await m.runWasm();
          r.equal = same(first, second);
          r.jsHash = fnv(canon(first));
          r.wasmHash = fnv(canon(second));
          let n = 1, a = 0, b = 0;
          for (;;) { a = timed(m.runJs, n); b = timed(m.runWasm, n); if (Math.max(a, b) >= MIN_MS || n > 1 << 24) break; n *= 2; }
          const j = [], w = [];
          for (let i = 0; i < ROUNDS; i += 1) { j.push(timed(m.runJs, n) / n); w.push(timed(m.runWasm, n) / n); await tick(); }
          r.jsUs = median(j) * 1e3; r.wasmUs = median(w) * 1e3; r.speed = r.jsUs / r.wasmUs; r.batch = n;
          r.checked = m.check ? await m.check() : 0;
        } catch (error) { r.error = `${error}\n${error?.stack ?? ""}`.slice(0, 500); }
        await tick();
      }
    } catch (error) { row.error = `${error}\n${error?.stack ?? ""}`.slice(0, 500); }
  }
  globalThis.__BENCH__ = out;
  // (A browser nothing drives, such as stock Firefox, hands its results back this way.)
  if (query.has("post")) await fetch("result", { method: "POST", body: JSON.stringify(out) });
}
