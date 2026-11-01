// The ops behind packages/city: vectors/tools/city-ops.ts, op for op. A city comes back through save and load before it's digested,
// and a block's lots are cut alone, in reverse, so an answer that matches shows those too.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "keel/city.hpp"
#include "keel/json.hpp"
#include "keel/sha256.hpp"
#include "vectors/maths_draw.hpp"
#include "vectors/vectors.hpp"

namespace keel::vectors {
namespace {

using json::Value;

template <class T>
std::string sha(const std::vector<T>& a) {
  return s(sha256_hex(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(a.data()), a.size() * sizeof(T))));
}
std::string sha_text(const std::string& t) { return s(sha256_hex(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(t.data()), t.size()))); }
double cls_n(RoadClass c) { return static_cast<double>(c); }

struct Spec {
  std::string seed;
  double size = 1500;
  std::optional<CellRef> cell;
  std::vector<LandmarkWant> wants;
  CityOptions options;
};
EdgeTrait trait_named(const std::string& n) {
  for (int i = 0; i < 5; ++i) {
    if (name_of(static_cast<EdgeTrait>(i)) == n) return static_cast<EdgeTrait>(i);
  }
  throw std::runtime_error("no trait " + n);
}
DistrictKind district_named(const std::string& n) {
  for (int i = 0; i < 7; ++i) {
    if (name_of(static_cast<DistrictKind>(i)) == n) return static_cast<DistrictKind>(i);
  }
  throw std::runtime_error("no district " + n);
}
Spec spec_of(const std::string& token) {
  const Value o = json::parse(s_of(token));
  Spec out;
  out.seed = o["seed"].as_string();
  if (const Value* v = o.find("size")) out.size = v->as_number();
  if (const Value* v = o.find("cell")) out.cell = CellRef{(*v)["world"].as_string(), (*v)["x"].as_number(), (*v)["z"].as_number()};
  if (const Value* v = o.find("wants")) {
    for (const Value& w : v->as_array()) {
      LandmarkWant x;
      x.kind = w["kind"].as_string();
      x.name = w["name"].as_string();
      x.half_l = w["halfL"].as_number();
      x.half_d = w["halfD"].as_number();
      if (const Value* r = w.find("road")) x.road = *road_class_named(r->as_string());
      if (const Value* ds = w.find("districts")) {
        std::vector<DistrictKind> list;
        for (const Value& k : ds->as_array()) list.push_back(district_named(k.as_string()));
        x.districts = std::move(list);
      }
      out.wants.push_back(std::move(x));
    }
  }
  if (const Value* v = o.find("bridges")) out.options.bridges = static_cast<int>(v->as_number());
  if (const Value* v = o.find("edges")) {
    std::vector<SiteEdge> list;
    for (const Value& e : v->as_array()) list.push_back({trait_named(e["trait"].as_string()), e["bearing"].as_number()});
    out.options.edges = std::move(list);
  }
  if (const Value* v = o.find("links")) {
    std::vector<CityLink> list;
    for (const Value& e : v->as_array()) list.push_back({e["bearing"].as_number(), e["bridge"].as_bool()});
    out.options.links = std::move(list);
  }
  return out;
}
CityPlan plan_of(const Spec& o) { return plan_city(o.seed, o.size, o.cell, o.wants, o.options); }
std::shared_ptr<const City> city_of(const std::string& token) {
  const Spec o = spec_of(token);
  auto made = shared_city(o.seed, o.size, o.cell, o.wants, o.options);
  if (made != shared_city(o.seed, o.size, o.cell, o.wants, o.options)) throw std::runtime_error("a city asked for twice isn't one copy");
  return std::make_shared<const City>(load_city(save_city(*made)));
}

void lot_numbers(const Lot& l, std::vector<double>& out) {
  for (const double n : {l.obb.x, l.obb.z, l.obb.hw, l.obb.hd, l.obb.yaw, l.height[0], l.height[1], static_cast<double>(l.use), static_cast<double>(l.frontage), static_cast<double>(l.block), static_cast<double>(l.district),
                         static_cast<double>(l.fronts.size())}) {
    out.push_back(n);
  }
  for (const LotFront& f : l.fronts) {
    out.push_back(f.edge);
    out.push_back(f.face);
    out.push_back(cls_n(f.cls));
  }
}
Tokens lots_out(std::span<const Lot> lots) {
  std::vector<double> out;
  std::string text;
  for (const Lot& l : lots) {
    lot_numbers(l, out);
    text += l.key + "|" + l.left.value_or("-") + "|" + l.right.value_or("-") + ";";
  }
  return {u(lots.size()), sha(out), sha_text(text)};
}
Tokens city_out(const City& c) {
  const RoadGraph& g = c.graph();
  const CityPlan& p = *c.plan;
  std::vector<double> nodes, edges, lattice, blocks, districts, marks, portals;
  std::string mark_text;
  for (const RoadNode& n : g.nodes) {
    nodes.push_back(n.id);
    nodes.push_back(n.x);
    nodes.push_back(n.z);
  }
  for (const RoadEdge& e : g.edges) {
    for (const double n : {static_cast<double>(e.a), static_cast<double>(e.b), cls_n(e.cls), e.half, static_cast<double>(e.lanes), e.one_way ? 1.0 : 0.0, e.bridge ? 1.0 : 0.0, static_cast<double>(e.path->length)}) edges.push_back(n);
    for (const std::vector<double>* a : {&e.path->x, &e.path->z, &e.path->yaw, &e.path->curve}) edges.insert(edges.end(), a->begin(), a->end());
  }
  for (const LatticeNode& l : p.net->lattice) {
    lattice.push_back(l.i);
    lattice.push_back(l.j);
    lattice.push_back(l.node);
  }
  for (const Block& b : p.blocks) {
    for (const double n : {static_cast<double>(b.id), static_cast<double>(b.cell[0]), static_cast<double>(b.cell[1]), static_cast<double>(b.corners.size())}) blocks.push_back(n);
    for (const auto& q : b.corners) {
      blocks.push_back(q[0]);
      blocks.push_back(q[1]);
    }
  }
  for (const District& t : p.districts) {
    for (const double n : {static_cast<double>(t.id), static_cast<double>(t.kind), t.density, t.wealth, t.decay, static_cast<double>(t.hues.size())}) districts.push_back(n);
    districts.insert(districts.end(), t.hues.begin(), t.hues.end());
    districts.push_back(static_cast<double>(t.blocks.size()));
    districts.insert(districts.end(), t.blocks.begin(), t.blocks.end());
  }
  for (const Landmark& m : p.landmarks) {
    mark_text += m.kind + "|" + m.name + ";";
    for (const double n : {m.obb.x, m.obb.z, m.obb.hw, m.obb.hd, m.obb.yaw, static_cast<double>(m.block), static_cast<double>(m.gate.edge), m.gate.x, m.gate.z, m.gate.yaw}) marks.push_back(n);
  }
  portals.assign(p.net->portals.begin(), p.net->portals.end());
  Tokens out{u(g.nodes.size()), u(g.edges.size()), sha(nodes), sha(edges), sha(lattice), sha(blocks), sha(districts), sha(marks), sha_text(mark_text), sha(portals)};
  for (std::string& t : lots_out(c.lots)) out.push_back(std::move(t));
  return out;
}

}  // namespace

void add_city_ops(Table& t) {
  t["city.site"] = [](const Tokens& in) {
    const std::string world = s_of(in.at(2));
    std::optional<CellRef> cell;
    if (!world.empty()) cell = CellRef{world, d(in.at(3)), d(in.at(4))};
    const CitySite site = city_site(s_of(in.at(0)), d(in.at(1)), cell);
    Draw r = drawer(static_cast<std::uint32_t>(u(in.at(5))));
    std::vector<double> nums{site.size, site.core, site.yaw, site.spacing}, gates, near;
    std::string traits, sides, biomes;
    for (const SiteEdge& e : site.edges) {
      traits += std::string(name_of(e.trait)) + ";";
      nums.push_back(e.bearing);
    }
    if (cell) {
      constexpr std::string_view names[] = {"west", "east", "south", "north"};
      for (const Gate& g : gates_of(*cell, site.size)) {
        gates.push_back(g.x);
        gates.push_back(g.z);
        sides += std::string(names[static_cast<int>(g.side)]) + ";";
      }
    }
    for (unsigned long long i = 0; i < u(in.at(5)); ++i) {
      const auto v = take<2>(r);
      const Ground g = ground_at(site, (v[0] - 0.5) * site.size * 2, (v[1] - 0.5) * site.size * 2);
      near.push_back(g.height);
      biomes += (i ? ";" : "") + std::string(name_of(g.biome));
    }
    const Climate c = climate_of(site);
    const ClimateAltitude a = climate_altitude(c);
    return Tokens{sha(nums), s(traits), sha(gates), s(sides), s(name_of(c)), d(a.conifers_above), d(a.treeline), sha(near), sha_text(biomes), d(city_reach(site)), d(portal_radius(site, 1.25))};
  };
  t["city.whole"] = [](const Tokens& in) { return city_out(*city_of(in.at(0))); };
  t["city.streets"] = [](const Tokens& in) {
    const Spec o = spec_of(in.at(0));
    const Network net = lay_roads(city_site(o.seed, o.size, o.cell, o.options), o.options);
    std::vector<double> cells;
    for (const LatticeCell& c : net.streets) {
      cells.push_back(c.i);
      cells.push_back(c.j);
      cells.push_back(c.street ? (c.street->along == 'i' ? 1 : 2) : 0);
      cells.push_back(c.street ? c.street->from : -1);
      cells.push_back(c.street ? c.street->to : -1);
    }
    return Tokens{sha(cells)};
  };
  t["city.blocks"] = [](const Tokens& in) {
    const CityPlan plan = plan_of(spec_of(in.at(0)));
    std::vector<int> ids;
    const std::string text = s_of(in.at(1));
    for (std::size_t at = 0; at < text.size();) {
      const std::size_t end = std::min(text.find(',', at), text.size());
      ids.push_back(std::stoi(text.substr(at, end - at)));
      at = end + 1;
    }
    std::vector<Tokens> made(ids.size());
    for (std::size_t i = ids.size(); i-- > 0;) made[i] = lots_out(lots_of_block(plan, ids[i]));
    Tokens out;
    for (const Tokens& m : made) out.insert(out.end(), m.begin(), m.end());
    return out;
  };
  t["city.lot"] = [](const Tokens& in) {
    const auto lot = lot_alone(plan_of(spec_of(in.at(0))), s_of(in.at(1)));
    std::vector<Lot> one;
    if (lot) one.push_back(*lot);
    return lots_out(one);
  };
  t["city.junctions"] = [](const Tokens& in) {
    const auto c = city_of(in.at(0));
    const Streets st(*c->plan->net);
    const RoadGraph& g = c->graph();
    std::vector<double> j, cross, at;
    const auto arm = [](const JunctionArm* a, std::vector<double>& out) {
      if (!a) {
        out.push_back(-1);
        return;
      }
      for (const double n : {static_cast<double>(a->edge), a->at_start ? 1.0 : 0.0, cls_n(a->cls), a->half, a->dx, a->dz, static_cast<double>(a->group), a->box, a->crossing ? (*a->crossing)[0] : -1, a->crossing ? (*a->crossing)[1] : -1, a->stop.value_or(-1), a->sight}) out.push_back(n);
    };
    for (const Junction& q : st.junctions()) {
      for (const double n : {static_cast<double>(q.node), q.x, q.z, q.reach, static_cast<double>(q.arms.size()), static_cast<double>(q.corners.size())}) j.push_back(n);
      for (const JunctionArm& a : q.arms) arm(&a, j);
      for (const JunctionCorner& k : q.corners) {
        j.push_back(k.a);
        j.push_back(k.b);
        j.push_back(k.r);
      }
    }
    for (const Crossing& q : st.crossings()) {
      for (const double n : {static_cast<double>(q.edge), static_cast<double>(q.node), q.at_start ? 1.0 : 0.0, q.from, q.to}) cross.push_back(n);
    }
    const auto points = static_cast<std::uint32_t>(u(in.at(1)));
    Draw r = drawer(points);
    for (std::uint32_t i = 0; i < points; ++i) {
      const double a = r(), b = r(), x = g.bounds[0] + (g.bounds[2] - g.bounds[0]) * a, z = g.bounds[1] + (g.bounds[3] - g.bounds[1]) * b;
      const auto q = st.at(x, z);
      if (!q) {
        at.push_back(-1);
        at.push_back(st.kerb_at(x, z, std::nullopt));
        continue;
      }
      for (const double n : {static_cast<double>(q->road.edge), q->road.d, q->road.s, q->road.half, q->road.curve, cls_n(q->cls), q->kerb, q->kerb_w, q->slab_w, q->box ? 1.0 : 0.0, q->crossing ? 1.0 : 0.0, q->near_crossing ? 1.0 : 0.0, q->stop ? 1.0 : 0.0, q->sight ? 1.0 : 0.0, static_cast<double>(q->node), q->to_junction}) at.push_back(n);
      arm(q->arm ? &*q->arm : nullptr, at);
    }
    return Tokens{u(st.junctions().size()), sha(j), sha(cross), sha(at)};
  };
  t["city.height"] = [](const Tokens& in) {
    const auto c = city_of(in.at(0));
    const double cell = d(in.at(1));
    // A piece at a time, then through save and load: what's digested is what came back.
    CityHeightSteps steps(c, cell);
    int stretches = 0;
    while (steps.step()) ++stretches;
    const auto drained = steps.finish();
    if (stretches < 4 || steps.progress() != 1) throw std::runtime_error("the ground took no steps");
    if (height_of(c, cell) != height_of(c, cell)) throw std::runtime_error("a city's ground asked for twice isn't one copy");
    const CityHeight h = load_height(save_height(*drained), *c);
    if (save_height(h) != save_height(*height_of(c, cell))) throw std::runtime_error("steps and whole differ");
    const RoadGraph& g = c->graph();
    const auto points = static_cast<std::uint32_t>(u(in.at(2)));
    Draw r = drawer(points);
    std::vector<double> got, prof, pads;
    for (std::uint32_t i = 0; i < points; ++i) {
      const double a = r(), b = r(), e = r(), x = g.bounds[0] + (g.bounds[2] - g.bounds[0]) * a, z = g.bounds[1] + (g.bounds[3] - g.bounds[1]) * b;
      const int edge = static_cast<int>(std::floor(e * static_cast<double>(g.edges.size())));
      const auto under = h.under(x, z, 6 + e * 10, 4 + a * 8, b * 6);
      for (const double n : {h.height_at(x, z), h.natural(x, z), h.pavement_at(x, z), h.pavement_at(x, z, edge), h.road_at(edge, e * (g.edges[static_cast<std::size_t>(edge)].path->length - 1)), under[0], under[1]}) got.push_back(n);
    }
    for (std::size_t i = 0; i < g.edges.size(); ++i) {
      const double L = g.edges[i].path->length - 1;
      const int id = static_cast<int>(i);
      prof.push_back(h.road_at(id, 0));
      prof.push_back(h.road_at(id, L / 3));
      prof.push_back(h.road_at(id, L));
    }
    for (const Lot& l : c->lots) pads.push_back(h.pad(l));
    return Tokens{d(h.grid.x0), d(h.grid.z0), u(static_cast<std::size_t>(h.grid.w)), u(static_cast<std::size_t>(h.grid.h)), sha(h.grid.data), d(h.min), d(h.max), d(h.slope), sha(got), sha(prof), sha(pads)};
  };
  t["city.weather"] = [](const Tokens& in) {
    const auto c = city_of(in.at(0));
    const Weather w(c->site());
    const auto points = static_cast<std::uint32_t>(u(in.at(1)));
    Draw r = drawer(points);
    const auto& b = c->graph().bounds;
    const double span = d(in.at(2)) * 518400;
    std::vector<double> nums;
    std::string words;
    for (std::uint32_t i = 0; i < points; ++i) {
      const double a = r(), f = r(), e = r(), t2 = r(), minute = std::floor((t2 - 0.25) * span), x = b[0] + (b[2] - b[0]) * a, z = b[1] + (b[3] - b[1]) * f, alt = e * 900 - 20;
      const Calendar cal = calendar_at(minute);
      const Sky k = w.sky(minute);
      const AirNow n = w.now(x, z, alt, minute);
      const Here h = w.at(x, z, alt, minute);
      for (const double v : {cal.minute, cal.year, cal.day_of_year, cal.minute_of_day, static_cast<double>(cal.season), cal.year_phase, cal.season_phase, cal.sun, k.cover, k.rate, k.wind_dir, k.wind, k.gust, k.lightning, k.fog, k.temp, n.temp, n.rate, h.air.temp, h.air.rate, h.water, h.ice ? 1.0 : 0.0, h.snow}) nums.push_back(v);
      words += std::string(name_of(cal.season)) + "|" + std::string(name_of(k.kind)) + "|" + std::string(name_of(n.precip)) + "|" + std::string(name_of(n.intensity)) + "|" + std::string(name_of(h.air.precip)) + "|" + std::string(name_of(h.air.intensity)) + "|" + std::string(name_of(w.surface_at(x, z, alt, minute))) + "|" + std::string(name_of(road_surface_of(h))) + ";";
    }
    return Tokens{s(name_of(w.climate())), sha(nums), sha_text(words)};
  };
  t["city.plows"] = [](const Tokens& in) {
    const auto c = city_of(in.at(0));
    const auto fleet = plows_for(c);
    if (fleet != plows_for(c)) throw std::runtime_error("a city's plows asked for twice aren't one fleet");
    const Plows& p = *fleet;
    const RoadGraph& g = c->graph();
    const auto points = static_cast<std::uint32_t>(u(in.at(3)));
    Draw r = drawer(points);
    std::vector<double> legs, where, got;
    std::string words;
    double shift = -1;
    for (double k = d(in.at(1)); k < d(in.at(2)) && shift < 0; k += 1) {
      if (!p.legs(k).empty()) shift = k;
    }
    if (shift >= 0) {
      for (const PlowLeg& l : p.legs(shift)) {
        for (const double v : {static_cast<double>(l.plow), static_cast<double>(l.edge), l.fwd ? 1.0 : 0.0, l.t0, l.t1}) legs.push_back(v);
      }
      const double first = p.legs(shift)[0].t0;
      for (std::uint32_t i = 0; i < points; ++i) {
        const double a = r(), b = r(), minute = first + a * (shift * 1440 + 1440 - first);
        for (const PlowAt& q : p.at(minute)) {
          for (const double v : {static_cast<double>(q.plow), static_cast<double>(q.edge), q.s, q.fwd ? 1.0 : 0.0, q.x, q.z, q.yaw}) where.push_back(v);
        }
        const int e = static_cast<int>(std::floor(b * static_cast<double>(g.edges.size())));
        const Path& path = *g.edges[static_cast<std::size_t>(e)].path;
        const double along = a * (path.length - 1);
        const auto at = static_cast<std::size_t>(std::floor(along));
        const double x = path.x[at], z = path.z[at];
        const std::vector<double> ps = p.passes(e, along, minute);
        const Here h = p.road(x, z, 10, minute);
        got.push_back(static_cast<double>(ps.size()));
        got.insert(got.end(), ps.begin(), ps.end());
        for (const double v : {h.water, h.snow, h.ice ? 1.0 : 0.0, p.cleared(e, along, x, z, 10, minute)}) got.push_back(v);
        words += std::string(name_of(p.surface_at(x, z, 10, minute))) + ";";
      }
    }
    return Tokens{u(static_cast<unsigned long long>(p.fleet())), d(shift), sha(legs), sha(where), sha(got), sha_text(words)};
  };
  t["city.parts"] = [](const Tokens& in) {
    std::string text;
    const auto parts = city_parts(*city_of(in.at(0)));
    for (std::size_t i = 0; i < parts.size(); ++i) text += (i ? "\n" : "") + parts[i].path + "|" + parts[i].kind + "|" + parts[i].tag + "|" + parts[i].on + "|" + std::to_string(parts[i].id);
    return Tokens{u(parts.size()), sha_text(text)};
  };
}

}  // namespace keel::vectors
