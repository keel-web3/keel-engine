// Starts one WebAssembly part and carries bytes across. Every glue file uses this, so the boundary is one piece of code.
export async function startPart(bytes) {
  const compiled = await WebAssembly.compile(bytes);
  const imports = {};
  for (const i of WebAssembly.Module.imports(compiled)) (imports[i.module] ??= {})[i.name] = i.name === "emscripten_notify_memory_growth" ? () => {} : () => { throw new Error(`part called ${i.name}`); };
  const x = (await WebAssembly.instantiate(compiled, imports)).exports;
  x._initialize?.();
  const heap = () => new Uint8Array(x.memory.buffer);
  const encoder = new TextEncoder(), decoder = new TextDecoder();
  const take = (at, n) => { const b = x.memory.buffer.slice(at, at + n); return b; };
  const kp = {
    x,
    heap,
    /** Copies bytes in; the caller frees. */
    put(view) {
      const b = new Uint8Array(view.buffer, view.byteOffset, view.byteLength), at = x.kp_alloc(b.length);
      heap().set(b, at);
      return at;
    },
    text(s) {
      const b = encoder.encode(s), at = x.kp_alloc(b.length);
      heap().set(b, at);
      return [at, b.length];
    },
    /** Runs a guarded call: a C++ throw comes back as an Error. */
    check(ok) {
      if (!ok) throw new Error(decoder.decode(new Uint8Array(x.memory.buffer, x.kp_error_ptr(), x.kp_error_len())));
    },
    /** The last result, copied out, as bytes or as a typed array type. */
    out(Type = Uint8Array) { const n = x.kp_out_len(); return new Type(take(x.kp_out_ptr(), n)); },
    outText() { return decoder.decode(new Uint8Array(x.memory.buffer, x.kp_out_ptr(), x.kp_out_len())); },
  };
  return kp;
}
