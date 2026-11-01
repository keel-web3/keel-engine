// keel/elevation: the hill pass. A callback amplitude stays in JavaScript.
#include "keel/elevation.hpp"
#include "kp.hpp"

namespace {
keel::HeightGrid held;
int held_seed = 0;
keel::HillOptions held_options;
}  // namespace

/** data: w * h floats, overwritten in place with the hills added. */
KP_EXPORT int kp_add_hills(float* data, double x0, double z0, double cell, int w, int h, int seed, double amplitude, double scale, int octaves) {
  KP_GUARD(
      keel::HeightGrid g;
      g.x0 = x0; g.z0 = z0; g.cell = cell; g.w = w; g.h = h;
      g.data.assign(data, data + static_cast<std::size_t>(w) * h);
      keel::HillOptions o;
      o.amplitude = amplitude; o.scale = scale; o.octaves = octaves;
      keel::add_hills(g, seed, o);
      std::copy(g.data.begin(), g.data.end(), data);)
}
KP_EXPORT int kp_seed_int(const char* at, std::size_t bytes) { return keel::seed_int(kp::text(at, bytes)); }

/** The same pass n times with nothing crossing: what the kernel costs without the boundary. */
KP_EXPORT void kp_hills_prepare(double x0, double z0, double cell, int w, int h, int seed, double amplitude, double scale, int octaves) {
  held = {};
  held.x0 = x0; held.z0 = z0; held.cell = cell; held.w = w; held.h = h;
  held.data.assign(static_cast<std::size_t>(w) * h, 0.f);
  held_seed = seed;
  held_options.amplitude = amplitude; held_options.scale = scale; held_options.octaves = octaves;
}
KP_EXPORT void kp_hills_repeat(int n) { for (int i = 0; i < n; i += 1) keel::add_hills(held, held_seed, held_options); }
