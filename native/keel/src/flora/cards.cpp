// Foliage geometry one unit tall, root at the origin: packages/flora/src/cards.ts. Every vertex carries aCard (u, v, sway).
#include <cmath>
#include <numbers>

#include "keel/flora.hpp"
#include "keel/js_seeded.hpp"
#include "keel/jsmath.hpp"

namespace keel::flora {
namespace {

using lit::Attribute;
using lit::ArrayKind;
using lit::Geometry;
using lit::TypedArray;
constexpr double kPi = std::numbers::pi;

struct Piece {
  std::vector<double> position, normal, card, index, id;
};

lit::GeometryPtr build(const Piece& p) {
  auto g = std::make_shared<Geometry>();
  g->setAttribute("position", std::make_shared<Attribute>(TypedArray(ArrayKind::f32, p.position), 3));
  g->setAttribute("normal", std::make_shared<Attribute>(TypedArray(ArrayKind::f32, p.normal), 3));
  g->setAttribute("aCard", std::make_shared<Attribute>(TypedArray(ArrayKind::f32, p.card), 3));
  g->setAttribute("aCardPart", std::make_shared<Attribute>(TypedArray(ArrayKind::u16, p.id), 1));
  g->setIndex(p.index);
  g->computeBoundingSphere();
  return g;
}

Piece cards(int planes, const CardOptions& o, int only) {
  Piece out;
  const double half = o.aspect / 2;
  for (int p = 0; p < planes; p += 1) {
    if (only >= 0 && p != only) continue;
    const double yaw = (static_cast<double>(p) / planes) * kPi;
    const double cx = jsmath::cos(yaw), cz = -jsmath::sin(yaw);
    const double nx = jsmath::sin(yaw), nz = jsmath::cos(yaw);
    const int base = static_cast<int>(out.position.size() / 3);
    for (int r = 0; r <= o.rows; r += 1) {
      const double v = static_cast<double>(r) / o.rows;
      const double lean = planes == 1 ? 0 : jsmath::sin(o.tilt) * v;
      for (int s = 0; s <= 1; s += 1) {
        const double u = s, x = (u - 0.5) * 2 * half;
        out.position.insert(out.position.end(), {cx * x + nx * lean, v * jsmath::cos(o.tilt * (planes == 1 ? 0 : 1)), cz * x + nz * lean});
        out.normal.insert(out.normal.end(), {nx, 0.25, nz});
        out.card.insert(out.card.end(), {u, v, v * v});
        out.id.push_back(p);
      }
    }
    for (int r = 0; r < o.rows; r += 1) {
      const double a = base + r * 2, b = a + 1, c = a + 2, d = a + 3;
      out.index.insert(out.index.end(), {a, b, c, b, d, c});
    }
  }
  return out;
}

Piece blades(const BladeOptions& o, int only) {
  std::uint32_t s = js::to_uint32(o.seed);
  if (s == 0) s = 1;
  const auto rand = [&] {
    s = s * 1664525u + 1013904223u;
    return s / 4294967296.0;
  };
  Piece out;
  for (int b = 0; b < o.blades; b += 1) {
    const double yaw = (static_cast<double>(b) / o.blades) * kPi * 2 + rand() * 0.8;
    const double dx = jsmath::cos(yaw), dz = jsmath::sin(yaw);
    const double reach = o.spread * (0.3 + 0.7 * rand());
    const double height = 0.55 + 0.45 * rand();
    const double over = o.bend * (0.5 + rand());
    if (only >= 0 && b != only) continue;
    const double ox = dx * reach * 0.25, oz = dz * reach * 0.25;
    const int base = static_cast<int>(out.position.size() / 3);
    for (int k = 0; k <= o.segments; k += 1) {
      const double t = static_cast<double>(k) / o.segments;
      const double w = o.width * (1 - t * 0.9) * 0.5;
      const double along = reach * t + over * t * t;
      const double y = height * (t - 0.35 * over * t * t);
      for (const double side : {-1.0, 1.0}) {
        out.position.insert(out.position.end(), {ox + dx * along - dz * w * side, y, oz + dz * along + dx * w * side});
        out.normal.insert(out.normal.end(), {dx * 0.4, 1, dz * 0.4});
        out.card.insert(out.card.end(), {side < 0 ? 0.0 : 1.0, t, t * t});
        out.id.push_back(b);
      }
    }
    for (int k = 0; k < o.segments; k += 1) {
      const double a = base + k * 2, bb = a + 1, c = a + 2, d = a + 3;
      out.index.insert(out.index.end(), {a, bb, c, bb, d, c});
    }
  }
  return out;
}

}  // namespace

lit::GeometryPtr cross_cards(int planes, const CardOptions& options) { return build(cards(planes, options, -1)); }
lit::GeometryPtr blade_clump(const BladeOptions& options) { return build(blades(options, -1)); }
lit::GeometryPtr cross_card(int planes, int plane, const CardOptions& options) { return build(cards(planes, options, plane)); }
lit::GeometryPtr clump_blade(const BladeOptions& options, int blade) { return build(blades(options, blade)); }

}  // namespace keel::flora
