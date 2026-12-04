// Small hashes and streams: packages/core/src/hash.ts, random.ts and color.ts. Text is UTF-8 here and is hashed as the
// UTF-16 code units the TypeScript sees, so a seed that holds a surrogate pair hashes the same.
#pragma once

#include <cstdint>
#include <string_view>

namespace keel {

std::uint32_t fnv1a32(std::string_view utf8);
/** The same bits as a signed integer. */
inline std::int32_t fnv1a32_signed(std::string_view utf8) { return static_cast<std::int32_t>(fnv1a32(utf8)); }
std::uint32_t seed_tag_hash(std::string_view seed, std::string_view tag);

/** createMulberry32: a 32-bit stream with one word of state, so it saves and restores. */
class Mulberry32 {
 public:
  explicit Mulberry32(std::uint32_t seed) : a_(seed) {}
  double next();
  std::uint32_t state() const { return a_; }
  void restore(std::uint32_t state) { a_ = state; }

 private:
  std::uint32_t a_;
};

/** A presentation sRGB byte in linear light. Its `**` is keel::jsmath's. */
double srgb8_to_linear(double byte);

}  // namespace keel
