// A cut with no machine behind it: the same numbers as the cartridge's runtime, and its report in a file.
// test/gbc_compare.mjs reads that file as it reads a cartridge's battery RAM.
#ifndef MOLTEN_RT_H
#define MOLTEN_RT_H
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define MOLTEN_QUEUE 8
#define MOLTEN_STUB(name, ...) static void name(__VA_ARGS__) {}
static uint8_t input_pad;
static uint32_t w_tick;
static uint8_t overflowed;
static uint8_t saved[1 << 17];
static size_t saved_at = 32;
static void rt_overflow(uint8_t what) { overflowed |= (uint8_t)(1 << what); }
static void rt_save(const void* from, uint16_t size) {
  memcpy(saved + saved_at, from, size);
  saved_at += size;
}
static const int16_t quarter_sine[65] = {0,6,13,19,25,31,38,44,50,56,62,68,74,80,86,92,98,104,109,115,121,126,132,137,142,147,152,157,162,167,172,177,181,185,190,194,198,202,206,209,213,216,220,223,226,229,231,234,237,239,241,243,245,247,248,250,251,252,253,254,255,255,256,256,256};
static int16_t rt_sin8(uint8_t a) {
  uint8_t q = a & 63;
  int16_t v = (a & 64) ? quarter_sine[64 - q] : quarter_sine[q];
  return (a & 128) ? (int16_t)-v : v;
}
static int16_t rt_cos8(uint8_t a) { return rt_sin8((uint8_t)(a + 64)); }
static int16_t rt_min(int16_t a, int16_t b) { return a < b ? a : b; }
static int16_t rt_max(int16_t a, int16_t b) { return a > b ? a : b; }
static int16_t rt_abs(int16_t a) { return a < 0 ? (int16_t)-a : a; }
static uint16_t rt_umin(uint16_t a, uint16_t b) { return a < b ? a : b; }
static uint16_t rt_umax(uint16_t a, uint16_t b) { return a > b ? a : b; }
static int16_t rt_wrap(int16_t a, int16_t n) {
  if (n == 0 || n == -1) return 0;
  int16_t m = a % n;
  return m < 0 ? (int16_t)(m + n) : m;
}
static int32_t rt_clamp32(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : v; }
static int32_t rt_min32(int32_t a, int32_t b) { return a < b ? a : b; }
static int32_t rt_max32(int32_t a, int32_t b) { return a > b ? a : b; }
// As rt_step_down, for a value in a wider range.
static int32_t rt_step32(int32_t raw, uint8_t by, uint8_t how) {
  int32_t down = raw >> by;
  uint32_t rest = (uint32_t)raw & (((uint32_t)1 << by) - 1u);
  uint32_t half = (uint32_t)1 << (by - 1);
  if (how == 1) return down + (rest != 0 ? 1 : 0);
  if (how == 2) return down + (raw < 0 && rest != 0 ? 1 : 0);
  if (how == 3) return down + (rest >= half ? 1 : 0);
  return down + (raw < 0 ? (rest > half ? 1 : 0) : (rest >= half ? 1 : 0));
}
// Towards 0, 0 by 0, on magnitudes: SDCC's 32-bit division on an SM83 can't be trusted with a sign.
static int32_t rt_rdiv32(int32_t a, int32_t b) {
  uint32_t x = a < 0 ? (uint32_t)0 - (uint32_t)a : (uint32_t)a, y = b < 0 ? (uint32_t)0 - (uint32_t)b : (uint32_t)b;
  uint32_t q;
  if (y == 0) return 0;
  q = x / y;
  return (a < 0) != (b < 0) ? (int32_t)((uint32_t)0 - q) : (int32_t)q;
}
static uint32_t rt_clampu32(uint32_t v, uint32_t hi) { return v > hi ? hi : v; }
// Raw fixed point down by `by` bits: 1 ceil, 2 trunc, 3 round, 4 near. A plain shift is floor.
static int16_t rt_step_down(int16_t raw, uint8_t by, uint8_t how) {
  int16_t down = (int16_t)(raw >> by);
  uint16_t rest = (uint16_t)raw & (uint16_t)((1u << by) - 1u);
  uint16_t half = (uint16_t)(1u << (by - 1));
  if (how == 1) return (int16_t)(down + (rest != 0 ? 1 : 0));
  if (how == 2) return (int16_t)(down + (raw < 0 && rest != 0 ? 1 : 0));
  if (how == 3) return (int16_t)(down + (rest >= half ? 1 : 0));
  return (int16_t)(down + (raw < 0 ? (rest > half ? 1 : 0) : (rest >= half ? 1 : 0)));
}
static int32_t rt_wrap32(int32_t a, int32_t n) {
  if (n == 0 || n == -1) return 0;
  // On magnitudes: SDCC's 32-bit % on an SM83 gives the wrong sign for a negative count.
  uint32_t left = (a < 0 ? (uint32_t)0 - (uint32_t)a : (uint32_t)a) % (n < 0 ? (uint32_t)0 - (uint32_t)n : (uint32_t)n);
  if (left == 0 || a >= 0) return (int32_t)left;
  return (int32_t)((uint32_t)n - left);
}
static uint32_t rt_magnitude(int32_t a) {
  if (a < 0) return (uint32_t)0 - (uint32_t)a;
  return (uint32_t)a;
}
// On magnitudes, for the same reason as rt_wrap32. A count of 0 gives 0, and the lowest value by -1 comes back round.
static uint32_t rt_udiv32(uint32_t a, uint32_t n) {
  if (n == 0) return 0;
  return a / n;
}
static uint32_t rt_urem32(uint32_t a, uint32_t n) {
  if (n == 0) return 0;
  return a % n;
}
static int32_t rt_div32(int32_t a, int32_t n) {
  uint32_t q = rt_udiv32(rt_magnitude(a), rt_magnitude(n));
  if (a < 0) q = (uint32_t)0 - q;
  if (n < 0) q = (uint32_t)0 - q;
  return (int32_t)q;
}
static int32_t rt_rem32(int32_t a, int32_t n) {
  uint32_t r = rt_urem32(rt_magnitude(a), rt_magnitude(n));
  if (a < 0) r = (uint32_t)0 - r;
  return (int32_t)r;
}
// A bit at a time: no 32-bit shift by a count, which some of these machines have no code for.
static int32_t rt_clz32(uint32_t x) {
  int32_t n = 0;
  if (x == 0) return 32;
  while ((x & 0x80000000UL) == 0) {
    x += x;
    n += 1;
  }
  return n;
}
static uint32_t rt_rotl32(uint32_t x, uint8_t n, uint8_t width, uint32_t top) {
  n &= (uint8_t)(width - 1);
  while (n != 0) {
    uint8_t out = (x & top) != 0 ? 1 : 0;
    x &= ~top;
    x += x;
    if (out) x |= 1;
    n -= 1;
  }
  return x;
}
// Back round a range with its low end at `low`.
static int32_t rt_wrap_range(int32_t v, int32_t low, int32_t span) { return rt_wrap32(v - low, span) + low; }
static int16_t rt_qmul8(int16_t a, int16_t b) { return (int16_t)(((int32_t)a * b) >> 8); }
static int16_t rt_qmul4(int16_t a, int16_t b) { return (int16_t)(((int32_t)a * b) >> 4); }
static int16_t rt_qdiv8(int16_t a, int16_t b) { return b == 0 ? 0 : (int16_t)(((int32_t)a * 256) / b); }
static int16_t rt_qdiv4(int16_t a, int16_t b) { return b == 0 ? 0 : (int16_t)(((int32_t)a * 16) / b); }
MOLTEN_STUB(rt_draw_begin, void)
MOLTEN_STUB(rt_draw_end, void)
MOLTEN_STUB(rt_draw_sheet, uint8_t s, int16_t x, int16_t y, uint8_t v)
MOLTEN_STUB(rt_draw_spot, int16_t x, int16_t y, uint8_t l)
MOLTEN_STUB(rt_show_camera, int16_t x, int16_t y)
MOLTEN_STUB(rt_show_meter, uint8_t a, int16_t v, int16_t t)
MOLTEN_STUB(rt_screen, uint8_t on)
MOLTEN_STUB(rt_line, uint8_t y)
MOLTEN_STUB(rt_text, const char* s)
MOLTEN_STUB(rt_number, uint16_t v)
#endif
