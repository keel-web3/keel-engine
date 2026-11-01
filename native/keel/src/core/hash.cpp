// packages/core/src/hash.ts, random.ts, color.ts.
#include "keel/hash.hpp"

#include <string>

#include "keel/jsmath.hpp"

namespace keel {

std::uint32_t fnv1a32(std::string_view text) {
  std::uint32_t h = 2166136261u;
  const auto mix = [&](std::uint32_t unit) { h = (h ^ unit) * 16777619u; };
  for (std::size_t i = 0; i < text.size();) {
    const auto b = static_cast<unsigned char>(text[i]);
    const int more = b < 0x80 ? 0 : b < 0xe0 ? 1 : b < 0xf0 ? 2 : 3;
    std::uint32_t c = more == 0 ? b : b & (0x3f >> more);
    for (int k = 1; k <= more && i + k < text.size(); ++k) c = (c << 6) | (static_cast<unsigned char>(text[i + k]) & 0x3f);
    i += static_cast<std::size_t>(more) + 1;
    if (c >= 0x10000) {
      c -= 0x10000;
      mix(0xd800 + (c >> 10));
      mix(0xdc00 + (c & 0x3ff));
    } else {
      mix(c);
    }
  }
  return h;
}

std::uint32_t seed_tag_hash(std::string_view seed, std::string_view tag) {
  std::string text(seed);
  text += '|';
  text += tag;
  std::uint32_t h = fnv1a32(text);
  h ^= h >> 16;
  h *= 0x85ebca6bu;
  h ^= h >> 13;
  h *= 0xc2b2ae35u;
  h ^= h >> 16;
  return h;
}

double Mulberry32::next() {
  a_ += 0x6d2b79f5u;
  std::uint32_t t = (a_ ^ (a_ >> 15)) * (a_ | 1u);
  t ^= t + (t ^ (t >> 7)) * (t | 61u);
  return (t ^ (t >> 14)) / 4294967296.0;
}

double srgb8_to_linear(double byte) {
  const double value = byte / 255;
  return value <= 0.04045 ? value / 12.92 : jsmath::pow((value + 0.055) / 1.055, 2.4);
}

}  // namespace keel
