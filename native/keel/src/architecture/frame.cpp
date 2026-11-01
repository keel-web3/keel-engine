// frame.ts: the frame a building stands in, and every box, capsule, plant and ad written through it.
#include <algorithm>
#include <cstdio>

#include "build.hpp"
#include "keel/dmath.hpp"
#include "keel/js_number.hpp"

namespace keel {

std::string_view name_of(AnySlot s) { return s.layer ? kStreetSlotNames[s.index] : kSlotNames[s.index]; }
std::optional<AnySlot> slot_named(std::string_view name) {
  for (std::size_t i = 0; i < 32; ++i) {
    if (kSlotNames[i] == name) return AnySlot{0, static_cast<std::uint8_t>(i)};
    if (kStreetSlotNames[i] == name) return AnySlot{1, static_cast<std::uint8_t>(i)};
  }
  return std::nullopt;
}

static int rank_of(RoadClass cls) {
  switch (cls) {
    case RoadClass::highway: return 3;
    case RoadClass::arterial: return 2;
    case RoadClass::street: return 1;
    case RoadClass::alley: return 0;
    case RoadClass::ramp: return 3;
    case RoadClass::freeway: return 4;
  }
  return 0;
}

const LotFront* main_front(const Lot& lot) {
  // (The first in order of rank, then face: ties keep the list's order, as a stable sort leaves them.)
  const LotFront* best = nullptr;
  for (const LotFront& f : lot.fronts) {
    if (!best) {
      best = &f;
      continue;
    }
    const int d = rank_of(f.cls) - rank_of(best->cls);
    if (d > 0 || (d == 0 && f.face < best->face)) best = &f;
  }
  return best;
}

Frame frame_of(const Lot& lot) {
  const LotFront* front = main_front(lot);
  const int face = front ? front->face : 0;
  const Obb& o = lot.obb;
  const bool odd = face % 2 == 1;
  return {o.x, o.z, o.yaw + (face * arch::kPi) / 2, odd ? o.hd : o.hw, odd ? o.hw : o.hd, 0};
}

namespace arch {

std::string num(double x) { return js::number_text(x); }

std::string fixed1(double x) {
  const double a = std::fabs(x);
  char buf[64];
  // (printf rounds an exact tie to even; toFixed takes the larger. Only quarters tie at one place.)
  const double q = a * 4;
  if (std::floor(q) == q && std::fmod(q, 2) == 1) std::snprintf(buf, sizeof buf, "%.1f", std::ceil(a * 10) / 10);
  else std::snprintf(buf, sizeof buf, "%.1f", a);
  return (x < 0 ? "-" : "") + std::string(buf);
}

std::array<double, 2> to_frame(const Placer& b, double wx, double wz) {
  const double c = dcos(b.frame.yaw), s = dsin(b.frame.yaw), dx = wx - b.frame.x, dz = wz - b.frame.z;
  return {dx * c - dz * s, dx * s + dz * c};
}

std::array<double, 3> to_world(const Placer& b, double x, double y, double z) {
  const double c = dcos(b.frame.yaw), s = dsin(b.frame.yaw);
  return {b.frame.x + x * c + z * s, y + b.frame.y, b.frame.z - x * s + z * c};
}

static double grid_u(const Build& b) { return 8 + std::floor(b.D.u("gridU") * 900); }
static double grid_v(const Build& b) { return std::floor(b.D.u("gridV") * 900); }

void add_box(Placer& b, int lod, double x, double y, double z, double w, double h, double d, AnySlot slot, const BoxOptions& o) {
  if (w <= 0 || h <= 0 || d <= 0) return;
  if (!b.emit_solids) {
    if (slot.layer == 0) b.top = js::max(b.top, y + h);
    return;
  }
  const auto c = to_world(b, x, y, z);
  SolidBox box;
  box.c = c;
  box.h = {w, h, d};
  box.yaw = b.frame.yaw + o.turn;
  box.mat = slot.index;
  box.wedge = o.wedge;
  box.lo = o.wedge ? o.lo : 0;
  if (o.metric) {
    box.has_grid = true;
    box.grid = *o.metric;
  } else if (o.grid && b.is_build) {
    const Build& B = static_cast<const Build&>(b);
    box.has_grid = true;
    box.grid = {B.bay, B.storey, grid_u(B) + (x - w - (B.site.x - B.site.hw)) / B.bay, grid_v(B) + (y - h) / B.storey};
  }
  b.solids.push_back(BuildingSolid{lod, slot.layer, box, false});
  if (slot.layer == 0) b.top = js::max(b.top, y + h);
}

void add_capsule(Placer& b, int lod, const std::array<double, 3>& a, const std::array<double, 3>& e, double r, AnySlot slot) {
  if (!b.emit_solids) {
    if (slot.layer == 0) b.top = js::max(b.top, a[1] + r, e[1] + r);
    return;
  }
  SolidCapsule cap;
  cap.a = to_world(b, a[0], a[1], a[2]);
  cap.b = to_world(b, e[0], e[1], e[2]);
  cap.r = r;
  cap.mat = slot.index;
  b.solids.push_back(BuildingSolid{lod, slot.layer, cap, false});
  if (slot.layer == 0) b.top = js::max(b.top, a[1] + r, e[1] + r);
}

Placer sub_placer(const Placer& p, double x, double z, double turn) {
  const auto w = to_world(p, x, 0, z);
  return Placer{p.emit_solids, p.D, Frame{w[0], w[2], p.frame.yaw + turn, 0, 0, w[1]}, p.solids, p.plants, p.ads, 0, false};
}

Placer placer_at(const Draws& D, double x, double z, double yaw, std::vector<BuildingSolid>& solids, std::vector<PlantSpot>& plants, std::vector<AdSlotSpec>& ads, double y) {
  return Placer{true, D, Frame{x, z, yaw, 0, 0, y}, solids, plants, ads, 0, false};
}

void add_plant(Placer& p, PlantKind kind, double x, double y, double z, double scale, double seed) {
  const auto w = to_world(p, x, y, z);
  p.plants.push_back({kind, w[0], w[1], w[2], scale, seed});
}

void add_ad(Placer& p, std::string id, AdKind kind, double x, double y, double z, double w, double h) {
  const auto pos = to_world(p, x, y, z), ahead = to_world(p, x, y, z + 1);
  p.ads.push_back({std::move(id), kind, {w, h}, pos, {ahead[0] - pos[0], ahead[2] - pos[2]}});
}

void add_mass(Build& b, const Mass& m, int lod) {
  b.out.masses.push_back(m);
  add_box(b, lod, m.x, (m.y0 + m.y1) / 2, m.z, m.hw, (m.y1 - m.y0) / 2, m.hd, m.slot, {.grid = true});
}

const Mass* top_mass(const Build& b) {
  const Mass* t = nullptr;
  for (const Mass& m : b.out.masses) {
    if (!t || m.y1 > t->y1) t = &m;
  }
  return t;
}

double within(const Draws& D, std::string_view tag, const Range& r, double i) { return r[0] + (r[1] - r[0]) * D.u(tag, i); }
double count(const Draws& D, std::string_view tag, const Range& r, double i) { return js::min(r[1], r[0] + std::floor((r[1] - r[0] + 1) * D.u(tag, i))); }

}  // namespace arch
}  // namespace keel
