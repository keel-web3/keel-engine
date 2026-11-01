// mathUtils, ported from packages/lit/src/math/mathUtils.ts: r180 (MIT, see packages/lit/NOTICE).
#include <stdexcept>
#include <cstdio>

#include "keel/lit_math.hpp"

namespace keel::lit {
namespace {

std::int32_t _stream = 0x2f6b9a1d;
double _seed = 1234567;

// Mulberry32: `t` is a JS number held as an int32 by Math.imul's reading of it.
double mulberry(std::uint32_t t0) {
  std::uint32_t t = t0;
  t = (t ^ (t >> 15)) * (t | 1);
  t ^= t + (t ^ (t >> 7)) * (t | 61);
  return static_cast<double>(t ^ (t >> 14)) / 4294967296.0;
}

std::string hex2(int b) {
  static constexpr char digits[] = "0123456789abcdef";
  return {digits[(b >> 4) & 15], digits[b & 15]};
}

}  // namespace

std::int32_t to_int32(double x) {
  if (!std::isfinite(x)) return 0;
  double m = std::fmod(std::trunc(x), 4294967296.0);
  if (m < 0) m += 4294967296.0;
  return static_cast<std::int32_t>(static_cast<std::uint32_t>(m));
}

std::string js_int_text(double x) {
  if (std::isnan(x)) return "NaN";
  char b[400];
  std::snprintf(b, sizeof b, "%.0f", x == 0 ? 0.0 : x);
  return b;
}

std::string js_fixed3(double x) {
  if (std::isnan(x)) return "NaN";
  if (std::fabs(x) >= 1e21) throw std::runtime_error("toFixed past 1e21 prints as String(x): not reached by a colour");
  // The exact decimal of the double, rounded half up as toFixed does (printf would round an exact tie to even).
  char b[1200];
  std::snprintf(b, sizeof b, "%.1074f", std::fabs(x));
  std::string t = b;
  const std::size_t dot = t.find('.');
  const bool up = t[dot + 4] >= '5';
  t.resize(dot + 4);
  if (up) {
    for (std::size_t i = t.size(); i-- > 0;) {
      if (t[i] == '.') continue;
      if (t[i] == '9') {
        t[i] = '0';
        if (i == 0) t.insert(t.begin(), '1');
      } else {
        t[i] += 1;
        break;
      }
    }
  }
  const bool nonzero = t.find_first_not_of("0.") != std::string::npos;
  return (x < 0 && nonzero ? "-" : "") + t;
}

double random() {
  const std::int32_t t = static_cast<std::int32_t>(static_cast<std::uint32_t>(_stream) + 0x6d2b79f5u);
  _stream = t;
  return mulberry(static_cast<std::uint32_t>(t));
}

void reseedRandom(double seed) { _stream = to_int32(seed); }

std::string generateUUID() {
  const std::int32_t d0 = to_int32(random() * 0xffffffffu), d1 = to_int32(random() * 0xffffffffu), d2 = to_int32(random() * 0xffffffffu), d3 = to_int32(random() * 0xffffffffu);
  return hex2(d0 & 0xff) + hex2((d0 >> 8) & 0xff) + hex2((d0 >> 16) & 0xff) + hex2((d0 >> 24) & 0xff) + "-" + hex2(d1 & 0xff) + hex2((d1 >> 8) & 0xff) + "-" + hex2(((d1 >> 16) & 0x0f) | 0x40) + hex2((d1 >> 24) & 0xff) + "-" +
         hex2((d2 & 0x3f) | 0x80) + hex2((d2 >> 8) & 0xff) + "-" + hex2((d2 >> 16) & 0xff) + hex2((d2 >> 24) & 0xff) + hex2(d3 & 0xff) + hex2((d3 >> 8) & 0xff) + hex2((d3 >> 16) & 0xff) + hex2((d3 >> 24) & 0xff);
}

double clamp(double value, double min, double max) { return js::max(min, js::min(max, value)); }
double euclideanModulo(double n, double m) { return std::fmod(std::fmod(n, m) + m, m); }
double mapLinear(double x, double a1, double a2, double b1, double b2) { return b1 + ((x - a1) * (b2 - b1)) / (a2 - a1); }
double inverseLerp(double x, double y, double value) {
  if (x != y) return (value - x) / (y - x);
  return 0;
}
double lerp(double x, double y, double t) { return (1 - t) * x + t * y; }
double damp(double x, double y, double lambda, double dt) { return lerp(x, y, 1 - jsmath::exp(-lambda * dt)); }
double pingpong(double x, double length) { return length - std::fabs(euclideanModulo(x, length * 2) - length); }
double smoothstep(double x, double min, double max) {
  if (x <= min) return 0;
  if (x >= max) return 1;
  x = (x - min) / (max - min);
  return x * x * (3 - 2 * x);
}
double smootherstep(double x, double min, double max) {
  if (x <= min) return 0;
  if (x >= max) return 1;
  x = (x - min) / (max - min);
  return x * x * x * (x * (x * 6 - 15) + 10);
}
double randInt(double low, double high) { return low + std::floor(random() * (high - low + 1)); }
double randFloat(double low, double high) { return low + random() * (high - low); }
double randFloatSpread(double range) { return range * (0.5 - random()); }
double seededRandom(std::optional<double> s) {
  if (s) _seed = *s;
  _seed += 0x6d2b79f5;
  return mulberry(to_uint32(_seed));
}
double degToRad(double degrees) { return degrees * DEG2RAD; }
double radToDeg(double radians) { return radians * RAD2DEG; }
bool isPowerOfTwo(double value) { return (to_int32(value) & to_int32(value - 1)) == 0 && value != 0; }
double ceilPowerOfTwo(double value) { return jsmath::pow(2, std::ceil(jsmath::log(value) / kLN2)); }
double floorPowerOfTwo(double value) { return jsmath::pow(2, std::floor(jsmath::log(value) / kLN2)); }

void setQuaternionFromProperEuler(Quaternion& q, double a, double b, double c, std::string_view order) {
  const double c2 = jsmath::cos(b / 2), s2 = jsmath::sin(b / 2);
  const double c13 = jsmath::cos((a + c) / 2), s13 = jsmath::sin((a + c) / 2);
  const double c1_3 = jsmath::cos((a - c) / 2), s1_3 = jsmath::sin((a - c) / 2);
  const double c3_1 = jsmath::cos((c - a) / 2), s3_1 = jsmath::sin((c - a) / 2);
  if (order == "XYX") q.set(c2 * s13, s2 * c1_3, s2 * s1_3, c2 * c13);
  else if (order == "YZY") q.set(s2 * s1_3, c2 * s13, s2 * c1_3, c2 * c13);
  else if (order == "ZXZ") q.set(s2 * c1_3, s2 * s1_3, c2 * s13, c2 * c13);
  else if (order == "XZX") q.set(c2 * s13, s2 * s3_1, s2 * c3_1, c2 * c13);
  else if (order == "YXY") q.set(s2 * c3_1, c2 * s13, s2 * s3_1, c2 * c13);
  else if (order == "ZYZ") q.set(s2 * s3_1, s2 * c3_1, c2 * s13, c2 * c13);
}

double denormalize(double value, ArrayKind array) {
  switch (array) {
    case ArrayKind::f32: return value;
    case ArrayKind::u32: return value / 4294967295.0;
    case ArrayKind::u16: return value / 65535.0;
    case ArrayKind::u8: return value / 255.0;
    case ArrayKind::i32: return js::max(value / 2147483647.0, -1.0);
    case ArrayKind::i16: return js::max(value / 32767.0, -1.0);
    case ArrayKind::i8: return js::max(value / 127.0, -1.0);
  }
  throw std::runtime_error("Invalid component type.");
}

double normalize(double value, ArrayKind array) {
  switch (array) {
    case ArrayKind::f32: return value;
    case ArrayKind::u32: return jsmath::round(value * 4294967295.0);
    case ArrayKind::u16: return jsmath::round(value * 65535.0);
    case ArrayKind::u8: return jsmath::round(value * 255.0);
    case ArrayKind::i32: return jsmath::round(value * 2147483647.0);
    case ArrayKind::i16: return jsmath::round(value * 32767.0);
    case ArrayKind::i8: return jsmath::round(value * 127.0);
  }
  throw std::runtime_error("Invalid component type.");
}

std::string_view name_of(EulerOrder order) {
  static constexpr std::string_view names[] = {"XYZ", "YXZ", "ZXY", "ZYX", "YZX", "XZY"};
  return names[static_cast<int>(order)];
}
std::string_view name_of(ColorSpace space) {
  static constexpr std::string_view names[] = {"", "srgb", "linear"};
  return names[static_cast<int>(space)];
}

}  // namespace keel::lit
