// KEEL optimize: the covered-layer ray kernel in C++ (Emscripten, wasm SIMD). Same algorithm and answer as
// src/occlusion.ts jsKernel.classify: per inner triangle, 1 if any sample ray escapes the occluder grid.
// No libc, no imports: a bump allocator over linear memory, grown with memory.grow.
// Build: packages/optimize/native/build.sh (emcc -O3 -msimd128). Threads are left out: they need a
// cross-origin-isolated page (COOP/COEP), which the SKYWAY site does not serve.
#include <wasm_simd128.h>
#include <stdint.h>

extern "C" {
extern unsigned char __heap_base;
static uintptr_t heap_top = 0;

__attribute__((export_name("reset"))) void reset() { heap_top = (uintptr_t)&__heap_base; }
__attribute__((export_name("alloc"))) void* alloc(uint32_t bytes) {
  if (!heap_top) reset();
  uintptr_t p = (heap_top + 15) & ~(uintptr_t)15;
  uintptr_t end = p + bytes;
  uintptr_t have = __builtin_wasm_memory_size(0) * 65536u;
  if (end > have) {
    uintptr_t need = (end - have + 65535u) / 65536u;
    if (__builtin_wasm_memory_grow(0, need) == (uintptr_t)-1) return 0;
  }
  heap_top = end;
  return (void*)p;
}

static inline float fabsf_(float x) { return x < 0 ? -x : x; }
static inline float sqrtf_(float x) { return __builtin_sqrtf(x); }
static inline int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

struct Grid {
  const float* tris; float lo[3]; float cell; int n[3]; const int32_t* start; const int32_t* list;
};

// 4 triangles at once (SIMD Moller-Trumbore); returns true on any hit with t > 1e-6
static inline bool hit4(const Grid& g, const int32_t* ids, int cnt, float ox, float oy, float oz, float dx, float dy, float dz) {
  float a[9][4];
  for (int l = 0; l < 4; l++) {
    const float* T = g.tris + (l < cnt ? ids[l] : ids[0]) * 9;
    for (int k = 0; k < 9; k++) a[k][l] = T[k];
  }
  v128_t ax = wasm_v128_load(a[0]), ay = wasm_v128_load(a[1]), az = wasm_v128_load(a[2]);
  v128_t e1x = wasm_f32x4_sub(wasm_v128_load(a[3]), ax), e1y = wasm_f32x4_sub(wasm_v128_load(a[4]), ay), e1z = wasm_f32x4_sub(wasm_v128_load(a[5]), az);
  v128_t e2x = wasm_f32x4_sub(wasm_v128_load(a[6]), ax), e2y = wasm_f32x4_sub(wasm_v128_load(a[7]), ay), e2z = wasm_f32x4_sub(wasm_v128_load(a[8]), az);
  v128_t Dx = wasm_f32x4_splat(dx), Dy = wasm_f32x4_splat(dy), Dz = wasm_f32x4_splat(dz);
  v128_t qx = wasm_f32x4_sub(wasm_f32x4_mul(Dy, e2z), wasm_f32x4_mul(Dz, e2y));
  v128_t qy = wasm_f32x4_sub(wasm_f32x4_mul(Dz, e2x), wasm_f32x4_mul(Dx, e2z));
  v128_t qz = wasm_f32x4_sub(wasm_f32x4_mul(Dx, e2y), wasm_f32x4_mul(Dy, e2x));
  v128_t det = wasm_f32x4_add(wasm_f32x4_add(wasm_f32x4_mul(e1x, qx), wasm_f32x4_mul(e1y, qy)), wasm_f32x4_mul(e1z, qz));
  v128_t okDet = wasm_f32x4_gt(wasm_f32x4_abs(det), wasm_f32x4_splat(1e-12f));
  v128_t inv = wasm_f32x4_div(wasm_f32x4_splat(1.f), det);
  v128_t sx = wasm_f32x4_sub(wasm_f32x4_splat(ox), ax), sy = wasm_f32x4_sub(wasm_f32x4_splat(oy), ay), sz = wasm_f32x4_sub(wasm_f32x4_splat(oz), az);
  v128_t u = wasm_f32x4_mul(wasm_f32x4_add(wasm_f32x4_add(wasm_f32x4_mul(sx, qx), wasm_f32x4_mul(sy, qy)), wasm_f32x4_mul(sz, qz)), inv);
  v128_t rx = wasm_f32x4_sub(wasm_f32x4_mul(sy, e1z), wasm_f32x4_mul(sz, e1y));
  v128_t ry = wasm_f32x4_sub(wasm_f32x4_mul(sz, e1x), wasm_f32x4_mul(sx, e1z));
  v128_t rz = wasm_f32x4_sub(wasm_f32x4_mul(sx, e1y), wasm_f32x4_mul(sy, e1x));
  v128_t v = wasm_f32x4_mul(wasm_f32x4_add(wasm_f32x4_add(wasm_f32x4_mul(Dx, rx), wasm_f32x4_mul(Dy, ry)), wasm_f32x4_mul(Dz, rz)), inv);
  v128_t t = wasm_f32x4_mul(wasm_f32x4_add(wasm_f32x4_add(wasm_f32x4_mul(e2x, rx), wasm_f32x4_mul(e2y, ry)), wasm_f32x4_mul(e2z, rz)), inv);
  v128_t zero = wasm_f32x4_splat(0.f), one = wasm_f32x4_splat(1.f);
  v128_t m = wasm_v128_and(okDet, wasm_f32x4_ge(u, zero));
  m = wasm_v128_and(m, wasm_f32x4_le(u, one));
  m = wasm_v128_and(m, wasm_f32x4_ge(v, zero));
  m = wasm_v128_and(m, wasm_f32x4_le(wasm_f32x4_add(u, v), one));
  m = wasm_v128_and(m, wasm_f32x4_gt(t, wasm_f32x4_splat(1e-6f)));
  return wasm_v128_any_true(m);
}

static bool occluded(const Grid& g, float ox, float oy, float oz, float dx, float dy, float dz) {
  float o[3] = {ox, oy, oz}, d[3] = {dx, dy, dz};
  float t0 = 0.f, t1 = 3.4e38f;
  for (int c = 0; c < 3; c++) {
    float lo = g.lo[c], hi = lo + g.n[c] * g.cell;
    if (fabsf_(d[c]) < 1e-12f) { if (o[c] < lo || o[c] > hi) return false; continue; }
    float a = (lo - o[c]) / d[c], b = (hi - o[c]) / d[c];
    if (a > b) { float s = a; a = b; b = s; }
    if (a > t0) t0 = a; if (b < t1) t1 = b;
    if (t0 > t1) return false;
  }
  int i[3], s[3]; float tm[3], td[3];
  for (int c = 0; c < 3; c++) {
    float p = o[c] + d[c] * t0;
    i[c] = clampi((int)__builtin_floorf((p - g.lo[c]) / g.cell), 0, g.n[c] - 1);
    s[c] = d[c] > 0 ? 1 : -1;
    if (fabsf_(d[c]) < 1e-12f) { tm[c] = 3.4e38f; td[c] = 3.4e38f; }
    else { float nb = g.lo[c] + (i[c] + (s[c] > 0 ? 1 : 0)) * g.cell; tm[c] = (nb - o[c]) / d[c]; td[c] = g.cell / fabsf_(d[c]); }
  }
  for (;;) {
    int ci = (i[0] * g.n[1] + i[1]) * g.n[2] + i[2];
    for (int k = g.start[ci], e = g.start[ci + 1]; k < e; k += 4) {
      int cnt = e - k < 4 ? e - k : 4;
      if (hit4(g, g.list + k, cnt, ox, oy, oz, dx, dy, dz)) return true;
    }
    int c = tm[0] < tm[1] ? (tm[0] < tm[2] ? 0 : 2) : (tm[1] < tm[2] ? 1 : 2);
    i[c] += s[c];
    if (i[c] < 0 || i[c] >= g.n[c]) return false;
    tm[c] += td[c];
  }
}

// grid: tris (9 f32 each), lo[3], cell, n[3] (i32), start (ncells+1 i32), list (i32)
__attribute__((export_name("classify")))
void classify(const float* tris, const float* lo, float cell, const int32_t* n, const int32_t* start, const int32_t* list,
              const float* inner, int32_t nT, const float* dirs, int32_t nd, float margin, int32_t oneSided, uint8_t* out) {
  Grid g; g.tris = tris; g.lo[0] = lo[0]; g.lo[1] = lo[1]; g.lo[2] = lo[2]; g.cell = cell; g.n[0] = n[0]; g.n[1] = n[1]; g.n[2] = n[2]; g.start = start; g.list = list;
  float S[12];
  for (int t = 0; t < nT; t++) {
    const float* b = inner + t * 9;
    float e1x = b[3] - b[0], e1y = b[4] - b[1], e1z = b[5] - b[2], e2x = b[6] - b[0], e2y = b[7] - b[1], e2z = b[8] - b[2];
    float nx = e1y * e2z - e1z * e2y, ny = e1z * e2x - e1x * e2z, nz = e1x * e2y - e1y * e2x;
    float nl = sqrtf_(nx * nx + ny * ny + nz * nz);
    if (nl < 1e-14f) { out[t] = 1; continue; }
    nx /= nl; ny /= nl; nz /= nl;
    float cx = (b[0] + b[3] + b[6]) / 3.f, cy = (b[1] + b[4] + b[7]) / 3.f, cz = (b[2] + b[5] + b[8]) / 3.f;
    S[0] = cx; S[1] = cy; S[2] = cz;
    for (int k = 0; k < 3; k++) {
      float x = b[k * 3] - cx, y = b[k * 3 + 1] - cy, z = b[k * 3 + 2] - cz, l = sqrtf_(x * x + y * y + z * z);
      if (l <= 0) l = 1;
      float sc = (l + margin) / l;
      S[3 + k * 3] = cx + x * sc; S[4 + k * 3] = cy + y * sc; S[5 + k * 3] = cz + z * sc;
    }
    uint8_t vis = 0;
    for (int di = 0; di < nd && !vis; di++) {
      float dx = dirs[di * 3], dy = dirs[di * 3 + 1], dz = dirs[di * 3 + 2];
      if (oneSided && dx * nx + dy * ny + dz * nz <= 0.02f) continue;
      for (int s = 0; s < 4; s++) {
        float ox = S[s * 3] + dx * 2e-4f, oy = S[s * 3 + 1] + dy * 2e-4f, oz = S[s * 3 + 2] + dz * 2e-4f;
        if (!occluded(g, ox, oy, oz, dx, dy, dz)) { vis = 1; break; }
      }
    }
    out[t] = vis;
  }
}
}
