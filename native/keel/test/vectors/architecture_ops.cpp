// The ops behind packages/architecture: vectors/tools/architecture-ops.ts, op for op. Plans come back through save and load before
// they're digested, and each block and a run of lots are built alone against the whole, so an answer that matches shows those too.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>

#include "keel/architecture.hpp"
#include "keel/architecture_catalogue.hpp"
#include "keel/city.hpp"
#include "keel/colour.hpp"
#include "keel/js_math.hpp"
#include "keel/json.hpp"
#include "keel/sha256.hpp"
#include "vectors/maths_draw.hpp"
#include "vectors/vectors.hpp"

namespace keel::vectors {

std::shared_ptr<const City> city_for_vectors(const std::string& token);

namespace {

using N = std::vector<double>;
using T = std::vector<std::string>;

template <class E>
std::string sha(const std::vector<E>& a) {
  return s(sha256_hex(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(a.data()), a.size() * sizeof(E))));
}
std::string sha_text(const std::string& t) { return s(sha256_hex(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(t.data()), t.size()))); }
Tokens digest(const N& n, const T& t) {
  std::string text;
  for (std::size_t i = 0; i < t.size(); ++i) text += (i ? "\n" : "") + t[i];
  return {u(static_cast<std::uint32_t>(n.size())), sha(n), sha_text(text)};
}
template <std::size_t M>
void put(N& n, const std::array<double, M>& a) {
  n.insert(n.end(), a.begin(), a.end());
}

std::shared_ptr<const Catalogue> g_cat;
std::shared_ptr<const StreetCatalogue> g_sc;

std::shared_ptr<const City> city_for(const std::string& t) {
  static std::map<std::string, std::shared_ptr<const City>> memo;
  auto& got = memo[t];
  if (!got) got = city_for_vectors(t);
  return got;
}
std::shared_ptr<const CityHeight> height_for(const std::string& t, const std::string& cell) {
  const double c = d(cell);
  if (c == 0) return nullptr;
  static std::map<std::string, std::shared_ptr<const CityHeight>> memo;
  auto& got = memo[t + "|" + cell];
  if (!got) got = height_of(city_for(t), c);
  return got;
}
Planning planning(const std::string& t, const std::string& cell, const std::string& flags) {
  const auto f = u(flags);
  return {g_cat, city_for(t), height_for(t, cell), {(f & 1) != 0, (f & 2) != 0}};
}

void solid_box(const SolidBox& b, N& n) {
  n.push_back(0);
  put(n, b.c);
  put(n, b.h);
  n.insert(n.end(), {b.yaw, static_cast<double>(b.mat), b.wedge ? 1.0 : 0.0, b.lo, b.has_grid ? 1.0 : 0.0, b.has_grid ? b.grid[0] : 0, b.has_grid ? b.grid[1] : 0, b.has_grid ? b.grid[2] : 0, b.has_grid ? b.grid[3] : 0});
}
void solid_capsule(const SolidCapsule& c, N& n) {
  n.push_back(1);
  put(n, c.a);
  put(n, c.b);
  n.push_back(c.r);
  n.push_back(c.mat);
}
void solids_out(const std::vector<BuildingSolid>& solids, N& n) {
  n.push_back(static_cast<double>(solids.size()));
  for (const BuildingSolid& q : solids) {
    n.push_back(q.lod);
    n.push_back(q.layer);
    if (const SolidBox* b = q.box()) solid_box(*b, n);
    else solid_capsule(*q.capsule(), n);
  }
}
void spots_out(const std::vector<LightSpot>& lights, const std::vector<PropSpot>& props, const std::vector<PlantSpot>& plants, const std::vector<AdSlotSpec>& ads, N& n, T& t) {
  n.push_back(static_cast<double>(lights.size()));
  for (const LightSpot& l : lights) n.insert(n.end(), {l.x, l.z, l.r});
  n.push_back(static_cast<double>(props.size()));
  for (const PropSpot& q : props) {
    t.emplace_back(name_of(q.kind));
    n.insert(n.end(), {q.x, q.z, q.r, q.breaks ? 1.0 : 0.0, q.sign ? 1.0 : 0.0});
    if (q.sign) {
      t.emplace_back(name_of(q.sign->kind));
      n.insert(n.end(), {q.sign->limit, q.sign->variant, static_cast<double>(q.sign->direction), q.sign->road ? 1.0 : 0.0, static_cast<double>(q.sign->road.value_or(0))});
    }
  }
  n.push_back(static_cast<double>(plants.size()));
  for (const PlantSpot& q : plants) {
    t.emplace_back(name_of(q.kind));
    n.insert(n.end(), {q.x, q.y, q.z, q.scale, q.seed});
  }
  n.push_back(static_cast<double>(ads.size()));
  for (const AdSlotSpec& a : ads) {
    t.push_back(a.id);
    t.emplace_back(a.kind == AdKind::billboard ? "billboard" : a.kind == AdKind::backlit ? "backlit" : "shelter");
    n.insert(n.end(), {a.size[0], a.size[1], a.pos[0], a.pos[1], a.pos[2], a.normal[0], a.normal[1]});
  }
}
std::string activity_name(Activity a) { return a == Activity::none ? "none" : a == Activity::fitness ? "fitness" : "play"; }
void path_out(const std::vector<Point2>& path, N& n) {
  for (const Point2& q : path) put(n, q);
}
void plan_out(const BuildingPlan& p, N& n, T& t) {
  t.push_back(p.key);
  t.push_back(p.archetype);
  t.emplace_back(name_of(p.condition));
  t.emplace_back(name_of(p.wall));
  n.insert(n.end(), {p.height, p.base ? 1.0 : 0.0, p.base.value_or(0), p.foot ? 1.0 : 0.0, p.foot.value_or(0)});
  solids_out(p.solids, n);
  n.push_back(static_cast<double>(p.walks.size()));
  for (const BuildingWalk& w : p.walks) {
    t.push_back(w.key);
    t.push_back(activity_name(w.activity));
    n.insert(n.end(), {w.width, w.clearance, static_cast<double>(w.path.size())});
    path_out(w.path, n);
    n.push_back(w.y ? 1 : 0);
    n.push_back(w.y.value_or(0));
  }
  n.push_back(static_cast<double>(p.activity_areas.size()));
  for (const BuildingActivityArea& a : p.activity_areas) {
    t.push_back(a.key);
    t.push_back(activity_name(a.kind));
    t.push_back(a.access.walk);
    n.insert(n.end(), {static_cast<double>(a.version), a.center[0], a.center[1], a.y, a.heading, a.radius, a.body_radius, static_cast<double>(a.access.path.size())});
    path_out(a.access.path, n);
  }
  n.push_back(static_cast<double>(p.approaches.size()));
  for (const BuildingApproach& a : p.approaches) n.insert(n.end(), {a.x, a.z, a.fx, a.fz, a.length, a.half_width});
  n.push_back(static_cast<double>(p.surfaces.size()));
  for (const GarageSurface& a : p.surfaces) n.insert(n.end(), {a.x, a.z, a.yaw, a.hw, a.hd, a.back, a.front});
  n.push_back(static_cast<double>(p.barriers.size()));
  for (const Barrier& a : p.barriers) n.insert(n.end(), {a.x, a.z, a.hw, a.hd, a.yaw, a.y_min, a.y_max});
  n.push_back(static_cast<double>(p.doors.size()));
  for (const DoorHole& a : p.doors) n.insert(n.end(), {a.x, a.z, a.hw, a.h});
  n.push_back(static_cast<double>(p.vehicles.size()));
  for (const ParkedVehicle& a : p.vehicles) {
    t.push_back(a.key);
    n.insert(n.end(), {a.x, a.y, a.z, a.yaw, a.hw, a.hd});
  }
  n.push_back(static_cast<double>(p.parking.size()));
  for (const ParkingBay& a : p.parking) {
    t.push_back(a.key);
    n.insert(n.end(), {a.x, a.y, a.z, a.yaw, a.hw, a.hd, a.occupied ? 1.0 : 0.0, static_cast<double>(a.route.size())});
    for (const RoutePoint& q : a.route) n.insert(n.end(), {q.x, q.z, q.has_y ? 1.0 : -1.0, q.has_y ? q.y : 0});
  }
  n.push_back(static_cast<double>(p.footprint.size()));
  for (const Obb& o : p.footprint) n.insert(n.end(), {o.x, o.z, o.hw, o.hd, o.yaw});
  n.insert(n.end(), {p.door ? 1.0 : 0.0, p.door ? p.door->x : 0, p.door ? p.door->z : 0, p.door ? p.door->ground : 0, p.door ? p.door->pave : 0});
  spots_out(p.lights, p.props, p.plants, p.ads, n, t);
  n.push_back(static_cast<double>(p.water.size()));
  for (const WaterSpec& w : p.water) n.insert(n.end(), {w.obb.x, w.obb.z, w.obb.hw, w.obb.hd, w.obb.yaw, w.y});
  n.push_back(static_cast<double>(p.anchors.size()));
  for (const AnchorSpot& a : p.anchors) n.insert(n.end(), {a.x, a.y, a.z});
}
void look_out(const DistrictLook& l, N& n, T& t) {
  t.push_back(l.key);
  t.emplace_back(name_of(l.kind));
  n.push_back(static_cast<double>(l.hues.size()));
  n.insert(n.end(), l.hues.begin(), l.hues.end());
  n.insert(n.end(), {l.share, l.warm, l.dirt, l.wealth});
}
Tokens blocks_out(std::span<const BlockPlan> blocks) {
  N n;
  T t;
  for (const BlockPlan& b : blocks) {
    t.push_back(b.key);
    n.push_back(b.block);
    look_out(b.look, n, t);
    n.insert(n.end(), {b.lake ? 1.0 : 0.0, b.lake ? b.lake->obb.x : 0, b.lake ? b.lake->obb.z : 0, b.lake ? b.lake->obb.hw : 0, b.lake ? b.lake->obb.hd : 0, b.lake ? b.lake->obb.yaw : 0, b.lake ? b.lake->y : 0, static_cast<double>(b.plans.size())});
    for (const BuildingPlan& p : b.plans) plan_out(p, n, t);
  }
  Tokens out{u(static_cast<std::uint32_t>(blocks.size()))};
  for (auto& x : digest(n, t)) out.push_back(std::move(x));
  return out;
}
std::vector<std::uint8_t> plain(const BuildingPlan& p) { return save_plans(std::span<const BlockPlan>(std::vector<BlockPlan>{BlockPlan{"", 0, {}, {p}, std::nullopt}})); }
std::vector<std::uint8_t> plain(const BlockPlan& b) { return save_plans(std::span<const BlockPlan>(&b, 1)); }

Tokens streets_out(const StreetPlan& p) {
  N n;
  T t;
  n.push_back(static_cast<double>(p.chunks.size()));
  for (const StreetChunk& c : p.chunks) {
    t.push_back(c.key);
    n.push_back(c.district);
    solids_out(c.solids, n);
  }
  spots_out(p.lights, p.props, p.plants, p.ads, n, t);
  n.push_back(static_cast<double>(p.parts.size()));
  for (const auto& q : p.parts) {
    n.insert(n.end(), {q ? 1.0 : 0.0, q ? static_cast<double>(q->from) : 0, q ? static_cast<double>(q->to) : 0});
    t.push_back(q ? q->chunk : "-");
  }
  n.push_back(static_cast<double>(p.barriers.size()));
  for (const StreetBarrier& b : p.barriers) {
    t.push_back(b.guard ? std::string(name_of(b.guard->material)) : "-");
    n.insert(n.end(), {b.x, b.z, b.hw, b.hd, b.yaw, b.y_min, b.y_max, b.guard ? b.guard->strength : 0, b.guard ? b.guard->height : 0, b.guard ? b.guard->mass : 0, b.guard ? b.guard->y : 0, b.guard && b.guard->breaks ? 1.0 : 0.0});
  }
  n.push_back(static_cast<double>(p.signs.size()));
  for (const StreetSign& q : p.signs) {
    t.push_back(q.id);
    t.push_back(q.text);
    n.insert(n.end(), {q.size[0], q.size[1], q.pos[0], q.pos[1], q.pos[2], q.normal[0], q.normal[1]});
  }
  Tokens out{u(static_cast<std::uint32_t>(p.chunks.size())), u(static_cast<std::uint32_t>(p.props.size())), u(static_cast<std::uint32_t>(p.plants.size()))};
  for (auto& x : digest(n, t)) out.push_back(std::move(x));
  return out;
}
void role_out(const FacadeLook& r, N& n, T& t) {
  t.push_back(r.finish);
  t.push_back(r.pattern.kind);
  n.insert(n.end(), {r.hue, r.chroma, r.light, r.span, r.pattern.freq, r.pattern.angle, r.pattern.width, r.pattern.shift});
}
void paint_out(const FacadeLayer& p, N& n, T& t) {
  for (float f : p.bloom) n.push_back(f);
  for (const auto& q : p.paint) {
    n.push_back(q ? 1 : 0);
    if (!q) continue;
    role_out(q->look, n, t);
    n.insert(n.end(), {q->ink ? 1.0 : 0.0, q->dither, q->mirror ? 1.0 : 0.0, q->mirror.value_or(0), q->detail ? 1.0 : 0.0});
    if (q->ink) role_out(*q->ink, n, t);
    t.push_back(q->screen);
    if (q->detail) {
      t.push_back(q->detail->material);
      n.insert(n.end(), {q->detail->grime.value_or(-1), q->detail->foot.value_or(-1), q->detail->scale.value_or(-1), q->detail->edge ? (*q->detail->edge ? 1.0 : 0.0) : -1.0});
    }
  }
}
StreetGrid grid_of(const std::string& token) {
  const json::Value o = json::parse(s_of(token));
  StreetGrid g;
  if (const auto* v = o.find("driveways")) {
    for (const auto& x : v->as_array()) {
      Driveway w{x["x"].as_number(), x["z"].as_number(), x["fx"].as_number(), x["fz"].as_number()};
      if (const auto* l = x.find("length")) w.length = l->as_number();
      if (const auto* l = x.find("halfWidth")) w.half_width = l->as_number();
      g.driveways.push_back(w);
    }
  }
  if (const auto* v = o.find("substations")) {
    for (const auto& x : v->as_array()) g.substations.push_back({x["x"].as_number(), x["z"].as_number()});
  }
  if (const auto* v = o.find("feeds")) {
    for (const auto& x : v->as_array()) g.feeds.push_back({x["x"].as_number(), x["z"].as_number()});
  }
  return g;
}
/** A plan's pieces lie in order inside its solids, and a block's meshes carry each building's id. */
void check_named(const std::vector<BlockPlan>& blocks) {
  for (const BlockPlan& b : blocks) {
    for (const BuildingPlan& p : b.plans) {
      int at = 0;
      for (const BuildingPart& q : p.parts) {
        if (q.from < at || q.to < q.from || q.to > static_cast<int>(p.solids.size())) throw std::runtime_error("a piece isn't in its plan's solids: " + p.key + " " + q.name);
        at = q.to;
      }
      if (p.part < kPartBuilding) throw std::runtime_error("a building without an id: " + p.key);
    }
    const PlanWorld w = block_world(b.plans);
    std::size_t at = 0;
    for (const BuildingPlan& p : b.plans) {
      const PlanWorld own = world_of(p);
      for (std::size_t i = 0; i < own.boxes.size(); ++i, ++at) {
        if (w.box_parts[at] != p.part) throw std::runtime_error("a block's box lost its building: " + p.key);
      }
    }
  }
}

}  // namespace

void add_architecture_ops(Table& t) {
  t["architecture.catalogues"] = [](const Tokens& in) {
    g_cat = catalogue_from_json(s_of(in.at(0)));
    g_sc = street_catalogue_from_json(s_of(in.at(1)));
    if (g_cat != catalogue_from_json(s_of(in.at(0))) || g_sc != street_catalogue_from_json(s_of(in.at(1)))) throw std::runtime_error("a catalogue asked for twice isn't one copy");
    return Tokens{s(g_cat->version), u(static_cast<std::uint32_t>(g_cat->archetypes.size())), s(g_sc->version)};
  };
  t["architecture.city"] = [](const Tokens& in) {
    const Planning p = planning(in.at(0), in.at(1), in.at(2));
    PlanCitySteps steps(p);
    N progress;
    while (steps.step()) progress.push_back(steps.progress());
    const std::vector<BlockPlan> made = steps.finish();
    const auto held = plans_of(p);
    if (held != plans_of(p)) throw std::runtime_error("a city's plans asked for twice aren't one copy");
    if (save_plans(made) != save_plans(*held)) throw std::runtime_error("steps and whole differ");
    const std::vector<BlockPlan> blocks = load_plans(save_plans(made));
    if (save_plans(blocks) != save_plans(made)) throw std::runtime_error("saved plans didn't come back");
    check_named(blocks);
    // Every block alone, in reverse, and a spread of lots alone.
    for (auto b = blocks.rbegin(); b != blocks.rend(); ++b) {
      const auto alone = block_alone(p, b->block);
      if (!alone || plain(*alone) != plain(*b)) throw std::runtime_error("a block alone isn't the same bits: " + b->key);
    }
    for (std::size_t i = blocks.size(); i-- > 0;) {
      if (i % 7 != 0) continue;
      for (const BuildingPlan& q : blocks[i].plans) {
        if (plain(building_alone(p, q.key)) != plain(q)) throw std::runtime_error("a lot alone isn't the same bits: " + q.key);
      }
    }
    Tokens out{u(static_cast<std::uint32_t>(progress.size())), sha(progress)};
    for (auto& x : blocks_out(blocks)) out.push_back(std::move(x));
    return out;
  };
  t["architecture.lot"] = [](const Tokens& in) {
    N n;
    T text;
    plan_out(building_alone(planning(in.at(0), in.at(1), in.at(2)), s_of(in.at(3))), n, text);
    return digest(n, text);
  };
  t["architecture.block"] = [](const Tokens& in) {
    const auto b = block_alone(planning(in.at(0), in.at(1), in.at(2)), static_cast<int>(u(in.at(3))));
    if (!b) throw std::runtime_error("no such block");
    N n;
    for (int lod : {0, 1, 2}) {
      for (int layer : {0, 1}) {
        const PlanWorld w = block_world(b->plans, lod, layer);
        n.push_back(static_cast<double>(w.boxes.size()));
        n.push_back(static_cast<double>(w.capsules.size()));
        n.push_back(static_cast<double>(w.boxes.size()));
        for (const SolidBox& q : w.boxes) {
          n.push_back(0);
          n.push_back(0);
          solid_box(q, n);
        }
        n.push_back(static_cast<double>(w.capsules.size()));
        for (const SolidCapsule& q : w.capsules) {
          n.push_back(0);
          n.push_back(0);
          solid_capsule(q, n);
        }
      }
    }
    Tokens out{u(static_cast<std::uint32_t>(n.size())), sha(n)};
    for (auto& x : blocks_out(std::span<const BlockPlan>(&*b, 1))) out.push_back(std::move(x));
    return out;
  };
  t["architecture.streets"] = [](const Tokens& in) {
    const StreetGrid grid = grid_of(in.at(2));
    const StreetPlanning p{g_sc, city_for(in.at(0)), height_for(in.at(0), in.at(1)), grid};
    PlanStreetsSteps steps(p);
    N progress;
    while (steps.step()) progress.push_back(steps.progress());
    const StreetPlan made = steps.finish();
    const StreetPlan back = load_streets(save_streets(made));
    if (save_streets(back) != save_streets(made)) throw std::runtime_error("saved streets didn't come back");
    if (grid.driveways.empty() && grid.substations.empty() && grid.feeds.empty()) {
      if (streets_of(p) != streets_of(p)) throw std::runtime_error("a city's streets asked for twice aren't one copy");
      if (save_streets(*streets_of(p)) != save_streets(made)) throw std::runtime_error("steps and whole differ");
    }
    for (const StreetChunk& c : back.chunks) {
      const std::string cell = c.key.substr(c.key.rfind("|street") + 7);
      if (street_chunk(back, cell) != &c) throw std::runtime_error("a chunk isn't found by its cell");
    }
    for (std::size_t i = 0; i < back.parts.size(); ++i) {
      if (const auto& q = back.parts[i]) {
        const StreetChunk* c = street_chunk(back, q->chunk);
        if (!c || q->to < q->from || q->to > static_cast<int>(c->solids.size())) throw std::runtime_error("a prop's solids aren't in its chunk");
      }
    }
    Tokens out{u(static_cast<std::uint32_t>(progress.size())), sha(progress)};
    for (auto& x : streets_out(back)) out.push_back(std::move(x));
    return out;
  };
  t["architecture.parts"] = [](const Tokens& in) {
    const Planning p = planning(in.at(0), in.at(1), u(0));
    const auto blocks = plans_of(p);
    const auto streets = streets_of({g_sc, p.city, p.height, {}});
    std::string text;
    std::uint32_t rows = 0;
    for (const CityPart& q : architecture_parts(*blocks, streets.get())) {
      if (q.tag == "piece") continue;  // (The TS has no names for a building's pieces: check_named holds them.)
      text += (rows ? "\n" : "") + q.path + "|" + q.kind + "|" + q.tag + "|" + q.on;
      ++rows;
    }
    return Tokens{u(rows), sha_text(text)};
  };
  t["architecture.paint"] = [](const Tokens& in) {
    const auto c = city_for(in.at(0));
    N n;
    T text;
    for (const District& district : c->plan->districts) {
      for (int block : {0, 1, 7}) {
        const double variant = block_variant(*g_cat, c->site().seed, district, block);
        const DistrictLook look = look_of(*g_cat, district, variant);
        n.push_back(variant);
        look_out(look, n, text);
        for (bool night : {true, false}) {
          paint_out(district_paint(*g_cat, look, night), n, text);
          paint_out(street_paint(*g_sc, look, night), n, text);
        }
      }
    }
    return digest(n, text);
  };
  t["architecture.signs"] = [](const Tokens& in) {
    const auto points = u(in.at(0));
    Draw r = drawer(points);
    N n;
    for (std::uint32_t i = 0; i < points; ++i) {
      const double a = r(), b = r(), c = r();
      const auto kind = static_cast<TrafficSignKind>(i % 11);
      solids_out(traffic_sign_solids(kind, 30 + std::floor(a * 9) * 10, a * 100, b * 4, c * 100, c * 6, {std::floor(b * 30) - 3, a < .5 ? 1 : -1}), n);
    }
    solids_out(traffic_sign_solids(TrafficSignKind::speed), n);
    return Tokens{u(static_cast<std::uint32_t>(n.size())), sha(n)};
  };
  t["architecture.protection"] = [](const Tokens& in) {
    const auto points = u(in.at(0));
    Draw r = drawer(points);
    N n;
    T text;
    for (std::uint32_t i = 0; i < points; ++i) {
      const double drop = r() * 12, curve = r() * .2;
      const auto g = road_protection(drop, curve, i % 2 == 0);
      text.push_back(g ? std::string(name_of(g->material)) : "-");
      n.insert(n.end(), {g ? g->height : 0, g ? g->strength : 0, g ? g->mass : 0, g && g->breaks ? 1.0 : 0.0});
    }
    return digest(n, text);
  };
  t["architecture.guards"] = [](const Tokens& in) {
    const auto L = u(in.at(0));
    const bool major = u(in.at(1)) == 1;
    std::vector<double> x, z, y, half;
    for (std::uint32_t i = 0; i < L; ++i) {
      const double k = i, a = k * 4;
      x.push_back(a + std::fmod(20 * std::floor(a / 40), 7));
      z.push_back((a * a) / 400 - a / 3);
      y.push_back(6 + k / 9);
      half.push_back(5 + std::fmod(k, 3));
    }
    const auto guards = road_guards(x, z, y, half, [](double a, double b) { return (a + b > 30 ? -2 : 8) + a * .01; }, major, [](double a, double, double) { return a < 900; });
    N n;
    T text;
    for (const RoadGuard& g : guards) {
      text.emplace_back(name_of(g.material));
      n.insert(n.end(), {g.height, g.strength, g.mass, g.breaks ? 1.0 : 0.0, g.x, g.z, g.y, g.yaw, g.hw, g.hd});
    }
    return digest(n, text);
  };
}

}  // namespace keel::vectors
