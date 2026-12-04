// Screens: KEEL's packages/core/src/dither.ts SCREENS -- the threshold maps a layer of continuous light is only ever shown
// through. Each map is a pure function of the pixel (never of time or of a neighbour's error), so a pixel whose light does not
// change never changes tone: the loop doesn't crawl.
//
//   bayer2 bayer4 bayer8 chunky   ordered (Bayer) lattices; chunky is bayer4 at 2 x 2 pixels a cell
//   halftone                      a 45 degree clustered dot, ranked once over its 6 x 6 tile (dither.ts dotScreen + equalize)
//   coarseDot                     the old flat-level coarse dot (two cosines)
//   lines diagonal hatch          line screens: horizontal lines; a diagonal ranked over its 8 x 8 tile (equalize, along);
//                                 a crosshatch
//   stipple                       a 64 x 64 void-and-cluster blue-noise tile (sigma 1.5, on a torus: no seam), made once by the
//                                 proof of concept's tools/bluenoise.mjs; dither.ts carries it as base64, this port as bytes
//   ign checker weave             interleaved gradient noise, a two-level checker, a weave
//
// Values to the bit: the ranked tiles are the TypeScript's Float32Array tables (each rank's (rank + 0.5) / n rounded to
// float32), the cosines and atan2 the halftone is ranked by are keel::jsmath's (V8's), and the rest is the same IEEE
// arithmetic in the same order. test/specimen/test_sprite.cpp holds every map's 64 x 64 tile to native/vectors/sprites.json.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace keel {

/** dither.ts ScreenId, in SCREENS order. */
enum class ScreenId : std::uint8_t { bayer2, bayer4, bayer8, chunky, halftone, coarse_dot, lines, diagonal, hatch, stipple, ign, checker, weave };
inline constexpr int kScreenCount = 13;

/** The TypeScript's spelling ("coarseDot" for coarse_dot); "" past the last. */
std::string_view name_of(ScreenId id);
/** The screen spelled `name`, if there is one. */
std::optional<ScreenId> screen_named(std::string_view name);

/** SCREENS[id].at(x, y): the threshold in 0..1 at pixel (x, y). */
double screen_at(ScreenId id, int x, int y);

/** A layer screen: which map, how many tone steps on the ramp, and where the steps sit. */
struct LayerScreen {
  ScreenId id = ScreenId::bayer4;
  int steps = 2;
  int bias = 0;
};

enum class ScreenFamily : std::uint8_t { ordered, dot, line, noise, pattern };
enum class Band : std::uint8_t { tiny, small, large };
std::string_view name_of(ScreenFamily family);
std::string_view name_of(Band band);

/** A screen chosen for a target: a layer screen, and why. */
struct TargetScreen {
  LayerScreen screen;
  ScreenFamily family = ScreenFamily::ordered;
  Band band = Band::large;
};

/** screenIndex: a ramp index in [0, ramp_len). `lums` (null or empty for none) mixes two tones in light; its `**` is keel::jsmath's. */
int screen_index(double light, int x, int y, const LayerScreen& screen, int ramp_len, std::span<const float> lums = {});
/** How well two screens sit in one picture: 0 (never) .. 4. */
int screen_pair(ScreenId a, ScreenId b);
Band band_of(double width, double height);
/** `preference` is a family or a screen's name, default "ordered". Throws on anything else. */
TargetScreen screen_for_target(double width, double height, std::string_view preference = "ordered");

/** What measureScreen finds in a map, taken from the map rather than its label. */
struct ScreenMeasure {
  int levels = 0;
  double max_bin = 0, period = 0, angle = 0, r = 0;
  std::vector<int> lines;
};
ScreenMeasure measure_screen(ScreenId id, int tile = 24);

/** The stipple's blue-noise tile: byte (y & 63) * 64 + (x & 63); stipple's threshold is (byte + 0.5) / 256. */
const std::array<std::uint8_t, 4096>& blue_noise();

}  // namespace keel
