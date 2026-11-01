// What the files of keel_worldgen share and nobody else does.
#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "keel/worldgen.hpp"

namespace keel::worldgen::detail {

extern const char* const kBiomeText[];
extern const std::size_t kBiomeTexts;
extern const char* const kActText[];
extern const std::size_t kActTexts;
extern const char* const kCrawlThemeText[];
extern const std::size_t kCrawlThemeTexts;

/** JavaScript's x | 0. */
std::int32_t to_int32(double x);
inline std::size_t at(int k) { return static_cast<std::size_t>(k); }
/** A number key on an optional object as `x?.[key] ?? fallback`. */
std::optional<double> opt_number(const Value* v, std::string_view key);
std::optional<std::string> opt_string(const Value& v, std::string_view key);
Value strings_json(const std::vector<std::string>& list);
std::vector<std::string> strings_of(const Value& v);
inline double clamp(double v, double a, double b) { return v < a ? a : v > b ? b : v; }
inline bool is_wet(const TileLayers& L, int k) { return L.water[at(k)] != terrain::kWaterNone && L.water[at(k)] > L.height[at(k)]; }

}  // namespace keel::worldgen::detail
