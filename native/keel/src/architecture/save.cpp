// A city's buildings and streets by name, and as plain bytes: what plan_city and plan_streets return, with no pointers, the same bits back.
#include "build.hpp"
#include "keel/plain.hpp"

namespace keel {
namespace {

using W = PlainWriter;
using R = PlainReader;

template <class T, class F>
void list(W& w, const std::vector<T>& a, F&& each) {
  w.value(static_cast<std::uint64_t>(a.size()));
  for (const T& v : a) each(v);
}
template <class T, class F>
std::vector<T> list(R& r, F&& each) {
  const auto n = r.value<std::uint64_t>();
  std::vector<T> a;
  for (std::uint64_t i = 0; i < n; ++i) a.push_back(each());
  return a;
}
template <class T>
void opt(W& w, const std::optional<T>& v) {
  w.value<std::uint8_t>(v ? 1 : 0);
  if (v) w.value(*v);
}
template <class T>
std::optional<T> opt(R& r) {
  if (!r.value<std::uint8_t>()) return std::nullopt;
  return r.value<T>();
}
template <std::size_t N>
void nums(W& w, const std::array<double, N>& a) {
  for (double v : a) w.value(v);
}
template <std::size_t N>
std::array<double, N> nums(R& r) {
  std::array<double, N> a{};
  for (double& v : a) v = r.value<double>();
  return a;
}
void put_slot(W& w, AnySlot s) {
  w.value(s.layer);
  w.value(s.index);
}
AnySlot get_slot(R& r) {
  AnySlot s;
  s.layer = r.value<std::uint8_t>();
  s.index = r.value<std::uint8_t>();
  return s;
}

void put_solids(W& w, const std::vector<BuildingSolid>& a) {
  list(w, a, [&](const BuildingSolid& s) {
    w.value<std::int32_t>(s.lod);
    w.value<std::int32_t>(s.layer);
    if (const SolidBox* b = s.box()) {
      w.value<std::uint8_t>(0);
      nums(w, b->c);
      nums(w, b->h);
      w.value(b->yaw);
      w.value<std::int32_t>(b->mat);
      w.value<std::uint8_t>(b->wedge ? 1 : 0);
      w.value(b->lo);
      w.value<std::uint8_t>(b->has_grid ? 1 : 0);
      nums(w, b->grid);
    } else {
      const SolidCapsule* c = s.capsule();
      w.value<std::uint8_t>(1);
      nums(w, c->a);
      nums(w, c->b);
      w.value(c->r);
      w.value<std::int32_t>(c->mat);
    }
  });
}
std::vector<BuildingSolid> get_solids(R& r) {
  return list<BuildingSolid>(r, [&] {
    BuildingSolid s;
    s.lod = r.value<std::int32_t>();
    s.layer = r.value<std::int32_t>();
    if (r.value<std::uint8_t>() == 0) {
      SolidBox b;
      b.c = nums<3>(r);
      b.h = nums<3>(r);
      b.yaw = r.value<double>();
      b.mat = r.value<std::int32_t>();
      b.wedge = r.value<std::uint8_t>() != 0;
      b.lo = r.value<double>();
      b.has_grid = r.value<std::uint8_t>() != 0;
      b.grid = nums<4>(r);
      s.shape = b;
    } else {
      SolidCapsule c;
      c.a = nums<3>(r);
      c.b = nums<3>(r);
      c.r = r.value<double>();
      c.mat = r.value<std::int32_t>();
      s.shape = c;
    }
    return s;
  });
}
void put_parked(W& w, const ParkedVehicle& v) {
  w.text(v.key);
  w.value(v.x);
  w.value(v.y);
  w.value(v.z);
  w.value(v.yaw);
  w.value(v.hw);
  w.value(v.hd);
}
ParkedVehicle get_parked(R& r) {
  ParkedVehicle v;
  v.key = r.text();
  v.x = r.value<double>();
  v.y = r.value<double>();
  v.z = r.value<double>();
  v.yaw = r.value<double>();
  v.hw = r.value<double>();
  v.hd = r.value<double>();
  return v;
}
void put_path(W& w, const std::vector<Point2>& a) {
  list(w, a, [&](const Point2& p) { nums(w, p); });
}
std::vector<Point2> get_path(R& r) {
  return list<Point2>(r, [&] { return nums<2>(r); });
}
void put_obb(W& w, const Obb& o) { nums(w, std::array<double, 5>{o.x, o.z, o.hw, o.hd, o.yaw}); }
Obb get_obb(R& r) {
  const auto a = nums<5>(r);
  return {a[0], a[1], a[2], a[3], a[4]};
}
void put_water(W& w, const WaterSpec& s) {
  put_obb(w, s.obb);
  w.value(s.y);
}
WaterSpec get_water(R& r) {
  WaterSpec s;
  s.obb = get_obb(r);
  s.y = r.value<double>();
  return s;
}
void put_light(W& w, const LightSpot& l) { nums(w, std::array<double, 3>{l.x, l.z, l.r}); }
LightSpot get_light(R& r) {
  const auto a = nums<3>(r);
  return {a[0], a[1], a[2]};
}
void put_prop(W& w, const PropSpot& p) {
  w.value<std::uint8_t>(p.sign ? 1 : 0);
  if (p.sign) {
    w.value(p.sign->kind);
    w.value(p.sign->limit);
    w.value(p.sign->variant);
    w.value<std::int32_t>(p.sign->direction);
    opt<int>(w, p.sign->road);
  }
  w.value(p.kind);
  nums(w, std::array<double, 3>{p.x, p.z, p.r});
  w.value<std::uint8_t>(p.breaks ? 1 : 0);
}
PropSpot get_prop(R& r) {
  PropSpot p;
  if (r.value<std::uint8_t>()) {
    TrafficSignSpec s;
    s.kind = r.value<TrafficSignKind>();
    s.limit = r.value<double>();
    s.variant = r.value<double>();
    s.direction = r.value<std::int32_t>();
    s.road = opt<int>(r);
    p.sign = s;
  }
  p.kind = r.value<PropKind>();
  const auto a = nums<3>(r);
  p.x = a[0];
  p.z = a[1];
  p.r = a[2];
  p.breaks = r.value<std::uint8_t>() != 0;
  return p;
}
void put_plant(W& w, const PlantSpot& p) {
  w.value(p.kind);
  nums(w, std::array<double, 5>{p.x, p.y, p.z, p.scale, p.seed});
}
PlantSpot get_plant(R& r) {
  PlantSpot p;
  p.kind = r.value<PlantKind>();
  const auto a = nums<5>(r);
  p.x = a[0];
  p.y = a[1];
  p.z = a[2];
  p.scale = a[3];
  p.seed = a[4];
  return p;
}
void put_ad(W& w, const AdSlotSpec& a) {
  w.text(a.id);
  w.value(a.kind);
  nums(w, a.size);
  nums(w, a.pos);
  nums(w, a.normal);
}
AdSlotSpec get_ad(R& r) {
  AdSlotSpec a;
  a.id = r.text();
  a.kind = r.value<AdKind>();
  a.size = nums<2>(r);
  a.pos = nums<3>(r);
  a.normal = nums<2>(r);
  return a;
}

void put_plan(W& w, const BuildingPlan& p) {
  list(w, p.activity_areas, [&](const BuildingActivityArea& a) {
    w.value<std::int32_t>(a.version);
    w.text(a.key);
    w.value(a.kind);
    nums(w, a.center);
    nums(w, std::array<double, 4>{a.y, a.heading, a.radius, a.body_radius});
    w.text(a.access.walk);
    put_path(w, a.access.path);
  });
  list(w, p.walks, [&](const BuildingWalk& a) {
    w.text(a.key);
    w.value(a.width);
    w.value(a.clearance);
    put_path(w, a.path);
    w.value(a.activity);
    opt(w, a.y);
  });
  list(w, p.approaches, [&](const BuildingApproach& a) { nums(w, std::array<double, 6>{a.x, a.z, a.fx, a.fz, a.length, a.half_width}); });
  list(w, p.surfaces, [&](const GarageSurface& a) { nums(w, std::array<double, 7>{a.x, a.z, a.yaw, a.hw, a.hd, a.back, a.front}); });
  list(w, p.barriers, [&](const Barrier& a) { nums(w, std::array<double, 7>{a.x, a.z, a.hw, a.hd, a.yaw, a.y_min, a.y_max}); });
  list(w, p.doors, [&](const DoorHole& a) { nums(w, std::array<double, 4>{a.x, a.z, a.hw, a.h}); });
  list(w, p.vehicles, [&](const ParkedVehicle& a) { put_parked(w, a); });
  list(w, p.parking, [&](const ParkingBay& a) {
    put_parked(w, a);
    w.value<std::uint8_t>(a.occupied ? 1 : 0);
    list(w, a.route, [&](const RoutePoint& q) {
      nums(w, std::array<double, 3>{q.x, q.z, q.y});
      w.value<std::uint8_t>(q.has_y ? 1 : 0);
    });
  });
  w.text(p.key);
  w.text(p.archetype);
  w.value(p.condition);
  put_slot(w, p.wall);
  put_solids(w, p.solids);
  list(w, p.footprint, [&](const Obb& o) { put_obb(w, o); });
  w.value(p.height);
  opt(w, p.base);
  opt(w, p.foot);
  w.value<std::uint8_t>(p.door ? 1 : 0);
  if (p.door) nums(w, std::array<double, 4>{p.door->x, p.door->z, p.door->ground, p.door->pave});
  list(w, p.lights, [&](const LightSpot& l) { put_light(w, l); });
  list(w, p.props, [&](const PropSpot& q) { put_prop(w, q); });
  list(w, p.plants, [&](const PlantSpot& q) { put_plant(w, q); });
  list(w, p.ads, [&](const AdSlotSpec& q) { put_ad(w, q); });
  list(w, p.water, [&](const WaterSpec& q) { put_water(w, q); });
  list(w, p.anchors, [&](const AnchorSpot& q) { nums(w, std::array<double, 3>{q.x, q.y, q.z}); });
  w.value<std::int32_t>(p.part);
  list(w, p.parts, [&](const BuildingPart& q) {
    w.text(q.name);
    w.value<std::int32_t>(q.from);
    w.value<std::int32_t>(q.to);
  });
}
BuildingPlan get_plan(R& r) {
  BuildingPlan p;
  p.activity_areas = list<BuildingActivityArea>(r, [&] {
    BuildingActivityArea a;
    a.version = r.value<std::int32_t>();
    a.key = r.text();
    a.kind = r.value<Activity>();
    a.center = nums<2>(r);
    const auto n = nums<4>(r);
    a.y = n[0];
    a.heading = n[1];
    a.radius = n[2];
    a.body_radius = n[3];
    a.access.walk = r.text();
    a.access.path = get_path(r);
    return a;
  });
  p.walks = list<BuildingWalk>(r, [&] {
    BuildingWalk a;
    a.key = r.text();
    a.width = r.value<double>();
    a.clearance = r.value<double>();
    a.path = get_path(r);
    a.activity = r.value<Activity>();
    a.y = opt<double>(r);
    return a;
  });
  p.approaches = list<BuildingApproach>(r, [&] {
    const auto n = nums<6>(r);
    return BuildingApproach{n[0], n[1], n[2], n[3], n[4], n[5]};
  });
  p.surfaces = list<GarageSurface>(r, [&] {
    const auto n = nums<7>(r);
    return GarageSurface{n[0], n[1], n[2], n[3], n[4], n[5], n[6]};
  });
  p.barriers = list<Barrier>(r, [&] {
    const auto n = nums<7>(r);
    return Barrier{n[0], n[1], n[2], n[3], n[4], n[5], n[6]};
  });
  p.doors = list<DoorHole>(r, [&] {
    const auto n = nums<4>(r);
    return DoorHole{n[0], n[1], n[2], n[3]};
  });
  p.vehicles = list<ParkedVehicle>(r, [&] { return get_parked(r); });
  p.parking = list<ParkingBay>(r, [&] {
    ParkingBay a;
    static_cast<ParkedVehicle&>(a) = get_parked(r);
    a.occupied = r.value<std::uint8_t>() != 0;
    a.route = list<RoutePoint>(r, [&] {
      const auto n = nums<3>(r);
      return RoutePoint{n[0], n[1], n[2], r.value<std::uint8_t>() != 0};
    });
    return a;
  });
  p.key = r.text();
  p.archetype = r.text();
  p.condition = r.value<Condition>();
  p.wall = get_slot(r);
  p.solids = get_solids(r);
  p.footprint = list<Obb>(r, [&] { return get_obb(r); });
  p.height = r.value<double>();
  p.base = opt<double>(r);
  p.foot = opt<double>(r);
  if (r.value<std::uint8_t>()) {
    const auto n = nums<4>(r);
    p.door = Door{n[0], n[1], n[2], n[3]};
  }
  p.lights = list<LightSpot>(r, [&] { return get_light(r); });
  p.props = list<PropSpot>(r, [&] { return get_prop(r); });
  p.plants = list<PlantSpot>(r, [&] { return get_plant(r); });
  p.ads = list<AdSlotSpec>(r, [&] { return get_ad(r); });
  p.water = list<WaterSpec>(r, [&] { return get_water(r); });
  p.anchors = list<AnchorSpot>(r, [&] {
    const auto n = nums<3>(r);
    return AnchorSpot{n[0], n[1], n[2]};
  });
  p.part = r.value<std::int32_t>();
  p.parts = list<BuildingPart>(r, [&] {
    BuildingPart q;
    q.name = r.text();
    q.from = r.value<std::int32_t>();
    q.to = r.value<std::int32_t>();
    return q;
  });
  return p;
}

}  // namespace

std::vector<std::uint8_t> save_plans(std::span<const BlockPlan> blocks) {
  W w;
  w.value(static_cast<std::uint64_t>(blocks.size()));
  for (const BlockPlan& b : blocks) {
    w.text(b.key);
    w.value<std::int32_t>(b.block);
    w.text(b.look.key);
    w.value(b.look.kind);
    w.array(b.look.hues);
    nums(w, std::array<double, 4>{b.look.share, b.look.warm, b.look.dirt, b.look.wealth});
    list(w, b.plans, [&](const BuildingPlan& p) { put_plan(w, p); });
    w.value<std::uint8_t>(b.lake ? 1 : 0);
    if (b.lake) put_water(w, *b.lake);
  }
  return w.take();
}

std::vector<BlockPlan> load_plans(std::span<const std::uint8_t> bytes) {
  R r(bytes);
  return list<BlockPlan>(r, [&] {
    BlockPlan b;
    b.key = r.text();
    b.block = r.value<std::int32_t>();
    b.look.key = r.text();
    b.look.kind = r.value<DistrictKind>();
    b.look.hues = r.array<double>();
    const auto n = nums<4>(r);
    b.look.share = n[0];
    b.look.warm = n[1];
    b.look.dirt = n[2];
    b.look.wealth = n[3];
    b.plans = list<BuildingPlan>(r, [&] { return get_plan(r); });
    if (r.value<std::uint8_t>()) b.lake = get_water(r);
    return b;
  });
}

std::vector<std::uint8_t> save_streets(const StreetPlan& plan) {
  W w;
  list(w, plan.chunks, [&](const StreetChunk& c) {
    w.text(c.key);
    w.value<std::int32_t>(c.district);
    put_solids(w, c.solids);
  });
  list(w, plan.lights, [&](const LightSpot& l) { put_light(w, l); });
  list(w, plan.props, [&](const PropSpot& q) { put_prop(w, q); });
  list(w, plan.parts, [&](const std::optional<PropPart>& p) {
    w.value<std::uint8_t>(p ? 1 : 0);
    if (p) {
      w.text(p->chunk);
      w.value<std::int32_t>(p->from);
      w.value<std::int32_t>(p->to);
    }
  });
  list(w, plan.plants, [&](const PlantSpot& q) { put_plant(w, q); });
  list(w, plan.ads, [&](const AdSlotSpec& q) { put_ad(w, q); });
  list(w, plan.barriers, [&](const StreetBarrier& b) {
    nums(w, std::array<double, 7>{b.x, b.z, b.hw, b.hd, b.yaw, b.y_min, b.y_max});
    w.value<std::uint8_t>(b.guard ? 1 : 0);
    if (b.guard) {
      w.value(b.guard->material);
      nums(w, std::array<double, 9>{b.guard->height, b.guard->strength, b.guard->mass, b.guard->x, b.guard->z, b.guard->y, b.guard->yaw, b.guard->hw, b.guard->hd});
      w.value<std::uint8_t>(b.guard->breaks ? 1 : 0);
    }
  });
  list(w, plan.signs, [&](const StreetSign& s) {
    w.text(s.id);
    w.text(s.text);
    nums(w, s.size);
    nums(w, s.pos);
    nums(w, s.normal);
  });
  return w.take();
}

StreetPlan load_streets(std::span<const std::uint8_t> bytes) {
  R r(bytes);
  StreetPlan p;
  p.chunks = list<StreetChunk>(r, [&] {
    StreetChunk c;
    c.key = r.text();
    c.district = r.value<std::int32_t>();
    c.solids = get_solids(r);
    return c;
  });
  p.lights = list<LightSpot>(r, [&] { return get_light(r); });
  p.props = list<PropSpot>(r, [&] { return get_prop(r); });
  p.parts = list<std::optional<PropPart>>(r, [&]() -> std::optional<PropPart> {
    if (!r.value<std::uint8_t>()) return std::nullopt;
    PropPart q;
    q.chunk = r.text();
    q.from = r.value<std::int32_t>();
    q.to = r.value<std::int32_t>();
    return q;
  });
  p.plants = list<PlantSpot>(r, [&] { return get_plant(r); });
  p.ads = list<AdSlotSpec>(r, [&] { return get_ad(r); });
  p.barriers = list<StreetBarrier>(r, [&] {
    StreetBarrier b;
    const auto n = nums<7>(r);
    b.x = n[0];
    b.z = n[1];
    b.hw = n[2];
    b.hd = n[3];
    b.yaw = n[4];
    b.y_min = n[5];
    b.y_max = n[6];
    if (r.value<std::uint8_t>()) {
      RoadGuard g;
      g.material = r.value<GuardMaterial>();
      const auto m = nums<9>(r);
      g.height = m[0];
      g.strength = m[1];
      g.mass = m[2];
      g.x = m[3];
      g.z = m[4];
      g.y = m[5];
      g.yaw = m[6];
      g.hw = m[7];
      g.hd = m[8];
      g.breaks = r.value<std::uint8_t>() != 0;
      b.guard = g;
    }
    return b;
  });
  p.signs = list<StreetSign>(r, [&] {
    StreetSign s;
    s.id = r.text();
    s.text = r.text();
    s.size = nums<2>(r);
    s.pos = nums<3>(r);
    s.normal = nums<2>(r);
    return s;
  });
  return p;
}

std::vector<CityPart> architecture_parts(std::span<const BlockPlan> blocks, const StreetPlan* streets) {
  std::vector<CityPart> out;
  for (const BlockPlan& b : blocks) {
    const std::string block = "block[" + std::to_string(b.block) + "]";
    out.push_back({block, std::string(name_of(b.look.kind)), "area", "city", kPartBlock + b.block});
    for (const BuildingPlan& p : b.plans) {
      const std::string lot = block + ".lot[" + p.key + "]";
      out.push_back({lot, p.archetype, "building", block, p.part});
      for (std::size_t i = 0; i < p.parts.size(); ++i) out.push_back({lot + "." + p.parts[i].name + "[" + std::to_string(i) + "]", p.parts[i].name, "piece", lot, p.part});
    }
  }
  if (streets) {
    for (std::size_t i = 0; i < streets->chunks.size(); ++i) out.push_back({"street.chunk[" + std::to_string(i) + "]", "chunk", "street", "city", kPartChunk + static_cast<int>(i)});
    for (std::size_t i = 0; i < streets->props.size(); ++i) {
      std::string on = "city";
      if (i < streets->parts.size() && streets->parts[i]) {
        for (std::size_t c = 0; c < streets->chunks.size(); ++c) {
          if (streets->chunks[c].key == streets->parts[i]->chunk) on = "street.chunk[" + std::to_string(c) + "]";
        }
      }
      out.push_back({"street.prop[" + std::to_string(i) + "]", std::string(name_of(streets->props[i].kind)), "prop", on, kPartProp + static_cast<int>(i)});
    }
  }
  return out;
}

}  // namespace keel
