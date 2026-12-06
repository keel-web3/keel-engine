// The WASM backend of the covered-layer kernel (native/occlusion.cpp, wasm SIMD). Import-free; instantiated
// synchronously on first use. Any failure (no WebAssembly, no SIMD, memory) falls back to the JS kernel: a slow
// backend is never the only path.
import { OCCLUSION_WASM_B64 } from "./occlusion-wasm-bytes.ts";
import { jsKernel, type OccluderGrid, type RayKernel } from "./occlusion.ts";

interface Exports {
  memory: WebAssembly.Memory;
  reset(): void;
  alloc(bytes: number): number;
  classify(tris: number, lo: number, cell: number, n: number, start: number, list: number, inner: number, nT: number, dirs: number, nd: number, margin: number, oneSided: number, out: number): void;
}

let mod: Exports | null | undefined;
function load(): Exports | null {
  if (mod !== undefined) return mod;
  try {
    if (typeof WebAssembly === "undefined") return (mod = null);
    const bin = typeof atob === "function" ? Uint8Array.from(atob(OCCLUSION_WASM_B64), (c) => c.charCodeAt(0)) : new Uint8Array((globalThis as unknown as { Buffer: { from(s: string, e: string): Uint8Array } }).Buffer.from(OCCLUSION_WASM_B64, "base64"));
    mod = new WebAssembly.Instance(new WebAssembly.Module(bin), {}).exports as unknown as Exports;
  } catch { mod = null; }
  return mod;
}

export const wasmKernel: RayKernel = {
  name: "wasm",
  classify(grid: OccluderGrid, inner: Float32Array, dirs: Float32Array, margin: number, oneSided: boolean): Uint8Array {
    const m = load();
    if (!m) return jsKernel.classify(grid, inner, dirs, margin, oneSided);
    m.reset();
    const put = (a: Float32Array | Int32Array): number => {
      const p = m.alloc(Math.max(4, a.byteLength));
      if (!p) throw new Error("optimize wasm: out of memory");
      (a instanceof Float32Array ? new Float32Array(m.memory.buffer, p, a.length) : new Int32Array(m.memory.buffer, p, a.length)).set(a);
      return p;
    };
    const nT = inner.length / 9;
    const pTris = put(grid.tris), pLo = put(new Float32Array(grid.lo)), pN = put(new Int32Array(grid.dims));
    const pStart = put(grid.cellStart), pList = put(grid.cellTris), pInner = put(inner), pDirs = put(dirs);
    const pOut = m.alloc(Math.max(4, nT));
    if (!pOut) throw new Error("optimize wasm: out of memory");
    m.classify(pTris, pLo, grid.cell, pN, pStart, pList, pInner, nT, pDirs, dirs.length / 3, margin, oneSided ? 1 : 0, pOut);
    return new Uint8Array(m.memory.buffer, pOut, nT).slice();
  },
};

/** The best kernel this page can run: WASM SIMD, else JS. */
export function bestKernel(): RayKernel { return load() ? wasmKernel : jsKernel; }
