// Primitive patterns (see keel/patterns.hpp), after packages/bake/src/primitive-patterns.ts.
#include "keel/patterns.hpp"

#include <bit>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace keel {

namespace {

/**
 * Math.cos and Math.sin of i * Math.PI * 2 / count as node 22 (V8) returns them, IEEE bits, for count 1..12 and i < count in
 * that order (written by node; the angle itself is computed below exactly as the TypeScript computes it).
 */
constexpr std::uint64_t kRing[78][2] = {
    // count 1
    {0x3ff0000000000000, 0x0000000000000000},
    // count 2
    {0x3ff0000000000000, 0x0000000000000000},
    {0xbff0000000000000, 0x3ca1a62633145c07},
    // count 3
    {0x3ff0000000000000, 0x0000000000000000},
    {0xbfdffffffffffffc, 0x3febb67ae8584cab},
    {0xbfe0000000000004, 0xbfebb67ae8584ca9},
    // count 4
    {0x3ff0000000000000, 0x0000000000000000},
    {0x3c91a62633145c07, 0x3ff0000000000000},
    {0xbff0000000000000, 0x3ca1a62633145c07},
    {0xbcaa79394c9e8a0a, 0xbff0000000000000},
    // count 5
    {0x3ff0000000000000, 0x0000000000000000},
    {0x3fd3c6ef372fe950, 0x3fee6f0e134454ff},
    {0xbfe9e3779b97f4a7, 0x3fe2cf2304755a5f},
    {0xbfe9e3779b97f4a8, 0xbfe2cf2304755a5d},
    {0x3fd3c6ef372fe94c, 0xbfee6f0e13445500},
    // count 6
    {0x3ff0000000000000, 0x0000000000000000},
    {0x3fe0000000000001, 0x3febb67ae8584caa},
    {0xbfdffffffffffffc, 0x3febb67ae8584cab},
    {0xbff0000000000000, 0x3ca1a62633145c07},
    {0xbfe0000000000004, 0xbfebb67ae8584ca9},
    {0x3fe0000000000001, 0xbfebb67ae8584caa},
    // count 7
    {0x3ff0000000000000, 0x0000000000000000},
    {0x3fe3f3a0e28bedd2, 0x3fe904c37505de4b},
    {0xbfcc7b90e3024580, 0x3fef329c0558e969},
    {0xbfecd4bca9cb5c70, 0x3fdbc4c04d71abc3},
    {0xbfecd4bca9cb5c71, 0xbfdbc4c04d71abbf},
    {0xbfcc7b90e3024589, 0xbfef329c0558e969},
    {0x3fe3f3a0e28bedd0, 0xbfe904c37505de4c},
    // count 8
    {0x3ff0000000000000, 0x0000000000000000},
    {0x3fe6a09e667f3bcd, 0x3fe6a09e667f3bcc},
    {0x3c91a62633145c07, 0x3ff0000000000000},
    {0xbfe6a09e667f3bcc, 0x3fe6a09e667f3bcd},
    {0xbff0000000000000, 0x3ca1a62633145c07},
    {0xbfe6a09e667f3bce, 0xbfe6a09e667f3bcc},
    {0xbcaa79394c9e8a0a, 0xbff0000000000000},
    {0x3fe6a09e667f3bcb, 0xbfe6a09e667f3bce},
    // count 9
    {0x3ff0000000000000, 0x0000000000000000},
    {0x3fe8836fa2cf5039, 0x3fe491b7523c161c},
    {0x3fc63a1a7e0b738c, 0x3fef838b8c811c17},
    {0xbfdffffffffffffc, 0x3febb67ae8584cab},
    {0xbfee11f642522d1b, 0x3fd5e3a8748a0bf8},
    {0xbfee11f642522d1c, 0xbfd5e3a8748a0bf4},
    {0xbfe0000000000004, 0xbfebb67ae8584ca9},
    {0x3fc63a1a7e0b737c, 0xbfef838b8c811c18},
    {0x3fe8836fa2cf5037, 0xbfe491b7523c161f},
    // count 10
    {0x3ff0000000000000, 0x0000000000000000},
    {0x3fe9e3779b97f4a8, 0x3fe2cf2304755a5e},
    {0x3fd3c6ef372fe950, 0x3fee6f0e134454ff},
    {0xbfd3c6ef372fe94e, 0x3fee6f0e13445500},
    {0xbfe9e3779b97f4a7, 0x3fe2cf2304755a5f},
    {0xbff0000000000000, 0x3ca1a62633145c07},
    {0xbfe9e3779b97f4a8, 0xbfe2cf2304755a5d},
    {0xbfd3c6ef372fe952, 0xbfee6f0e134454ff},
    {0x3fd3c6ef372fe94c, 0xbfee6f0e13445500},
    {0x3fe9e3779b97f4a7, 0xbfe2cf2304755a60},
    // count 11
    {0x3ff0000000000000, 0x0000000000000000},
    {0x3feaeb8c8764f0ba, 0x3fe14cedf8bb580b},
    {0x3fda9628d9c712b6, 0x3fed1bb48eee2c13},
    {0xbfc2375f640f44d6, 0x3fefac9e043842f0},
    {0xbfe4f49e7f775886, 0x3fe82f19bb3a28a2},
    {0xbfeeb42a9bcd5057, 0x3fd207e7fd768dbf},
    {0xbfeeb42a9bcd5058, 0xbfd207e7fd768dba},
    {0xbfe4f49e7f775888, 0xbfe82f19bb3a28a0},
    {0xbfc2375f640f44de, 0xbfefac9e043842ef},
    {0x3fda9628d9c712af, 0xbfed1bb48eee2c15},
    {0x3feaeb8c8764f0ba, 0xbfe14cedf8bb580a},
    // count 12
    {0x3ff0000000000000, 0x0000000000000000},
    {0x3febb67ae8584cab, 0x3fdfffffffffffff},
    {0x3fe0000000000001, 0x3febb67ae8584caa},
    {0x3c91a62633145c07, 0x3ff0000000000000},
    {0xbfdffffffffffffc, 0x3febb67ae8584cab},
    {0xbfebb67ae8584cab, 0x3fdfffffffffffff},
    {0xbff0000000000000, 0x3ca1a62633145c07},
    {0xbfebb67ae8584cac, 0xbfdffffffffffffb},
    {0xbfe0000000000004, 0xbfebb67ae8584ca9},
    {0xbcaa79394c9e8a0a, 0xbff0000000000000},
    {0x3fe0000000000001, 0xbfebb67ae8584caa},
    {0x3febb67ae8584ca8, 0xbfe0000000000004},
};

/** Where count's rows start in kRing: 0, 1, 3, 6, ... */
constexpr int row_of(int count) { return count * (count - 1) / 2; }

}  // namespace

void ring_cos_sin(int count, int i, double& c, double& s) {
  if (count < 1 || count > 12 || i < 0 || i >= count) throw SpecimenError("primitive pattern count 1..12");
  const auto& r = kRing[row_of(count) + i];
  c = std::bit_cast<double>(r[0]);
  s = std::bit_cast<double>(r[1]);
}

std::vector<Part> expand_pattern(const Pattern& p) {
  const bool mirror = p.kind == RepeatKind::mirror, line = p.kind == RepeatKind::line, ring = p.kind == RepeatKind::ring;
  if (!mirror && !line && !ring) throw SpecimenError("unsupported primitive pattern");
  const int count = mirror ? 2 : p.count;
  if (count < 1 || count > 12) throw SpecimenError("primitive pattern count 1..12");
  if (mirror && p.axis != 0 && p.axis != 2) throw SpecimenError("mirror axis must be x or z");
  std::vector<Part> out;
  out.reserve(static_cast<std::size_t>(count));
  for (int i = 0; i < count; ++i) {
    const double angle = ring ? static_cast<double>(i) * std::numbers::pi * 2 / count : 0;
    double c = 1, s = 0;
    if (ring) ring_cos_sin(count, i, c, s);
    auto point = [&](const V3& v) -> V3 {
      if (mirror) {
        V3 q = v;
        if (i) q[static_cast<std::size_t>(p.axis)] *= -1;  // (0 becomes -0, as in JavaScript)
        return q;
      }
      if (line) return {v[0] + i * p.step[0], v[1] + i * p.step[1], v[2] + i * p.step[2]};
      const double x = v[0] - p.center[0], z = v[2] - p.center[2];
      return {p.center[0] + x * c + z * s, v[1], p.center[2] - x * s + z * c};
    };
    Part a = p.part;
    if (a.kind == PartKind::capsule) {
      a.a = point(p.part.a);
      a.b = point(p.part.b);
    } else {
      a.c = point(p.part.c);
      a.yaw = mirror && i ? (p.axis == 0 ? -p.part.yaw : std::numbers::pi - p.part.yaw) : p.part.yaw + angle;
    }
    out.push_back(std::move(a));
  }
  return out;
}

std::vector<Part> specimen_parts(const std::vector<Part>& parts, const std::vector<Pattern>* patterns) {
  std::vector<Part> out = parts;
  if (patterns)
    for (const Pattern& p : *patterns) {
      std::vector<Part> more = expand_pattern(p);
      out.insert(out.end(), more.begin(), more.end());
    }
  if (out.empty() || out.size() > 64) throw SpecimenError("expanded specimen part budget 1..64");
  return out;
}

std::vector<Part> specimen_parts(const Program& program) { return specimen_parts(program.parts, program.patterns ? &*program.patterns : nullptr); }

}  // namespace keel
