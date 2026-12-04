// The one-word generator several JS modules with no `needs` carry as `random` or `seeded`: seed >>> 0 || 1, then one Mulberry32
// step per draw. In a header because those modules take only host maths from core, and core's Mulberry32 isn't host maths.
#pragma once

#include <cmath>
#include <cstdint>

namespace keel::js {

/** ToUint32: `x >>> 0`, for any double. */
inline std::uint32_t to_uint32(double x) {
  if (!std::isfinite(x)) return 0;
  double m = std::fmod(std::trunc(x), 4294967296.0);
  if (m < 0) m += 4294967296.0;
  return static_cast<std::uint32_t>(m);
}

class Seeded {
 public:
  explicit Seeded(double seed) : s_(to_uint32(seed)) {
    if (s_ == 0) s_ = 1;
  }
  double operator()() {
    s_ += 0x6d2b79f5u;
    std::uint32_t t = (s_ ^ (s_ >> 15)) * (1u | s_);
    t = (t + (t ^ (t >> 7)) * (61u | t)) ^ t;
    return (t ^ (t >> 14)) / 4294967296.0;
  }

 private:
  std::uint32_t s_;
};

}  // namespace keel::js
