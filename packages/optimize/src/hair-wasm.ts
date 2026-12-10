// WASM SIMD HairSim solver bridge (native/hair.cpp). Import-free synchronous WebAssembly instantiation; returns
// null if WebAssembly/SIMD is unavailable so HairSim cleanly keeps its exact JS implementation as fallback.
import { HAIR_WASM_B64 } from "./hair-wasm-bytes.ts";

interface HairExports {
  memory: WebAssembly.Memory;
  reset(): void;
  create_sim(n: number, m: number, TS: number, nEars: number, nTseg: number, th: number, ph: number): number;
  sim_ptr(slot: number, which: number): number;
  hair_step(slot: number): void;
}

let mod: HairExports | null | undefined;
function load(): HairExports | null {
  if (mod !== undefined) return mod;
  try {
    if (typeof WebAssembly === "undefined") return (mod = null);
    const bin = typeof atob === "function"
      ? Uint8Array.from(atob(HAIR_WASM_B64), (c) => c.charCodeAt(0))
      : new Uint8Array((globalThis as unknown as { Buffer: { from(s: string, e: string): Uint8Array } }).Buffer.from(HAIR_WASM_B64, "base64"));
    mod = new WebAssembly.Instance(new WebAssembly.Module(bin), {}).exports as unknown as HairExports;
  } catch { mod = null; }
  return mod;
}

export function hairWasmAvailable(): boolean { return load() !== null; }

const freePool = new Map<string, number[]>();
const registry = typeof FinalizationRegistry === "function"
  ? new FinalizationRegistry<{ sig: string; slot: number }>(({ sig, slot }) => {
    const arr = freePool.get(sig);
    if (arr) arr.push(slot); else freePool.set(sig, [slot]);
  })
  : null;

export interface HairSimInitData {
  readonly n: number;
  readonly m: number;
  readonly TS: number;
  readonly segT: Float32Array;
  readonly windK: Float32Array;
  readonly phase: Float32Array;
  readonly gv: Float32Array;
  readonly rootL: Float32Array;
  readonly p1L: Float32Array;
  readonly d1L: Float32Array;
  readonly tailDir: Float32Array;
  readonly tiePath: Float32Array;
  readonly tieLen: Float32Array;
  readonly nbr: Int32Array;
  readonly tieK: Int32Array;
  readonly ears: Float32Array;
  readonly nEars: number;
  readonly tseg: Float32Array;
  readonly nTseg: number;
  readonly skullR: Float32Array;
  readonly skullTh: number;
  readonly skullPh: number;
}

export interface HairWasmSim {
  uploadState(pos: Float32Array, prev: Float32Array): void;
  downloadPos(pos: Float32Array): void;
  downloadPrev(prev: Float32Array): void;
  /** Fill stepF[0..255] via callback (avoids allocating per-step objects), step WASM, read output stats from stepF[256..263]. */
  step(fillParams: (stepF: Float32Array) => void): Float32Array;
  dispose(): void;
}

export function createHairWasmSim(init: HairSimInitData): HairWasmSim | null {
  const m = load();
  if (!m) return null;
  const sig = `${init.n}:${init.m}:${init.TS}:${init.nEars}:${init.nTseg}:${init.skullTh}:${init.skullPh}`;
  const pooled = freePool.get(sig)?.pop();
  const slot = pooled ?? m.create_sim(init.n, init.m, init.TS, init.nEars, init.nTseg, init.skullTh, init.skullPh);
  if (!slot) return null;

  const f32 = (which: number, len: number) => {
    const p = m.sim_ptr(slot, which);
    return new Float32Array(m.memory.buffer, p, len);
  };
  const i32 = (which: number, len: number) => {
    const p = m.sim_ptr(slot, which);
    return new Int32Array(m.memory.buffer, p, len);
  };

  // Upload immutable per-sim tables once
  f32(2, init.n).set(init.segT);
  f32(3, init.n).set(init.windK);
  f32(4, init.n).set(init.phase);
  f32(5, init.n * 2).set(init.gv);
  f32(6, init.n * 3).set(init.rootL);
  f32(7, init.n * 3).set(init.p1L);
  f32(8, init.n * 3).set(init.d1L);
  f32(9, init.n * 3).set(init.tailDir);
  f32(10, init.n * init.TS * 3).set(init.tiePath);
  f32(11, init.n * init.TS).set(init.tieLen);
  i32(12, init.n * 6).set(init.nbr);
  i32(13, init.n).set(init.tieK);
  if (init.nEars > 0) f32(14, init.nEars * 6).set(init.ears);
  if (init.nTseg > 0) f32(15, init.nTseg * 6).set(init.tseg);
  if (init.skullTh * init.skullPh > 0) f32(16, init.skullTh * init.skullPh).set(init.skullR);

  const V3 = init.n * init.m * 3;
  const stats = new Float32Array(8);
  let disposed = false;

  const handle: HairWasmSim = {
    uploadState(pos, prev) {
      f32(0, V3).set(pos);
      f32(1, V3).set(prev);
    },
    downloadPos(pos) {
      pos.set(f32(0, V3));
    },
    downloadPrev(prev) {
      prev.set(f32(1, V3));
    },
    step(fillParams) {
      const sf = f32(17, 512);
      fillParams(sf);
      m.hair_step(slot);
      stats.set(f32(17, 264).subarray(256, 264));
      return stats;
    },
    dispose() {
      if (disposed) return;
      disposed = true;
      registry?.unregister(handle);
      const arr = freePool.get(sig);
      if (arr) arr.push(slot); else freePool.set(sig, [slot]);
    },
  };
  registry?.register(handle, { sig, slot }, handle);
  return handle;
}
