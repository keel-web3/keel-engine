// Each line is what Molten says the answer is. Built with the undefined behaviour sanitizer, so a wrap
// that went through a C++ signed overflow stops the run.
#include <cmath>
#include <cstdio>
#include <cstring>
#include "gen/numbers.hpp"

using namespace test::numbers;

static int failures = 0;
#define SAME(a, b) do { if (!((a) == (b))) { std::printf("FAIL line %d\n", __LINE__); failures += 1; } } while (0)

static uint64_t bits(double x) { uint64_t b; std::memcpy(&b, &x, 8); return b; }

int main() {
  SAME(add_i32(LIMIT, 1), -2147483647 - 1);
  SAME(mul_i32(65536, 65536), 0);
  SAME(mul_i32(LIMIT, 2), -2);
  SAME(neg_i32(-2147483647 - 1), -2147483647 - 1);
  SAME(add_u8(SMALL, 10), uint8_t(4));
  SAME(mul_u32(0x80000000u, 2u), 0u);
  SAME(shift_left(1, 33), 2);
  SAME(shift_right(-16), -1);
  SAME(real_divide(1, 4), 0.25);
  SAME(to_u32(-1.0), 0xffffffffu);
  SAME(to_u32(4294967297.5), 1u);
  SAME(to_u32(std::nan("")), 0u);
  SAME(rounded(2.5), 3);
  SAME(rounded(-2.5), -2);
  SAME(rounded(0.49999999999999994), 0);
  SAME(bits(lowest(0.0, -0.0)), bits(-0.0));
  SAME(std::isnan(lowest(1.0, std::nan(""))), true);
  SAME(power(2.0, 10), 1024.0);
  SAME(power(2.0, -2), 0.25);
  SAME(power(3.0, 0), 1.0);
  // The chain is (a * 0.7) * 0.7 ... and differs from a * (0.7 * 0.7 ...), which is why it's defined.
  double a = 3200;
  for (int i = 0; i < 25; i += 1) {
    SAME(bits(chain(3200, i)), bits(a));
    a *= 0.7;
  }
  SAME(bits(chain(3200, 20)) != bits(apart(3200, 20)), true);
  SAME(added(5, 4), 11);
  SAME(fib(0), int64_t(0));
  SAME(fib(9), int64_t(34));
  SAME(fib(90), int64_t(2880067194370816120));
  SAME(tally(0, 1.5), 1.5);
  SAME(tally(-3, 1.5), 1.5);  // A range that's empty runs no turn, as sum's does.
  SAME(tally(3, 1), 12.0);    // (1 * 2 + 0) * 2 + 1 = 5, then 5 * 2 + 2: order is kept.
  SAME(nested(4), 10);        // 1, 2, 3, 4: each inner fold starts over.
  SAME(plain(Pattern::none), true);
  SAME(plain(Pattern::stripes), false);
  SAME(off() == Pattern::none, true);
  SAME(maybe(std::nullopt), true);
  SAME(maybe(Pattern::none), false);  // An optional's own none is "no value", not the member.
  SAME(looped(-1), 7);
  SAME(looped(9), 1);
  SAME(checked(std::optional<double>(2.5)), 2.5);
  SAME(checked(std::nullopt), 0.0);
  Cells cells;
  cells.count = 2;
  cells.rate = {2.0, -1.0};
  cells.heat = {0.0, 0.0};
  warm(cells);
  SAME(cells.heat[0], 2.0);
  SAME(cells.heat[1], 0.0);
  if (failures == 0) std::puts("ok");
  return failures == 0 ? 0 : 1;
}
