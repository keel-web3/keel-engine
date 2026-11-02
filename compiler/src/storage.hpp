// What holds a range on a small machine. A range type's value is the same whatever holds it, so this can't change a result.
#pragma once
#include <string>

#include "types.hpp"

namespace molten {

struct Store {
  int bits = 0;  // 0 if it fits nothing up to 32 bits.
  bool is_signed = false;
  std::string name() const { return (is_signed ? "i" : "u") + std::to_string(bits); }
  std::string c_name() const { return (is_signed ? "int" : "uint") + std::to_string(bits) + "_t"; }
};

// The smallest that holds it, and no smaller than `least`: in code a machine's word is cheapest, in a table the bytes are.
inline Store pick_store(const Bounds& r, int least) {
  bool is_signed = r.lo < 0;
  for (int bits : {8, 16, 32}) {
    if (bits < least) continue;
    Exact low = is_signed ? -(Exact(1) << (bits - 1)) : 0;
    Exact high = is_signed ? (Exact(1) << (bits - 1)) - 1 : (Exact(1) << bits) - 1;
    if (r.lo >= low && r.hi <= high) return {bits, is_signed};
  }
  return {0, is_signed};
}

}  // namespace molten
