// packages/elevation/src/raycast.ts.
#include <cmath>

#include "keel/elevation.hpp"
#include "keel/js_math.hpp"

namespace keel {

double raycast(const Elevation& e, double ox, double oy, double oz, double dx, double dy, double dz, double far, double near) {
  const double close = js::max(0, -dy) + e.slope * std::sqrt(dx * dx + dz * dz) + 1e-6;
  double t = near, prev = t;
  for (int k = 0; k < 256; ++k) {
    const double h = oy + dy * t - e.height_at(ox + dx * t, oz + dz * t);
    if (h < 0) {
      double lo = prev, hi = t;
      for (int r = 0; r < 20; ++r) {
        const double m = (lo + hi) / 2;
        if (oy + dy * m - e.height_at(ox + dx * m, oz + dz * m) < 0) hi = m;
        else lo = m;
      }
      return hi;
    }
    if (t >= far) return -1;
    prev = t;
    t = js::min(far, t + js::max(0.05 + t * 0.002, h / close));
  }
  return t;
}

}  // namespace keel
