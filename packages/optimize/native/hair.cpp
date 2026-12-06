// KEEL optimize: hair guide simulation kernel in C++ (Emscripten, wasm SIMD).
// Implements HairSim::integrate (Verlet + cohesion + cabin wind + gather + styling + length/bend constraints +
// DFTL follow-the-leader + bandGather + bendLimit + repel + two-pass collision against head/skull/ears/temples/
// capsules/torso spheres/collar/shell capsules/seat/headliner/window) matching skyway/src/hair.ts JS fallback.
// Freestanding (-nostdlib): no libc/libm imports; math helpers use double-precision polynomials where exact.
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

static inline float sqrtf_(float x) { return __builtin_sqrtf(x); }
static inline float fabsf_(float x) { return __builtin_fabsf(x); }
static inline double sqrtd_(double x) { return __builtin_sqrt(x); }
static inline double fabsd_(double x) { return __builtin_fabs(x); }
static inline double floord_(double x) { return __builtin_floor(x); }

static inline double sstepd(double a, double b, double x) {
  double t = (x - a) / (b - a);
  if (t < 0.0) t = 0.0; else if (t > 1.0) t = 1.0;
  return t * t * (3.0 - 2.0 * t);
}
static inline float sstepf(float a, float b, float x) {
  float t = (x - a) / (b - a);
  if (t < 0.0f) t = 0.0f; else if (t > 1.0f) t = 1.0f;
  return t * t * (3.0f - 2.0f * t);
}
static inline float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

// Freestanding trig/exp/log/pow (double precision for trig & pow -> matches JS Math.* to ~1e-11)
static constexpr double PI_D = 3.14159265358979323846;
static constexpr double TAU_D = 6.28318530717958647692;
static constexpr double HALF_PI_D = 1.57079632679489661923;

static double sin_d(double x) {
  // Range-reduce to [-pi, pi]
  x = x - TAU_D * floord_((x + PI_D) / TAU_D);
  if (x > HALF_PI_D) x = PI_D - x;
  else if (x < -HALF_PI_D) x = -PI_D - x;
  double x2 = x * x;
  // Degree-11 minimax-like Taylor over [-pi/2, pi/2]
  return x * (1.0 + x2 * (-1.6666666666666666e-1 + x2 * (8.333333333333333e-3
    + x2 * (-1.984126984126984e-4 + x2 * (2.755731922398589e-6 - 2.505210838544172e-8 * x2)))));
}
static double cos_d(double x) { return sin_d(x + HALF_PI_D); }
static inline float sin_f(double x) { return (float)sin_d(x); }
static inline float cos_f(double x) { return (float)cos_d(x); }

static double atan_d(double z) {
  // Reduce |z| <= 1 via identity atan(z) = pi/4 + atan((z-1)/(z+1)) for z > tan(pi/8)
  bool neg = z < 0.0;
  if (neg) z = -z;
  double base = 0.0;
  if (z > 1.0) { base = HALF_PI_D; z = -1.0 / z; }
  if (z > 0.41421356237309503) {
    base += 0.7853981633974483;
    z = (z - 1.0) / (z + 1.0);
  }
  double z2 = z * z;
  double r = z * (1.0 + z2 * (-0.3333333333333333 + z2 * (0.2 - z2 * (0.14285714285714285
    + z2 * (-0.1111111111111111 + z2 * (0.09090909090909091 - 0.07692307692307693 * z2))))));
  double res = base + r;
  return neg ? -res : res;
}
static double atan2_d(double y, double x) {
  if (x > 0.0) return atan_d(y / x);
  if (x < 0.0) return y >= 0.0 ? atan_d(y / x) + PI_D : atan_d(y / x) - PI_D;
  if (y > 0.0) return HALF_PI_D;
  if (y < 0.0) return -HALF_PI_D;
  return 0.0;
}
static double acos_d(double x) {
  if (x <= -1.0) return PI_D;
  if (x >= 1.0) return 0.0;
  return atan2_d(sqrtd_(1.0 - x * x), x);
}
static double exp_d(double x) {
  if (x < -700.0) return 0.0;
  if (x > 700.0) return 1e300;
  constexpr double LOG2E = 1.4426950408889634;
  constexpr double LN2 = 0.6931471805599453;
  double kf = floord_(x * LOG2E + 0.5);
  int k = (int)kf;
  double r = x - kf * LN2;
  double r2 = r * r;
  double p = 1.0 + r + r2 * (0.5 + r * (1.6666666666666666e-1 + r * (4.1666666666666664e-2
    + r * (8.333333333333333e-3 + r * (1.388888888888889e-3 + 1.984126984126984e-4 * r)))));
  union { uint64_t u; double d; } sc;
  int ek = k + 1023;
  if (ek <= 0) return 0.0;
  if (ek >= 2047) return 1e300;
  sc.u = (uint64_t)ek << 52;
  return p * sc.d;
}
static double log_d(double x) {
  if (x <= 0.0) return -1e300;
  union { double d; uint64_t u; } u = { x };
  int e = (int)(u.u >> 52) - 1023;
  u.u = (u.u & 0x000fffffffffffffull) | (1023ull << 52);
  double m = u.d;
  if (m > 1.4142135623730951) { m *= 0.5; e += 1; }
  double t = (m - 1.0) / (m + 1.0), t2 = t * t;
  double l = 2.0 * t * (1.0 + t2 * (0.3333333333333333 + t2 * (0.2 + t2 * (0.14285714285714285
    + t2 * (0.1111111111111111 + 0.09090909090909091 * t2)))));
  return l + e * 0.6931471805599453;
}
static double pow_d(double a, double b) { return a <= 0.0 ? 0.0 : exp_d(b * log_d(a)); }

struct SimSlot {
  int32_t n, m, TS, nEars, nTseg, skullTh, skullPh;
  float *pos, *prev, *vel, *cAcc, *cFr;
  float *seg, *segT, *windK, *phase, *gv;
  float *rootL, *p1L, *d1L, *tailDir, *tiePath, *tieLen, *kt;
  float *styleTarget, *styleDir;
  int32_t *nbr, *tieK;
  float *ears, *tseg, *skullR;
  float *stepF; // scratch & parameter transfer buffer
};

__attribute__((export_name("create_sim"))) SimSlot* create_sim(
    int32_t n, int32_t m, int32_t TS, int32_t nEars, int32_t nTseg, int32_t th, int32_t ph) {
  SimSlot* s = (SimSlot*)alloc(sizeof(SimSlot));
  if (!s) return 0;
  s->n = n; s->m = m; s->TS = TS; s->nEars = nEars; s->nTseg = nTseg; s->skullTh = th; s->skullPh = ph;
  int32_t V = n * m;
  s->pos = (float*)alloc(V * 3 * 4);
  s->prev = (float*)alloc(V * 3 * 4);
  s->vel = (float*)alloc(V * 3 * 4);
  s->cAcc = (float*)alloc(V * 3 * 4);
  s->cFr = (float*)alloc(V * 4);
  s->seg = (float*)alloc(n * 4);
  s->segT = (float*)alloc(n * 4);
  s->windK = (float*)alloc(n * 4);
  s->phase = (float*)alloc(n * 4);
  s->gv = (float*)alloc(n * 2 * 4);
  s->rootL = (float*)alloc(n * 3 * 4);
  s->p1L = (float*)alloc(n * 3 * 4);
  s->d1L = (float*)alloc(n * 3 * 4);
  s->tailDir = (float*)alloc(n * 3 * 4);
  s->tiePath = (float*)alloc(n * TS * 3 * 4);
  s->tieLen = (float*)alloc(n * TS * 4);
  s->kt = (float*)alloc(m * 4 * 4);
  s->styleTarget = (float*)alloc(n * 3 * 4);
  s->styleDir = (float*)alloc(n * 3 * 4);
  s->nbr = (int32_t*)alloc(n * 6 * 4);
  s->tieK = (int32_t*)alloc(n * 4);
  s->ears = (float*)alloc((nEars > 0 ? nEars * 6 : 1) * 4);
  s->tseg = (float*)alloc((nTseg > 0 ? nTseg * 6 : 1) * 4);
  s->skullR = (float*)alloc((th * ph > 0 ? th * ph : 1) * 4);
  s->stepF = (float*)alloc(512 * 4);
  if (!s->stepF) return 0;
  for (int i = 0; i < m; i++) {
    s->kt[i * 4 + 0] = (float)cos_d(0.55 * i);
    s->kt[i * 4 + 1] = (float)sin_d(0.55 * i);
    s->kt[i * 4 + 2] = (float)cos_d(0.95 * i);
    s->kt[i * 4 + 3] = (float)sin_d(0.95 * i);
  }
  return s;
}

__attribute__((export_name("sim_ptr"))) void* sim_ptr(SimSlot* s, int32_t which) {
  switch (which) {
    case 0: return s->pos;
    case 1: return s->prev;
    case 2: return s->segT;
    case 3: return s->windK;
    case 4: return s->phase;
    case 5: return s->gv;
    case 6: return s->rootL;
    case 7: return s->p1L;
    case 8: return s->d1L;
    case 9: return s->tailDir;
    case 10: return s->tiePath;
    case 11: return s->tieLen;
    case 12: return s->nbr;
    case 13: return s->tieK;
    case 14: return s->ears;
    case 15: return s->tseg;
    case 16: return s->skullR;
    case 17: return s->stepF;
    default: return 0;
  }
}

// Bounds & step scalar block offsets inside stepF[0..511]:
// [0..11]:  head frame (o,x,y,z)
// [12..23]: torso frame (o,x,y,z)
// [24..26]: gravity (gx,gy,gz)
// [27..29]: frameV (fvx,fvy,fvz) -- already * DT or in m/s? We'll match hair.ts: stepF holds raw m/s frameV!
// [30..38]: wt[0..8]
// [39]: t (seconds), [40]: speed, [41]: open, [42]: tie, [43]: roof, [44]: air
// [45]: dragK, [46]: keep, [47]: coh, [48]: ftlK, [49]: gust
// [50]: live (0/1), [51]: steps, [52]: shellAll, [53]: shStep (0/1), [54]: shCheck (0/1)
// [55..56]: sill[0,1], [57]: roofY
// [58..64]: seat { x, cushionTop, backAngle, backY, backZ, backHalfDepth, headrest }
// [65..70]: headEll { cx, cy, cz, rx, ry, rz }
// [71..73]: skullC { x, y, z }, [74]: hasSkull (0/1)
// [75]: noCollar (0/1), [76]: standingBack (0/1), [77..79]: tieP { x, y, z }
// [80]: hairLenK, [81]: nc (0..4), [82..113]: caps[4*8] (ax,ay,az, bx,by,bz, r, invL2)
// [114]: shn (0..16), [115]: shFr, [116]: shSweeps, [117]: shMeasure, [118]: seatFr, [119]: seatTol
// [120..231]: shLocal[16*7] (local torso caps: a, b, r)
// [232..247]: shCMax[16]
// Outputs written back to stepF[256..263]:
// [256]: shellDepth, [257]: shellBelow, [258]: shellPressed
// [259]: seatTrapDepth, [260]: seatBelow, [261]: seatDepth
// [262]: shellTestsAdded, [263]: shellTuckedAdded

static inline float faceX_f(float y) {
  return 0.071f + 0.007f * sstepf(0.03f, -0.01f, y) + 0.01f * sstepf(-0.02f, -0.08f, y);
}

static float skull_r(const SimSlot* s, float cx, float cy, float cz, float dx, float dy, float dz) {
  float l = sqrtf_(dx * dx + dy * dy + dz * dz);
  if (l < 1e-9f) l = 1e-9f;
  int TH = s->skullTh, PH = s->skullPh;
  double t = (acos_d((double)clampf(dy / l, -1.0f, 1.0f)) / PI_D) * TH - 0.5;
  double p = ((atan2_d((double)dx, (double)dz) + PI_D) / TAU_D) * PH - 0.5;
  int i0 = (int)floord_(t); if (i0 < 0) i0 = 0; if (i0 >= TH) i0 = TH - 1;
  int i1 = i0 + 1 < TH ? i0 + 1 : TH - 1;
  double ft = t - i0; if (ft < 0.0) ft = 0.0; else if (ft > 1.0) ft = 1.0;
  int jp = (int)floord_(p);
  int j0 = ((jp % PH) + PH) % PH;
  int j1 = (j0 + 1) % PH;
  double fp = p - jp;
  const float* R = s->skullR;
  float a = R[i0 * PH + j0], b = R[i0 * PH + j1], c = R[i1 * PH + j0], d = R[i1 * PH + j1];
  if (!(a > 0.0f && b > 0.0f && c > 0.0f && d > 0.0f)) return 0.0f;
  return (float)((a * (1.0 - fp) + b * fp) * (1.0 - ft) + (c * (1.0 - fp) + d * fp) * ft);
}

static inline float sdRBox(float px, float py, float pz, float cx, float cy, float cz, float hx, float hy, float hz, float r) {
  float dx = fabsf_(px - cx) - hx + r, dy = fabsf_(py - cy) - hy + r, dz = fabsf_(pz - cz) - hz + r;
  float ox = dx > 0.0f ? dx : 0.0f, oy = dy > 0.0f ? dy : 0.0f, oz = dz > 0.0f ? dz : 0.0f;
  float m = dx > dy ? (dx > dz ? dx : dz) : (dy > dz ? dy : dz);
  return sqrtf_(ox * ox + oy * oy + oz * oz) + (m < 0.0f ? m : 0.0f) - r;
}

static inline float seatPartFast(float sx, float backY, float backZ, float hr, float c, float sn, float cy0, int i, float x, float y, float z) {
  float lx = x - sx;
  if (i < 2) {
    float qy = y - cy0 - (i == 1 ? 0.06f : 0.0f), qz = z + 0.02f;
    float a = qy * 0.9968f + qz * 0.07991f, b = -qy * 0.07991f + qz * 0.9968f;
    return i == 0 ? sdRBox(lx, a, b, 0, 0, 0, 0.23f, 0.06f, 0.25f, 0.04f)
                  : sdRBox(fabsf_(lx), a, b, 0.2f, 0, 0, 0.035f, 0.05f, 0.23f, 0.03f);
  }
  float oy = y - backY, oz = z - backZ, ly = oy * c - oz * sn, lz = oy * sn + oz * c;
  if (i == 2) return sdRBox(lx, ly, lz, 0, -0.02f, 0, 0.23f, 0.29f, 0.06f, 0.04f);
  if (i == 3) return sdRBox(fabsf_(lx), ly, lz, 0.2f, -0.04f, 0.03f, 0.04f, 0.25f, 0.07f, 0.03f);
  return sdRBox(lx, ly, lz, 0, 0.33f + hr, 0, 0.13f, 0.075f, 0.05f, 0.04f);
}

static inline float seatSdfFast(float sx, float backY, float backZ, float hr, float c, float sn, float cy0, float x, float y, float z) {
  float lx = x - sx;
  if (lx > 0.4f || lx < -0.4f || y < 0.16f) return 1.0f;
  float oy = y - backY, oz = z - backZ, ly = oy * c - oz * sn, lz = oy * sn + oz * c;
  float ax = fabsf_(lx) - 0.245f;
  float m1 = lz - 0.105f;
  float lyh = ly - 0.415f - hr; if (lyh > m1) m1 = lyh;
  if (ax > m1) m1 = ax;
  float m2 = y - cy0 - 0.13f; if (ax > m2) m2 = ax;
  float lb = m1 < m2 ? m1 : m2;
  if (lb > 0.03f) return lb;
  float d = 1.0f;
  if (y - cy0 < 0.17f) {
    const float ca = 0.99680f, sa = 0.07991f;
    float qy = y - cy0, qz = z + 0.02f;
    float d0 = sdRBox(lx, qy * ca + qz * sa, -qy * sa + qz * ca, 0, 0, 0, 0.23f, 0.06f, 0.25f, 0.04f);
    if (d0 < d) d = d0;
    qy = y - cy0 - 0.06f;
    float d1 = sdRBox(fabsf_(lx), qy * ca + qz * sa, -qy * sa + qz * ca, 0.2f, 0, 0, 0.035f, 0.05f, 0.23f, 0.03f);
    if (d1 < d) d = d1;
  }
  float d2 = sdRBox(lx, ly, lz, 0, -0.02f, 0, 0.23f, 0.29f, 0.06f, 0.04f); if (d2 < d) d = d2;
  float d3 = sdRBox(fabsf_(lx), ly, lz, 0.2f, -0.04f, 0.03f, 0.04f, 0.25f, 0.07f, 0.03f); if (d3 < d) d = d3;
  float d4 = sdRBox(lx, ly, lz, 0, 0.33f + hr, 0, 0.13f, 0.075f, 0.05f, 0.04f); if (d4 < d) d = d4;
  return d;
}

static void ftl_pass(SimSlot* s, bool useKp, bool stabilize, float ftlK) {
  int n = s->n, m = s->m;
  float* pos = s->pos;
  float* prev = s->prev;
  const float* seg = s->seg;
  const int32_t* kp = s->tieK;
  for (int g = 0; g < n; g++) {
    int k1 = useKp ? kp[g] : 1;
    float L = seg[g];
    int base = g * m * 3;
    for (int k = k1 + 1; k < m; k++) {
      int o = base + k * 3, a = o - 3;
      float dx = pos[o] - pos[a], dy = pos[o + 1] - pos[a + 1], dz = pos[o + 2] - pos[a + 2];
      float l = sqrtf_(dx * dx + dy * dy + dz * dz);
      if (l == 0.0f) l = 1e-9f;
      float sc = L / l;
      float tx = pos[a] + dx * sc, ty = pos[a + 1] + dy * sc, tz = pos[a + 2] + dz * sc;
      float ex = tx - pos[o], ey = ty - pos[o + 1], ez = tz - pos[o + 2];
      pos[o] = tx; pos[o + 1] = ty; pos[o + 2] = tz;
      if (stabilize) { prev[o] += ex; prev[o + 1] += ey; prev[o + 2] += ez; }
      else if (k > k1 + 1) { prev[a] += ex * ftlK; prev[a + 1] += ey * ftlK; prev[a + 2] += ez * ftlK; }
    }
  }
}

static void collide_pass(SimSlot* s, bool useKp, bool isFinal) {
  const float* F = s->stepF;
  int n = s->n, m = s->m;
  float* pos = s->pos;
  float* prev = s->prev;
  float* cAcc = s->cAcc;
  float* cFr = s->cFr;
  const int32_t* kp = s->tieK;
  // Head & torso frames
  float hox = F[0], hoy = F[1], hoz = F[2], hx0 = F[3], hx1 = F[4], hx2 = F[5], hy0 = F[6], hy1 = F[7], hy2 = F[8], hz0 = F[9], hz1 = F[10], hz2 = F[11];
  float tox = F[12], toy = F[13], toz = F[14], tx0 = F[15], tx1 = F[16], tx2 = F[17], ty0 = F[18], ty1 = F[19], ty2 = F[20], tz0 = F[21], tz1 = F[22], tz2 = F[23];
  float speed = F[40], open = F[41], tie = F[42], live = F[50], gust = F[49];
  int shellAll = (int)F[52];
  bool shStep = F[53] > 0.5f;
  float sillX = F[55], sillY = F[56], roofY = F[57];
  float seatX = F[58], cushionTop = F[59], backAngle = F[60], backY = F[61], backZ = F[62], hr = F[64];
  float seatCos = (float)cos_d(backAngle), seatSin = (float)sin_d(backAngle), seatCy0 = cushionTop - 0.06f;
  float hc0 = F[65], hc1 = F[66], hc2 = F[67], invHr0 = 1.0f / F[68], invHr1 = 1.0f / F[69], invHr2 = 1.0f / F[70];
  float skC0 = F[71], skC1 = F[72], skC2 = F[73];
  bool hasSkull = F[74] > 0.5f, noCollar = F[75] > 0.5f, standingBack = F[76] > 0.5f;
  int nc = (int)F[81]; if (nc > 4) nc = 4;
  int shn = (int)F[114]; if (shn > 16) shn = 16;
  float shFr = F[115], seatFr = F[118], seatTol = F[119];
  int shSweeps = (int)F[116];
  bool shMeasure = F[117] > 0.5f;
  bool hasShell = F[248] > 0.5f;
  bool shCheck = isFinal && hasShell && (F[54] > 0.5f || shMeasure);
  const float* cmaxArr = F + 232;
  bool shTuck = false;
  for (int i = 0; i < shn; i++) if (cmaxArr[i] > 0.0f) shTuck = true;
  (void)speed;

  // 6 torso/neck spheres in SoA padded to 8 for SIMD
  float spX[8] = {}, spY[8] = {}, spZ[8] = {}, spR[8] = {}, spR2[8] = {};
  auto setSph = [&](int i, bool head, float lx, float ly, float lz, float r) {
    if (head) {
      spX[i] = hox + hx0 * lx + hy0 * ly + hz0 * lz;
      spY[i] = hoy + hx1 * lx + hy1 * ly + hz1 * lz;
      spZ[i] = hoz + hx2 * lx + hy2 * ly + hz2 * lz;
    } else {
      spX[i] = tox + tx0 * lx + ty0 * ly + tz0 * lz;
      spY[i] = toy + tx1 * lx + ty1 * ly + tz1 * lz;
      spZ[i] = toz + tx2 * lx + ty2 * ly + tz2 * lz;
    }
    spR[i] = r; spR2[i] = r * r;
  };
  setSph(0, true, 0, -0.13f, -0.03f, 0.055f);
  setSph(1, false, 0, 0.44f, -0.02f, 0.095f);
  setSph(2, false, 0.12f, 0.42f, 0.0f, 0.08f);
  setSph(3, false, -0.12f, 0.42f, 0.0f, 0.08f);
  setSph(4, false, 0, 0.33f, -0.03f, 0.12f);
  setSph(5, false, 0, 0.2f, -0.03f, 0.12f);
  float bx = (spX[0] + spX[1] + spX[2] + spX[3] + spX[4] + spX[5]) * (1.0f / 6.0f);
  float by = (spY[0] + spY[1] + spY[2] + spY[3] + spY[4] + spY[5]) * (1.0f / 6.0f);
  float bz = (spZ[0] + spZ[1] + spZ[2] + spZ[3] + spZ[4] + spZ[5]) * (1.0f / 6.0f);
  float br = 0.0f;
  for (int i = 0; i < 6; i++) {
    float dx = spX[i] - bx, dy = spY[i] - by, dz = spZ[i] - bz;
    float d = sqrtf_(dx * dx + dy * dy + dz * dz) + spR[i];
    if (d > br) br = d;
  }
  float br2 = br * br;

  // Shell world capsules in SoA (up to 16) for SIMD 4-wide sweep
  float shAx[16], shAy[16], shAz[16], shBx[16], shBy[16], shBz[16], shR[16], shInvL2[16], shB2[16];
  float shMidX[16], shMidY[16], shMidZ[16], shR2[16];
  float sbx = 0, sby = 0, sbz = 0, sbr2 = 0, shTop = -9.0f, shBot = 9.0f;
  float tyl = sqrtf_(ty0 * ty0 + ty1 * ty1 + ty2 * ty2); if (tyl == 0.0f) tyl = 1.0f;
  float tyx = ty0 / tyl, tyy = ty1 / tyl, tyz = ty2 / tyl;
  const float* shLocal = F + 120;
  for (int i = 0; i < shn; i++) {
    int r = i * 7;
    float ax = tox + tx0 * shLocal[r] + ty0 * shLocal[r + 1] + tz0 * shLocal[r + 2];
    float ay = toy + tx1 * shLocal[r] + ty1 * shLocal[r + 1] + tz1 * shLocal[r + 2];
    float az = toz + tx2 * shLocal[r] + ty2 * shLocal[r + 1] + tz2 * shLocal[r + 2];
    float bx_ = tox + tx0 * shLocal[r + 3] + ty0 * shLocal[r + 4] + tz0 * shLocal[r + 5];
    float by_ = toy + tx1 * shLocal[r + 3] + ty1 * shLocal[r + 4] + tz1 * shLocal[r + 5];
    float bz_ = toz + tx2 * shLocal[r + 3] + ty2 * shLocal[r + 4] + tz2 * shLocal[r + 5];
    float abx = bx_ - ax, aby = by_ - ay, abz = bz_ - az;
    float l2 = abx * abx + aby * aby + abz * abz;
    float inv = 1.0f / (l2 > 0.0f ? l2 : 1e-12f);
    float cr = shLocal[r + 6];
    shAx[i] = ax; shAy[i] = ay; shAz[i] = az;
    shBx[i] = abx; shBy[i] = aby; shBz[i] = abz;
    shMidX[i] = ax + abx * 0.5f; shMidY[i] = ay + aby * 0.5f; shMidZ[i] = az + abz * 0.5f;
    shR[i] = cr; shR2[i] = cr * cr; shInvL2[i] = inv;
    float hh = 0.5f / sqrtf_(inv) + cr;
    shB2[i] = hh * hh;
    sbx += ax + bx_; sby += ay + by_; sbz += az + bz_;
    float h0 = (ax - tox) * tyx + (ay - toy) * tyy + (az - toz) * tyz;
    float h1 = (bx_ - tox) * tyx + (by_ - toy) * tyy + (bz_ - toz) * tyz;
    if (h0 + cr > shTop) shTop = h0 + cr; if (h1 + cr > shTop) shTop = h1 + cr;
    if (h0 - cr < shBot) shBot = h0 - cr; if (h1 - cr < shBot) shBot = h1 - cr;
  }
  if (shn > 0) {
    sbx /= 2 * shn; sby /= 2 * shn; sbz /= 2 * shn;
    float sbr = 0.0f;
    for (int i = 0; i < shn; i++) {
      float ax = shAx[i], ay = shAy[i], az = shAz[i], bx_ = ax + shBx[i], by_ = ay + shBy[i], bz_ = az + shBz[i];
      float d0 = sqrtf_((ax - sbx) * (ax - sbx) + (ay - sby) * (ay - sby) + (az - sbz) * (az - sbz)) + shR[i];
      float d1 = sqrtf_((bx_ - sbx) * (bx_ - sbx) + (by_ - sby) * (by_ - sby) + (bz_ - sbz) * (bz_ - sbz)) + shR[i];
      if (d0 > sbr) sbr = d0; if (d1 > sbr) sbr = d1;
    }
    sbr2 = sbr * sbr;
  }
  for (int i = shn; i < 16; i++) {
    shAx[i] = shAy[i] = shAz[i] = shBx[i] = shBy[i] = shBz[i] = shMidX[i] = shMidY[i] = shMidZ[i] = 0.0f;
    shR[i] = 0.0f; shR2[i] = -1.0f; shInvL2[i] = 0.0f; shB2[i] = -1.0f;
  }

  constexpr float SEAT_GAP = 0.008f, HUG = 0.004f, HUG_K = 0.3f, TAIL_Z = -0.04f, SHELL_TOL = 0.002f;
  auto seatGap = [&](float x, float y, float z) {
    return seatSdfFast(seatX, backY, backZ, hr, seatCos, seatSin, seatCy0, x, y, z) - SEAT_GAP;
  };
  auto offSeat = [&](float x, float y, float z, float dx, float dy, float dz, float sc) {
    float g1 = seatGap(x + dx * sc, y + dy * sc, z + dz * sc);
    if (g1 >= 0.006f) return 1.0f;
    float g0 = seatGap(x, y, z);
    return (g0 > 0.006f && g0 > g1) ? (g0 - 0.006f) / (g0 - g1) : 0.0f;
  };

  float* outStats = s->stepF + 256;
  if (isFinal) { outStats[0] = outStats[1] = outStats[2] = outStats[3] = outStats[4] = outStats[5] = 0.0f; }
  int32_t shTests = 0, shTucked = 0;
  const float tieBack = (float)sstepd(0.02, 0.3, tie);
  const float* CP = F + 82;
  const float* ears = s->ears;
  const float* TS = s->tseg;
  int nEars = s->nEars, nTseg = s->nTseg;
  float shLimit = live > 0.5f && shn > 0 ? shR[0] : 0.0f; (void)shLimit;

  for (int g = 0; g < n; g++) {
    int kStart = useKp ? kp[g] : 1;
    if (kStart < 1) kStart = 1;
    int gBase = g * m * 3;
    for (int k = kStart + 1; k < m; k++) {
      int o = gBase + k * 3;
      float x = pos[o], y = pos[o + 1], z = pos[o + 2];
      float x0 = x, y0 = y, z0 = z, fr = 0.15f;
      bool seatHeld = seatGap(x, y, z) < 0.004f;
      bool headPushed = false;
      {
        float dx = x - hox, dy = y - hoy, dz = z - hoz;
        float lx = dx * hx0 + dy * hx1 + dz * hx2;
        float ly = dx * hy0 + dy * hy1 + dz * hy2;
        float lz = dx * hz0 + dy * hz1 + dz * hz2;
        bool moved = false;
        float ex = (lx - hc0) * invHr0, ey = (ly - hc1) * invHr1, ez = (lz - hc2) * invHr2;
        float e2 = ex * ex + ey * ey + ez * ez;
        if (e2 < 1.0f) {
          float sc = 1.0f / sqrtf_(e2 > 0.0f ? e2 : 1e-9f);
          lx = hc0 + (lx - hc0) * sc; ly = hc1 + (ly - hc1) * sc; lz = hc2 + (lz - hc2) * sc; moved = true;
        }
        if (hasSkull && e2 < 1.5f) {
          float sdx = lx - skC0, sdy = ly - skC1, sdz = lz - skC2;
          float l = sqrtf_(sdx * sdx + sdy * sdy + sdz * sdz);
          float R = skull_r(s, skC0, skC1, skC2, sdx, sdy, sdz);
          if (R > l) {
            float sr = R / l; lx = skC0 + sdx * sr; ly = skC1 + sdy * sr; lz = skC2 + sdz * sr; moved = true; headPushed = true;
          } else if (R > 0.0f && ly > -0.04f) {
            float over = l - R - HUG;
            if (over > 0.0f) {
              float sr = (l - over * HUG_K * sstepf(-0.04f, 0.0f, ly)) / l;
              lx = skC0 + sdx * sr; ly = skC1 + sdy * sr; lz = skC2 + sdz * sr; moved = true;
            }
          }
        }
        float ax = fabsf_(lx);
        if (ax > 0.05f && ax < 0.115f && ly > -0.045f && ly < 0.05f && lz > -0.035f && lz < 0.11f) {
          for (int i = 0; i < nEars; i++) {
            const float* e = ears + i * 6;
            if (lx * e[0] <= 0.0f) continue;
            float ey2 = (ly - e[1]) / e[4], ez2 = (lz - e[2]) / e[5], q = ey2 * ey2 + ez2 * ez2;
            if (q < 1.0f) {
              float ox = e[3] * sqrtf_(1.0f - q), sg = e[0] > 0.0f ? 1.0f : -1.0f;
              if ((lx - e[0]) * sg < ox) { lx = e[0] + sg * ox; moved = true; }
            }
          }
          constexpr float RC2 = 0.003f * 0.003f;
          for (int i = 0; i < nTseg; i++) {
            const float* ts = TS + i * 6;
            if (lx * ts[0] <= 0.0f) continue;
            float abx = ts[3] - ts[0], aby = ts[4] - ts[1], abz = ts[5] - ts[2];
            float h = clampf(((lx - ts[0]) * abx + (ly - ts[1]) * aby + (lz - ts[2]) * abz) / (abx * abx + aby * aby + abz * abz), 0.0f, 1.0f);
            float qx = ts[0] + abx * h, qy = ts[1] + aby * h, qz = ts[2] + abz * h;
            float lat = (ly - qy) * (ly - qy) + (lz - qz) * (lz - qz);
            if (lat < RC2) {
              float ox = sqrtf_(RC2 - lat), sg = qx > 0.0f ? 1.0f : (qx < 0.0f ? -1.0f : 0.0f);
              if ((lx - qx) * sg < ox) { lx = qx + sg * ox; moved = true; }
            }
          }
        }
        float zf = 0.125f - 4.0f * lx * lx;
        if (gust > 0.3f && lz > 0.03f && ly < 0.06f && ly > -0.15f && fabsf_(lx) < 0.06f) {
          if (lz < zf) { lz = zf; moved = true; }
        } else {
          float fLim = faceX_f(ly) * (standingBack ? 0.82f : 1.0f);
          if (lz > -0.01f && ly < 0.075f && ly > -0.2f && fabsf_(lx) < fLim) {
            float sx_ = lx >= 0.0f ? 1.0f : -1.0f;
            float nlx = fabsf_(lx) + 0.012f;
            lx = sx_ * (nlx < fLim ? nlx : fLim);
            moved = true;
          }
        }
        if (!seatHeld && gust <= 0.3f && k >= 2 && ly < 0.025f) {
          float zMax = -0.015f - 0.050f * sstepf(0.025f, -0.065f, ly);
          if (lz > zMax) { float dzm = lz - zMax; lz -= dzm < 0.014f ? dzm : 0.014f; moved = true; }
        }
        if (!seatHeld && tieBack > 0.0f && k > kp[g] && ly < 0.05f && lz > TAIL_Z) {
          float dzm = lz - TAIL_Z; lz -= (dzm < 0.002f ? dzm : 0.002f) * tieBack; moved = true;
        }
        if (moved) {
          x = hox + hx0 * lx + hy0 * ly + hz0 * lz;
          y = hoy + hx1 * lx + hy1 * ly + hz1 * lz;
          z = hoz + hx2 * lx + hy2 * ly + hz2 * lz;
        }
      }
      for (int i = 0; i < nc; i++) {
        int q = i * 8; float cr = CP[q + 6];
        float ax = CP[q], ay = CP[q + 1], az = CP[q + 2], abx = CP[q + 3] - ax, aby = CP[q + 4] - ay, abz = CP[q + 5] - az;
        float tt = clampf(((x - ax) * abx + (y - ay) * aby + (z - az) * abz) * CP[q + 7], 0.0f, 1.0f);
        float dx = x - ax - abx * tt, dy = y - ay - aby * tt, dz = z - az - abz * tt, d2 = dx * dx + dy * dy + dz * dz;
        if (d2 < cr * cr) { float d = sqrtf_(d2); if (d == 0.0f) d = 1e-9f; float p = cr - d; float sc = (p < 0.01f ? p : 0.01f) / d; x += dx * sc; y += dy * sc; z += dz * sc; }
      }
      if (seatGap(x, y, z) < 0.004f) fr = 0.2f;
      if ((x - bx) * (x - bx) + (y - by) * (y - by) + (z - bz) * (z - bz) < br2) {
        // SIMD pre-test against first 4 spheres then remaining 2
        v128_t vx = wasm_f32x4_splat(x), vy = wasm_f32x4_splat(y), vz = wasm_f32x4_splat(z);
        v128_t dx0 = wasm_f32x4_sub(vx, wasm_v128_load(spX));
        v128_t dy0 = wasm_f32x4_sub(vy, wasm_v128_load(spY));
        v128_t dz0 = wasm_f32x4_sub(vz, wasm_v128_load(spZ));
        v128_t d2_0 = wasm_f32x4_add(wasm_f32x4_add(wasm_f32x4_mul(dx0, dx0), wasm_f32x4_mul(dy0, dy0)), wasm_f32x4_mul(dz0, dz0));
        int m0 = wasm_i32x4_bitmask(wasm_f32x4_lt(d2_0, wasm_v128_load(spR2)));
        for (int i = 0; i < 6; i++) {
          if (i < 4 && !(m0 & (1 << i))) continue;
          float dx = x - spX[i], dy = y - spY[i], dz = z - spZ[i], d2 = dx * dx + dy * dy + dz * dz;
          if (d2 < spR2[i]) {
            float d = sqrtf_(d2); if (d == 0.0f) d = 1e-9f;
            float p = spR[i] - d, s0 = (p < 0.025f ? p : 0.025f) / d;
            float sc = s0 * offSeat(x, y, z, dx, dy, dz, s0);
            x += dx * sc; y += dy * sc; z += dz * sc;
          }
        }
      }
      {
        float dx = x - tox, dy = y - toy, dz = z - toz;
        float tx = dx * tx0 + dy * tx1 + dz * tx2, ty = dx * ty0 + dy * ty1 + dz * ty2, tz = dx * tz0 + dy * tz1 + dz * tz2;
        if (ty > 0.02f && ty < 0.49f && fabsf_(tx) < 0.25f) {
          float mx = fabsf_(tx) / 0.20f; if (mx > 1.0f) mx = 1.0f;
          float zBack = -0.072f - 0.032f * sstepf(0.46f, 0.33f, ty) * (1.0f - 0.45f * mx);
          if (tz > zBack) {
            float k0 = zBack - tz; if (k0 < -0.022f) k0 = -0.022f;
            float kk = k0 * offSeat(x, y, z, tz0, tz1, tz2, k0);
            x += tz0 * kk; y += tz1 * kk; z += tz2 * kk;
          }
        }
      }
      if (!noCollar) {
        float dx = x - tox, dy = y - toy, dz = z - toz;
        float tx = dx * tx0 + dy * tx1 + dz * tx2, ty = dx * ty0 + dy * ty1 + dz * ty2, tz = dx * tz0 + dy * tz1 + dz * tz2;
        float zc = -0.112f + 2.0f * tx * tx, zr = zc + 0.07f * sstepf(0.58f, 0.64f, ty);
        if (ty > 0.42f && ty < 0.64f && fabsf_(tx) < 0.085f && tz > zr && tz < zc + 0.07f) {
          float k0 = zr - tz; if (k0 < -0.006f) k0 = -0.006f;
          float kk = k0 * offSeat(x, y, z, tz0, tz1, tz2, k0);
          x += tz0 * kk; y += tz1 * kk; z += tz2 * kk;
        }
      }
      bool shPushed = false, trapped = headPushed && seatGap(x, y, z) < 0.0f;
      float tly = (x - tox) * tyx + (y - toy) * tyy + (z - toz) * tyz;
      bool inShellB = (isFinal || shellAll > 0) && shn > 0 && shStep && tly < shTop && tly > shBot
        && (x - sbx) * (x - sbx) + (y - sby) * (y - sby) + (z - sbz) * (z - sbz) < sbr2;
      if (inShellB && !shMeasure) {
        int sweeps = isFinal ? shSweeps : 1;
        bool hit = true;
        for (int sw = 0; sw < sweeps && hit; sw++) {
          hit = false;
          shTests += shn;
          for (int b = 0; b < shn; b += 4) {
            v128_t vx = wasm_f32x4_splat(x), vy = wasm_f32x4_splat(y), vz = wasm_f32x4_splat(z);
            v128_t ex = wasm_f32x4_sub(vx, wasm_v128_load(shMidX + b));
            v128_t ey = wasm_f32x4_sub(vy, wasm_v128_load(shMidY + b));
            v128_t ez = wasm_f32x4_sub(vz, wasm_v128_load(shMidZ + b));
            v128_t md2 = wasm_f32x4_add(wasm_f32x4_add(wasm_f32x4_mul(ex, ex), wasm_f32x4_mul(ey, ey)), wasm_f32x4_mul(ez, ez));
            int candMask = wasm_i32x4_bitmask(wasm_f32x4_le(md2, wasm_v128_load(shB2 + b)));
            if (!candMask) continue;
            for (int l = 0; l < 4 && b + l < shn; l++) {
              if (!(candMask & (1 << l))) continue;
              int i = b + l;
              float cr = shR[i], ax = shAx[i], ay = shAy[i], az = shAz[i], abx = shBx[i], aby = shBy[i], abz = shBz[i];
              float tt = clampf(((x - ax) * abx + (y - ay) * aby + (z - az) * abz) * shInvL2[i], 0.0f, 1.0f);
              float dx = x - ax - abx * tt, dy = y - ay - aby * tt, dz = z - az - abz * tt, d2 = dx * dx + dy * dy + dz * dz;
              if (d2 < shR2[i]) {
                float d = sqrtf_(d2); if (d == 0.0f) d = 1e-9f;
                float p = cr - d;
                float s0 = (isFinal ? p : (p < 0.012f ? p : 0.012f)) / d;
                x += dx * s0; y += dy * s0; z += dz * s0;
                if (shFr > fr) fr = shFr;
                shPushed = true; hit = true;
              }
            }
          }
        }
        if (isFinal && shTuck) {
          for (int i = 0; i < shn; i++) {
            float rm = cmaxArr[i];
            if (!(rm > 0.0f)) continue;
            float ax = shAx[i], ay = shAy[i], az = shAz[i], abx = shBx[i], aby = shBy[i], abz = shBz[i];
            float t0 = ((x - ax) * abx + (y - ay) * aby + (z - az) * abz) * shInvL2[i];
            if (t0 < 0.05f || t0 > 0.95f) continue;
            float dx = x - ax - abx * t0, dy = y - ay - aby * t0, dz = z - az - abz * t0, d = sqrtf_(dx * dx + dy * dy + dz * dz);
            if (d > rm && d < rm + 0.03f) { float s1 = (rm - d) / d; x += dx * s1; y += dy * s1; z += dz * s1; if (shFr > fr) fr = shFr; shTucked++; }
          }
        }
        if (shPushed && seatGap(x, y, z) < 0.0f) trapped = true;
      }
      float sx0 = x, sy0 = y, sz0 = z;
      if (!trapped) {
        float d0 = seatGap(x, y, z);
        if (d0 < 0.0f) {
          float e = 0.001f, s0 = d0 + SEAT_GAP;
          float nx = seatSdfFast(seatX, backY, backZ, hr, seatCos, seatSin, seatCy0, x + e, y, z) - s0;
          float ny = seatSdfFast(seatX, backY, backZ, hr, seatCos, seatSin, seatCy0, x, y + e, z) - s0;
          float nz = seatSdfFast(seatX, backY, backZ, hr, seatCos, seatSin, seatCy0, x, y, z + e) - s0;
          float oy = y - backY, oz = z - backZ;
          bool overTop = oy * seatSin + oz * seatCos < -0.01f;
          float bf = overTop ? 0.0f : ny * seatSin + nz * seatCos;
          if (bf < 0.0f) { ny -= seatSin * bf; nz -= seatCos * bf; if (nx * nx + ny * ny + nz * nz < 1e-10f) { nx = 0.0f; ny = seatSin; nz = seatCos; } }
          float nl = sqrtf_(nx * nx + ny * ny + nz * nz);
          if (nl > 1e-9f) { float cap = (isFinal && hasShell) ? 0.08f : 0.024f; float cc = (-d0 < cap ? -d0 : cap) / nl; x += nx * cc; y += ny * cc; z += nz * cc; }
          if (seatFr > fr) fr = seatFr;
          if (isFinal && hasShell && seatGap(x, y, z) < 0.0f) {
            for (int it = 0; it < 3; it++) for (int i = 0; i < 5; i++) {
              float sd = seatPartFast(seatX, backY, backZ, hr, seatCos, seatSin, seatCy0, i, x, y, z);
              if (sd >= SEAT_GAP) continue;
              float gx_ = seatPartFast(seatX, backY, backZ, hr, seatCos, seatSin, seatCy0, i, x + e, y, z) - sd;
              float gy_ = seatPartFast(seatX, backY, backZ, hr, seatCos, seatSin, seatCy0, i, x, y + e, z) - sd;
              float gz_ = seatPartFast(seatX, backY, backZ, hr, seatCos, seatSin, seatCy0, i, x, y, z + e) - sd;
              float gl = sqrtf_(gx_ * gx_ + gy_ * gy_ + gz_ * gz_); if (gl == 0.0f) gl = 1e-9f;
              gx_ /= gl; gy_ /= gl; gz_ /= gl;
              float mx = gx_, my = gy_, mz = gz_;
              if (i >= 2) {
                float down = -my * seatCos + mz * seatSin;
                if (down > 0.0f) { my += seatCos * down; mz -= seatSin * down; }
                float oy2 = y - backY, oz2 = z - backZ;
                bool rear = oy2 * seatSin + oz2 * seatCos < -0.01f;
                float fw = my * seatSin + mz * seatCos;
                if (!rear && fw < 0.0f) { my -= seatSin * fw; mz -= seatCos * fw; }
                if (mx * mx + my * my + mz * mz < 0.04f) { mx = 0.0f; my = rear ? -seatSin : seatSin; mz = rear ? -seatCos : seatCos; }
              } else {
                float dn = -my * 0.9968f - mz * 0.07991f; if (dn > 0.0f) { my += 0.9968f * dn; mz += 0.07991f * dn; }
                float bk = my * 0.07991f - mz * 0.9968f; if (bk > 0.0f) { my -= 0.07991f * bk; mz += 0.9968f * bk; }
                if (mx * mx + my * my + mz * mz < 0.04f) { mx = 0.0f; my = 0.9968f; mz = 0.07991f; }
              }
              float ml = sqrtf_(mx * mx + my * my + mz * mz); mx /= ml; my /= ml; mz /= ml;
              float ddot = mx * gx_ + my * gy_ + mz * gz_; if (ddot < 0.25f) ddot = 0.25f;
              float k2 = (SEAT_GAP - sd + 0.0003f) / ddot;
              x += mx * k2; y += my * k2; z += mz * k2;
            }
          }
        }
      }
      if (inShellB && !shMeasure && !trapped && (x != sx0 || y != sy0 || z != sz0)) {
        for (int i = 0; i < shn; i++) {
          float ax = shAx[i], ay = shAy[i], az = shAz[i], abx = shBx[i], aby = shBy[i], abz = shBz[i];
          float ex = x - shMidX[i], ey = y - shMidY[i], ez = z - shMidZ[i];
          if (ex * ex + ey * ey + ez * ez > shB2[i]) continue;
          float tt = clampf(((x - ax) * abx + (y - ay) * aby + (z - az) * abz) * shInvL2[i], 0.0f, 1.0f);
          float dx = x - ax - abx * tt, dy = y - ay - aby * tt, dz = z - az - abz * tt, d2 = dx * dx + dy * dy + dz * dz;
          if (d2 < shR2[i]) { float d = sqrtf_(d2); if (d == 0.0f) d = 1e-9f; float s0 = (shR[i] - d) / d; x += dx * s0; y += dy * s0; z += dz * s0; trapped = true; if (shFr > fr) fr = shFr; }
        }
      }
      {
        float rx = fabsf_(x) < 0.56f ? fabsf_(x) / 0.56f : 1.0f;
        float ry = roofY - 0.0217f * (rx * rx - 0.413f) - 0.004f;
        if (y > ry - 0.01f) y = ry - 0.01f;
      }
      {
        float trim = sillX - 0.11f;
        if (y < sillY + 0.004f && x > trim) {
          if (prev[o + 1] >= sillY || x > sillX) { y = sillY + 0.004f; if (x > sillX + 0.03f) x = sillX + 0.03f; }
          else x = trim;
        }
        float dySill = y - sillY; if (dySill < 0.0f) dySill = 0.0f;
        float xg = sillX - dySill * 1.16f, topY = 1.075f;
        float glassTop = z < -0.5f ? 2.0f : sillY + (1.0f - open) * (topY - sillY + 0.02f);
        if (y >= sillY && x > xg - 0.006f) {
          if (y < glassTop) x = xg - 0.006f;
          else if (x > xg) {
            if (z < -0.48f) z = -0.48f;
            if (y > topY - 0.012f) y = topY - 0.012f;
            if (x > xg + 0.05f) x = xg + 0.05f;
          }
        }
        if (y >= sillY && y < glassTop && x > xg - 0.02f) x = xg - 0.02f;
      }
      if (shCheck && inShellB) {
        float worst = 0.0f;
        for (int i = 0; i < shn; i++) {
          float ax = shAx[i], ay = shAy[i], az = shAz[i], abx = shBx[i], aby = shBy[i], abz = shBz[i];
          float tt = clampf(((x - ax) * abx + (y - ay) * aby + (z - az) * abz) * shInvL2[i], 0.0f, 1.0f);
          float dx = x - ax - abx * tt, dy = y - ay - aby * tt, dz = z - az - abz * tt;
          float d = sqrtf_(dx * dx + dy * dy + dz * dz); if (d == 0.0f) d = 1e-9f;
          if (shR[i] - d > worst) worst = shR[i] - d;
        }
        if (worst > outStats[0]) outStats[0] = worst;
        if (worst > SHELL_TOL) outStats[1] += 1.0f;
      }
      if (shCheck) {
        float g_ = seatGap(x, y, z) + SEAT_GAP;
        if (trapped) { outStats[2] += 1.0f; if (-g_ > outStats[3]) outStats[3] = -g_; }
        else if (g_ < -seatTol) { outStats[4] += 1.0f; if (-g_ > outStats[5]) outStats[5] = -g_; }
      }
      pos[o] = x; pos[o + 1] = y; pos[o + 2] = z;
      int q = g * m + k;
      float ix = x - x0, iy = y - y0, iz = z - z0;
      if (ix * ix + iy * iy + iz * iz > 1e-14f) {
        cAcc[o] += ix; cAcc[o + 1] += iy; cAcc[o + 2] += iz;
        if (fr > cFr[q]) cFr[q] = fr;
      }
      if (!isFinal) continue;
      float px = cAcc[o], py = cAcc[o + 1], pz = cAcc[o + 2], p2 = px * px + py * py + pz * pz;
      if (p2 > 1e-14f) {
        float pl = sqrtf_(p2), nx = px / pl, ny = py / pl, nz = pz / pl, f = cFr[q];
        float vx = x - px - prev[o], vy = y - py - prev[o + 1], vz = z - pz - prev[o + 2];
        float vn = vx * nx + vy * ny + vz * nz;
        if (vn < 0.0f) { vx -= vn * nx; vy -= vn * ny; vz -= vn * nz; }
        prev[o] = x - vx * (1.0f - f); prev[o + 1] = y - vy * (1.0f - f); prev[o + 2] = z - vz * (1.0f - f);
      }
    }
  }
  outStats[6] += (float)shTests;
  outStats[7] += (float)shTucked;
}

__attribute__((export_name("hair_step"))) void hair_step(SimSlot* s) {
  float* F = s->stepF;
  const int32_t n = s->n, m = s->m, TS = s->TS, V = n * m;
  float* pos = s->pos;
  float* prev = s->prev;
  float* vel = s->vel;
  const float HAIR_HZ = 120.0f, DT = 1.0f / HAIR_HZ, dt2 = DT * DT;
  const float VMAX = 4.5f, DRAG0 = 2.2f, DRAG1 = 3.6f;
  float gx = F[24], gy = F[25], gz = F[26];
  float fvx = F[27] * DT, fvy = F[28] * DT, fvz = F[29] * DT;
  const float* wt = F + 30;
  float speed = F[40], open = F[41], tie = F[42], roof = F[43], air = F[44];
  float dragK = F[45], keep = F[46], coh = F[47], ftlK = F[48];
  bool live = F[50] > 0.5f;
  float sillX = F[55], sillY = F[56], hairLenK = F[80];
  float hox = F[0], hoy = F[1], hoz = F[2], hx0 = F[3], hx1 = F[4], hx2 = F[5], hy0 = F[6], hy1 = F[7], hy2 = F[8], hz0 = F[9], hz1 = F[10], hz2 = F[11];

  float segF = (float)(1.0 / (double)hairLenK + (1.0 - 1.0 / (double)hairLenK) * sstepd(0.05, 0.9, tie));
  for (int g = 0; g < n; g++) s->seg[g] = s->segT[g] * segF;
  bool useKp = tie > 0.0f;
  const int32_t* kp = s->tieK;
  float vmax = VMAX * DT;
  for (int i = 0; i < V * 3; i++) vel[i] = pos[i] - prev[i];

  float U = speed * open;
  float b = (0.03f + 0.1f * open + air) * (U < 3.0f ? 1.0f : 0.0f);
  float Ur = (0.025f * speed < 1.1f ? 0.025f * speed : 1.1f) * roof * wt[3];
  float Uc = (0.045f * U < 2.2f ? 0.045f * U : 2.2f) * wt[3];
  bool doCabWind = !(U < 0.5f && Ur <= 0.05f);
  float uMaxShear = 8.0f < U * 0.12f ? 8.0f : U * 0.12f;

  for (int g = 0; g < n; g++) {
    double ph = s->phase[g], aW = (double)wt[6] + ph, bW = (double)wt[7] + 1.7 * ph;
    float G0 = sin_f(aW), G1 = cos_f(aW), G2 = sin_f(bW), G3 = cos_f(bW);
    const float* rl = s->rootL + g * 3;
    const float* p1l = s->p1L + g * 3;
    const float* d1l = s->d1L + g * 3;
    float rx = hox + hx0 * rl[0] + hy0 * rl[1] + hz0 * rl[2];
    float ry = hoy + hx1 * rl[0] + hy1 * rl[1] + hz1 * rl[2];
    float rz = hoz + hx2 * rl[0] + hy2 * rl[1] + hz2 * rl[2];
    float p1x = hox + hx0 * p1l[0] + hy0 * p1l[1] + hz0 * p1l[2];
    float p1y = hoy + hx1 * p1l[0] + hy1 * p1l[1] + hz1 * p1l[2];
    float p1z = hoz + hx2 * p1l[0] + hy2 * p1l[1] + hz2 * p1l[2];
    float d1x = hx0 * d1l[0] + hy0 * d1l[1] + hz0 * d1l[2];
    float d1y = hx1 * d1l[0] + hy1 * d1l[1] + hz1 * d1l[2];
    float d1z = hx2 * d1l[0] + hy2 * d1l[1] + hz2 * d1l[2];
    int o0 = g * m * 3;
    pos[o0] = prev[o0] = rx; pos[o0 + 1] = prev[o0 + 1] = ry; pos[o0 + 2] = prev[o0 + 2] = rz;
    pos[o0 + 3] = prev[o0 + 3] = p1x; pos[o0 + 4] = prev[o0 + 4] = p1y; pos[o0 + 5] = prev[o0 + 5] = p1z;
    s->styleTarget[g * 3] = p1x; s->styleTarget[g * 3 + 1] = p1y; s->styleTarget[g * 3 + 2] = p1z;
    s->styleDir[g * 3] = d1x; s->styleDir[g * 3 + 1] = d1y; s->styleDir[g * 3 + 2] = d1z;
    float kw = s->windK[g];
    float dragScale = live ? (0.7f + 0.6f * s->gv[g * 2 + 1]) : 1.0f;
    float kg = live ? (float)pow_d((double)keep, 0.55 + 0.9 * (double)s->gv[g * 2]) : keep;
    const int32_t* nbr = s->nbr + g * 6;
    int k0 = (useKp ? kp[g] : 1) + 1;
    for (int k = k0; k < m; k++) {
      int o = o0 + k * 3;
      float x = pos[o], y = pos[o + 1], z = pos[o + 2];
      float dx = x - prev[o], dy = y - prev[o + 1], dz = z - prev[o + 2];
      if (k > 3) {
        float sx = 0, sy = 0, sz = 0; int c = 0;
        for (int j = 0; j < 6; j++) {
          int hh = nbr[j];
          if (useKp && k <= kp[hh]) continue;
          int q = (hh * m + k) * 3;
          sx += vel[q]; sy += vel[q + 1]; sz += vel[q + 2]; c++;
        }
        if (c) { float f = coh / c; dx += (sx - dx * c) * f; dy += (sy - dy * c) * f; dz += (sz - dz * c) * f; }
      }
      float dl = sqrtf_(dx * dx + dy * dy + dz * dz);
      if (dl > vmax) { float sc = vmax / dl; dx *= sc; dy *= sc; dz *= sc; }
      float wx = 0, wy = 0, wz = 0;
      if (b > 0.0f) {
        wx = b * sin_f((double)wt[0] + z * 3.1);
        wy = 0.4f * b * sin_f((double)wt[1] + x * 2.7);
        wz = b * sin_f((double)wt[2] + y * 3.3);
      }
      if (Ur > 0.05f) {
        float over = sstepf(0.95f, 1.06f, y), headW = sstepf(0.74f, 0.86f, y);
        wz -= Ur * (0.75f * headW + 0.55f * over);
        wy += Ur * (0.75f + 0.25f * sin_f((double)wt[0] * 3.1 + x * 9.0)) * headW * (1.0f - over) * sstepf(-0.1f, -0.24f, z);
        wz += Ur * 0.18f * (1.0f - headW) * sstepf(-0.62f, -0.3f, z);
        wx += Ur * 0.22f * sin_f((double)wt[1] * 1.9 + z * 4.1 + y * 2.0);
      }
      if (doCabWind) {
        float dyS = y - sillY; if (dyS < 0.0f) dyS = 0.0f;
        float xg = sillX - dyS * 1.16f, dIn = xg - x;
        float opening = sstepf(-0.53f, -0.43f, z) * sstepf(0.45f, 0.2f, z) * sstepf(sillY - 0.02f, sillY + 0.04f, y) * sstepf(1.09f, 1.03f, y);
        float dxv = x - 0.5f, dzv = z + 0.32f, r = sqrtf_(dxv * dxv + dzv * dzv) + 1e-4f, R = 0.2f;
        float vt = Uc * 0.6f * (r < R ? r / R : R / r) / r * sstepf(0.55f, 0.85f, y);
        wx += vt * dzv; wz -= vt * dxv;
        wy += Uc * 0.22f * sstepf(0.7f, 0.95f, y) * (0.6f + 0.4f * sstepf(0.45f, 0.25f, x));
        {
          float jx = x - (sillX - 0.15f), jy = y - 0.98f, jz = z + 0.44f;
          float a = jx * -0.72f + jy * -0.18f + jz * 0.67f;
          float p2 = jx * jx + jy * jy + jz * jz - a * a, wv = 0.08f + 0.3f * (a > 0.0f ? a : 0.0f);
          if (p2 < 6.0f * wv * wv && a > -0.1f) {
            float jj = Uc * 0.8f * (float)exp_d(-p2 / (wv * wv)) * sstepf(-0.1f, 0.02f, a) * (float)exp_d(-(a > 0.0f ? a : 0.0f) / 0.7);
            wx -= 0.72f * jj; wy -= 0.18f * jj; wz += 0.67f * jj;
          }
        }
        float near_ = opening > 0.0f ? (float)exp_d(-(dIn > 0.0f ? dIn : 0.0f) / 0.3) * opening : 0.0f;
        float suck = Uc * 1.1f * near_;
        wx += suck; wy += 0.3f * suck; wz -= 0.4f * suck;
        wz -= uMaxShear * sstepf(0.0f, -0.03f, dIn) * opening;
        float u = (float)k / (float)(m - 1);
        float tb = Uc * (0.35f + 0.6f * near_) * (0.25f + u * u) + Ur * 0.55f * (0.25f + u * u);
        const float* KT = s->kt + k * 4;
        float st1 = G0 * KT[0] - G1 * KT[1], ct1 = G1 * KT[0] + G0 * KT[1];
        float st2 = G2 * KT[2] - G3 * KT[3], ct2 = G3 * KT[2] + G2 * KT[3];
        float sp = sin_f(y * 9.0 + z * 7.0 + (double)wt[8]);
        wx += tb * (st1 * 0.8f + 0.25f * st2 * u);
        wy += tb * (0.9f * (st1 * -0.3233f + ct1 * 0.9463f) * (0.6f + 0.4f * sp) + 0.3f * (st2 * 0.6967f + ct2 * 0.7174f) * u);
        wz += tb * (0.7f * ct1 * (0.7f + 0.3f * sp) + 0.2f * ct2 * u);
      }
      float u = (float)k / (float)(m - 1);
      float C = (DRAG0 + (DRAG1 - DRAG0) * u) * dragK * dragScale;
      float ax = gx + C * (wx * kw - dx * HAIR_HZ), ay = gy + C * (wy * kw - dy * HAIR_HZ), az = gz + C * (wz * kw - dz * HAIR_HZ);
      prev[o] = x; prev[o + 1] = y; prev[o + 2] = z;
      pos[o] = x + (dx - fvx) * kg + fvx + ax * dt2;
      pos[o + 1] = y + (dy - fvy) * kg + fvy + ay * dt2;
      pos[o + 2] = z + (dz - fvz) * kg + fvz + az * dt2;
    }
  }

  if (useKp) {
    bool pin = tie >= 0.999f;
    double a0 = 0.06 * sstepd(0.0, 0.15, tie) + 0.3 * tie * tie;
    float a = pin ? 1.0f : (float)(a0 + (1.0 - a0) * sstepd(0.8, 0.999, tie));
    for (int g = 0; g < n; g++) {
      int kT = kp[g], gTS = g * TS, ob = g * m * 3;
      float sg = s->segT[g];
      int j = 0;
      for (int k = 2; k < m; k++) {
        if (k > kT) break;
        float arc = (float)(k - 1) * sg;
        while (j < TS - 2 && s->tieLen[gTS + j + 1] < arc) j++;
        float l0 = s->tieLen[gTS + j], l1 = s->tieLen[gTS + j + 1];
        float f = l1 > l0 ? clampf((arc - l0) / (l1 - l0), 0.0f, 1.0f) : 0.0f;
        int oo0 = (gTS + j) * 3, oo1 = oo0 + 3;
        float qx = s->tiePath[oo0] + (s->tiePath[oo1] - s->tiePath[oo0]) * f;
        float qy = s->tiePath[oo0 + 1] + (s->tiePath[oo1 + 1] - s->tiePath[oo0 + 1]) * f;
        float qz = s->tiePath[oo0 + 2] + (s->tiePath[oo1 + 2] - s->tiePath[oo0 + 2]) * f;
        float tx = hox + hx0 * qx + hy0 * qy + hz0 * qz;
        float ty = hoy + hx1 * qx + hy1 * qy + hz1 * qz;
        float tz = hoz + hx2 * qx + hy2 * qy + hz2 * qz;
        int o = ob + k * 3;
        pos[o] += (tx - pos[o]) * a; pos[o + 1] += (ty - pos[o + 1]) * a; pos[o + 2] += (tz - pos[o + 2]) * a;
        if (pin) { prev[o] = pos[o]; prev[o + 1] = pos[o + 1]; prev[o + 2] = pos[o + 2]; }
      }
    }
  }

  for (int i = 0; i < V * 3; i++) s->cAcc[i] = 0.0f;
  for (int i = 0; i < V; i++) s->cFr[i] = 0.0f;

  static const float STYLE_W[6] = { 0, 0, 0.3f, 0.13f, 0.05f, 0.015f };
  int kMax = m < 6 ? m : 6;
  float lean = useKp ? sstepf(0.3f, 1.0f, tie) : 0.0f;
  for (int it = 0; it < 2; it++) {
    if (!useKp) {
      for (int g = 0; g < n; g++) {
        float L = s->seg[g]; int g3 = g * 3, ob = g * m * 3;
        float stx = s->styleTarget[g3], sty = s->styleTarget[g3 + 1], stz = s->styleTarget[g3 + 2];
        float sdx = s->styleDir[g3] * L, sdy = s->styleDir[g3 + 1] * L, sdz = s->styleDir[g3 + 2] * L;
        for (int k = 2; k < kMax; k++) {
          int o = ob + k * 3; float sc = STYLE_W[k], km1 = (float)(k - 1);
          float tx = stx + sdx * km1, ty = sty + sdy * km1 - 0.004f * km1 * km1, tz = stz + sdz * km1;
          pos[o] += (tx - pos[o]) * sc; pos[o + 1] += (ty - pos[o + 1]) * sc; pos[o + 2] += (tz - pos[o + 2]) * sc;
        }
      }
    }
    for (int g = 0; g < n; g++) {
      int ob = g * m * 3, k1 = useKp ? kp[g] : 1;
      float L = s->seg[g];
      if (useKp) {
        int T = ob + k1 * 3;
        float gx_ = s->tailDir[g * 3], gy_ = s->tailDir[g * 3 + 1], gz_ = s->tailDir[g * 3 + 2];
        float dx = hx0 * gx_ + hy0 * gy_ + hz0 * gz_, dy = hx1 * gx_ + hy1 * gy_ + hz1 * gz_, dz = hx2 * gx_ + hy2 * gy_ + hz2 * gz_;
        for (int j = 1; j <= 2; j++) {
          int o = T + j * 3; float sc = (j == 1 ? 0.16f : 0.05f) * lean;
          pos[o] += (pos[T] + dx * L * j - pos[o]) * sc;
          pos[o + 1] += (pos[T + 1] + dy * L * j - pos[o + 1]) * sc;
          pos[o + 2] += (pos[T + 2] + dz * L * j - pos[o + 2]) * sc;
        }
      }
      for (int k = k1; k < m - 1; k++) {
        int a = ob + k * 3, b_ = a + 3;
        float dx = pos[b_] - pos[a], dy = pos[b_ + 1] - pos[a + 1], dz = pos[b_ + 2] - pos[a + 2];
        float l = sqrtf_(dx * dx + dy * dy + dz * dz); if (l == 0.0f) l = 1e-9f;
        float c = (l - L) / l, wa = k <= k1 ? 0.0f : 0.5f, wb = k <= k1 ? 1.0f : 0.5f;
        pos[a] += dx * c * wa; pos[a + 1] += dy * c * wa; pos[a + 2] += dz * c * wa;
        pos[b_] -= dx * c * wb; pos[b_ + 1] -= dy * c * wb; pos[b_ + 2] -= dz * c * wb;
        if (k < m - 2) {
          int e = a + 6;
          float ex = pos[e] - pos[a], ey = pos[e + 1] - pos[a + 1], ez = pos[e + 2] - pos[a + 2];
          float le = sqrtf_(ex * ex + ey * ey + ez * ez); if (le == 0.0f) le = 1e-9f;
          float rest = 2.0f * L * 0.96f;
          if (le < rest) {
            float kk = (float)(k - k1 + 1), rm = 1.0f - kk / (float)m;
            float sc = (rm * rm * 0.5f + 0.04f) * 0.6f, ce = ((le - rest) / le) * sc;
            float fa = k <= k1 ? 0.0f : 0.5f, fe = k <= k1 ? 1.0f : 0.5f;
            pos[a] += ex * ce * fa; pos[a + 1] += ey * ce * fa; pos[a + 2] += ez * ce * fa;
            pos[e] -= ex * ce * fe; pos[e + 1] -= ey * ce * fe; pos[e + 2] -= ez * ce * fe;
          }
        }
      }
    }
  }

  ftl_pass(s, useKp, false, ftlK);

  if (useKp && tie >= 0.999f) {
    // bandGather via knot
    float px = 0, py = 0, pz = 0; int c = 0;
    for (int g = 0; g < n; g++) {
      int k1 = kp[g]; if (k1 <= 1) continue;
      int kk = k1 + 3 < m - 1 ? k1 + 3 : m - 1;
      int o = (g * m + kk) * 3;
      float dx = pos[o] - hox, dy = pos[o + 1] - hoy, dz = pos[o + 2] - hoz;
      px += dx * hx0 + dy * hx1 + dz * hx2; py += dx * hy0 + dy * hy1 + dz * hy2; pz += dx * hz0 + dy * hz1 + dz * hz2; c++;
    }
    if (c > 0) {
      float pullx = px / c, pully = py / c, pullz = pz / c;
      float hc0 = F[65], hc1 = F[66], hc2 = F[67], hr0 = F[68], hr1 = F[69], hr2 = F[70];
      float rx = F[77], ry = (0.012f + (F[78] - 0.012f)), rz = F[79];
      double az0 = atan2_d(rx - hc0, -(rz - hc2)), ap = atan2_d(pullx - hc0, -(pullz - hc2));
      double d = ap - az0;
      d -= TAU_D * (double)((int)floord_(d / TAU_D + 0.5));
      double dd = d * 0.8; if (dd < -0.95) dd = -0.95; else if (dd > 0.95) dd = 0.95;
      double az = az0 + dd;
      double yy = (ry - hc1) / hr1, r2 = 1.0 - yy * yy; if (r2 < 0.05) r2 = 0.05;
      double ring = sqrtd_(r2), sx = sin_d(az) * hr0 * ring, sz = -cos_d(az) * hr2 * ring;
      double nx = sx / (hr0 * hr0), ny = (ry - hc1) / (hr1 * hr1), nz = sz / (hr2 * hr2);
      double nl = sqrtd_(nx * nx + ny * ny + nz * nz); if (nl == 0.0) nl = 1.0;
      nx /= nl; ny /= nl; nz /= nl;
      double hl = sqrtd_(nx * nx + nz * nz); if (hl == 0.0) hl = 1.0;
      float kpx = (float)(hc0 + sx + (nx / hl) * 0.018), kpy = ry, kpz = (float)(hc2 + sz + (nz / hl) * 0.018);
      float ax = pullx - kpx, ay = pully - kpy, azv = pullz - kpz;
      float al = sqrtf_(ax * ax + ay * ay + azv * azv); if (al == 0.0f) al = 1.0f;
      ax /= al; ay /= al; azv /= al;
      float cwX = hox + hx0 * kpx + hy0 * kpy + hz0 * kpz;
      float cwY = hoy + hx1 * kpx + hy1 * kpy + hz1 * kpz;
      float cwZ = hoz + hx2 * kpx + hy2 * kpy + hz2 * kpz;
      float awX = hx0 * ax + hy0 * ay + hz0 * azv;
      float awY = hx1 * ax + hy1 * ay + hz1 * azv;
      float awZ = hx2 * ax + hy2 * ay + hz2 * azv;
      for (int g = 0; g < n; g++) {
        int k1 = kp[g]; if (k1 <= 1 || k1 + 1 >= m) continue;
        int o = (g * m + k1 + 1) * 3;
        float dx = pos[o] - cwX, dy = pos[o + 1] - cwY, dz = pos[o + 2] - cwZ;
        float alg = dx * awX + dy * awY + dz * awZ;
        float rrx = dx - awX * alg, rry = dy - awY * alg, rrz = dz - awZ * alg;
        float rl = sqrtf_(rrx * rrx + rry * rry + rrz * rrz);
        if (rl <= 0.009f) continue;
        float kk = ((rl - 0.009f) / rl) * 0.5f;
        pos[o] -= rrx * kk; pos[o + 1] -= rry * kk; pos[o + 2] -= rrz * kk;
        prev[o] -= rrx * kk * 0.5f; prev[o + 1] -= rry * kk * 0.5f; prev[o + 2] -= rrz * kk * 0.5f;
      }
    }
    if (live) {
      for (int g = 0; g < n; g++) {
        int k1 = kp[g], span = m - 1 - k1; if (span < 1) span = 1;
        for (int k = k1 + 1; k < m - 1; k++) {
          int a = (g * m + k - 1) * 3, b_ = a + 3, c_ = b_ + 3;
          float ax = pos[b_] - pos[a], ay = pos[b_ + 1] - pos[a + 1], az = pos[b_ + 2] - pos[a + 2];
          float la = sqrtf_(ax * ax + ay * ay + az * az); if (la == 0.0f) la = 1e-9f;
          ax /= la; ay /= la; az /= la;
          float vx = pos[c_] - pos[b_], vy = pos[c_ + 1] - pos[b_ + 1], vz = pos[c_ + 2] - pos[b_ + 2];
          float l = sqrtf_(vx * vx + vy * vy + vz * vz); if (l == 0.0f) l = 1e-9f;
          float cs = (ax * vx + ay * vy + az * vz) / l;
          double lim = 0.2 + 0.4 * pow_d((double)(k - k1) / (double)span, 1.5), cm = cos_d(lim);
          if ((double)cs >= cm) continue;
          float px_ = vx / l - ax * cs, py_ = vy / l - ay * cs, pz_ = vz / l - az * cs;
          float lp = sqrtf_(px_ * px_ + py_ * py_ + pz_ * pz_); if (lp < 1e-6f) continue;
          px_ /= lp; py_ /= lp; pz_ /= lp;
          float sm = sin_f(lim), cmf = (float)cm;
          float nx = pos[b_] + (ax * cmf + px_ * sm) * l, ny = pos[b_ + 1] + (ay * cmf + py_ * sm) * l, nz = pos[b_ + 2] + (az * cmf + pz_ * sm) * l;
          float ex = nx - pos[c_], ey = ny - pos[c_ + 1], ez = nz - pos[c_ + 2];
          pos[c_] = nx; pos[c_ + 1] = ny; pos[c_ + 2] = nz;
          prev[c_] += ex * 0.5f; prev[c_ + 1] += ey * 0.5f; prev[c_ + 2] += ez * 0.5f;
        }
      }
    }
  }

  // Repel
  {
    const float R0 = 0.0026f, FAN = 0.007f;
    for (int g = 0; g < n; g++) for (int j = 0; j < 6; j++) {
      int h = s->nbr[g * 6 + j];
      if (h < g) continue;
      int ka = useKp ? kp[g] : 1, kb = useKp ? kp[h] : 1;
      int kMin = ka < kb ? ka : kb; kMin = kMin + 1 > 3 ? kMin + 1 : 3;
      int kMax_ = ka > kb ? ka : kb;
      for (int k = kMin; k < m; k++) {
        int a = (g * m + k) * 3, b_ = (h * m + k) * 3;
        float wa = k > ka ? 1.0f : 0.0f, wb = k > kb ? 1.0f : 0.0f;
        float dx = pos[b_] - pos[a], dy = pos[b_ + 1] - pos[a + 1], dz = pos[b_ + 2] - pos[a + 2];
        float d2 = dx * dx + dy * dy + dz * dz;
        float R = useKp ? R0 + FAN * sstepf((float)kMax_, (float)(m - 1), (float)k) : R0;
        if (d2 < R * R && d2 > 1e-12f) {
          float d = sqrtf_(d2), c = ((R - d) / d) * 0.5f / (wa + wb);
          pos[a] -= dx * c * wa; pos[a + 1] -= dy * c * wa; pos[a + 2] -= dz * c * wa;
          pos[b_] += dx * c * wb; pos[b_ + 1] += dy * c * wb; pos[b_ + 2] += dz * c * wb;
        }
      }
    }
  }

  bool useKc = useKp && tie >= 0.999f;
  s->stepF[262] = 0.0f; s->stepF[263] = 0.0f;
  collide_pass(s, useKc, false);
  ftl_pass(s, useKp, false, ftlK);
  collide_pass(s, useKc, true);
  ftl_pass(s, useKp, true, ftlK);
}

} // extern "C"
