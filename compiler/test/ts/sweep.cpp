// The maths sweep on C++ and WASM: one digest per function over the inputs proof.js makes. Build with -I the folder of maths.hpp.
#include <bit>
#include <cmath>
#include <cstdio>
#include "maths.hpp"

struct Digest {
  uint64_t h = 0xcbf29ce484222325ull;
  void word(uint64_t w) { for (int i = 0; i < 64; i += 8) { h ^= (w >> i) & 255; h *= 0x100000001b3ull; } }
  void real(double x) { word(std::isnan(x) ? 0x7ff8000000000000ull : std::bit_cast<uint64_t>(x)); }
};
static uint32_t seed;
static uint32_t u32() { return seed = seed * 1664525u + 1013904223u; }
static double unit() { return u32() / 4294967296.0; }
static const double special[] = {0, -0.0, 0.5, -0.5, 1.5, -1.5, 2.5, -2.5, 0.49999999999999994, -0.49999999999999994, 4503599627370495.5, 4503599627370496, 9007199254740993.0, 5e-324, -5e-324, 2.2250738585072014e-308, 1e-310, 1e-300, 1, -1, 1e15};
static const int specials = sizeof special / sizeof *special;
static double wild() {
  uint64_t lo = u32(), hi = u32();
  double x = std::bit_cast<double>(lo | hi << 32);
  return std::isfinite(x) ? x : unit();
}
static double any(int i) { return i < specials ? special[i] : (i & 1 ? wild() : (unit() * 2 - 1) * std::ldexp(1.0, int(u32() % 40))); }
static double angle(int i) { return i < specials && std::fabs(special[i]) < 800000 ? special[i] : (unit() * 2 - 1) * std::ldexp(1.0, int(u32() % 20)); }
static double within(int bits) { return (unit() * 2 - 1) * std::ldexp(1.0, int(u32() % bits)); }

template <class F> static void line(const char* name, F each) {
  Digest d;
  seed = 20261101;
  for (int i = 0; i < 200000; i += 1) each(d, i);
  std::printf("%s %016llx\n", name, (unsigned long long)d.h);
}

int main() {
  using namespace maths;
  long fused_differs = 0;
  line("sine", [](Digest& d, int i) { d.real(sine(angle(i))); });
  line("cosine", [](Digest& d, int i) { d.real(cosine(angle(i))); });
  line("mul_add", [&](Digest& d, int i) { double a = 1 + unit(), b = 1 + unit(), c = (unit() - 0.5) * 8; fused_differs += std::fma(a, b, c) != a * b + c; d.real(mul_add(a, b, c)); });
  line("mul_sub", [](Digest& d, int i) { double a = any(i), b = any(i), c = any(i); d.real(mul_sub(a, b, c)); });
  line("single_mul_add", [](Digest& d, int i) { float a = float(unit() * 4), b = float(unit() * 4), c = float(unit() - 0.5); d.real(single_mul_add(a, b, c)); });
  line("rounded", [](Digest& d, int i) { d.real(rounded(any(i))); });
  line("floored", [](Digest& d, int i) { d.real(floored(any(i))); });
  line("ceiled", [](Digest& d, int i) { d.real(ceiled(any(i))); });
  line("rooted", [](Digest& d, int i) { d.real(rooted(any(i))); });
  line("cut32", [](Digest& d, int i) { d.word(uint64_t(int64_t(cut32(within(31))))); });
  line("cut64", [](Digest& d, int i) { d.word(uint64_t(cut64(within(63)))); });
  line("wrapped", [](Digest& d, int i) { int32_t x = int32_t(u32()), n = int32_t(1 + u32() % 1000); d.word(uint64_t(int64_t(wrapped(x, n)))); });
  line("mixed", [](Digest& d, int i) { double a = any(i), b = any(i), t = unit(); d.real(mixed(a, b, t)); });
  line("sine8", [](Digest& d, int i) { d.word(uint64_t(int64_t(sine8(uint8_t(u32() >> 24))))); });
  line("fixed_mul", [](Digest& d, int i) { int16_t a = int16_t(u32() >> 16), b = int16_t(u32() >> 16); d.word(uint64_t(int64_t(fixed_mul(a, b)))); });
  line("int_mul", [](Digest& d, int i) { int32_t a = int32_t(u32()), b = int32_t(u32()); d.word(uint64_t(int64_t(int_mul(a, b)))); });
  line("uint_mul", [](Digest& d, int i) { uint32_t a = u32(), b = u32(); d.word(uint_mul(a, b)); });
  line("long_mul", [](Digest& d, int i) { uint64_t a = u32(), b = u32(), c = u32(), e = u32(); d.word(uint64_t(long_mul(int64_t(a | b << 32), int64_t(c | e << 32)))); });
  line("shifted", [](Digest& d, int i) { uint32_t a = u32(); int32_t n = int32_t(u32() % 32); d.word(shifted(a, n)); });
  std::printf("fused_differs %ld\n", fused_differs);
}
