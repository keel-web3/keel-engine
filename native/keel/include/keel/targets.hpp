// Output targets: packages/core/src/targets.ts. Era labels are art presets; hardware targets also name a native asset format.
#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace keel {

using Rgb = std::array<int, 3>;

struct TargetProfile {
  std::string_view id, label, kind;
  int width, height, palette_limit, channel_bits, screen;
  double dither;
  std::string_view hardware;  // "" for none
};

/** By id ("game-boy") or era ("16" for "16-bit"). Throws on anything else. */
const TargetProfile& target_profile(std::string_view id);
/** Game Boy Color's R0..4, G5..9, B10..14 word. */
int rgb555(const std::array<double, 3>& colour);
Rgb from_rgb555(int word);
/** The first equally close entry wins. */
std::size_t nearest_colour(const Rgb& colour, std::span<const Rgb> palette);
/** Weighted median cut; representatives stay in the source colour space. */
std::vector<Rgb> reduce_colours(std::span<const std::array<double, 3>> input, int limit);
/** Keeps ramp bases and palette indices valid: entries stay put and only their colours change. */
std::vector<Rgb> adapt_target_palette(std::span<const std::array<double, 3>> input, std::string_view target);

/** How many ramp entries a target with this short side can show (Infinity = no cut). packages/core/src/palette.ts rampBudget. */
double ramp_budget(double short_side);
/** The indices into a ramp of `len` kept at `short_side`: foot and top always, evenly between. */
std::vector<std::size_t> ramp_indices_for_target(std::size_t len, double short_side);

}  // namespace keel
