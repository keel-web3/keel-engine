// keel-modules' tree-render: the pure pieces a frame calls per leaf and per joint. Live trees and forests hold lit objects and stay in JavaScript.
#include "keel/tree_render.hpp"
#include "kp.hpp"

// Something in the library links libc's environment, which asks for it at start. A part has none: answered here so nothing is imported.
extern "C" {
unsigned short kp_env_sizes(unsigned long*, unsigned long*) __asm__("__wasi_environ_sizes_get");
unsigned short kp_env_get(unsigned char**, unsigned char*) __asm__("__wasi_environ_get");
__attribute__((used)) unsigned short kp_env_sizes(unsigned long* count, unsigned long* bytes) { *count = 0; *bytes = 0; return 0; }
__attribute__((used)) unsigned short kp_env_get(unsigned char**, unsigned char*) { return 0; }
}

namespace {
keel::TreeFrame frame;
keel::LeafSlots slots;
float slot[16];
double sway_out[2];
double seg[7];
double sw[7];
}  // namespace

/** The arrays crownShade reads, in the part's own memory. Returns grow, x, y, z, node, dx, dy, dz, rank. */
KP_EXPORT const void* const* kp_crown_arrays(int nodes, int count) {
  static const void* t[9];
  frame.grow.assign(static_cast<std::size_t>(nodes), 0); frame.x.assign(static_cast<std::size_t>(nodes), 0); frame.y.assign(static_cast<std::size_t>(nodes), 0); frame.z.assign(static_cast<std::size_t>(nodes), 0);
  slots.count = count;
  slots.node.assign(static_cast<std::size_t>(count), 0);
  slots.dx.assign(static_cast<std::size_t>(count), 0); slots.dy.assign(static_cast<std::size_t>(count), 0); slots.dz.assign(static_cast<std::size_t>(count), 0); slots.rank.assign(static_cast<std::size_t>(count), 0);
  const void* a[9] = {frame.grow.data(), frame.x.data(), frame.y.data(), frame.z.data(), slots.node.data(), slots.dx.data(), slots.dy.data(), slots.dz.data(), slots.rank.data()};
  std::copy(a, a + 9, t);
  return t;
}
KP_EXPORT int kp_crown() { KP_GUARD(kp::out(keel::crown_shade(frame, slots));) }
KP_EXPORT double kp_crown_repeat(int n) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) {
    slots.rank[0] = static_cast<float>(i & 1) * 0.5f;
    sum += keel::crown_shade(frame, slots)[0];
  }
  return sum;
}

KP_EXPORT float* kp_slot() { return slot; }
/** One slot's sixteen floats in, and out again after: a segment leaves some of them alone. */
KP_EXPORT void kp_segment(double ax, double ay, double az, double bx, double by, double bz, double radius) { keel::write_segment(slot, 0, {ax, ay, az}, {bx, by, bz}, radius); }
KP_EXPORT void kp_segment_prepare(double ax, double ay, double az, double bx, double by, double bz, double radius) { seg[0] = ax; seg[1] = ay; seg[2] = az; seg[3] = bx; seg[4] = by; seg[5] = bz; seg[6] = radius; }
KP_EXPORT double kp_segment_repeat(int n) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) {
    keel::write_segment(slot, 0, {seg[0] + i * 1e-9, seg[1], seg[2]}, {seg[3], seg[4], seg[5]}, seg[6]);
    sum += slot[0];
  }
  return sum;
}
KP_EXPORT double* kp_sway(double x, double y, double z, double elapsed, double wind, double height, double dir) {
  const keel::Offset o = keel::sway_at(x, y, z, elapsed, wind, height, dir);
  sway_out[0] = o.x; sway_out[1] = o.z;
  return sway_out;
}
KP_EXPORT void kp_sway_prepare(double x, double y, double z, double elapsed, double wind, double height, double dir) { sw[0] = x; sw[1] = y; sw[2] = z; sw[3] = elapsed; sw[4] = wind; sw[5] = height; sw[6] = dir; }
KP_EXPORT double kp_sway_repeat(int n) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) sum += keel::sway_at(sw[0], sw[1], sw[2], sw[3] + i * 1e-9, sw[4], sw[5], sw[6]).x;
  return sum;
}
