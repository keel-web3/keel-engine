// What composing a biome and staging one both read: a place on the land, and the small picks the catalogue's rules use.
#pragma once

#include <cmath>
#include <optional>
#include <string>
#include <string_view>

#include "keel/biome.hpp"
#include "keel/js_math.hpp"

namespace keel::biome {

inline std::uint32_t text_hash(std::string_view s) {
  std::uint32_t h = 7;
  for (const char c : s) h = h * 31u + static_cast<unsigned char>(c);
  return h;
}

inline const std::string* pick(const std::optional<Names>& list, double roll) {
  if (!list || list->empty()) return nullptr;
  const double n = static_cast<double>(list->size());
  return &(*list)[static_cast<std::size_t>(std::fmod(std::floor(roll * n), n))];
}

inline double land_height(const BiomeComposition& c, double x, double z) {
  const int side = c.side;
  const double u = js::max(0, js::min(side - 1e-3, (x + c.half) / c.cell)), v = js::max(0, js::min(side - 1e-3, (z + c.half) / c.cell));
  const double i = std::floor(u), j = std::floor(v), fu = u - i, fv = v - j;
  const std::size_t k = static_cast<std::size_t>(j * (side + 1) + i);
  const std::vector<float>& h = c.heights;
  return (static_cast<double>(h[k]) * (1 - fu) + static_cast<double>(h[k + 1]) * fu) * (1 - fv) + (static_cast<double>(h[k + side + 1]) * (1 - fu) + static_cast<double>(h[k + side + 2]) * fu) * fv;
}

}  // namespace keel::biome
