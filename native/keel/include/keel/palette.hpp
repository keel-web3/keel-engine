// The colour table: packages/core/src/palette.ts. A piece chooses a harmony, not colours: up to four ramps in OKLCH laid into 32
// entries, 31 kept free. oklch itself is colour.hpp's. Palettes are plain data; ramps are the named parts, by key, accent, outside
// and accent2, and palette_ramp builds one alone.
#pragma once

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "keel/colour.hpp"
#include "keel/rng.hpp"

namespace keel {

inline constexpr int kPaletteTable = 32, kPaletteTransparent = 31;

struct RampSpec {
  std::vector<double> hues;
  double chroma = 0, lift = 0, top = 0, gamma = 0, shift = 0;
  bool cool_top = false;
};
struct PaletteRamps {
  RampSpec key, accent;
  std::optional<RampSpec> outside, accent2;
};
struct RampSlot {
  int base = 0, len = 0;
};
struct Palette {
  std::vector<RGB> colours;
  RampSlot key, accent;
  std::optional<RampSlot> outside, accent2;
};
struct Harmony {
  std::string scheme;
  double hue = 0;
  int hues = 0;
  std::string name, accent_name;
  PaletteRamps ramps;
};
struct PaletteForce {
  std::optional<std::string> scheme;
  std::optional<double> hue;
};
enum class RampName { key, accent, outside, accent2 };

double cmax(double L, double hue_deg);
std::string hue_name(double deg);
double hue_wrap(double h);
/** The table's colours for one ramp, before accents are pushed apart: the whole's bits unless a push moved them. */
std::vector<RGB> palette_ramp(const PaletteRamps& ramps, RampName name);
Palette build_palette(const PaletteRamps& ramps);
int hue_count(const PaletteRamps& ramps);
Harmony make_palette(Stream& S, const PaletteForce& force = {});

}  // namespace keel
