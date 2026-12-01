// Zero-dependency WebAssembly bulk math kernels for KEEL's hot loops, with exact JS fallback.
//
// Builds a compact, standard WebAssembly 1.0 binary in-memory (~1 KB) and compiles it once via
// WebAssembly.Module / Instance. Linear memory grows automatically on demand and is reused across
// calls with zero per-frame allocations.
//
// Kernels:
//   - batchFrustumCullSpheres: frustum + maxDistance + minScreenPx culling of N [cx, cy, cz, r] spheres
//   - batchGuideCatmullRom:    frame-space transform + Catmull-Rom derivatives into RGBA32F guide texture
//   - batchComputeNormals:     indexed-mesh area-weighted smooth vertex normals

interface WasmExports {
  memory: WebAssembly.Memory;
  cullSpheres(spheresPtr: number, count: number, planesPtr: number, camPtr: number, maxDist: number, minPx: number, focalPx: number, outMaskPtr: number): number;
  guideCatmullRom(guidesPtr: number, n: number, m: number, framePtr: number, hasFrame: number, outPtr: number): void;
  computeNormals(posPtr: number, idxPtr: number, vertCount: number, idxCount: number, outNorPtr: number): void;
}

// ---- Minimal standard WebAssembly 1.0 binary encoder (pure, readable, auditable)
const T_I32 = 0x7f, T_F32 = 0x7d;
const OP = {
  block: 0x02, loop: 0x03, if_: 0x04, else_: 0x05, end: 0x0b,
  br: 0x0c, br_if: 0x0d,
  local_get: 0x20, local_set: 0x21, local_tee: 0x22,
  i32_load: 0x28, f32_load: 0x2a, i32_store8: 0x3a, f32_store: 0x38,
  i32_const: 0x41, f32_const: 0x43,
  i32_eqz: 0x45, i32_eq: 0x46, i32_lt_s: 0x48, i32_gt_s: 0x4a, i32_ge_s: 0x4e,
  f32_lt: 0x5d, f32_gt: 0x5e, f32_le: 0x5f,
  i32_add: 0x6a, i32_sub: 0x6b, i32_mul: 0x6c, i32_shl: 0x74,
  f32_abs: 0x8b, f32_neg: 0x8c, f32_sqrt: 0x91,
  f32_add: 0x92, f32_sub: 0x93, f32_mul: 0x94, f32_div: 0x95,
} as const;

function uleb(v: number): number[] {
  const out: number[] = [];
  let x = v >>> 0;
  do { let b = x & 0x7f; x >>>= 7; if (x) b |= 0x80; out.push(b); } while (x);
  return out;
}
function sleb(v: number): number[] {
  const out: number[] = [];
  let x = v | 0;
  for (;;) {
    const b = x & 0x7f;
    x >>= 7;
    if ((x === 0 && (b & 0x40) === 0) || (x === -1 && (b & 0x40) !== 0)) { out.push(b); break; }
    out.push(b | 0x80);
  }
  return out;
}
const f32Bytes = (() => {
  const f = new Float32Array(1), u = new Uint8Array(f.buffer);
  return (v: number): number[] => { f[0] = v; return [u[0]!, u[1]!, u[2]!, u[3]!]; };
})();
const section = (id: number, body: number[]): number[] => [id, ...uleb(body.length), ...body];
const str = (s: string): number[] => [...uleb(s.length), ...Array.from(s, (c) => c.charCodeAt(0))];
const f32Load = (offset = 0): number[] => [OP.f32_load, 2, ...uleb(offset)];
const f32Store = (offset = 0): number[] => [OP.f32_store, 2, ...uleb(offset)];
const i32Load = (offset = 0): number[] => [OP.i32_load, 2, ...uleb(offset)];
const i32Store8 = (offset = 0): number[] => [OP.i32_store8, 0, ...uleb(offset)];
const get = (i: number): number[] => [OP.local_get, ...uleb(i)];
const set = (i: number): number[] => [OP.local_set, ...uleb(i)];
const tee = (i: number): number[] => [OP.local_tee, ...uleb(i)];
const i32c = (v: number): number[] => [OP.i32_const, ...sleb(v)];
const f32c = (v: number): number[] => [OP.f32_const, ...f32Bytes(v)];

function buildWasmBytes(): Uint8Array<ArrayBuffer> {
  // Type 0: cullSpheres(i32,i32,i32,i32,f32,f32,f32,i32) -> i32
  // Type 1: guideCatmullRom(i32,i32,i32,i32,i32,i32) -> ()
  // Type 2: computeNormals(i32,i32,i32,i32,i32) -> ()
  const types = [
    3,
    0x60, 8, T_I32, T_I32, T_I32, T_I32, T_F32, T_F32, T_F32, T_I32, 1, T_I32,
    0x60, 6, T_I32, T_I32, T_I32, T_I32, T_I32, T_I32, 0,
    0x60, 5, T_I32, T_I32, T_I32, T_I32, T_I32, 0,
  ];
  const funcs = [3, 0, 1, 2];
  // 16 pages initial (1 MB), growable
  const mem = [1, 0, 16];
  const exportsSec = [
    4,
    ...str("memory"), 0x02, 0,
    ...str("cullSpheres"), 0x00, 0,
    ...str("guideCatmullRom"), 0x00, 1,
    ...str("computeNormals"), 0x00, 2,
  ];

  // ---- Function 0: cullSpheres
  // params: 0=spheresPtr, 1=count, 2=planesPtr, 3=camPtr, 4=maxDist, 5=minPx, 6=focalPx, 7=outMaskPtr
  // locals (i32): 8=i, 9=p, 10=vis, 11=sp, 12=pp, 13=ok
  // locals (f32): 14=cx, 15=cy, 16=cz, 17=r, 18=nr, 19=dx, 20=dy, 21=dz, 22=dist
  const fn0Body: number[] = [
    2, 6, T_I32, 9, T_F32,
    ...i32c(0), ...set(8), // i = 0
    ...i32c(0), ...set(10), // vis = 0
    OP.block, 0x40,
      OP.loop, 0x40,
        ...get(8), ...get(1), OP.i32_ge_s, OP.br_if, 1,
        // sp = spheresPtr + (i << 4)
        ...get(0), ...get(8), ...i32c(4), OP.i32_shl, OP.i32_add, ...tee(11),
        ...f32Load(0), ...set(14),
        ...get(11), ...f32Load(4), ...set(15),
        ...get(11), ...f32Load(8), ...set(16),
        ...get(11), ...f32Load(12), ...tee(17), OP.f32_neg, ...set(18),
        ...i32c(1), ...set(13), // ok = 1
        // 6 planes check
        ...i32c(0), ...set(9),
        OP.block, 0x40,
          OP.loop, 0x40,
            ...get(9), ...i32c(6), OP.i32_ge_s, OP.br_if, 1,
            // pp = planesPtr + (p << 4)
            ...get(2), ...get(9), ...i32c(4), OP.i32_shl, OP.i32_add, ...tee(12),
            ...f32Load(0), ...get(14), OP.f32_mul,
            ...get(12), ...f32Load(4), ...get(15), OP.f32_mul, OP.f32_add,
            ...get(12), ...f32Load(8), ...get(16), OP.f32_mul, OP.f32_add,
            ...get(12), ...f32Load(12), OP.f32_add,
            ...get(18), OP.f32_lt,
            OP.if_, 0x40,
              ...i32c(0), ...set(13),
              OP.br, 2,
            OP.end,
            ...get(9), ...i32c(1), OP.i32_add, ...set(9),
            OP.br, 0,
          OP.end,
        OP.end,
        // if ok && (maxDist > 0 || minPx > 0)
        ...get(13),
        OP.if_, 0x40,
          ...get(4), ...f32c(0), OP.f32_gt,
          ...get(5), ...f32c(0), OP.f32_gt,
          OP.i32_add,
          OP.if_, 0x40,
            ...get(14), ...get(3), ...f32Load(0), OP.f32_sub, ...set(19),
            ...get(15), ...get(3), ...f32Load(4), OP.f32_sub, ...set(20),
            ...get(16), ...get(3), ...f32Load(8), OP.f32_sub, ...set(21),
            ...get(19), ...get(19), OP.f32_mul,
            ...get(20), ...get(20), OP.f32_mul, OP.f32_add,
            ...get(21), ...get(21), OP.f32_mul, OP.f32_add,
            OP.f32_sqrt, ...get(17), OP.f32_sub, ...set(22), // dist = len - r
            // if maxDist > 0 && dist > maxDist -> ok = 0
            ...get(4), ...f32c(0), OP.f32_gt,
            OP.if_, 0x40,
              ...get(22), ...get(4), OP.f32_gt,
              OP.if_, 0x40, ...i32c(0), ...set(13), OP.end,
            OP.end,
            // if ok && minPx > 0 && dist > 0 && (2*r*focalPx)/dist < minPx -> ok = 0
            ...get(13),
            OP.if_, 0x40,
              ...get(5), ...f32c(0), OP.f32_gt,
              OP.if_, 0x40,
                ...get(22), ...f32c(0), OP.f32_gt,
                OP.if_, 0x40,
                  ...f32c(2), ...get(17), OP.f32_mul, ...get(6), OP.f32_mul, ...get(22), OP.f32_div,
                  ...get(5), OP.f32_lt,
                  OP.if_, 0x40, ...i32c(0), ...set(13), OP.end,
                OP.end,
              OP.end,
            OP.end,
          OP.end,
        OP.end,
        // outMask[i] = ok; vis += ok
        ...get(7), ...get(8), OP.i32_add, ...get(13), ...i32Store8(0),
        ...get(10), ...get(13), OP.i32_add, ...set(10),
        ...get(8), ...i32c(1), OP.i32_add, ...set(8),
        OP.br, 0,
      OP.end,
    OP.end,
    ...get(10),
    OP.end,
  ];

  // ---- Function 1: guideCatmullRom
  // params: 0=guidesPtr, 1=n, 2=m, 3=framePtr, 4=hasFrame, 5=outPtr
  // locals (i32): 6=g, 7=k, 8=row, 9=drow, 10=gp, 11=op, 12=pa, 13=pb, 14=m1
  // locals (f32): 15=x, 16=y, 17=z, 18=dx, 19=dy, 20=dz, 21=sc,
  //               22=ox,23=oy,24=oz, 25=xx,26=xy,27=xz, 28=yx,29=yy,30=yz, 31=zx,32=zy,33=zz
  const fn1Body: number[] = [
    2, 9, T_I32, 19, T_F32,
    ...get(2), ...i32c(1), OP.i32_sub, ...set(14), // m1 = m - 1
    // preload frame if hasFrame
    ...get(4),
    OP.if_, 0x40,
      ...get(3), ...f32Load(0), ...set(22),  ...get(3), ...f32Load(4), ...set(23),  ...get(3), ...f32Load(8), ...set(24),
      ...get(3), ...f32Load(12), ...set(25), ...get(3), ...f32Load(16), ...set(26), ...get(3), ...f32Load(20), ...set(27),
      ...get(3), ...f32Load(24), ...set(28), ...get(3), ...f32Load(28), ...set(29), ...get(3), ...f32Load(32), ...set(30),
      ...get(3), ...f32Load(36), ...set(31), ...get(3), ...f32Load(40), ...set(32), ...get(3), ...f32Load(44), ...set(33),
    OP.end,
    ...i32c(0), ...set(6), // g = 0
    OP.block, 0x40,
      OP.loop, 0x40,
        ...get(6), ...get(1), OP.i32_ge_s, OP.br_if, 1,
        // row = outPtr + (g * 2 * m * 16) = outPtr + ((g * m) << 5)
        ...get(5), ...get(6), ...get(2), OP.i32_mul, ...i32c(5), OP.i32_shl, OP.i32_add, ...tee(8),
        // drow = row + (m << 4)
        ...get(2), ...i32c(4), OP.i32_shl, OP.i32_add, ...set(9),
        // pass 1: points into row
        ...i32c(0), ...set(7),
        OP.block, 0x40,
          OP.loop, 0x40,
            ...get(7), ...get(2), OP.i32_ge_s, OP.br_if, 1,
            // gp = guidesPtr + ((g*m + k) * 12)
            ...get(0), ...get(6), ...get(2), OP.i32_mul, ...get(7), OP.i32_add, ...i32c(12), OP.i32_mul, OP.i32_add, ...tee(10),
            ...f32Load(0), ...set(15),
            ...get(10), ...f32Load(4), ...set(16),
            ...get(10), ...f32Load(8), ...set(17),
            ...get(4),
            OP.if_, 0x40,
              ...get(15), ...get(22), OP.f32_sub, ...set(18),
              ...get(16), ...get(23), OP.f32_sub, ...set(19),
              ...get(17), ...get(24), OP.f32_sub, ...set(20),
              ...get(18), ...get(25), OP.f32_mul, ...get(19), ...get(26), OP.f32_mul, OP.f32_add, ...get(20), ...get(27), OP.f32_mul, OP.f32_add, ...set(15),
              ...get(18), ...get(28), OP.f32_mul, ...get(19), ...get(29), OP.f32_mul, OP.f32_add, ...get(20), ...get(30), OP.f32_mul, OP.f32_add, ...set(16),
              ...get(18), ...get(31), OP.f32_mul, ...get(19), ...get(32), OP.f32_mul, OP.f32_add, ...get(20), ...get(33), OP.f32_mul, OP.f32_add, ...set(17),
            OP.end,
            // op = row + (k << 4)
            ...get(8), ...get(7), ...i32c(4), OP.i32_shl, OP.i32_add, ...tee(11),
            ...get(15), ...f32Store(0),
            ...get(11), ...get(16), ...f32Store(4),
            ...get(11), ...get(17), ...f32Store(8),
            ...get(11), ...f32c(1), ...f32Store(12),
            ...get(7), ...i32c(1), OP.i32_add, ...set(7),
            OP.br, 0,
          OP.end,
        OP.end,
        // pass 2: Catmull-Rom derivatives into drow
        ...i32c(0), ...set(7),
        OP.block, 0x40,
          OP.loop, 0x40,
            ...get(7), ...get(2), OP.i32_ge_s, OP.br_if, 1,
            // pa = row + (max(0, k-1) << 4)
            ...get(7), ...i32c(0), OP.i32_gt_s,
            OP.if_, T_I32, ...get(7), ...i32c(1), OP.i32_sub, OP.else_, ...i32c(0), OP.end,
            ...i32c(4), OP.i32_shl, ...get(8), OP.i32_add, ...set(12),
            // pb = row + (min(m-1, k+1) << 4)
            ...get(7), ...get(14), OP.i32_lt_s,
            OP.if_, T_I32, ...get(7), ...i32c(1), OP.i32_add, OP.else_, ...get(14), OP.end,
            ...i32c(4), OP.i32_shl, ...get(8), OP.i32_add, ...set(13),
            // sc = (k == 0 || k == m-1) ? 1.0 : 0.5
            ...get(7), OP.i32_eqz, ...get(7), ...get(14), OP.i32_eq, OP.i32_add,
            OP.if_, T_F32, ...f32c(1), OP.else_, ...f32c(0.5), OP.end, ...set(21),
            // op = drow + (k << 4)
            ...get(9), ...get(7), ...i32c(4), OP.i32_shl, OP.i32_add, ...tee(11),
            ...get(13), ...f32Load(0), ...get(12), ...f32Load(0), OP.f32_sub, ...get(21), OP.f32_mul, ...f32Store(0),
            ...get(11), ...get(13), ...f32Load(4), ...get(12), ...f32Load(4), OP.f32_sub, ...get(21), OP.f32_mul, ...f32Store(4),
            ...get(11), ...get(13), ...f32Load(8), ...get(12), ...f32Load(8), OP.f32_sub, ...get(21), OP.f32_mul, ...f32Store(8),
            ...get(11), ...f32c(0), ...f32Store(12),
            ...get(7), ...i32c(1), OP.i32_add, ...set(7),
            OP.br, 0,
          OP.end,
        OP.end,
        ...get(6), ...i32c(1), OP.i32_add, ...set(6),
        OP.br, 0,
      OP.end,
    OP.end,
    OP.end,
  ];

  // ---- Function 2: computeNormals
  // params: 0=posPtr, 1=idxPtr, 2=vertCount, 3=idxCount, 4=outNorPtr
  // locals (i32): 5=i, 6=a, 7=b, 8=c, 9=pa, 10=pb, 11=pc, 12=na, 13=nb, 14=nc
  // locals (f32): 15=ax,16=ay,17=az, 18=e1x,19=e1y,20=e1z, 21=e2x,22=e2y,23=e2z, 24=nx,25=ny,26=nz, 27=len
  const fn2Body: number[] = [
    2, 10, T_I32, 13, T_F32,
    // zero outNor (vertCount * 3 floats)
    ...i32c(0), ...set(5),
    ...get(2), ...i32c(3), OP.i32_mul, ...set(6),
    OP.block, 0x40,
      OP.loop, 0x40,
        ...get(5), ...get(6), OP.i32_ge_s, OP.br_if, 1,
        ...get(4), ...get(5), ...i32c(2), OP.i32_shl, OP.i32_add, ...f32c(0), ...f32Store(0),
        ...get(5), ...i32c(1), OP.i32_add, ...set(5),
        OP.br, 0,
      OP.end,
    OP.end,
    // accumulate face cross products
    ...i32c(0), ...set(5),
    OP.block, 0x40,
      OP.loop, 0x40,
        ...get(5), ...get(3), OP.i32_ge_s, OP.br_if, 1,
        ...get(1), ...get(5), ...i32c(2), OP.i32_shl, OP.i32_add, ...tee(9),
        ...i32Load(0), ...i32c(12), OP.i32_mul, ...set(6),
        ...get(9), ...i32Load(4), ...i32c(12), OP.i32_mul, ...set(7),
        ...get(9), ...i32Load(8), ...i32c(12), OP.i32_mul, ...set(8),
        ...get(0), ...get(6), OP.i32_add, ...tee(9), ...f32Load(0), ...set(15),
        ...get(9), ...f32Load(4), ...set(16),
        ...get(9), ...f32Load(8), ...set(17),
        ...get(0), ...get(7), OP.i32_add, ...tee(10),
        ...f32Load(0), ...get(15), OP.f32_sub, ...set(18),
        ...get(10), ...f32Load(4), ...get(16), OP.f32_sub, ...set(19),
        ...get(10), ...f32Load(8), ...get(17), OP.f32_sub, ...set(20),
        ...get(0), ...get(8), OP.i32_add, ...tee(11),
        ...f32Load(0), ...get(15), OP.f32_sub, ...set(21),
        ...get(11), ...f32Load(4), ...get(16), OP.f32_sub, ...set(22),
        ...get(11), ...f32Load(8), ...get(17), OP.f32_sub, ...set(23),
        // n = e1 x e2
        ...get(19), ...get(23), OP.f32_mul, ...get(20), ...get(22), OP.f32_mul, OP.f32_sub, ...set(24),
        ...get(20), ...get(21), OP.f32_mul, ...get(18), ...get(23), OP.f32_mul, OP.f32_sub, ...set(25),
        ...get(18), ...get(22), OP.f32_mul, ...get(19), ...get(21), OP.f32_mul, OP.f32_sub, ...set(26),
        // add to na, nb, nc
        ...get(4), ...get(6), OP.i32_add, ...tee(12), ...get(12), ...f32Load(0), ...get(24), OP.f32_add, ...f32Store(0),
        ...get(12), ...get(12), ...f32Load(4), ...get(25), OP.f32_add, ...f32Store(4),
        ...get(12), ...get(12), ...f32Load(8), ...get(26), OP.f32_add, ...f32Store(8),
        ...get(4), ...get(7), OP.i32_add, ...tee(13), ...get(13), ...f32Load(0), ...get(24), OP.f32_add, ...f32Store(0),
        ...get(13), ...get(13), ...f32Load(4), ...get(25), OP.f32_add, ...f32Store(4),
        ...get(13), ...get(13), ...f32Load(8), ...get(26), OP.f32_add, ...f32Store(8),
        ...get(4), ...get(8), OP.i32_add, ...tee(14), ...get(14), ...f32Load(0), ...get(24), OP.f32_add, ...f32Store(0),
        ...get(14), ...get(14), ...f32Load(4), ...get(25), OP.f32_add, ...f32Store(4),
        ...get(14), ...get(14), ...f32Load(8), ...get(26), OP.f32_add, ...f32Store(8),
        ...get(5), ...i32c(3), OP.i32_add, ...set(5),
        OP.br, 0,
      OP.end,
    OP.end,
    // normalize each vertex normal
    ...i32c(0), ...set(5),
    OP.block, 0x40,
      OP.loop, 0x40,
        ...get(5), ...get(2), OP.i32_ge_s, OP.br_if, 1,
        ...get(4), ...get(5), ...i32c(12), OP.i32_mul, OP.i32_add, ...tee(12),
        ...f32Load(0), ...set(24),
        ...get(12), ...f32Load(4), ...set(25),
        ...get(12), ...f32Load(8), ...set(26),
        ...get(24), ...get(24), OP.f32_mul,
        ...get(25), ...get(25), OP.f32_mul, OP.f32_add,
        ...get(26), ...get(26), OP.f32_mul, OP.f32_add,
        OP.f32_sqrt, ...tee(27), ...f32c(1e-20), OP.f32_gt,
        OP.if_, 0x40,
          ...f32c(1), ...get(27), OP.f32_div, ...set(27),
          ...get(12), ...get(24), ...get(27), OP.f32_mul, ...f32Store(0),
          ...get(12), ...get(25), ...get(27), OP.f32_mul, ...f32Store(4),
          ...get(12), ...get(26), ...get(27), OP.f32_mul, ...f32Store(8),
        OP.else_,
          ...get(12), ...f32c(0), ...f32Store(0),
          ...get(12), ...f32c(1), ...f32Store(4),
          ...get(12), ...f32c(0), ...f32Store(8),
        OP.end,
        ...get(5), ...i32c(1), OP.i32_add, ...set(5),
        OP.br, 0,
      OP.end,
    OP.end,
    OP.end,
  ];

  const code = [
    3,
    ...uleb(fn0Body.length), ...fn0Body,
    ...uleb(fn1Body.length), ...fn1Body,
    ...uleb(fn2Body.length), ...fn2Body,
  ];

  return new Uint8Array([
    0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00,
    ...section(1, types),
    ...section(3, funcs),
    ...section(5, mem),
    ...section(7, exportsSec),
    ...section(10, code),
  ]);
}

let _wasm: WasmExports | null = null;
let _tried = false;

function getWasm(): WasmExports | null {
  if (_tried) return _wasm;
  _tried = true;
  if (typeof WebAssembly === "undefined") return null;
  try {
    const mod = new WebAssembly.Module(buildWasmBytes());
    const inst = new WebAssembly.Instance(mod);
    _wasm = inst.exports as unknown as WasmExports;
  } catch {
    _wasm = null;
  }
  return _wasm;
}

function ensureBytes(wasm: WasmExports, needBytes: number): void {
  const cur = wasm.memory.buffer.byteLength;
  if (needBytes <= cur) return;
  const pages = Math.ceil((needBytes - cur) / 65536);
  wasm.memory.grow(pages);
}

/** True when the embedded WebAssembly bulk kernels compiled and are active. */
export function wasmKernelsReady(): boolean {
  return getWasm() !== null;
}

/**
 * Batch frustum + distance + screen-pixel culling of N spheres `[cx, cy, cz, r]` against
 * 6 frustum planes `[nx, ny, nz, c]`. Writes 1 (visible) / 0 (culled) to `outMask` and returns visible count.
 */
export function batchFrustumCullSpheres(
  spheres: Float32Array,
  count: number,
  planes: Float32Array,
  camPos: readonly [number, number, number],
  maxDist: number,
  minPx: number,
  focalPx: number,
  outMask: Uint8Array,
): number {
  const wasm = getWasm();
  if (wasm && count >= 16) {
    const spBytes = count * 16;
    const plOff = spBytes;
    const camOff = plOff + 96;
    const maskOff = camOff + 16;
    ensureBytes(wasm, maskOff + count);
    const f32 = new Float32Array(wasm.memory.buffer);
    const u8 = new Uint8Array(wasm.memory.buffer);
    f32.set(spheres.subarray(0, count * 4), 0);
    f32.set(planes.subarray(0, 24), plOff >> 2);
    const ci = camOff >> 2;
    f32[ci] = camPos[0]; f32[ci + 1] = camPos[1]; f32[ci + 2] = camPos[2];
    const vis = wasm.cullSpheres(0, count, plOff, camOff, maxDist, minPx, focalPx, maskOff);
    outMask.set(u8.subarray(maskOff, maskOff + count), 0);
    return vis;
  }
  // Exact JS fallback (and tiny counts where copy overhead exceeds compute)
  let vis = 0;
  const cx0 = camPos[0], cy0 = camPos[1], cz0 = camPos[2];
  const doDist = maxDist > 0 || minPx > 0;
  for (let i = 0; i < count; i++) {
    const o = i * 4;
    const x = spheres[o]!, y = spheres[o + 1]!, z = spheres[o + 2]!, r = spheres[o + 3]!, nr = -r;
    let ok = 1;
    for (let p = 0; p < 24; p += 4) {
      if (planes[p]! * x + planes[p + 1]! * y + planes[p + 2]! * z + planes[p + 3]! < nr) { ok = 0; break; }
    }
    if (ok && doDist) {
      const dx = x - cx0, dy = y - cy0, dz = z - cz0;
      const dist = Math.sqrt(dx * dx + dy * dy + dz * dz) - r;
      if (maxDist > 0 && dist > maxDist) ok = 0;
      else if (minPx > 0 && dist > 0 && (2 * r * focalPx) / dist < minPx) ok = 0;
    }
    outMask[i] = ok;
    vis += ok;
  }
  return vis;
}

export interface GuideFrameLike {
  readonly o: readonly [number, number, number];
  readonly x: readonly [number, number, number];
  readonly y: readonly [number, number, number];
  readonly z: readonly [number, number, number];
}

/**
 * Transform `n × m` spline guide points into `frame` (optional) and write RGBA32F point rows (2g)
 * + Catmull-Rom derivative rows (2g+1) into `outRgba` using the WASM kernel.
 */
export function batchGuideCatmullRom(
  guides: Float32Array,
  n: number,
  m: number,
  frame: GuideFrameLike | null,
  outRgba: Float32Array,
): void {
  const wasm = getWasm();
  const ptFloats = n * m * 3;
  const outFloats = n * m * 8;
  if (wasm && n * m >= 32) {
    const frameOff = ((ptFloats * 4 + 15) & ~15);
    const outOff = frameOff + 64;
    ensureBytes(wasm, outOff + outFloats * 4);
    const f32 = new Float32Array(wasm.memory.buffer);
    f32.set(guides.subarray(0, ptFloats), 0);
    if (frame) {
      const fi = frameOff >> 2;
      f32[fi] = frame.o[0]; f32[fi + 1] = frame.o[1]; f32[fi + 2] = frame.o[2];
      f32[fi + 3] = frame.x[0]; f32[fi + 4] = frame.x[1]; f32[fi + 5] = frame.x[2];
      f32[fi + 6] = frame.y[0]; f32[fi + 7] = frame.y[1]; f32[fi + 8] = frame.y[2];
      f32[fi + 9] = frame.z[0]; f32[fi + 10] = frame.z[1]; f32[fi + 11] = frame.z[2];
    }
    wasm.guideCatmullRom(0, n, m, frameOff, frame ? 1 : 0, outOff);
    outRgba.set(f32.subarray(outOff >> 2, (outOff >> 2) + outFloats), 0);
    return;
  }
  for (let g = 0; g < n; g++) {
    const row = g * 2 * m * 4, drow = row + m * 4;
    for (let k = 0; k < m; k++) {
      const i = (g * m + k) * 3;
      let x = guides[i]!, y = guides[i + 1]!, z = guides[i + 2]!;
      if (frame) {
        const dx = x - frame.o[0], dy = y - frame.o[1], dz = z - frame.o[2];
        x = dx * frame.x[0] + dy * frame.x[1] + dz * frame.x[2];
        y = dx * frame.y[0] + dy * frame.y[1] + dz * frame.y[2];
        z = dx * frame.z[0] + dy * frame.z[1] + dz * frame.z[2];
      }
      const o = row + k * 4;
      outRgba[o] = x; outRgba[o + 1] = y; outRgba[o + 2] = z; outRgba[o + 3] = 1;
    }
    for (let k = 0; k < m; k++) {
      const a = row + Math.max(0, k - 1) * 4, b = row + Math.min(m - 1, k + 1) * 4;
      const s = k === 0 || k === m - 1 ? 1 : 0.5;
      const o = drow + k * 4;
      outRgba[o] = (outRgba[b]! - outRgba[a]!) * s;
      outRgba[o + 1] = (outRgba[b + 1]! - outRgba[a + 1]!) * s;
      outRgba[o + 2] = (outRgba[b + 2]! - outRgba[a + 2]!) * s;
      outRgba[o + 3] = 0;
    }
  }
}

/**
 * Area-weighted smooth vertex normals for an indexed triangle mesh in WASM linear memory.
 */
export function batchComputeNormals(
  positions: Float32Array,
  indices: Uint32Array,
  outNormals: Float32Array,
): void {
  const vertCount = (positions.length / 3) | 0;
  const idxCount = indices.length;
  const wasm = getWasm();
  if (wasm && vertCount >= 64) {
    const posBytes = vertCount * 12;
    const idxOff = (posBytes + 15) & ~15;
    const norOff = (idxOff + idxCount * 4 + 15) & ~15;
    ensureBytes(wasm, norOff + posBytes);
    const f32 = new Float32Array(wasm.memory.buffer);
    const u32 = new Uint32Array(wasm.memory.buffer);
    f32.set(positions.subarray(0, vertCount * 3), 0);
    u32.set(indices, idxOff >> 2);
    wasm.computeNormals(0, idxOff, vertCount, idxCount, norOff);
    outNormals.set(f32.subarray(norOff >> 2, (norOff >> 2) + vertCount * 3), 0);
    return;
  }
  outNormals.fill(0, 0, vertCount * 3);
  for (let i = 0; i < idxCount; i += 3) {
    const a = indices[i]! * 3, b = indices[i + 1]! * 3, c = indices[i + 2]! * 3;
    const ax = positions[a]!, ay = positions[a + 1]!, az = positions[a + 2]!;
    const e1x = positions[b]! - ax, e1y = positions[b + 1]! - ay, e1z = positions[b + 2]! - az;
    const e2x = positions[c]! - ax, e2y = positions[c + 1]! - ay, e2z = positions[c + 2]! - az;
    const nx = e1y * e2z - e1z * e2y, ny = e1z * e2x - e1x * e2z, nz = e1x * e2y - e1y * e2x;
    outNormals[a]! += nx; outNormals[a + 1]! += ny; outNormals[a + 2]! += nz;
    outNormals[b]! += nx; outNormals[b + 1]! += ny; outNormals[b + 2]! += nz;
    outNormals[c]! += nx; outNormals[c + 1]! += ny; outNormals[c + 2]! += nz;
  }
  for (let i = 0; i < vertCount * 3; i += 3) {
    const nx = outNormals[i]!, ny = outNormals[i + 1]!, nz = outNormals[i + 2]!;
    const l = Math.sqrt(nx * nx + ny * ny + nz * nz);
    if (l > 1e-20) { const inv = 1 / l; outNormals[i] = nx * inv; outNormals[i + 1] = ny * inv; outNormals[i + 2] = nz * inv; }
    else { outNormals[i] = 0; outNormals[i + 1] = 1; outNormals[i + 2] = 0; }
  }
}
