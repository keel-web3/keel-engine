// Value noise and the small curves over it: packages/core/src/math.ts (smooth, vnoise2, fbm2). Exact on every host: arithmetic and
// Math.imul only, so a noise field has one set of bits everywhere.
#pragma once

namespace keel {

/** smoothstep from a to b. */
double smooth(double a, double b, double v);
/** Value noise in 0..1. */
double vnoise2(double x, double y, int s = 0);
/** Octaves of value noise, normalised to 0..1. */
double fbm2(double x, double y, int s = 0, int octaves = 3);

}  // namespace keel
