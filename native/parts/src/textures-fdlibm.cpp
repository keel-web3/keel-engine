// The texture generator on fdlibm with no fused multiply-adds. It defines keel::jsmath itself, so the linker never takes the software fma version, and
// the painter's source stays the one the module has. These functions round a few results the other way from V8. Whether a pixel moves is measured, not assumed.
#include <cmath>

#include "keel/dmath.hpp"
#include "keel/jsmath.hpp"
#include "textures.hpp"

namespace keel::jsmath {
double sin(double x) { return dsin(x); }
double cos(double x) { return dcos(x); }
double exp(double x) { return dexp(x); }
double pow(double x, double y) { return dpow(x, y); }
double atan2(double y, double x) { return datan2(y, x); }
double atan(double x) { return datan(x); }
double tan(double x) { return dtan(x); }
double asin(double x) { return dasin(x); }
double acos(double x) { return dacos(x); }
double log(double x) { return dlog(x); }
double log2(double x) { return dlog2(x); }
double cbrt(double x) { return dcbrt(x); }
double round(double x) {
  if (!std::isfinite(x)) return x;
  const double f = std::floor(x);
  const double r = (x - f >= 0.5) ? f + 1 : f;
  return (r == 0 && (x < 0 || std::signbit(x))) ? -0.0 : r;
}
}  // namespace keel::jsmath
