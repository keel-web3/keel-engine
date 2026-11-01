// plan.ts: a lot's building, planned. approaches.ts and site-access.ts: its ways in and its beds. city.ts: every lot, by block.
#include <stdexcept>
#include <algorithm>
#include <map>
#include <mutex>
#include <tuple>
#include <unordered_map>

#include "build.hpp"
#include "keel/colour.hpp"
#include "keel/dmath.hpp"

namespace keel {

using namespace arch;

namespace arch {

bool open_space(const Archetype& a) {
  for (const MassOp& m : a.massing) {
    if (m.op == MassKind::park || m.op == MassKind::plaza || m.op == MassKind::commons) return true;
  }
  return false;
}

}  // namespace arch

namespace {

double affinity(const Archetype& a, const Lot& lot) {
  if (!a.affinity) return 1;
  const LotFront* front = main_front(lot);
  const RoadClass cls = front ? front->cls : RoadClass::street;
  const double road = a.affinity->roads[static_cast<std::size_t>(cls)].value_or(1);
  return road * (lot.fronts.size() >= 2 ? a.affinity->corner.value_or(1) : 1);
}

double weight_of(const Weights<std::string>& w, const std::string& id) {
  for (const auto& kv : w) {
    if (kv.first == id) return kv.second;
  }
  return 0;
}

struct Choice {
  const Archetype* a = nullptr;
  AnySlot wall = S::concreteLight;
  bool fixed = false;
};

DistrictKind district_kind(const City& city, const Lot& lot) {
  const auto& d = city.plan->districts;
  return lot.district >= 0 && static_cast<std::size_t>(lot.district) < d.size() ? d[static_cast<std::size_t>(lot.district)].kind : DistrictKind::suburb;
}

const Archetype* by_id(const Catalogue& cat, const std::optional<std::string>& id) { return id && !id->empty() ? cat.archetype(*id) : nullptr; }

std::optional<Choice> roll(const Zoning& z, const Lot& lot, const Draws& D, double again) {
  const Catalogue& cat = *z.cat;
  const DistrictKind kind = district_kind(*z.city, lot);
  const Frame f = frame_of(lot);
  const auto bl = z.blend.find(lot.key);
  const Blend* blend = bl == z.blend.end() ? nullptr : &bl->second;
  const auto sum_of = [&](DistrictKind k) {
    double sum = 0;
    for (const auto& kv : cat.weights[static_cast<std::size_t>(k)]) sum += js::max(0, kv.second);
    return sum != 0 ? sum : 1.0;
  };
  const auto& own = cat.weights[static_cast<std::size_t>(kind)];
  const double own_sum = sum_of(kind), t = blend ? blend->t : 0;
  const auto* nb = blend ? &cat.weights[static_cast<std::size_t>(blend->kind)] : nullptr;
  const double nb_sum = blend ? sum_of(blend->kind) : 1;
  const auto weights_of = [&](bool strict) {
    Weights<std::string> out;
    for (const Archetype& a : cat.archetypes) {
      const double w = (weight_of(own, a.id) / own_sum) * (1 - t) + (nb ? (weight_of(*nb, a.id) / nb_sum) * t : 0);
      if (w > 0 && (strict ? fits_lot(a, f, lot) : !open_space(a))) out.emplace_back(a.id, w * affinity(a, lot));
    }
    return out;
  };
  Weights<std::string> weights = weights_of(true);
  if (weights.empty()) weights = weights_of(false);
  const auto id = pick(D, "archetype", weights, again);
  const Archetype* a = by_id(cat, id);
  if (!a) return std::nullopt;
  return Choice{a, pick_slot(D, "walls", a->materials, S::concreteLight, again), false};
}

std::optional<Choice> choose(const Zoning& z, const Lot& lot, const Draws& D, double again) {
  const Catalogue& cat = *z.cat;
  const Archetype* landmark = by_id(cat, cat.landmark);
  if (landmark) {
    const auto l = z.landmarks.find(lot.district);
    if (l != z.landmarks.end() && l->second == lot.key) return Choice{landmark, S::concreteLight, true};
  }
  const auto as = z.assigned.find(lot.key);
  if (as != z.assigned.end()) {
    if (const Archetype* unique = by_id(cat, as->second)) return Choice{unique, pick_slot(D, "walls", unique->materials, S::concreteLight), true};
  }
  const Archetype* corner = cat.corners ? by_id(cat, cat.corners->archetype) : nullptr;
  const DistrictKind kind = district_kind(*z.city, lot);
  if (again == 0 && corner && lot.fronts.size() >= 2) {
    bool busy = false;
    for (const LotFront& f : lot.fronts) busy = busy || f.cls == RoadClass::arterial || f.cls == RoadClass::highway;
    if (busy && fits_lot(*corner, frame_of(lot), lot) && D.u("cornerLot") < cat.corners->chance[static_cast<std::size_t>(kind)].value_or(0)) return Choice{corner, pick_slot(D, "walls", corner->materials, S::concreteLight), false};
  }
  return roll(z, lot, D, again);
}

Range band_of(const Lot& lot, const Blend* blend) {
  if (!blend || lot.use == LotUse::garage || lot.use == LotUse::yard) return lot.height;
  const double lo = js::max(1, js_round(lot.height[0] + (blend->band[0] - lot.height[0]) * blend->t));
  return {lo, js::max(lo, js_round(lot.height[1] + (blend->band[1] - lot.height[1]) * blend->t))};
}

bool glass(AnySlot s) { return s == S::glassBlue || s == S::glassGreen || s == S::glassBronze || s == S::darkGlass || s == S::officeGrid; }

/** Which side of a building (its frame's +x: 1, -x: -1) looks onto a road besides its front. 0: none. */
int side_on_road(const Lot& lot) {
  const LotFront* front = main_front(lot);
  const int main = front ? front->face : 0;
  for (const LotFront& f : lot.fronts) {
    const int r = (f.face - main + 4) % 4;
    if (r == 1) return 1;
    if (r == 3) return -1;
  }
  return 0;
}

Site envelope(const Archetype& a, const Frame& f) {
  const double front = a.setbacks[0], side = a.setbacks[1], rear = a.setbacks[2];
  const double hw = js::max(js::min(4, f.hw), f.hw - side), total = js::min(front + rear, js::max(0, 2 * f.hd - 8));
  const double k = front + rear > 0 ? total / (front + rear) : 0;
  return {0, (rear * k - front * k) / 2, hw, f.hd - total / 2};
}

/** One piece of a building: what `run` adds to its solids, under its name. */
template <class F>
void piece(BuildingPlan& plan, const BuildOut& out, std::string_view name, F&& run) {
  const int from = static_cast<int>(out.solids.size());
  run();
  const int to = static_cast<int>(out.solids.size());
  if (to > from) plan.parts.push_back({std::string(name), from, to});
}

}  // namespace

BuildingPlan plan_lot(const Planning& p, const Lot& lot) {
  const auto zoned = zoning_of(p.cat, p.city);
  const Zoning& z = *zoned;
  const Catalogue& cat = *p.cat;
  const City& city = *p.city;
  const CityHeight* height = p.height.get();
  const Draws D = draws_of(city, lot);
  BuildingPlan plan;
  plan.key = lot.key;
  const auto idx = z.lot_index.find(lot.key);
  plan.part = kPartBuilding + (idx == z.lot_index.end() ? 0 : idx->second);
  if (lot.height[1] <= 0) return plan;
  const auto cm = z.commons.find(lot.block);
  const CommonsBlock* commons = cm == z.commons.end() ? nullptr : &cm->second;
  const Archetype* common = commons && cat.commons ? cat.archetype(cat.commons->archetype) : nullptr;
  std::optional<Choice> first = common ? std::optional<Choice>(Choice{common, S::concreteLight, true}) : choose(z, lot, D, 0);
  const Lot* left = lot.left ? z.lot(*lot.left) : nullptr;
  if (first && left && !first->fixed) {
    const auto l = choose(z, *left, draws_of(city, *left), 0);
    for (double again = 1; again <= 2 && first && l && l->a->id == first->a->id && (first->a->solo || l->wall == first->wall); again += 1) {
      const auto next = choose(z, lot, D, again);
      if (next) first = next;
    }
  }
  if (!first) return plan;
  const Archetype& a = *first->a;
  const AnySlot wall = first->wall;
  const auto& districts = city.plan->districts;
  const District* district = lot.district >= 0 && static_cast<std::size_t>(lot.district) < districts.size() ? &districts[static_cast<std::size_t>(lot.district)] : nullptr;
  const double decay = district ? district->decay : 0, u = D.u("condition");
  const Condition condition = u < decay ? Condition::derelict : u < decay * 2.5 ? Condition::worn : Condition::pristine;
  FacadeStyle facade{"", {3, 3}, {3.3, 3.3}, {4, 4}};
  {
    const std::size_t i = static_cast<std::size_t>(std::floor(D.u("facade") * static_cast<double>(a.facades.size())));
    if (i < a.facades.size()) {
      const auto it = cat.facades.find(a.facades[i]);
      if (it != cat.facades.end()) facade = it->second;
    }
  }
  const auto bl = z.blend.find(lot.key);
  const Range band = band_of(lot, bl == z.blend.end() ? nullptr : &bl->second);
  const double lo = js::min(js::max(a.storeys[0], band[0]), a.storeys[1]), hi = js::max(lo, js::min(a.storeys[1], band[1]));
  const double r = D.u("storeys"), s = D.u("hero") < 0.12 ? 0.9 + 0.1 * r : r * r;
  const double storeys = js_round(lo + (hi - lo) * s);
  const Frame f0 = commons ? Frame{lot.obb.x, lot.obb.z, lot.obb.yaw, lot.obb.hw, lot.obb.hd, 0} : frame_of(lot);
  const Site site = envelope(a, f0);
  double base = 0, rise = 0;
  std::optional<Door> door;
  if (height) {
    if (commons || open_space(a)) base = height->pad(lot) + kDoorLift;
    else {
      const LotFront* front = main_front(lot);
      Floor fl = floor_of(*height, f0, site, D, a.stoop, front ? std::optional<int>(front->edge) : std::nullopt);
      base = fl.base;
      rise = fl.rise;
      door = fl.door;
    }
  }
  const double storey = within(D, "storey", facade.storey);
  Frame f = f0;
  f.y = base;
  std::optional<CommonsSite> site2;
  if (commons) {
    const Rect& q = commons->lots.at(lot.key);
    double level = 0.1, floor = -0.2;
    if (height && commons->water) {
      const auto ll = lake_level(*commons, *height);
      level = ll[1] - base;
      floor = ll[0] - base;
    }
    site2 = CommonsSite{commons, (q.x0 + q.x1) / 2, (q.z0 + q.z1) / 2, level, floor};
  }
  const double hues = district ? static_cast<double>(district->hues.size()) : 1;
  const double bay = within(D, "bay", facade.bay), ground_h = within(D, "groundH", facade.ground_h);
  const double neon_at = count(D, "neon", {0, js::min(3, hues - 1)});
  BuildOut out;
  Build b{Placer{!p.options.resident_access_only, D, f, out.solids, out.plants, out.ads, 0, true},
          p.options.activity_areas,
          out,
          lot.key,
          site,
          bay,
          storey,
          ground_h,
          storeys,
          js::max(storey, storeys * storey),
          wall,
          condition == Condition::derelict,
          AnySlot{0, static_cast<std::uint8_t>(S::neonA.index + neon_at)},
          site2};
  for (const MassOp& op : a.massing) {
    MassOp shaped_op;
    const bool shape = op.op == MassKind::extrude && op.passage && *op.passage != 0 && height;
    if (shape) {
      shaped_op = op;
      shaped_op.clearance = js::max(5.2, height->under(f.x, f.z, f.hw, f.hd, f.yaw)[1] - base + 4.8);
    }
    piece(plan, out, name_of(op.op), [&] {
      if (mass(b, shape ? shaped_op : op)) return;
      if (op.op == MassKind::roof) roof(b, op);
      else if (op.op == MassKind::crown) crown(b, op);
      else if (op.op == MassKind::cornice) cornice(b);
      else if (op.op == MassKind::bands) bands(b, op);
    });
  }
  double foot = base;
  if (!p.options.resident_access_only) {
    piece(plan, out, "rooftop", [&] { rooftop(b, a.roof); });
    piece(plan, out, "signs", [&] { signs(b, a.signs); });
    const double mural_chance = district ? cat.murals[static_cast<std::size_t>(district->kind)].value_or(0) : 0;
    const int turn = side_on_road(lot);
    piece(plan, out, "mural", [&] {
      if (turn && !out.masses.empty() && out.masses[0].hw >= 3 && out.masses[0].hd >= 3 && !b.derelict && !glass(wall) && D.u("muralRoll") < mural_chance) mural(b, turn);
    });
    if (height) {
      settle(b, *height);
      piece(plan, out, "plinths", [&] { foot = plinths(b, *height); });
      piece(plan, out, "stoop", [&] {
        if (out.walks.empty()) stoop_steps(b, *height, rise);
      });
    }
  }
  std::vector<Obb> footprint;
  for (const Mass& m : out.masses) {
    if (m.y0 >= 0.01) continue;
    if (std::fabs(m.x - site.x) + m.hw <= site.hw && std::fabs(m.z - site.z) + m.hd <= site.hd) {
      const auto w = to_world(b, m.x, 0, m.z);
      footprint.push_back({w[0], w[2], m.hw, m.hd, f.yaw});
      continue;
    }
    const double x0 = js::max(m.x - m.hw, site.x - site.hw), x1 = js::min(m.x + m.hw, site.x + site.hw);
    const double z0 = js::max(m.z - m.hd, site.z - site.hd), z1 = js::min(m.z + m.hd, site.z + site.hd);
    if (x1 - x0 < 0.05 || z1 - z0 < 0.05) continue;
    const auto w = to_world(b, (x0 + x1) / 2, 0, (z0 + z1) / 2);
    footprint.push_back({w[0], w[2], (x1 - x0) / 2, (z1 - z0) / 2, f.yaw});
  }
  plan.archetype = a.id;
  plan.condition = condition;
  plan.wall = wall;
  plan.solids = std::move(out.solids);
  plan.walks = std::move(out.walks);
  if (b.activity_areas_enabled) plan.activity_areas = std::move(out.activity_areas);
  plan.surfaces = std::move(out.surfaces);
  plan.barriers = std::move(out.barriers);
  plan.doors = std::move(out.doors);
  plan.vehicles = std::move(out.vehicles);
  plan.parking = std::move(out.parking);
  plan.footprint = std::move(footprint);
  plan.height = b.top;
  if (height) {
    plan.base = base;
    plan.foot = foot;
  }
  plan.door = door;
  plan.lights = std::move(out.lights);
  plan.props = std::move(out.props);
  plan.plants = std::move(out.plants);
  plan.ads = std::move(out.ads);
  plan.water = std::move(out.water);
  plan.anchors = std::move(out.anchors);
  return plan;
}

namespace arch {

void with_approaches(BuildingPlan& plan, const City& city, const Lot& lot, const CityHeight* height, const PlanOptions& options) {
  const Frame frame = frame_of(lot);
  const double fx = dsin(frame.yaw), fz = dcos(frame.yaw);
  struct Entrance {
    std::string key;
    std::vector<RoutePoint> route;
  };
  std::vector<Entrance> entrances;
  if (!plan.parking.empty()) {
    for (const ParkingBay& b : plan.parking) entrances.push_back({b.key, b.route});
  } else if (plan.archetype == "car_dealership" || plan.archetype == "big_box" || plan.archetype == "gas_station") {
    entrances.push_back({plan.key + ":frontcourt", {RoutePoint{frame.x + fx * frame.hd * 0.7, frame.z + fz * frame.hd * 0.7}}});
  }
  if (entrances.empty()) return;
  const LotFront* front_of = main_front(lot);
  const int edge_id = front_of ? front_of->edge : lot.frontage;
  const auto& edges = city.graph().edges;
  if (edge_id < 0 || static_cast<std::size_t>(edge_id) >= edges.size()) return;
  const RoadEdge& edge = edges[static_cast<std::size_t>(edge_id)];
  if (edge.bridge) return;
  std::vector<BuildingApproach> approaches;
  std::map<std::pair<double, double>, RoutePoint> joins;
  for (const Entrance& bay : entrances) {
    if (bay.route.empty()) continue;
    const RoutePoint& entrance = bay.route[0];
    const RoutePoint& first = bay.key.find(":bay:") != std::string::npos && bay.route.size() > 1 ? bay.route[1] : entrance;
    const std::pair<double, double> key{entrance.x, entrance.z};
    if (joins.count(key)) continue;
    const PathAt q = locate(*edge.path, first.x, first.z);
    const PathPoint road = point_at(*edge.path, q.s, sign(q.d != 0 && !std::isnan(q.d) ? q.d : 1) * (edge.half - 0.1));
    const double dx = first.x - road.x, dz = first.z - road.z, length = dhypot(dx, dz);
    if (length < 0.1 || length > 120 || q.s < edge.half + 7 || q.s > edge.path->length - edge.half - 8) continue;
    const double back = height ? height->road_at(edge.id, q.s) : 0;
    const double front = first.has_y ? first.y : height ? height->height_at(first.x, first.z) : 0;
    if (std::fabs(front - back) / length > 0.15) continue;
    const double half_width = bay.key.size() >= 12 && bay.key.compare(bay.key.size() - 12, 12, ":home-garage") == 0 ? 1.8 : 3.2, yaw = datan2(dx, dz);
    approaches.push_back({road.x, road.z, dx / length, dz / length, length, half_width});
    const double n = std::ceil(length / 0.75);
    const auto level = [&](double t) { return js::max(back + (front - back) * t, height ? height->height_at(road.x + dx * t, road.z + dz * t) : 0) + 0.025; };
    const int from = static_cast<int>(plan.solids.size());
    for (double j = 0; j < n; j += 1) {
      const double t = (j + 0.5) / n, y0 = level(j / n), y1 = level((j + 1) / n), x = road.x + dx * t, z = road.z + dz * t;
      plan.surfaces.push_back({x, z, yaw, half_width, length / (2 * n), y0, y1});
      if (!options.resident_access_only) {
        SolidBox box;
        box.c = {x, js::max(y0, y1) - 0.012, z};
        box.h = {half_width, 0.015, length / (2 * n) + 0.01};
        box.yaw = yaw;
        box.mat = S::concreteLight.index;
        plan.solids.push_back(BuildingSolid{1, 0, box, false});
      }
    }
    if (static_cast<int>(plan.solids.size()) > from) plan.parts.push_back({"approach", from, static_cast<int>(plan.solids.size())});
    joins[key] = RoutePoint{road.x, road.z, back + 0.02, true};
  }
  if (approaches.empty()) return;
  plan.approaches = std::move(approaches);
  for (ParkingBay& bay : plan.parking) {
    if (bay.route.empty()) continue;
    const auto j = joins.find({bay.route[0].x, bay.route[0].z});
    if (j != joins.end()) bay.route.insert(bay.route.begin(), j->second);
  }
}

void with_site_access(BuildingPlan& plan, const City& city, const Lot& lot, const CityHeight* height, const PlanOptions& options) {
  if (plan.archetype == "none" || plan.footprint.empty()) return;
  const Frame f = frame_of(lot);
  const double c = dcos(f.yaw), s = dsin(f.yaw);
  const LotFront* front_of = main_front(lot);
  const int edge_id = front_of ? front_of->edge : lot.frontage;
  const auto& edges = city.graph().edges;
  const RoadEdge* edge = edge_id >= 0 && static_cast<std::size_t>(edge_id) < edges.size() ? &edges[static_cast<std::size_t>(edge_id)] : nullptr;
  const auto ground = [&](double x, double z) { return height ? height->height_at(x, z) : 0; };
  const int walk_from = static_cast<int>(plan.solids.size());
  if (edge && !edge->bridge && plan.door) {
    const Door door = *plan.door;
    const PathAt q = locate(*edge->path, door.x, door.z);
    const Sidewalk width = sidewalk_of(edge->cls);
    const double off = edge->half + width.kerb + width.slab - 0.45;
    const PathPoint end = point_at(*edge->path, q.s, sign(q.d != 0 && !std::isnan(q.d) ? q.d : 1) * off);
    const double dx = end.x - door.x, dz = end.z - door.z, length = dhypot(dx, dz);
    if (length > 0.3 && length < 60) {
      bool clear = true;
      for (const Obb& b : plan.footprint) {
        const double bc = dcos(b.yaw), bs = dsin(b.yaw);
        for (double t = 0.08; t < 1 && clear; t += 0.08) {
          const double x = door.x + dx * t - b.x, z = door.z + dz * t - b.z;
          if (std::fabs(x * bc - z * bs) < b.hw - 0.05 && std::fabs(x * bs + z * bc) < b.hd - 0.05) clear = false;
        }
        if (!clear) break;
      }
      if (clear) {
        plan.walks.push_back({plan.key + ":front-walk", 1.8, 3, {{door.x, door.z}, {end.x, end.z}}});
        const double n = std::ceil(length / 1.5), yaw = datan2(dx, dz);
        for (double i = 0; i < n; i += 1) {
          const double t = (i + 0.5) / n, x = door.x + dx * t, z = door.z + dz * t;
          if (!options.resident_access_only) {
            SolidBox box;
            box.c = {x, ground(x, z) + 0.018, z};
            box.h = {0.9, 0.018, length / (2 * n) + 0.01};
            box.yaw = yaw;
            box.mat = S::concreteLight.index;
            plan.solids.push_back(BuildingSolid{1, 0, box, false});
          }
        }
      }
    }
  }
  if (static_cast<int>(plan.solids.size()) > walk_from) plan.parts.push_back({"front-walk", walk_from, static_cast<int>(plan.solids.size())});
  if (options.resident_access_only) return;
  const Draws D(city.site().seed, "lot-planting|" + lot.key);
  const auto sq = [](double v) { return v * v; };
  const auto blocked = [&](double x, double z, double r) {
    for (const Obb& b : plan.footprint) {
      const double dx = x - b.x, dz = z - b.z, bc = dcos(b.yaw), bs = dsin(b.yaw);
      if (std::fabs(dx * bc - dz * bs) < b.hw + r && std::fabs(dx * bs + dz * bc) < b.hd + r) return true;
    }
    for (const BuildingWalk& w : plan.walks) {
      for (std::size_t i = 1; i < w.path.size(); i++) {
        const Point2& a = w.path[i - 1];
        const Point2& b = w.path[i];
        const double dx = b[0] - a[0], dz = b[1] - a[1], l = dx * dx + dz * dz;
        const double t = js::max(0, js::min(1, ((x - a[0]) * dx + (z - a[1]) * dz) / (l != 0 ? l : 1)));
        if (sq(x - a[0] - dx * t) + sq(z - a[1] - dz * t) < sq(w.width / 2 + r)) return true;
      }
    }
    for (const BuildingApproach& a : plan.approaches) {
      const double dx = x - a.x, dz = z - a.z, t = js::max(0, js::min(a.length, dx * a.fx + dz * a.fz));
      if (sq(dx - a.fx * t) + sq(dz - a.fz * t) < sq(a.half_width + r)) return true;
    }
    for (const ParkingBay& bay : plan.parking) {
      const double dx = x - bay.x, dz = z - bay.z, bc = dcos(bay.yaw), bs = dsin(bay.yaw);
      if (std::fabs(dx * bc - dz * bs) < bay.hw + r || dhypot(dx, dz) < 6 + r) {
        if (std::fabs(dx * bc - dz * bs) < bay.hw + r && std::fabs(dx * bs + dz * bc) < bay.hd + r) return true;
      }
      for (std::size_t i = 1; i < bay.route.size(); i++) {
        const RoutePoint& a = bay.route[i - 1];
        const RoutePoint& b = bay.route[i];
        const double vx = b.x - a.x, vz = b.z - a.z, l = vx * vx + vz * vz;
        const double t = js::max(0, js::min(1, ((x - a.x) * vx + (z - a.z) * vz) / (l != 0 ? l : 1)));
        if (sq(x - a.x - vx * t) + sq(z - a.z - vz * t) < sq(3.3 + r)) return true;
      }
    }
    for (const PropSpot& p : plan.props) {
      if (sq(p.x - x) + sq(p.z - z) < sq(p.r + r + 0.5)) return true;
    }
    for (const PlantSpot& p : plan.plants) {
      if (sq(p.x - x) + sq(p.z - z) < sq(2 + r)) return true;
    }
    return false;
  };
  const int beds_from = static_cast<int>(plan.solids.size());
  const auto street_box = [&](std::array<double, 3> at, std::array<double, 3> half, AnySlot slot) {
    SolidBox box;
    box.c = at;
    box.h = half;
    box.yaw = f.yaw;
    box.mat = slot.index;
    plan.solids.push_back(BuildingSolid{1, 1, box, false});
  };
  double n = 0;
  for (double side : {-1.0, 1.0}) {
    for (double z = -f.hd + 3; z < f.hd - 2; z += 6, n += 1) {
      const double u = side * (f.hw - 2), x = f.x + u * c + z * s, wz = f.z - u * s + z * c;
      const bool is_tree = D.u("tree", n) < 0.28;
      const double r = is_tree ? 1.6 : 0.6;
      if (f.hw < 4 || blocked(x, wz, r)) continue;
      const double scale = is_tree ? 0.72 : 0.8, bed = is_tree ? 1.1 : 0.7, y = ground(x, wz);
      street_box({x, y + 0.025, wz}, {bed, 0.025, bed}, S::grass);
      for (double way : {-1.0, 1.0}) {
        street_box({x + way * bed * c, y + 0.04, wz - way * bed * s}, {0.045, 0.04, bed + 0.045}, S::planter);
        street_box({x + way * bed * s, y + 0.04, wz + way * bed * c}, {bed, 0.04, 0.045}, S::planter);
      }
      plan.plants.push_back({is_tree ? PlantKind::street : PlantKind::bush, x, ground(x, wz), wz, scale, std::floor(D.u("plant", n) * 0x7fffffff)});
      if (is_tree) plan.props.push_back({std::nullopt, PropKind::tree, x, wz, 0.3 * scale, false});
    }
  }
  if (static_cast<int>(plan.solids.size()) > beds_from) plan.parts.push_back({"beds", beds_from, static_cast<int>(plan.solids.size())});
}

}  // namespace arch

namespace {

BuildingPlan whole_lot(const Planning& p, const Lot& lot) {
  BuildingPlan plan = plan_lot(p, lot);
  with_approaches(plan, *p.city, lot, p.height.get(), p.options);
  with_site_access(plan, *p.city, lot, p.height.get(), p.options);
  return plan;
}

BlockPlan block_of(const Planning& p, const Zoning& z, int block, int first_district, std::vector<BuildingPlan> plans) {
  const Catalogue& cat = *p.cat;
  const City& city = *p.city;
  const District& district = city.plan->districts[static_cast<std::size_t>(first_district)];
  BlockPlan out;
  out.key = cat.version + "|" + city.site().seed + "|block" + std::to_string(block);
  out.block = block;
  out.look = look_of(cat, district, block_variant(cat, city.site().seed, district, block));
  out.plans = std::move(plans);
  const auto c = z.commons.find(block);
  if (c != z.commons.end() && c->second.water) out.lake = lake_of(c->second, p.height ? lake_level(c->second, *p.height)[1] : 0.1);
  return out;
}

}  // namespace

BuildingPlan building_alone(const Planning& p, std::string_view lot_key) {
  const Lot* lot = zoning_of(p.cat, p.city)->lot(lot_key);
  if (!lot) throw std::runtime_error("no such lot: " + std::string(lot_key));
  return whole_lot(p, *lot);
}

std::optional<BlockPlan> block_alone(const Planning& p, int block) {
  const auto z = zoning_of(p.cat, p.city);
  std::vector<BuildingPlan> plans;
  int first = 0;
  for (const Lot& lot : p.city->lots) {
    if (lot.block != block) continue;
    if (plans.empty()) first = lot.district;
    plans.push_back(whole_lot(p, lot));
  }
  if (plans.empty()) return std::nullopt;
  return block_of(p, *z, block, first, std::move(plans));
}

struct PlanCitySteps::State {
  Planning p;
  std::vector<BlockPlan> out;
  std::optional<Steps> steps;

  static Steps run(State* s) {
    const Planning& p = s->p;
    std::vector<int> order, first;
    std::vector<std::vector<BuildingPlan>> by_block;
    std::unordered_map<int, std::size_t> at;
    double made = 0;
    const double lots = static_cast<double>(p.city->lots.size());
    for (const Lot& lot : p.city->lots) {
      auto it = at.find(lot.block);
      if (it == at.end()) {
        it = at.emplace(lot.block, order.size()).first;
        order.push_back(lot.block);
        first.push_back(lot.district);
        by_block.emplace_back();
      }
      by_block[it->second].push_back(whole_lot(p, lot));
      made += 1;
      if (std::fmod(made, 16) == 0) co_yield made / js::max(1, lots) * 0.9;
    }
    const auto zoning = zoning_of(p.cat, p.city);
    double grouped = 0;
    for (std::size_t i = 0; i < order.size(); ++i) {
      s->out.push_back(block_of(p, *zoning, order[i], first[i], std::move(by_block[i])));
      grouped += 1;
      if (std::fmod(grouped, 8) == 0) co_yield 0.9 + grouped / static_cast<double>(order.size()) * 0.1;
    }
  }
};

PlanCitySteps::PlanCitySteps(Planning p) : s_(std::make_unique<State>()) {
  s_->p = std::move(p);
  s_->steps.emplace(State::run(s_.get()));
}
PlanCitySteps::~PlanCitySteps() = default;
bool PlanCitySteps::step() { return s_->steps->next(); }
double PlanCitySteps::progress() const { return s_->steps->value(); }
std::vector<BlockPlan> PlanCitySteps::finish() {
  while (step()) {
  }
  return std::move(s_->out);
}

std::vector<BlockPlan> plan_city(const Planning& p) {
  PlanCitySteps steps(p);
  return steps.finish();
}

std::shared_ptr<const std::vector<BlockPlan>> plans_of(const Planning& p) {
  struct Held {
    Planning p;
    std::vector<BlockPlan> blocks;
  };
  using Key = std::tuple<const Catalogue*, const City*, const CityHeight*, bool, bool>;
  static std::mutex lock;
  static std::map<Key, std::weak_ptr<const std::vector<BlockPlan>>> table;
  const Key key{p.cat.get(), p.city.get(), p.height.get(), p.options.resident_access_only, p.options.activity_areas};
  std::lock_guard guard(lock);
  if (auto got = table[key].lock()) return got;
  auto held = std::make_shared<Held>(Held{p, plan_city(p)});
  std::shared_ptr<const std::vector<BlockPlan>> out(held, &held->blocks);
  table[key] = out;
  return out;
}

PlanWorld block_world(std::span<const BuildingPlan> plans, int lod, int layer) {
  PlanWorld w;
  for (const BuildingPlan& p : plans) {
    for (const BuildingSolid& s : p.solids) {
      if (s.lod < lod || s.layer != layer) continue;
      if (const SolidBox* b = s.box()) {
        w.boxes.push_back(*b);
        w.box_parts.push_back(p.part);
      }
      if (const SolidCapsule* c = s.capsule()) {
        w.capsules.push_back(*c);
        w.capsule_parts.push_back(p.part);
      }
    }
  }
  return w;
}
PlanWorld world_of(const BuildingPlan& plan, int lod, int layer) { return block_world(std::span<const BuildingPlan>(&plan, 1), lod, layer); }

}  // namespace keel
