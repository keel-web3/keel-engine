// Colour: OKLCH to sRGB bytes and a role's colour ramp -- the parts of KEEL's packages/core palette.ts (`oklch`) and look.ts
// (`rampColours`) that CRUCIBLE's material colours are built from (alchemy's paletteOf: a dominant material's ramp, three
// entries dark to light, plus the hot ramp a burning or molten object adds).
//
// DETERMINISM. The TypeScript rounds to bytes after Math.cos/Math.sin/`**` (presentation-grade: V8 may differ by an ulp across
// CPUs). The port uses keel::dcos, dsin and dpow instead (fdlibm: what V8 computes on x86-64), so native output is identical on
// every native platform, and equal to the TypeScript's bytes except when a channel lands within an ulp of a rounding edge.
// test/core/test_colour.cpp holds it to native/vectors/colour.json: every byte within 1 of the TypeScript's, and it reports how
// many differ at all (none, when the vectors were written).
#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace keel {

/** An sRGB colour, bytes 0..255. */
using RGB = std::array<int, 3>;

/** OKLCH -> sRGB bytes, pulling chroma in (18 bisection steps) until the colour exists in sRGB. hue in degrees. */
RGB oklch(double L, double C, double hue_deg);
/** The steps of oklch, for palette.hpp. */
std::array<double, 3> oklab_to_linear(double L, double a, double b);
bool in_gamut(const std::array<double, 3>& rgb);
int encode_srgb(double c);

/** A look's finish (look.ts FINISHES, in order): how the ramp bends. Not the specimen material Finish (program.hpp). */
enum class LookFinish : std::uint8_t { matte, cloth, leather, metal, glow };

/** What rampColours reads from a RoleLook: its hue (degrees), chroma, mid lightness, lightness span and finish. */
struct RoleRamp {
  double hue = 0, chroma = 0, light = 0.6, span = 0.4;
  LookFinish finish = LookFinish::matte;
};

/**
 * A role's ramp (rampColours): max(1, round(len)) sRGB entries, dark to light, built in OKLCH from its hue, chroma, lightness
 * and span and bent by its finish -- shadows lean violet and lights gold, a metal gets deep darks and a near-white glint, a
 * glow a lifted foot.
 */
std::vector<RGB> ramp_colours(const RoleRamp& r, double len);

/** JavaScript's Math.round: halves round toward +infinity (and -0.5 <= x < 0 gives -0). */
double js_round(double x);

}  // namespace keel
