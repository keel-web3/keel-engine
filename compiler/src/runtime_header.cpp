// molten.hpp, the small runtime every generated header includes. `build` writes it beside the output.
#include "lower_cpp.hpp"
#include "runtime_dmath.hpp"

namespace molten {

const char* const kRuntimeHeader = R"RUNTIME(// molten.hpp: what generated Molten C++ calls. Written by `molten build`. Do not edit.
// Build with -ffp-contract=off, so a * b + c is never fused and every backend gets the same bits.
// The pragma is a second guard for clang. Compilers that ignore it still need the flag.
#pragma once
#pragma STDC FP_CONTRACT OFF
#include <algorithm>
#include <compare>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <memory>
#include <tuple>
#include <utility>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <type_traits>
#include <vector>

namespace mol {

inline constexpr double TICK = 120;

// Fixed point. q8 is 8.8 and q4 is 12.4, held as int16_t. A product floors, and a quotient truncates, as the
// cartridge's C does: both go through 32 bits, and the result wraps to 16.
inline constexpr int64_t rmul(int64_t a, int64_t b, int frac) { return int64_t((__int128(a) * b) >> frac); }
inline constexpr int64_t rdiv(int64_t a, int64_t b, int frac) { return b == 0 ? 0 : int64_t((__int128(a) * (__int128(1) << frac)) / b); }
// Comes back round a range, which can be wider than the type that holds it.
inline constexpr int64_t wrap_range(int64_t x, int64_t low, int64_t high) {
  __int128 span = __int128(high) - low + 1, left = (__int128(x) - low) % span;
  return int64_t(left < 0 ? left + span + low : left + low);
}
inline constexpr int16_t qmul(int16_t a, int16_t b, int frac) { return int16_t(uint16_t(uint32_t((int32_t(a) * int32_t(b)) >> frac))); }
inline constexpr int16_t qdiv(int16_t a, int16_t b, int frac) { return b == 0 ? int16_t(0) : int16_t(uint16_t(uint32_t((int32_t(a) * (int32_t(1) << frac)) / int32_t(b)))); }
// A quarter sine in q8, 0 to 64 of a 256-step turn. One table, so every backend gets the same bits.
inline constexpr int16_t kQuarterSine[65] = {0,6,13,19,25,31,38,44,50,56,62,68,74,80,86,92,98,104,109,115,121,126,132,137,142,147,152,157,162,167,172,177,181,185,190,194,198,202,206,209,213,216,220,223,226,229,231,234,237,239,241,243,245,247,248,250,251,252,253,254,255,255,256,256,256};
inline int16_t sin8(uint8_t a) {
  uint8_t q = a & 63;
  int16_t v = (a & 64) ? kQuarterSine[64 - q] : kQuarterSine[q];
  return (a & 128) ? int16_t(-v) : v;
}
inline int16_t cos8(uint8_t a) { return sin8(uint8_t(a + 64)); }
inline constexpr double inf = std::numeric_limits<double>::infinity();

struct Vec3 {
  double x = 0, y = 0, z = 0;
};

// Where a `draw ... at place` line draws. The engine reads it inside a stub, and defines these two for a space's cells and a recipe's levels.
inline Vec3 drawn_at{};
template <class Space> void draw_space(const Space& space, const Vec3& at);
template <class Recipe> void draw_recipe(const Recipe& recipe, const Vec3& at);

inline Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec3 operator-(Vec3 a) { return {-a.x, -a.y, -a.z}; }
inline Vec3 operator*(Vec3 a, double s) { return {a.x * s, a.y * s, a.z * s}; }
inline Vec3 operator*(double s, Vec3 a) { return {s * a.x, s * a.y, s * a.z}; }
inline Vec3 operator/(Vec3 a, double s) { return {a.x / s, a.y / s, a.z / s}; }

// Signed integers wrap. C++ signed overflow is undefined, so these go through unsigned.
template <class T> constexpr T add(T a, T b) { using U = std::make_unsigned_t<T>; return T(U(a) + U(b)); }
template <class T> constexpr T sub(T a, T b) { using U = std::make_unsigned_t<T>; return T(U(a) - U(b)); }
template <class T> constexpr T mul(T a, T b) {
  // Through 32 bits at least: two uint16_t promote to int, and 65535 * 65535 overflows that.
  using U = std::make_unsigned_t<T>;
  using W = std::conditional_t<(sizeof(T) < 4), uint32_t, U>;
  return T(U(W(U(a)) * W(U(b))));
}
template <class T> constexpr T neg(T a) { using U = std::make_unsigned_t<T>; return T(U(0) - U(a)); }

// A shift count wraps to the type's width, as it does in WASM and JS.
template <class T> constexpr T shl(T a, int n) { using U = std::make_unsigned_t<T>; return T(U(U(a) << (n & (sizeof(T) * 8 - 1)))); }
template <class T> constexpr T shr(T a, int n) { return T(a >> (n & (sizeof(T) * 8 - 1))); }

// x ^ n by repeated multiplication. std::pow isn't exact across engines.
template <class T> constexpr T pow(T base, int32_t n) {
  bool invert = n < 0;
  uint32_t left = invert ? uint32_t(0) - uint32_t(n) : uint32_t(n);
  T out = T(1);
  T square = base;
  while (left != 0) {
    if (left & 1u) {
      if constexpr (std::is_integral_v<T>) out = mul(out, square); else out = T(out * square);
    }
    left >>= 1;
    if (left != 0) {
      if constexpr (std::is_integral_v<T>) square = mul(square, square); else square = T(square * square);
    }
  }
  if constexpr (std::is_floating_point_v<T>) return invert ? T(1) / out : out;
  else return invert ? T(0) : out;
}

// Fixed point is its value over a power of two, whichever way it converts. A real to fixed point is the nearest step, with
// halves away from zero, which is what a literal bakes to. It wraps like any other conversion, and NaN and infinity give 0.
template <class T> inline T to_int(double x);
inline int16_t to_fixed(double x, int frac) {
  double scaled = x * double(1 << frac);
  double whole = std::trunc(scaled);
  if (std::fabs(scaled - whole) >= 0.5) whole += scaled < 0 ? -1 : 1;
  return to_int<int16_t>(whole);
}
template <class T> constexpr T from_fixed(int64_t raw, int frac) { return T(raw) / T(1 << frac); }

// A real number to an integer: drop the fraction, then wrap, as JS `| 0` does. NaN and infinity give 0.
template <class T> inline T to_int(double x) {
  if (!(std::fabs(x) < std::numeric_limits<double>::infinity())) return T(0);
  double whole = std::trunc(x);
  if (std::fabs(whole) < 9223372036854775808.0) return T(uint64_t(int64_t(whole)));
  double low = std::fmod(whole, 18446744073709551616.0);
  if (low < 0) low += 18446744073709551616.0;
  return T(uint64_t(low));
}

// A word on a conversion. Clamp stops at the type's ends where wrapping would come back round. NaN gives 0.
template <class T, class S> constexpr T clamp_int(S x) {
  if (std::cmp_less(x, std::numeric_limits<T>::min())) return std::numeric_limits<T>::min();
  if (std::cmp_greater(x, std::numeric_limits<T>::max())) return std::numeric_limits<T>::max();
  return T(x);
}
template <class T> inline T clamp_real(double x) {
  if (x != x) return T(0);
  double whole = std::trunc(x);
  if (whole <= double(std::numeric_limits<T>::min())) return std::numeric_limits<T>::min();
  if (whole >= double(std::numeric_limits<T>::max())) return std::numeric_limits<T>::max();
  return T(whole);
}
inline int16_t clamp_fixed(double x, int frac) {
  if (x != x) return 0;
  double scaled = x * double(1 << frac);
  if (scaled >= 32767.0) return 32767;
  if (scaled <= -32768.0) return -32768;
  return to_fixed(x, frac);
}
template <class S> constexpr int16_t clamp_to_fixed(S x, int frac) {
  if (std::cmp_greater(x, 32767 >> frac)) return 32767;
  if (std::cmp_less(x, -32768 >> frac)) return -32768;
  return int16_t(int32_t(x) * (1 << frac));
}

// Raw fixed point down by `by` bits. floor is a plain shift, so it's not here.
enum class Step { ceil, trunc, round, near };
template <class R> constexpr R step_down(R raw, int by, Step how) {
  R down = raw >> by;
  R rest = raw - down * (R(1) << by);
  R half = R(1) << (by - 1);
  switch (how) {
    case Step::ceil: return down + (rest != 0 ? 1 : 0);
    case Step::trunc: return down + (raw < 0 && rest != 0 ? 1 : 0);
    case Step::round: return down + (rest >= half ? 1 : 0);
    default: return down + (raw < 0 ? (rest > half ? 1 : 0) : (rest >= half ? 1 : 0));
  }
}

// `known` in a run: the value has to survive the conversion. A shipped build doesn't come here.
inline const char* known_table = "";
inline uint64_t known_row = 0;
struct KnownMiss {
  std::string table, what;
  uint64_t row;
};
inline std::vector<KnownMiss> known_missed;
template <class T, class S> inline T known_check(T out, S from, int from_frac, int to_frac, const char* where) {
  bool held = false;
  if constexpr (std::is_floating_point_v<S>) {
    held = double(from) == double(out) / double(1 << to_frac);
  } else {
    __extension__ typedef __int128 Wide;
    held = Wide(from) * (1 << to_frac) == Wide(out) * (1 << from_frac);
  }
  if (!held && known_missed.size() < 64) known_missed.push_back({known_table, std::string("a `known` broke at ") + where, known_row});
  return out;
}

inline double floor(double x) { return std::floor(x); }
inline float floor(float x) { return std::floor(x); }
inline double ceil(double x) { return std::ceil(x); }
inline float ceil(float x) { return std::ceil(x); }
inline double sqrt(double x) { return std::sqrt(x); }
inline float sqrt(float x) { return std::sqrt(x); }
inline double abs(double x) { return std::fabs(x); }
inline float abs(float x) { return std::fabs(x); }
template <class T> constexpr T abs(T x) requires std::is_integral_v<T> { return x < 0 ? neg(x) : x; }

// Rounds halves up, as JS Math.round does.
inline double round(double x) {
  double down = std::floor(x);
  return x - down >= 0.5 ? down + 1 : down;
}

// min and max match JS Math.min and Math.max: NaN wins, and -0 is below 0.
template <class T> inline T min(T a, T b) {
  if constexpr (std::is_floating_point_v<T>) {
    if (a != a) return a;
    if (b != b) return b;
    if (a == 0 && b == 0) return std::signbit(a) ? a : b;
  }
  return b < a ? b : a;
}

template <class T> inline T max(T a, T b) {
  if constexpr (std::is_floating_point_v<T>) {
    if (a != a) return a;
    if (b != b) return b;
    if (a == 0 && b == 0) return std::signbit(a) ? b : a;
  }
  return b > a ? b : a;
}

template <class T> inline T mix(T a, T b, T t) { return a + t * (b - a); }

// The integer in 0..count that's equal to value modulo count.
// Text, as bytes. A code past the end is 0.
inline int32_t code_at(const std::string& s, int32_t i) { return i >= 0 && size_t(i) < s.size() ? int32_t(uint8_t(s[size_t(i)])) : 0; }
inline int32_t text_size(const std::string& s) { return int32_t(s.size()); }
// JS counts text in UTF-16 units and Molten in bytes, so a hash KEEL keeps over units has these. `size` comes back as the count.
inline int32_t utf16_walk(const std::string& s, int32_t want, int32_t& size) {
  size = 0;
  for (size_t i = 0; i < s.size();) {
    uint8_t b = uint8_t(s[i]);
    int more = b >= 0xf0 ? 3 : b >= 0xe0 ? 2 : b >= 0xc0 ? 1 : 0;
    uint32_t c = more == 3 ? b & 7u : more == 2 ? b & 15u : more == 1 ? b & 31u : b;
    for (int k = 1; k <= more && i + size_t(k) < s.size(); k += 1) c = (c << 6) | (uint8_t(s[i + size_t(k)]) & 63u);
    i += size_t(more) + 1;
    if (c >= 0x10000) {
      if (want == size) return int32_t(0xd800 + ((c - 0x10000) >> 10));
      if (want == size + 1) return int32_t(0xdc00 + ((c - 0x10000) & 0x3ff));
      size += 2;
    } else {
      if (want == size) return int32_t(c);
      size += 1;
    }
  }
  return 0;
}
inline int32_t utf16_at(const std::string& s, int32_t i) { int32_t size = 0; return utf16_walk(s, i, size); }
inline int32_t utf16_size(const std::string& s) { int32_t size = 0; utf16_walk(s, -1, size); return size; }
// A hole in a text. A whole number prints with no point, a real one to two places, the same on every backend.
inline std::string shown(const std::string& s) { return s; }
inline std::string shown(bool b) { return b ? "true" : "false"; }
template <class T> requires std::is_integral_v<T> inline std::string shown(T v) { return std::to_string(v); }
inline std::string shown(double v) {
  char out[64];
  if (std::fabs(v) < 9e15 && v == double(int64_t(v))) std::snprintf(out, sizeof out, "%lld", (long long)int64_t(v));
  else std::snprintf(out, sizeof out, "%.2f", v);
  return out;
}
inline std::string shown(float v) { return shown(double(v)); }

// A count of 0 gives 0. So does -1, which divides the lowest value out of range in C++ and leaves nothing over anyway.
template <class T> constexpr T wrap(T value, T count) {
  if (count == T(0)) return T(0);
  if constexpr (std::is_signed_v<T>) {
    if (count == T(-1)) return T(0);
  }
  T left = T(value % count);
  return left < T(0) ? add(left, count) : left;
}

// Toward zero, on the integers themselves. A count of 0 gives 0, and the lowest value by -1 comes back round.
template <class T> constexpr T div(T value, T count) {
  if (count == T(0)) return T(0);
  if constexpr (std::is_signed_v<T>) {
    if (count == T(-1)) return T(std::make_unsigned_t<T>(0) - std::make_unsigned_t<T>(value));
  }
  return T(value / count);
}
template <class T> constexpr T rem(T value, T count) {
  if (count == T(0)) return T(0);
  if constexpr (std::is_signed_v<T>) {
    if (count == T(-1)) return T(0);
  }
  return T(value % count);
}
template <class T> constexpr int32_t clz(T value) { return std::countl_zero(std::make_unsigned_t<T>(value)); }
template <class T, class N> constexpr T rotl(T value, N count) { return T(std::rotl(std::make_unsigned_t<T>(value), int(uint64_t(count) & (sizeof(T) * 8 - 1)))); }

inline double length(Vec3 a) { return std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z); }
inline Vec3 unit(Vec3 a) {
  double l = length(a);
  return {a.x / l, a.y / l, a.z / l};
}

template <class T> inline bool in_range(T x, T low, T high) { return x >= low && x <= high; }

// Which rows of a face a query holds. near is every row closer than `radius`, in row order.
using Rows = std::vector<uint32_t>;

template <class Place> inline Rows near(size_t count, Place place, Vec3 at, double radius) {
  Rows out;
  for (size_t i = 0; i < count; i += 1) {
    Vec3 d = place(i) - at;
    if (d.x * d.x + d.y * d.y + d.z * d.z < radius * radius) out.push_back(uint32_t(i));
  }
  return out;
}

template <class Test> inline Rows where(const Rows& rows, Test test) {
  Rows out;
  for (uint32_t i : rows) {
    if (test(i)) out.push_back(i);
  }
  return out;
}

// One row of a face: the face as it stood at the end of last tick, and which row.
template <class Face> struct Row {
  const Face* face = nullptr;
  size_t i = 0;
};

template <class Face, class Key> inline std::optional<Row<Face>> get_row(const Face& face, const std::optional<Key>& key) {
  if (!key) return std::nullopt;
  for (size_t i = 0; i < face.count; i += 1) {
    if (face.key[i] == *key) return Row<Face>{&face, i};
  }
  return std::nullopt;
}

inline Rows every(size_t count) {
  Rows out(count);
  for (size_t i = 0; i < count; i += 1) out[i] = i;
  return out;
}

template <class Face, class Test> inline std::optional<Row<Face>> first_row(const Face& face, const Rows& rows, Test test) {
  for (size_t i : rows) {
    Row<Face> row{&face, i};
    if (test(row)) return row;
  }
  return std::nullopt;
}

// The row with the smallest number. A tie goes to the first.
template <class Face, class Score> inline std::optional<Row<Face>> closest_row(const Face& face, const Rows& rows, Score score) {
  std::optional<Row<Face>> best;
  double least = 0;
  for (size_t i : rows) {
    Row<Face> row{&face, i};
    const double s = score(row);
    if (!best || s < least) best = row, least = s;
  }
  return best;
}

// What was sent last tick lands now: in key order, and in sent order within a key. A send to a row that
// has ended lands nowhere. Rows that share a key are taken in row order, so the first row of a key is the one a send
// lands on, on every engine: an unstable sort here picked a different row from TS once a table held over about 30 rows.
template <class Key, class Event, class Land> inline void deliver(std::vector<std::pair<Key, Event>>& queue, const std::vector<Key>& keys, Land land) {
  std::stable_sort(queue.begin(), queue.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
  std::vector<size_t> rows(keys.size());
  for (size_t i = 0; i < rows.size(); i += 1) rows[i] = i;
  std::stable_sort(rows.begin(), rows.end(), [&](size_t a, size_t b) { return keys[a] < keys[b]; });
  size_t at = 0;
  for (const auto& sent : queue) {
    while (at < rows.size() && keys[rows[at]] < sent.first) at += 1;
    if (at < rows.size() && keys[rows[at]] == sent.first) land(rows[at], sent.second);
  }
}

// Rows stop in place, so the ones left keep their order. `ends` is sorted with no repeats.
template <class T> inline void erase_rows(std::vector<T>& column, const std::vector<size_t>& ends) {
  size_t kept = 0, next = 0;
  for (size_t i = 0; i < column.size(); i += 1) {
    if (next < ends.size() && ends[next] == i) {
      next += 1;
      continue;
    }
    if (kept != i) column[kept] = std::move(column[i]);
    kept += 1;
  }
  column.resize(kept);
}

inline void settle_ends(std::vector<size_t>& ends) {
  std::sort(ends.begin(), ends.end());
  ends.erase(std::unique(ends.begin(), ends.end()), ends.end());
}

// Exact bits, for golden vectors.
constexpr double bits(uint64_t b) { return std::bit_cast<double>(b); }
constexpr uint64_t bits_of(double x) { return std::bit_cast<uint64_t>(x); }
inline bool same(double a, double b) { return bits_of(a) == bits_of(b); }
inline bool same(float a, float b) { return std::bit_cast<uint32_t>(a) == std::bit_cast<uint32_t>(b); }
template <class T> inline bool same(T a, T b) requires std::is_integral_v<T> { return a == b; }
inline bool same(Vec3 a, Vec3 b) { return same(a.x, b.x) && same(a.y, b.y) && same(a.z, b.z); }

// What the vectors and always lines found. Plain text, so it works in a WASM with no libc output.
// The engine's exact cosine, from packages/core/src/dmath.ts (fdlibm's s_cos.c), for |x| up to 2^19 * pi/2.
// A bigger angle stops, since nothing here needs fdlibm's long reduction.
inline int32_t hi_word(double x) { return int32_t(std::bit_cast<uint64_t>(x) >> 32); }
inline double from_hi(uint32_t hi) { return std::bit_cast<double>(uint64_t(hi) << 32); }
inline double k_sin(double x, double y) {
  int32_t ix = hi_word(x) & 0x7fffffff;
  if (ix < 0x3e400000) return x;
  double z = x * x, v = z * x;
  double r = 8.33333333332248946124e-03 + z * (-1.98412698298579493134e-04 + z * (2.75573137070700676789e-06 + z * (-2.50507602534068634195e-08 + z * 1.58969099521155010221e-10)));
  return x - ((z * (0.5 * y - v * r) - y) - v * -1.66666666666666324348e-01);
}
inline double k_cos(double x, double y) {
  int32_t ix = hi_word(x) & 0x7fffffff;
  if (ix < 0x3e400000) return 1;
  double z = x * x;
  double r = z * (4.16666666666666019037e-02 + z * (-1.38888888888741095749e-03 + z * (2.48015872894767294178e-05 + z * (-2.75573143513906633035e-07 + z * (2.08757232129817482790e-09 + z * -1.13596475577881948265e-11)))));
  if (ix < 0x3fd33333) return 1 - (0.5 * z - (z * r - x * y));
  double qx = ix > 0x3fe90000 ? 0.28125 : from_hi(uint32_t(ix - 0x00200000));
  double hz = 0.5 * z - qx, a = 1 - qx;
  return a - (hz - (z * r - x * y));
}
inline int rem_pio2(double x, double& y0, double& y1) {
  static const int32_t hw[32] = {0x3ff921fb, 0x400921fb, 0x4012d97c, 0x401921fb, 0x401f6a7a, 0x4022d97c, 0x4025fdbb, 0x402921fb, 0x402c463a, 0x402f6a7a, 0x4031475c, 0x4032d97c,
    0x40346b9c, 0x4035fdbb, 0x40378fdb, 0x403921fb, 0x403ab41b, 0x403c463a, 0x403dd85a, 0x403f6a7a, 0x40407e4c, 0x4041475c, 0x4042106c, 0x4042d97c,
    0x4043a28c, 0x40446b9c, 0x404534ac, 0x4045fdbb, 0x4046c6cb, 0x40478fdb, 0x404858eb, 0x404921fb};
  const double p1 = 1.57079632673412561417e+00, p1t = 6.07710050650619224932e-11, p2 = 6.07710050630396597660e-11, p2t = 2.02226624879595063154e-21;
  const double p3 = 2.02226624871116645580e-21, p3t = 8.47842766036889956997e-32;
  int32_t hx = hi_word(x), ix = hx & 0x7fffffff;
  if (ix <= 0x3fe921fb) { y0 = x; y1 = 0; return 0; }
  if (ix < 0x4002d97c) {
    if (hx > 0) {
      double z = x - p1;
      if (ix != 0x3ff921fb) { y0 = z - p1t; y1 = (z - y0) - p1t; }
      else { z -= p2; y0 = z - p2t; y1 = (z - y0) - p2t; }
      return 1;
    }
    double z = x + p1;
    if (ix != 0x3ff921fb) { y0 = z + p1t; y1 = (z - y0) + p1t; }
    else { z += p2; y0 = z + p2t; y1 = (z - y0) + p2t; }
    return -1;
  }
  if (ix > 0x413921fb) std::abort();
  double t = std::fabs(x);
  int32_t n = int32_t(t * 6.36619772367581382433e-01 + 0.5);
  double fn = n, r = t - fn * p1, w = fn * p1t;
  if (n < 32 && ix != hw[n - 1]) {
    y0 = r - w;
  } else {
    int32_t j = ix >> 20;
    y0 = r - w;
    int32_t i = j - ((hi_word(y0) >> 20) & 0x7ff);
    if (i > 16) {
      t = r; w = fn * p2; r = t - w; w = fn * p2t - ((t - r) - w); y0 = r - w;
      i = j - ((hi_word(y0) >> 20) & 0x7ff);
      if (i > 49) { t = r; w = fn * p3; r = t - w; w = fn * p3t - ((t - r) - w); y0 = r - w; }
    }
  }
  y1 = (r - y0) - w;
  if (hx < 0) { y0 = -y0; y1 = -y1; return -n; }
  return n;
}
inline double dcos(double x) {
  int32_t ix = hi_word(x) & 0x7fffffff;
  if (ix <= 0x3fe921fb) return k_cos(x, 0);
  if (ix >= 0x7ff00000) return x - x;
  double a = 0, b = 0;
  int n = rem_pio2(x, a, b);
  switch (n & 3) {
    case 0: return k_cos(a, b);
    case 1: return -k_sin(a, b);
    case 2: return -k_cos(a, b);
    default: return k_sin(a, b);
  }
}

inline double dsin(double x) {
  int32_t ix = hi_word(x) & 0x7fffffff;
  if (ix <= 0x3fe921fb) {
    if (ix < 0x3e400000) return x;
    double z = x * x, v = z * x;
    double r = 8.33333333332248946124e-03 + z * (-1.98412698298579493134e-04 + z * (2.75573137070700676789e-06 + z * (-2.50507602534068634195e-08 + z * 1.58969099521155010221e-10)));
    return x + v * (-1.66666666666666324348e-01 + z * r);
  }
  if (ix >= 0x7ff00000) return x - x;
  double a = 0, b = 0;
  int n = rem_pio2(x, a, b);
  switch (n & 3) {
    case 0: return k_sin(a, b);
    case 1: return k_cos(a, b);
    case 2: return -k_sin(a, b);
    default: return -k_cos(a, b);
  }
}

)RUNTIME" R"RUNTIME(
// The rest of dmath, from the same source.
)RUNTIME" MOLTEN_DMATH_CPP R"RUNTIME(
using dm::dtan; using dm::datan; using dm::datan2; using dm::dexp; using dm::dlog; using dm::dlog10; using dm::dlog2; using dm::dpow; using dm::dcbrt; using dm::dasin; using dm::dacos; using dm::dhypot;

// One part of one thing: what a manifest lists, and the bytes once it's built.
struct Part {
  std::string path, base, kind = "generated", parent_path;
  int32_t index = -1, number = -1, parent = -1;
  std::vector<std::string> tags;
  std::vector<std::pair<std::string, std::string>> values;
  std::function<std::vector<float>()> make;
  std::vector<float> art;
  uint64_t size = 0, digest = 0;
};
inline uint64_t fnv(const void* data, size_t bytes) {
  uint64_t h = 0xcbf29ce484222325ull;
  const unsigned char* p = static_cast<const unsigned char*>(data);
  for (size_t i = 0; i < bytes; i += 1) { h ^= p[i]; h *= 0x100000001b3ull; }
  return h;
}
// What a path asks for: a part, a branch of them, a tag, or a value. Empty asks for all of it.
struct Select {
  std::string path, value_name, value;
  bool tag = false;
  int32_t index = -1;
  bool wants(const Part& p) const {
    if (!path.empty()) {
      if (tag) {
        if (std::find(p.tags.begin(), p.tags.end(), path) == p.tags.end()) return false;
      } else if (p.base != path && p.base.rfind(path + ".", 0) != 0) {
        return false;
      }
    }
    if (index >= 0 && p.index != index) return false;
    if (!value_name.empty()) {
      bool found = false;
      for (const auto& v : p.values) found = found || (v.first == value_name && v.second == value);
      if (!found) return false;
    }
    return true;
  }
};
inline std::string text_of(double v) { char b[40]; std::snprintf(b, sizeof(b), "%.17g", v); return b; }
inline std::string text_of(int64_t v) { return std::to_string(v); }
inline std::string text_of(int32_t v) { return std::to_string(v); }
inline std::string text_of(bool v) { return v ? "true" : "false"; }
inline std::string text_of(const std::string& v) { return v; }
inline std::string text_of(std::initializer_list<const char*> names, int v) { return *(names.begin() + v); }
inline std::vector<Part> finish(std::vector<Part> rows, const Select& s, bool art) {
  std::vector<Part> out;
  for (Part& p : rows) {
    if (!s.wants(p)) continue;
    if (art && p.make) {
      p.art = p.make();
      p.size = p.art.size() * sizeof(float);
      p.digest = fnv(p.art.data(), p.size);
    }
    p.make = nullptr;
    out.push_back(std::move(p));
  }
  std::stable_sort(out.begin(), out.end(), [](const Part& a, const Part& b) { return a.number < b.number; });
  return out;
}
inline int32_t number_of(const std::vector<Part>& rows, const std::string& path) {
  for (const Part& p : rows) {
    if (p.path == path) return p.number;
  }
  return -1;
}
// A hit gives a number, from the spheres. This is the path that number has.
inline std::string path_of(const std::vector<Part>& rows, int32_t number) {
  for (const Part& p : rows) {
    if (p.number == number) return p.path;
  }
  return "";
}
// What generated things share. The same key gives the same pointer, and nothing here is ever written again.
template <class Key, class Value>
class Shared {
 public:
  template <class Make>
  std::shared_ptr<const Value> get(const Key& key, Make make) {
    auto it = held_.find(key);
    if (it != held_.end()) return it->second;
    auto made = std::make_shared<const Value>(make());
    held_.emplace(key, made);
    return made;
  }
  size_t size() const { return held_.size(); }
 private:
  std::map<Key, std::shared_ptr<const Value>> held_;
};

struct Report {
  int checks = 0;
  int failures = 0;
  size_t used = 0;
  char text[2048] = {};
  void put(const char* s) {
    while (*s != 0 && used + 1 < sizeof(text)) text[used++] = *s++;
  }
  void put(uint64_t v) {
    const char* digits = "0123456789abcdef";
    for (int shift = 60; shift >= 0; shift -= 4) {
      char one[2] = {digits[(v >> shift) & 15], 0};
      put(one);
    }
  }
  const char* table = "";  // Which table is being checked, for a replay.
  void (*on_fail)(Report&, const char*, uint64_t) = nullptr;
  void check(bool ok, const char* what, uint64_t which) {
    checks += 1;
    if (ok) return;
    failures += 1;
    if (on_fail != nullptr) on_fail(*this, what, which);
    put(what);
    put(" failed at ");
    put(which);
    put("\n");
  }
};

// Seeded stand-ins for `any` and `unit` in an always line. `any` real numbers span sizes from
// 2^-8 up to 2^32, either sign. They're always finite: an always line says nothing about NaN.
struct Sample {
  uint64_t state;
  uint64_t next() {
    state += 0x9e3779b97f4a7c15ull;
    uint64_t z = state;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return z ^ (z >> 31);
  }
  double real() {
    double whole = double(next() >> 11) / 9007199254740992.0;
    int size = int(next() % 40) - 8;
    double sized = size >= 0 ? whole * double(uint64_t(1) << size) : whole / double(uint64_t(1) << -size);
    return next() & 1 ? -sized : sized;
  }
  template <class T> T any() {
    if constexpr (std::is_floating_point_v<T>) return T(real());
    else return T(next());
  }
  Vec3 direction() {
    double x = double(next() >> 11) / 4503599627370496.0 - 1;
    double y = double(next() >> 11) / 4503599627370496.0 - 1;
    double z = double(next() >> 11) / 4503599627370496.0 - 1;
    return unit(Vec3{x, y, z});
  }
};

}  // namespace mol

// What a screen says to the engine. A build with a screen needs these from its host.
namespace stubs::ui {
void title(const std::string& line);
void note(const std::string& line);
void line(const std::string& line);
void alert(const std::string& line);
void cell(const std::string& name, const std::string& value);
void button(const std::string& label, bool on, const std::string& action, std::vector<double> args);
void row();
}
)RUNTIME";

}  // namespace molten
