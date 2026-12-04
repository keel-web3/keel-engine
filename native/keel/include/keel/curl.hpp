// Curl noise: a divergence-free flow field (the curl of n1 grad n2 for two 3D value noises with analytic quintic gradients, two
// octaves) -- KEEL's packages/core/src/curl.ts. Presentation only: the TypeScript uses plain Math (Math.cos / Math.sin of the
// time's angle), and this port calls V8's own (keel/jsmath.hpp), so it is exact to the bit like the rest: the lattice hash is
// integer work, the arithmetic in the TypeScript's order.
//
// Time slides the field's domain round a circle (kFlowPeriod seconds a lap), so it flows without a seam wherever a renderer's
// clock wraps: pass time modulo kFlowPeriod.
#pragma once

#include <array>

namespace keel {

/** Seconds the field's flow takes to come round again. */
inline constexpr double kFlowPeriod = 4096;

/** The curl field at (x, y, z) and time t; each component roughly -1..1. */
std::array<double, 3> curl_noise(double x, double y, double z, double t);

}  // namespace keel
