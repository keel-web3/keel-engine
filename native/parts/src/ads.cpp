// keel/ads: pickSlot, the ray against each slot's face. Slots cross as seven doubles each: normal x z, pos x y z, size x y.
#include "kp.hpp"

#include <cmath>

namespace {
constexpr int kStride = 7;
double picked_t = 0;
double* held = nullptr;
int held_count = 0;
double ray_held[6];
double reach_held = 0;

int pick(const double* s, int count, double ox, double oy, double oz, double dx, double dy, double dz, double reach, double& best_t) {
  int best = -1;
  for (int i = 0; i < count; i += 1, s += kStride) {
    double nl = std::sqrt(s[0] * s[0] + s[1] * s[1]);
    if (nl == 0 || nl != nl) nl = 1;  // sqrt(...) || 1
    const double ux = s[0] / nl, uz = s[1] / nl;
    const double facing = dx * ux + dz * uz;
    if (facing >= -1e-6) continue;  // seen from behind, or edge on
    const double t = ((s[2] - ox) * ux + (s[4] - oz) * uz) / facing;
    if (t <= 0 || t > reach || (best >= 0 && t >= best_t)) continue;
    const double px = ox + dx * t - s[2], py = oy + dy * t - s[3], pz = oz + dz * t - s[4];
    const double across = px * uz - pz * ux;
    if (std::fabs(across) <= s[5] / 2 && std::fabs(py) <= s[6] / 2) { best = i; best_t = t; }
  }
  return best;
}
}  // namespace

/** The slot's index, or -1. kp_pick_t then holds where along the ray. */
KP_EXPORT int kp_pick_slot(const double* slots, int count, double ox, double oy, double oz, double dx, double dy, double dz, double reach) {
  return pick(slots, count, ox, oy, oz, dx, dy, dz, reach, picked_t);
}
KP_EXPORT double kp_pick_t() { return picked_t; }

/** Keeps the slots (the part owns them from here) and the ray for kp_pick_repeat. */
KP_EXPORT void kp_pick_prepare(double* slots, int count, double ox, double oy, double oz, double dx, double dy, double dz, double reach) {
  held = slots; held_count = count;
  ray_held[0] = ox; ray_held[1] = oy; ray_held[2] = oz; ray_held[3] = dx; ray_held[4] = dy; ray_held[5] = dz;
  reach_held = reach;
}
KP_EXPORT double kp_pick_repeat(int n) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) {
    // A new origin each turn, or the compiler lifts the call out of the loop.
    double t = 0;
    const int hit = pick(held, held_count, ray_held[0] + i * 1e-9, ray_held[1], ray_held[2], ray_held[3], ray_held[4], ray_held[5], reach_held, t);
    sum += hit + t;
  }
  return sum;
}
