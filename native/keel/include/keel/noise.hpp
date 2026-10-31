// Value noise and the small curves over it: packages/core/src/math.ts (smooth, hash2, hash3, vnoise2, wrapNoise2, fbm2, loopFbm2). Exact on every host: arithmetic and
// Math.imul only, so a noise field has one set of bits everywhere.
#pragma once

namespace keel {

/** hash2: one whole-number lattice point to 0..1. */
double hash2(double x, double y, int s = 0);
/** hash3: the same over three axes. */
double hash3(double x, double y, double z, int s = 0);
/** smoothstep from a to b. */
double smooth(double a, double b, double v);
/** Value noise in 0..1. */
double vnoise2(double x, double y, int s = 0);
/** Octaves of value noise, normalised to 0..1. */
double fbm2(double x, double y, int s = 0, int octaves = 3);

/** Value noise that wraps every `period` cells in x. */
double wrap_noise2(double x, double y, double period, int s = 0);
/** fbm that drifts by (dx, dy) over one loop and closes: at t = 0 and t = 1 it's the same field. */
double loop_fbm2(double x, double y, double dx, double dy, double t, int s = 0, int octaves = 3);

}  // namespace keel
