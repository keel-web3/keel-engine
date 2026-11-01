// keel/architecture: a traffic sign's solids, and frameOf, the small one. planLot, planCity and planStreets read a catalogue, and a catalogue from its data takes JSON, which this part doesn't link.
#include "keel/architecture.hpp"
#include "kp.hpp"

#include <array>
#include <vector>

namespace {
// 22 doubles a solid: capsule?, lod, layer, then a box's c, h, yaw, mat, wedge, lo, grid?, grid, or a capsule's a, b, r, mat, and room left over.
std::vector<double> flat;
void solids_out(const std::vector<keel::BuildingSolid>& list) {
  flat.assign(list.size() * 22, 0);
  double* d = flat.data();
  for (const keel::BuildingSolid& s : list) {
    d[1] = s.lod; d[2] = s.layer;
    if (const keel::SolidBox* b = s.box()) {
      d[3] = b->c[0]; d[4] = b->c[1]; d[5] = b->c[2]; d[6] = b->h[0]; d[7] = b->h[1]; d[8] = b->h[2];
      d[9] = b->yaw; d[10] = b->mat; d[11] = b->wedge ? 1 : 0; d[12] = b->lo; d[13] = b->has_grid ? 1 : 0;
      d[14] = b->grid[0]; d[15] = b->grid[1]; d[16] = b->grid[2]; d[17] = b->grid[3];
    } else {
      const keel::SolidCapsule* c = s.capsule();
      d[0] = 1;
      d[3] = c->a[0]; d[4] = c->a[1]; d[5] = c->a[2]; d[6] = c->b[0]; d[7] = c->b[1]; d[8] = c->b[2];
      d[9] = c->r; d[10] = c->mat;
    }
    d += 22;
  }
  kp::out(flat);
}
keel::TrafficSignOptions sign_options(int has_variant, double variant, int has_direction, int direction) {
  keel::TrafficSignOptions o;
  if (has_variant) o.variant = variant;
  if (has_direction) o.direction = direction;
  return o;
}
keel::RoadClass class_of(int i) {
  static const std::array<keel::RoadClass, 6> list = [] {
    std::array<keel::RoadClass, 6> a{};
    const std::array<std::string_view, 6> names{"highway", "arterial", "street", "alley", "ramp", "freeway"};
    for (std::size_t k = 0; k < 6; k += 1) a[k] = *keel::road_class_named(names[k]);
    return a;
  }();
  return list[static_cast<std::size_t>(i)];
}
keel::Lot held_lot;
std::array<double, 5> framed;
void frame_into(const keel::Lot& lot) {
  const keel::Frame f = keel::frame_of(lot);
  framed = {f.x, f.z, f.yaw, f.hw, f.hd};
}
void fill_lot(keel::Lot& lot, double x, double z, double hw, double hd, double yaw, const double* fronts, int n) {
  lot.obb = {x, z, hw, hd, yaw};
  lot.fronts.resize(static_cast<std::size_t>(n));
  for (int i = 0; i < n; i += 1) {
    keel::LotFront& f = lot.fronts[static_cast<std::size_t>(i)];
    f.edge = static_cast<int>(fronts[i * 3]); f.face = static_cast<int>(fronts[i * 3 + 1]); f.cls = class_of(static_cast<int>(fronts[i * 3 + 2]));
  }
}
}  // namespace

KP_EXPORT int kp_traffic_sign(int kind, double limit, double x, double y, double z, double yaw, int has_variant, double variant, int has_direction, int direction) {
  KP_GUARD(solids_out(keel::traffic_sign_solids(static_cast<keel::TrafficSignKind>(kind), limit, x, y, z, yaw, sign_options(has_variant, variant, has_direction, direction)));)
}
KP_EXPORT double kp_sign_repeat(int n, int kind, double limit, double x, double y, double z, double yaw) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) sum += static_cast<double>(keel::traffic_sign_solids(static_cast<keel::TrafficSignKind>(kind), limit, x + i, y, z, yaw).size());
  return sum;
}

/** fronts: edge, face, class threes; the result is five doubles at the returned pointer. */
KP_EXPORT const double* kp_frame_of(double x, double z, double hw, double hd, double yaw, const double* fronts, int n) {
  fill_lot(held_lot, x, z, hw, hd, yaw, fronts, n);
  frame_into(held_lot);
  return framed.data();
}
KP_EXPORT double kp_frame_repeat(int n) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) {
    held_lot.obb.x += 1e-9;
    frame_into(held_lot);
    sum += framed[0];
  }
  return sum;
}
