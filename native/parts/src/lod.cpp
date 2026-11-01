// keel/lod: the box distance a selection runs per node and per frame. Small on purpose: this is the case the boundary loses.
#include "keel/lod.hpp"
#include "kp.hpp"

namespace {
keel::lod::Vec3 p, lo, hi;
}

KP_EXPORT double kp_box_distance(double px, double py, double pz, double ax, double ay, double az, double bx, double by, double bz) {
  return keel::lod::box_distance({px, py, pz}, {ax, ay, az}, {bx, by, bz});
}
KP_EXPORT void kp_box_prepare(double px, double py, double pz, double ax, double ay, double az, double bx, double by, double bz) {
  p = {px, py, pz}; lo = {ax, ay, az}; hi = {bx, by, bz};
}
KP_EXPORT double kp_box_repeat(int n) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) {
    // A new point each turn, or the compiler lifts the call out of the loop.
    p[0] = i * 1e-9;
    sum += keel::lod::box_distance(p, lo, hi);
  }
  return sum;
}
