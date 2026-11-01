// keel/materials' painted atlas in integer maths, with no libc, no allocator and no exceptions. Every value is a 32-bit Q16 or an exact 64-bit product.
// It follows packages/materials/src/atlas.ts step for step, with the same draws in the same order, so the shapes stay and only rounding moves. Sine, atan2 and
// the two powers are small approximations, so its pixels are close to the module's, not equal: docs/WASM-TEXTURES.md has the number.
// tools/wasm-textures/int-paint.mjs is the same code in JavaScript. A change here is a change there, and tools/test/wasm-textures.test.mjs holds them equal.
#include <stdint.h>

#define EXPORT extern "C" __attribute__((used, visibility("default")))
extern "C" unsigned char __heap_base;

namespace {
using i32 = int32_t;
using u32 = uint32_t;
using i64 = int64_t;
constexpr i32 ONE = 65536;

// x ** 2.4 at x = i / 32, and x ** 0.85 at x = i / 32.
const i32 kPow24[65] = {0,16,84,223,446,761,1179,1707,2353,3121,4019,5052,6225,7544,9012,10635,12417,14361,16473,18755,21213,23848,26665,29667,32857,36239,39816,43591,47566,51746,56132,60728,65536,70559,75800,81261,86945,92855,98992,105360,111960,118796,125869,133182,140736,148535,156581,164875,173420,182218,191270,200580,210149,219979,230073,240431,251056,261951,273116,284554,296267,308256,320524,333071,345901};
const i32 kPow85[33] = {0,3444,6208,8763,11191,13528,15795,18007,20171,22295,24384,26442,28471,30476,32457,34418,36358,38281,40187,42077,43952,45813,47661,49496,51319,53131,54933,56723,58504,60275,62038,63791,65536};
// Family, then ramp and accent, then twelve colours. The module's MATERIAL_PALETTES, as bytes.
const unsigned char kRamps[5][2][12][3] = {{{{13,12,13},{23,20,18},{29,24,21},{34,28,24},{39,31,26},{44,35,29},{50,39,32},{57,44,35},{65,50,39},{75,57,44},{88,66,51},{108,81,62}},{{13,12,13},{23,20,18},{29,24,21},{34,28,24},{39,31,26},{44,35,29},{50,39,32},{57,44,35},{65,50,39},{75,57,44},{88,66,51},{108,81,62}}},{{{14,34,11},{27,49,13},{36,59,14},{44,68,16},{52,78,18},{61,88,21},{71,99,25},{81,111,29},{93,123,32},{107,137,35},{123,151,39},{146,171,49}},{{8,26,12},{16,38,16},{21,45,19},{25,51,21},{30,58,24},{36,65,28},{43,74,32},{50,84,37},{59,94,43},{68,105,48},{83,120,46},{123,152,45}}},{{{48,20,6},{72,29,7},{87,36,6},{100,42,8},{113,47,8},{125,54,9},{140,62,11},{156,72,13},{174,83,16},{190,95,18},{208,108,20},{226,130,28}},{{43,16,9},{59,20,12},{70,23,14},{80,25,15},{91,27,17},{102,30,19},{115,35,21},{129,38,25},{143,42,27},{159,47,29},{172,53,33},{192,66,38}}},{{{42,15,26},{61,22,38},{78,30,49},{95,40,61},{112,51,74},{130,63,88},{148,76,103},{166,91,119},{184,108,136},{201,127,154},{217,149,173},{232,176,196}},{{44,20,36},{64,29,51},{82,39,65},{99,50,79},{116,62,94},{134,75,109},{152,89,125},{170,105,142},{187,122,159},{203,142,177},{219,164,195},{235,192,215}}},{{{31,49,64},{58,81,101},{84,108,130},{110,135,158},{138,159,181},{162,179,197},{182,195,209},{199,208,220},{212,218,227},{222,226,232},{229,231,236},{237,237,240}},{{31,49,64},{58,81,101},{84,108,130},{110,135,158},{138,159,181},{162,179,197},{182,195,209},{199,208,220},{212,218,227},{222,226,232},{229,231,236},{237,237,240}}}};

unsigned char* top;
void* take(u32 bytes) {
  unsigned char* at = top;
  top += (bytes + 7) & ~7u;
  const u32 have = static_cast<u32>(__builtin_wasm_memory_size(0)) * 65536u, want = static_cast<u32>(reinterpret_cast<uintptr_t>(top));
  if (want > have) __builtin_wasm_memory_grow(0, (want - have + 65535u) >> 16);
  return at;
}
void fill(void* at, u32 bytes) {
  auto* p = static_cast<unsigned char*>(at);
  for (u32 i = 0; i < bytes; i += 1) p[i] = 0;
}

inline i32 mul(i32 a, i32 b) { return static_cast<i32>((static_cast<i64>(a) * b) >> 16); }
inline i32 div(i32 a, i32 b) { return static_cast<i32>((static_cast<i64>(a) * 65536) / b); }
inline i32 clamp01(i32 t) { return t < 0 ? 0 : t > ONE ? ONE : t; }
inline i32 min(i32 a, i32 b) { return a < b ? a : b; }
inline i32 max(i32 a, i32 b) { return a > b ? a : b; }
inline i32 abs(i32 a) { return a < 0 ? -a : a; }
inline i32 smooth(i32 a, i32 b, i32 t) {
  const i32 x = clamp01(div(t - a, b - a));
  return mul(mul(x, x), 3 * ONE - 2 * x);
}
// One turn is 65536.
inline i32 isin(i32 turn) {
  const i32 t = turn & 0xffff, q = t >> 14;
  i32 x = (t & 0x3fff) << 2;
  if (q & 1) x = ONE - x;
  const i32 x2 = mul(x, x), s = mul(x, 102874 - mul(x2, 41906 - mul(x2, 4568)));
  return q & 2 ? -s : s;
}
inline i32 icos(i32 turn) { return isin(turn + 16384); }
inline i32 iatan2(i32 y, i32 x) {
  const i32 ax = abs(x), ay = abs(y);
  if (ax == 0 && ay == 0) return 0;
  const bool steep = ay > ax;
  const i32 z = steep ? div(ax, ay) : div(ay, ax);
  i32 a = mul(z, 8192 + mul(ONE - z, 2552 + mul(z, 691)));
  if (steep) a = 16384 - a;
  if (x < 0) a = 32768 - a;
  return y < 0 ? -a : a;
}
inline i32 pow24(i32 x) {
  const i32 v = min(x, 2 * ONE - 1), i = v >> 11, f = (v & 2047) << 5;
  return kPow24[i] + mul(kPow24[i + 1] - kPow24[i], f);
}
inline i32 pow85(i32 x) {
  const i32 v = min(x, ONE - 1), i = v >> 11, f = (v & 2047) << 5;
  return kPow85[i] + mul(kPow85[i + 1] - kPow85[i], f);
}

struct Rand {
  u32 s;
  u32 next() {
    s += 0x6d2b79f5u;
    u32 t = (s ^ (s >> 15)) * (1u | s);
    t = (t + (t ^ (t >> 7)) * (61u | t)) ^ t;
    return t ^ (t >> 14);
  }
  i32 q() { return static_cast<i32>(next() >> 16); }
};

struct Noise {
  i32 size;
  i32* grid;
  Noise(Rand& rand, i32 size_) : size(size_), grid(static_cast<i32*>(take((size_ + 1) * (size_ + 1) * 4))) {
    for (i32 i = 0; i < (size + 1) * (size + 1); i += 1) grid[i] = rand.q();
  }
  i32 at(i32 x, i32 y) const {
    const i32 gx = clamp01(x) * size, gy = clamp01(y) * size;
    const i32 ix = min(size - 1, gx >> 16), iy = min(size - 1, gy >> 16);
    const i32 fx = gx - (ix << 16), fy = gy - (iy << 16);
    const i32 sx = mul(mul(fx, fx), 3 * ONE - 2 * fx), sy = mul(mul(fy, fy), 3 * ONE - 2 * fy);
    const i32* g = grid + iy * (size + 1) + ix;
    const i32 upper = g[0] + mul(g[1] - g[0], sx), lower = g[size + 1] + mul(g[size + 2] - g[size + 1], sx);
    return upper + mul(lower - upper, sy);
  }
};

struct Block {
  i32 n, columns, side;
  i32* field;
  i32* lean;
};

i32 knots(const i32 (*table)[2], i32 count, i32 t) {
  i32 i = 1;
  while (i < count - 1 && t > table[i][0]) i += 1;
  const i32 a = table[i - 1][0], va = table[i - 1][1], b = table[i][0], vb = table[i][1];
  return va + mul(vb - va, clamp01(div(t - a, b - a)));
}
void shade_rows(Block& block, const i32 (*table)[2], i32 count) {
  for (i32 y = 0; y < block.side; y += 1) {
    const i32 f = knots(table, count, ((2 * y + 1) << 15) / block.side);
    for (i32 x = 0; x < block.side; x += 1) block.field[y * block.side + x] = mul(block.field[y * block.side + x], f);
  }
}

const i32 kPlate[7][2] = {{0, 22282}, {4588, 39322}, {18350, 56361}, {39322, 48497}, {47186, 34079}, {60293, 26214}, {65536, 3932}};
const i32 kBarkRows[4][2] = {{0, 76022}, {11141, 65536}, {52429, 65536}, {65536, 52429}};
const i32 kSnowRows[5][2] = {{0, 65536}, {19661, 64225}, {39322, 58982}, {47186, 40632}, {65536, 31457}};

void bark(Block& b, Rand& rand, i32 variance) {
  const i32 n = b.n, side = b.side;
  i32* field = b.field;
  const Noise grain(rand, 24);
  for (i32 c = 0; c < b.columns; c += 1) {
    const i32 x0 = c * n;
    i32 y0 = -(mul(rand.q(), n * 91750) >> 16);
    while (y0 < side) {
      const i32 length = (n * (ONE + mul(rand.q(), ONE + variance)) + 32768) >> 16;
      const i32 y1 = y0 + length;
      const i32 gain = ONE + mul(mul(rand.q() - 32768, 15729), 32768 + variance);
      struct {
        i32 x, from, to;
      } furrows[4];
      const i32 count = 2 + (mul(rand.q(), 144179) >> 16);
      for (i32 k = 0; k < count; k += 1) {
        const i32 t = (k << 16) + 32768 + mul(rand.q() - 32768, 39322);
        const i32 x = 2 + (((t / count) * (n - 5) + 32768) >> 16);
        const i32 reach = (length * (29491 + mul(rand.q(), 36045)) + 32768) >> 16;
        if (rand.q() < 39322) { furrows[k].x = x; furrows[k].from = y0 + 1; furrows[k].to = y0 + 1 + reach; }
        else { furrows[k].x = x; furrows[k].from = y1 - 1 - reach; furrows[k].to = y1 - 1; }
      }
      for (i32 y = max(0, y0); y < min(side, y1); y += 1) {
        const i32 along = ((y - y0) << 16) / length;
        i32 walls[6], open = 1;
        walls[0] = 0;
        for (i32 k = 0; k < count; k += 1) {
          if (y < furrows[k].from || y >= furrows[k].to) continue;
          i32 at = open;
          while (at > 1 && walls[at - 1] > furrows[k].x) { walls[at] = walls[at - 1]; at -= 1; }
          walls[at] = furrows[k].x;
          open += 1;
        }
        walls[open] = n - 1;
        for (i32 x = 0; x < n; x += 1) {
          i32 t = mul(knots(kPlate, 7, (x << 16) / (n - 1)), gain);
          bool in_furrow = false;
          for (i32 k = 1; k < open; k += 1) in_furrow = in_furrow || walls[k] == x;
          if (in_furrow) t = mul(t, 27525);
          else {
            i32 w = 0;
            while (x > walls[w + 1]) w += 1;
            const i32 a = walls[w], e = walls[w + 1], r = ((x - a) << 16) / max(1, e - a);
            t = mul(t, 53740 + mul(mul(23593, isin(min(ONE, mul(r, 81920)) >> 1)), ONE - mul(22938, r)));
          }
          if (y == y0) t = mul(t, 9830);
          else if (y == y0 + 1) t = mul(t, x > 0 && x < n - 1 ? 73402 : 39322);
          else if (y == y1 - 1) t = mul(t, 47186);
          t = mul(t, ONE - mul(7864, along));
          t += mul(grain.at(((x0 + x) << 16) / side, mul((y << 16) / side, 22938)) - 32768, 9175);
          field[y * side + x0 + x] = t;
        }
      }
      y0 = y1;
    }
  }
  shade_rows(b, kBarkRows, 4);
}

struct Leaflet {
  i32 x, y, along, across, angle, lobes, tone;
};
struct Rosette {
  i32 x, y, r, lean;
};

i32 lean_of(Rand& rand, i32 share) { return rand.q() < share ? 45875 + mul(rand.q(), 19661) : mul(rand.q(), 19661); }

void leaves(Block& b, Rand& rand, i32 variance, i32 size, i32 share) {
  const i32 n = b.n, side = b.side, cells = b.columns * b.columns;
  i32* field = b.field;
  auto* cover = static_cast<unsigned char*>(take(side * side));
  fill(cover, side * side);
  const Noise ground(rand, b.columns * 3);
  auto* cell_lean = static_cast<i32*>(take(cells * 4));
  for (i32 cell = 0; cell < cells; cell += 1) cell_lean[cell] = lean_of(rand, share);
  for (i32 y = 0; y < side; y += 1) {
    for (i32 x = 0; x < side; x += 1) {
      const i32 v = ((2 * (y % n) + 1) << 15) / n;
      const i32 edge = min(min(x % n, y % n), min(n - 1 - (x % n), n - 1 - (y % n)));
      const i32 rim = 16384 + mul(49152, smooth(-32768, 163840, edge << 16));
      field[y * side + x] = mul(rim, 26214 + mul(5243, ONE - v) + mul(ground.at((x << 16) / side, (y << 16) / side) - 32768, 10486));
      b.lean[y * side + x] = cell_lean[(y / n) * b.columns + x / n];
    }
  }
  auto* rosettes = static_cast<Rosette*>(take(cells * 2 * sizeof(Rosette)));
  i32 count = 0;
  for (i32 cell = 0; cell < cells; cell += 1) {
    const i32 cx = (cell % b.columns) * n, cy = cell / b.columns * n;
    const i32 r = mul(n * size, ONE + mul(mul(rand.q() - 32768, 19661), 32768 + variance));
    const i32 px = (cx << 16) + n * (32768 + mul(rand.q() - 32768, 13107));
    const i32 py = (cy << 16) + n * (30147 + mul(rand.q() - 32768, 9175));
    rosettes[count].x = px; rosettes[count].y = py; rosettes[count].r = r; rosettes[count].lean = cell_lean[cell];
    count += 1;
    if (rand.q() < 7864 + mul(variance, 13107)) {
      const bool right = rand.q() < 32768;
      const i32 qx = (cx << 16) + (right ? n << 16 : n * (19661 + mul(rand.q(), 26214)));
      const i32 qy = (cy << 16) + (right ? n * (19661 + mul(rand.q(), 32768)) : n << 16);
      rosettes[count].x = qx; rosettes[count].y = qy; rosettes[count].r = mul(r, 40632); rosettes[count].lean = cell_lean[cell];
      count += 1;
    }
  }
  for (i32 ro = 0; ro < count; ro += 1) {
    const Rosette rosette = rosettes[ro];
    const i32 leaves_in = 5 + (mul(rand.q(), 3 * ONE) >> 16);
    const i32 turn = rand.q();
    Leaflet list[8];
    for (i32 i = 0; i < leaves_in; i += 1) {
      const i32 angle = turn + (i << 16) / leaves_in + mul(rand.q() - 32768, 5215);
      const i32 reach = mul(rosette.r, 34079 + mul(rand.q(), 7864));
      Leaflet l;
      l.x = rosette.x + mul(icos(angle), reach);
      l.y = rosette.y + mul(isin(angle), reach);
      l.along = mul(rosette.r, 34079 + mul(rand.q(), 6554));
      l.across = mul(rosette.r, 27525 + mul(rand.q(), 5243));
      l.angle = angle;
      l.lobes = 5 + (mul(rand.q(), 2 * ONE) >> 16);
      l.tone = 55050 + mul(rand.q(), 10486);
      i32 at = i;
      while (at > 0 && list[at - 1].y > l.y) { list[at] = list[at - 1]; at -= 1; }
      list[at] = l;
    }
    const i32 heart = mul(rosette.r, 20972);
    list[leaves_in].x = rosette.x; list[leaves_in].y = rosette.y; list[leaves_in].along = heart; list[leaves_in].across = heart;
    list[leaves_in].angle = 0; list[leaves_in].lobes = 5; list[leaves_in].tone = 62259;
    const i32 reach_max = mul(rosette.r, 85197);
    const i32 y_from = (rosette.y - reach_max) >> 16, y_to = rosette.y + reach_max, x_from = (rosette.x - reach_max) >> 16, x_to = rosette.x + reach_max;
    for (i32 li = 0; li <= leaves_in; li += 1) {
      const Leaflet& l = list[li];
      for (i32 y = y_from; (y << 16) <= y_to; y += 1) {
        for (i32 x = x_from; (x << 16) <= x_to; x += 1) {
          if (x < 0 || y < 0 || x >= side || y >= side) continue;
          const i32 dx = (x << 16) + 32768 - l.x, dy = (y << 16) + 32768 - l.y;
          const i32 c = icos(l.angle), s = isin(l.angle);
          const i32 a = div(mul(dx, c) + mul(dy, s), l.along), e = div(mul(dy, c) - mul(dx, s), l.across);
          const i32 outline = ONE + mul(6554, icos(iatan2(e, a) * l.lobes)) - mul(7864, max(0, -a));
          const i64 r2 = static_cast<i64>(a) * a + static_cast<i64>(e) * e;
          if (outline <= 0 || r2 > static_cast<i64>(outline) * outline) continue;
          const i32 lit = clamp01(32768 - mul(div(dx + dy, l.along + l.across), 58982));
          const bool rib = abs(mul(e, l.across)) < 36045 && a < 45875;
          const i32 inner = outline - 13107, i = y * side + x;
          const i32 rim = r2 > static_cast<i64>(inner) * inner ? 45875 : ONE;
          field[i] = mul(mul(mul(39322 + mul(26214, lit), l.tone), rim), rib ? 57672 : ONE) + 16384;
          b.lean[i] = rosette.lean;
          cover[i] = 1;
        }
      }
    }
  }
  for (i32 y = side - 1; y > 0; y -= 1) {
    for (i32 x = side - 1; x > 0; x -= 1) {
      const i32 i = y * side + x;
      if (cover[i] == 0 && cover[i - side - 1] == 1) field[i] = mul(field[i], 45875);
    }
  }
}

void snow(Block& b, Rand& rand, i32 variance) {
  const i32 n = b.n, side = b.side, cells = b.columns * b.columns;
  i32* field = b.field;
  const Noise drift(rand, b.columns * 2);
  for (i32 cell = 0; cell < cells; cell += 1) {
    const i32 cx = (cell % b.columns) * n, cy = cell / b.columns * n;
    const i32 hx = 32768 + mul(mul(rand.q() - 32768, 6554), 32768 + variance);
    const i32 hy = 27525 + mul(rand.q() - 32768, 6554);
    const i32 gain = ONE + mul(mul(rand.q() - 32768, 6554), 32768 + variance);
    const i32 phase = rand.q() * 6;
    const i32 spacing = 294912 + mul(rand.q(), 98304);
    i32 lumps[4][2];
    for (i32 k = 0; k < 4; k += 1) {
      lumps[k][0] = rand.q();
      lumps[k][1] = 1638 + mul(mul(rand.q(), 2294), 32768 + variance);
    }
    for (i32 y = 0; y < n; y += 1) {
      for (i32 x = 0; x < n; x += 1) {
        const i32 u = ((2 * x + 1) << 15) / n, v = ((2 * y + 1) << 15) / n;
        const i32 angle = iatan2(v - hy, u - hx);
        i32 lump = 0;
        for (i32 k = 0; k < 4; k += 1) lump += mul(lumps[k][1], isin(angle * (k + 2) + lumps[k][0]));
        const i32 d = pow24(div(abs(u - hx), 39322)) + pow24(div(abs(v - hy), v < hy ? 36045 : 60293)) + lump;
        const i32 pillow = mul(mul(23593 + mul(41943, pow85(smooth(0, ONE, ONE - d))), 56361 + mul(9175, smooth(0, 19661, v))), ONE - mul(13107, smooth(22938, ONE, v)));
        const i32 crease = div(x * 39322 - ((n - y) << 16) + phase, spacing) & 0xffff;
        const i32 wind = crease < 13107 ? -3277 : crease < 26214 ? 1311 : 0;
        const i32 X = cx + x, Y = cy + y;
        field[Y * side + X] = mul(pillow + mul(wind, smooth(19661, 45875, pillow)), gain) + mul(drift.at((X << 16) / side, (Y << 16) / side) - 32768, 3932);
      }
    }
  }
  shade_rows(b, kSnowRows, 5);
}

void colour(const Block& b, const unsigned char (*ramps)[12][3], const i32* cell_gain, unsigned char* out, i32 width, i32 ox, i32 oy) {
  const i32 side = b.side, count = side * side;
  auto* key = static_cast<u32*>(take(count * 4));
  auto* order = static_cast<u32*>(take(count * 4));
  auto* spare = static_cast<u32*>(take(count * 4));
  auto* tally = static_cast<u32*>(take(2048 * 4));
  for (i32 i = 0; i < count; i += 1) {
    order[i] = i;
    key[i] = static_cast<u32>(mul(b.field[i], cell_gain[(i / side / b.n) * b.columns + (i % side) / b.n])) ^ 0x80000000u;
  }
  // Least digit first, and stable, so equal values stay in index order, as the module's comparison puts them.
  for (i32 pass = 0; pass < 3; pass += 1) {
    const i32 shift = pass * 11;
    fill(tally, 2048 * 4);
    for (i32 i = 0; i < count; i += 1) tally[(key[i] >> shift) & 2047] += 1;
    u32 sum = 0;
    for (i32 i = 0; i < 2048; i += 1) {
      const u32 c = tally[i];
      tally[i] = sum;
      sum += c;
    }
    for (i32 i = 0; i < count; i += 1) {
      const u32 v = order[i];
      spare[tally[(key[v] >> shift) & 2047]++] = v;
    }
    u32* swap = order;
    order = spare;
    spare = swap;
  }
  for (i32 rank = 0; rank < count; rank += 1) {
    const i32 i = static_cast<i32>(order[rank]), w = b.lean[i];
    const i32 p = static_cast<i32>((static_cast<i64>(2 * rank + 1) * 12 * 32768) / count) - 32768;
    const i32 s = max(0, min(10, p >> 16)), f = clamp01(p - (s << 16));
    const i32 o = ((oy + i / side) * width + ox + i % side) * 3;
    for (i32 k = 0; k < 3; k += 1) {
      const i32 r = (ramps[0][s][k] << 16) + (ramps[0][s + 1][k] - ramps[0][s][k]) * f;
      const i32 a = (ramps[1][s][k] << 16) + (ramps[1][s + 1][k] - ramps[1][s][k]) * f;
      out[o + k] = static_cast<unsigned char>((static_cast<i64>(r) * (ONE - w) + static_cast<i64>(a) * w + 2147483648LL) >> 32);
    }
  }
}

i32 at_width, at_height;
}  // namespace

/** families holds 3 bits a family, first family lowest: 0 bark, 1 foliage, 2 autumn, 3 blossom, 4 snow. variance is Q16. Returns the RGBA, or null for options out of range. */
EXPORT unsigned char* kt_paint(u32 families, i32 count, i32 columns, i32 pixels, i32 size, u32 seed, i32 variance) {
  if (count < 1 || count > 5 || columns < 1 || columns > 16 || pixels < 8 || pixels > 64 || size < 16 || size > 4096 || variance < 0 || variance > ONE) return nullptr;
  top = &__heap_base;
  const i32 blocks = count == 1 ? 1 : count <= 4 ? 2 : 3, rows = (count + blocks - 1) / blocks, side = columns * pixels;
  const i32 art_w = blocks * side, art_h = rows * side, width = size, height = (size * art_h * 2 + art_w) / (art_w * 2);
  auto* art = static_cast<unsigned char*>(take(art_w * art_h * 3));
  auto* rgba = static_cast<unsigned char*>(take(width * height * 4));
  fill(art, art_w * art_h * 3);
  unsigned char* const mark = top;
  for (i32 f = 0; f < count; f += 1) {
    top = mark;
    const u32 family = (families >> (f * 3)) & 7;
    if (family > 4) return nullptr;
    Rand rand{seed * 0x9e3779b1u ^ (static_cast<u32>(f + 1) * 0x85ebca6bu)};
    if (rand.s == 0) rand.s = 1;
    Block b{pixels, columns, side, static_cast<i32*>(take(side * side * 4)), static_cast<i32*>(take(side * side * 4))};
    fill(b.field, side * side * 4);
    fill(b.lean, side * side * 4);
    if (family == 0) bark(b, rand, variance);
    else if (family == 1) leaves(b, rand, variance, 28836, 26214);
    else if (family == 2) leaves(b, rand, variance, 30802, 16384 + mul(variance, 6554));
    else if (family == 3) leaves(b, rand, variance, 27525, 22938);
    else snow(b, rand, variance);
    const i32 cells = columns * columns;
    auto* gain = static_cast<i32*>(take(cells * 4));
    for (i32 c = 0; c < cells; c += 1) gain[c] = ONE + mul(mul(rand.q() - 32768, 10486), variance);
    colour(b, kRamps[family], gain, art, art_w, (f % blocks) * side, (f / blocks) * side);
  }
  for (i32 y = 0; y < height; y += 1) {
    const i32 ay = min(art_h - 1, (y * art_h) / height);
    for (i32 x = 0; x < width; x += 1) {
      const i32 ax = min(art_w - 1, (x * art_w) / width), a = (ay * art_w + ax) * 3, o = (y * width + x) * 4;
      rgba[o] = art[a]; rgba[o + 1] = art[a + 1]; rgba[o + 2] = art[a + 2]; rgba[o + 3] = 255;
    }
  }
  at_width = width;
  at_height = height;
  return rgba;
}
/** Nothing to start. Emscripten's linker wants these two, and shrinking drops __trap. */
EXPORT void _initialize() {}
EXPORT void __trap() { __builtin_trap(); }
/** One sine: the bench's tiny call. Only the bench's copy of the part keeps it. */
EXPORT i32 kt_sin(i32 turn) { return isin(turn); }
EXPORT i32 kt_width() { return at_width; }
EXPORT i32 kt_height() { return at_height; }
