// The drawn inputs vectors/tools/maths-ops.ts sweeps over: a 32-bit xorshift, each draw u turned into u / 2^32.
#pragma once

#include <array>
#include <cstdint>
#include <functional>

namespace keel::vectors {

using Draw = std::function<double()>;

inline Draw drawer(std::uint32_t seed) {
  return [x = seed]() mutable {
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return x / 4294967296.0;
  };
}
// C++ doesn't promise the order of arguments in one list, so each is drawn into a name first.
template <std::size_t N>
std::array<double, N> take(Draw& r) {
  std::array<double, N> v{};
  for (double& x : v) x = r();
  return v;
}

}  // namespace keel::vectors
