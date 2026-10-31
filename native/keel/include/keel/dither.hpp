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
#include <string_view>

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

/** The stipple's blue-noise tile: byte (y & 63) * 64 + (x & 63); stipple's threshold is (byte + 0.5) / 256. */
const std::array<std::uint8_t, 4096>& blue_noise();

}  // namespace keel
