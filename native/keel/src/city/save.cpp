// A city, its ground, its region and its world as plain bytes: everything packages/city returns, with no pointers, the same bits back.
#include <map>
#include <utility>

#include "keel/city.hpp"
#include "keel/plain.hpp"
#include "shared.hpp"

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
void opt_text(W& w, const std::optional<std::string>& v) {
  w.value<std::uint8_t>(v ? 1 : 0);
  if (v) w.text(*v);
}
std::optional<std::string> opt_text(R& r) {
  if (!r.value<std::uint8_t>()) return std::nullopt;
  return r.text();
}

void put_edges(W& w, const std::vector<SiteEdge>& e) {
  list(w, e, [&](const SiteEdge& x) {
    w.value(x.trait);
    w.value(x.bearing);
  });
}
std::vector<SiteEdge> get_edges(R& r) {
  return list<SiteEdge>(r, [&] {
    SiteEdge x;
    x.trait = r.value<EdgeTrait>();
    x.bearing = r.value<double>();
    return x;
  });
}
void put_site(W& w, const CitySite& s) {
  w.text(s.seed);
  w.value(s.size);
  w.value(s.core);
  w.value(s.yaw);
  w.value(s.spacing);
  put_edges(w, s.edges);
  w.value<std::uint8_t>(s.cell ? 1 : 0);
  if (s.cell) {
    w.text(s.cell->world);
    w.value(s.cell->x);
    w.value(s.cell->z);
  }
}
CitySite get_site(R& r) {
  CitySite s;
  s.seed = r.text();
  s.size = r.value<double>();
  s.core = r.value<double>();
  s.yaw = r.value<double>();
  s.spacing = r.value<double>();
  s.edges = get_edges(r);
  if (r.value<std::uint8_t>()) {
    CellRef c;
    c.world = r.text();
    c.x = r.value<double>();
    c.z = r.value<double>();
    s.cell = std::move(c);
  }
  return s;
}
void put_graph(W& w, const RoadGraph& g) {
  list(w, g.nodes, [&](const RoadNode& n) {
    w.value(n.id);
    w.value(n.x);
    w.value(n.z);
  });
  list(w, g.edges, [&](const RoadEdge& e) {
    w.value(e.a);
    w.value(e.b);
    w.value(e.cls);
    w.value(e.half);
    w.value(e.lanes);
    w.value<std::uint8_t>(e.one_way);
    w.value<std::uint8_t>(e.bridge);
    w.array(save_path(*e.path));
  });
}
std::shared_ptr<const RoadGraph> get_graph(R& r) {
  auto nodes = list<RoadNode>(r, [&] {
    RoadNode n;
    n.id = r.value<int>();
    n.x = r.value<double>();
    n.z = r.value<double>();
    return n;
  });
  const auto specs = list<EdgeSpec>(r, [&] {
    EdgeSpec e;
    e.a = r.value<int>();
    e.b = r.value<int>();
    e.cls = r.value<RoadClass>();
    e.half = r.value<double>();
    e.lanes = r.value<int>();
    e.one_way = r.value<std::uint8_t>() != 0;
    e.bridge = r.value<std::uint8_t>() != 0;
    const auto bytes = r.array<std::uint8_t>();
    e.path = std::make_shared<const Path>(load_path(bytes));
    return e;
  });
  return std::make_shared<const RoadGraph>(road_graph(std::move(nodes), specs));
}
void put_obb(W& w, const Obb& o) { w.value(o); }

void put_course(W& w, const VenueCourse& c) {
  w.value(c.name);
  w.value(c.surface);
  w.value<std::uint8_t>(c.closed);
  w.array(c.x);
  w.array(c.z);
  w.array(c.half);
  w.array(c.crest);
  w.array(c.jumps);
  w.value(c.length);
}
VenueCourse get_course(R& r) {
  VenueCourse c;
  c.name = r.value<CourseName>();
  c.surface = r.value<VenueSurface>();
  c.closed = r.value<std::uint8_t>() != 0;
  c.x = r.array<double>();
  c.z = r.array<double>();
  c.half = r.array<double>();
  c.crest = r.array<double>();
  c.jumps = r.array<CourseJump>();
  c.length = r.value<double>();
  return c;
}
void put_settlement(W& w, const Settlement& s) {
  w.value(s.kind);
  w.value(s.x);
  w.value(s.z);
  w.value(s.y);
  w.value(s.r);
  w.value(s.top);
  w.text(s.seed);
  opt(w, s.place);
}
Settlement get_settlement(R& r) {
  Settlement s;
  s.kind = r.value<SettlementKind>();
  s.x = r.value<double>();
  s.z = r.value<double>();
  s.y = r.value<double>();
  s.r = r.value<double>();
  s.top = r.value<double>();
  s.seed = r.text();
  s.place = opt<int>(r);
  return s;
}
void put_line(W& w, const RegionLine& l) {
  w.value(l.kind);
  w.value<std::uint8_t>(l.feed);
  w.array(l.x);
  w.array(l.z);
  w.array(l.y);
}
RegionLine get_line(R& r) {
  RegionLine l;
  l.kind = r.value<LineKind>();
  l.feed = r.value<std::uint8_t>() != 0;
  l.x = r.array<double>();
  l.z = r.array<double>();
  l.y = r.array<double>();
  return l;
}

}  // namespace

std::vector<std::uint8_t> save_city(const City& city) {
  W w;
  const CityPlan& p = *city.plan;
  put_site(w, p.site);
  put_graph(w, *p.net->graph);
  w.array(p.net->lattice);
  list(w, p.net->streets, [&](const LatticeCell& c) {
    w.value(c.i);
    w.value(c.j);
    opt(w, c.street);
  });
  w.array(p.net->portals);
  list(w, p.blocks, [&](const Block& b) {
    w.value(b.id);
    w.array(b.corners);
    w.value(b.cell);
  });
  list(w, p.districts, [&](const District& d) {
    w.value(d.id);
    w.value(d.kind);
    w.value(d.density);
    w.value(d.wealth);
    w.value(d.decay);
    w.array(d.hues);
    w.array(d.blocks);
  });
  w.array(p.block_district);
  list(w, p.landmarks, [&](const Landmark& l) {
    w.text(l.kind);
    w.text(l.name);
    put_obb(w, l.obb);
    w.value(l.block);
    w.value(l.gate);
  });
  list(w, city.lots, [&](const Lot& l) {
    put_obb(w, l.obb);
    w.value(l.height);
    w.value(l.use);
    w.value(l.frontage);
    w.value(l.block);
    w.value(l.district);
    w.text(l.key);
    w.array(l.fronts);
    opt_text(w, l.left);
    opt_text(w, l.right);
  });
  return w.take();
}

City load_city(std::span<const std::uint8_t> bytes) {
  R r(bytes);
  auto plan = std::make_shared<CityPlan>();
  auto net = std::make_shared<Network>();
  plan->site = get_site(r);
  net->graph = get_graph(r);
  net->field = std::make_shared<RoadField>(net->graph);
  net->lattice = r.array<LatticeNode>();
  net->streets = list<LatticeCell>(r, [&] {
    LatticeCell c;
    c.i = r.value<int>();
    c.j = r.value<int>();
    c.street = opt<CellStreet>(r);
    return c;
  });
  net->portals = r.array<int>();
  plan->net = net;
  plan->blocks = list<Block>(r, [&] {
    Block b;
    b.id = r.value<int>();
    b.corners = r.array<std::array<double, 2>>();
    b.cell = r.value<std::array<int, 2>>();
    return b;
  });
  plan->districts = list<District>(r, [&] {
    District d;
    d.id = r.value<int>();
    d.kind = r.value<DistrictKind>();
    d.density = r.value<double>();
    d.wealth = r.value<double>();
    d.decay = r.value<double>();
    d.hues = r.array<double>();
    d.blocks = r.array<int>();
    return d;
  });
  plan->block_district = r.array<int>();
  plan->landmarks = list<Landmark>(r, [&] {
    Landmark l;
    l.kind = r.text();
    l.name = r.text();
    l.obb = r.value<Obb>();
    l.block = r.value<int>();
    l.gate = r.value<LandmarkGate>();
    return l;
  });
  City city;
  city.lots = list<Lot>(r, [&] {
    Lot l;
    l.obb = r.value<Obb>();
    l.height = r.value<std::array<double, 2>>();
    l.use = r.value<LotUse>();
    l.frontage = r.value<int>();
    l.block = r.value<int>();
    l.district = r.value<int>();
    l.key = r.text();
    l.fronts = r.array<LotFront>();
    l.left = opt_text(r);
    l.right = opt_text(r);
    return l;
  });
  city.plan = std::move(plan);
  return city;
}

std::vector<std::uint8_t> save_region(const Region& g) {
  W w;
  w.text(g.seed);
  w.value(g.edge);
  w.value(g.reach);
  w.value(g.sprawl);
  list(w, g.sectors, [&](const RegionSector& s) {
    w.value(s.bearing);
    w.value(s.land);
    w.value(s.backdrop);
    opt(w, s.shore);
  });
  opt(w, g.sea);
  w.array(g.lakes);
  w.value<std::uint8_t>(g.river ? 1 : 0);
  if (g.river) {
    w.array(g.river->x);
    w.array(g.river->z);
    w.value(g.river->width);
    w.value(g.river->level);
  }
  list(w, g.settlements, [&](const Settlement& s) { put_settlement(w, s); });
  list(w, g.sites, [&](const RegionSite& s) {
    w.value(s.kind);
    w.value(s.x);
    w.value(s.z);
    w.value(s.y);
    w.value(s.yaw);
    w.value(s.size);
    w.text(s.seed);
    opt(w, s.tier);
  });
  list(w, g.roads, [&](const RegionRoad& r) {
    w.value(r.kind);
    w.array(r.x);
    w.array(r.z);
    w.array(r.y);
    w.array(r.pier);
    w.value(r.half);
  });
  list(w, g.lines, [&](const RegionLine& l) { put_line(w, l); });
  list(w, g.pipes, [&](const RegionLine& l) { put_line(w, l); });
  w.value(g.airport);
  list(w, g.venues, [&](const Venue& v) {
    w.value(v.kind);
    w.text(v.seed);
    w.value(v.x);
    w.value(v.z);
    w.value(v.y);
    w.value(v.yaw);
    w.value(v.hw);
    w.value(v.hd);
    w.value(v.surface);
    w.value(v.gate);
    list(w, v.courses, [&](const VenueCourse& c) { put_course(w, c); });
    opt(w, v.bowl);
  });
  put_course(w, g.rally.course);
  w.text(g.rally.seed);
  w.array(g.rally.y);
  w.array(g.rally.splashes);
  w.array(g.rally.hairpins);
  w.value(g.rally.start);
  w.value(g.rally.finish);
  w.value(g.rally.road);
  w.value<std::uint8_t>(g.industry ? 1 : 0);
  if (g.industry) put_settlement(w, *g.industry);
  w.value(g.sky.wind);
  w.value(g.sky.cover);
  w.array(g.sky.clouds);
  w.array(g.exits);
  w.array(g.links);
  put_site(w, g.site);
  w.value(g.land_seed);
  w.value(g.ox);
  w.value(g.oz);
  list(w, g.places, [&](const AroundPlace& p) {
    w.value(p.place);
    w.value(p.kind);
    w.value(p.x);
    w.value(p.z);
    w.value(p.r);
    w.value(p.land);
    w.value(p.top);
    w.text(p.seed);
  });
  // In key order, so one region is always one run of bytes. The buckets are the roads again: load rebuilds them.
  const std::map<long long, Region::CorridorCell> cells(g.corridor.begin(), g.corridor.end());
  w.value(static_cast<std::uint64_t>(cells.size()));
  for (const auto& [key, c] : cells) {
    w.value(key);
    w.value(c);
  }
  return w.take();
}

Region load_region(std::span<const std::uint8_t> bytes) {
  R r(bytes);
  Region g;
  g.seed = r.text();
  g.edge = r.value<double>();
  g.reach = r.value<double>();
  g.sprawl = r.value<double>();
  g.sectors = list<RegionSector>(r, [&] {
    RegionSector s;
    s.bearing = r.value<double>();
    s.land = r.value<RegionLand>();
    s.backdrop = r.value<double>();
    s.shore = opt<double>(r);
    return s;
  });
  g.sea = opt<Sea>(r);
  g.lakes = r.array<Lake>();
  if (r.value<std::uint8_t>()) {
    River river;
    river.x = r.array<double>();
    river.z = r.array<double>();
    river.width = r.value<double>();
    river.level = r.value<double>();
    g.river = std::move(river);
  }
  g.settlements = list<Settlement>(r, [&] { return get_settlement(r); });
  g.sites = list<RegionSite>(r, [&] {
    RegionSite s;
    s.kind = r.value<SiteKind>();
    s.x = r.value<double>();
    s.z = r.value<double>();
    s.y = r.value<double>();
    s.yaw = r.value<double>();
    s.size = r.value<double>();
    s.seed = r.text();
    s.tier = opt<int>(r);
    return s;
  });
  g.roads = list<RegionRoad>(r, [&] {
    RegionRoad q;
    q.kind = r.value<RegionRoadKind>();
    q.x = r.array<double>();
    q.z = r.array<double>();
    q.y = r.array<double>();
    q.pier = r.array<std::uint8_t>();
    q.half = r.value<double>();
    return q;
  });
  g.lines = list<RegionLine>(r, [&] { return get_line(r); });
  g.pipes = list<RegionLine>(r, [&] { return get_line(r); });
  g.airport = r.value<Airport>();
  g.has_airport = true;
  g.venues = list<Venue>(r, [&] {
    Venue v;
    v.kind = r.value<VenueKind>();
    v.seed = r.text();
    v.x = r.value<double>();
    v.z = r.value<double>();
    v.y = r.value<double>();
    v.yaw = r.value<double>();
    v.hw = r.value<double>();
    v.hd = r.value<double>();
    v.surface = r.value<VenueSurface>();
    v.gate = r.value<VenueGate>();
    v.courses = list<VenueCourse>(r, [&] { return get_course(r); });
    v.bowl = opt<VenueBowl>(r);
    return v;
  });
  g.rally.course = get_course(r);
  g.rally.seed = r.text();
  g.rally.y = r.array<double>();
  g.rally.splashes = r.array<Splash>();
  g.rally.hairpins = r.array<int>();
  g.rally.start = r.value<VenueGate>();
  g.rally.finish = r.value<VenueGate>();
  g.rally.road = r.value<int>();
  if (r.value<std::uint8_t>()) g.industry = get_settlement(r);
  g.sky.wind = r.value<std::array<double, 2>>();
  g.sky.cover = r.value<double>();
  g.sky.clouds = r.array<RegionCloud>();
  g.exits = r.array<double>();
  g.links = r.array<RegionLink>();
  g.site = get_site(r);
  g.land_seed = r.value<int>();
  g.ox = r.value<double>();
  g.oz = r.value<double>();
  g.places = list<AroundPlace>(r, [&] {
    AroundPlace p;
    p.place = r.value<int>();
    p.kind = r.value<SettlementKind>();
    p.x = r.value<double>();
    p.z = r.value<double>();
    p.r = r.value<double>();
    p.land = r.value<double>();
    p.top = r.value<double>();
    p.seed = r.text();
    return p;
  });
  const auto cells = r.value<std::uint64_t>();
  for (std::uint64_t i = 0; i < cells; ++i) {
    const auto key = r.value<long long>();
    g.corridor[key] = r.value<Region::CorridorCell>();
  }
  for (std::size_t id = 0; id < g.roads.size(); ++id) {
    const RegionRoad& q = g.roads[id];
    for (std::size_t i = 0; i < q.x.size(); ++i) g.add_bucket(q.x[i], q.z[i], static_cast<int>(id), static_cast<int>(i));
  }
  return g;
}

std::vector<std::uint8_t> save_world(const CityWorld& world) {
  W w;
  w.text(world.seed);
  list(w, world.places, [&](const WorldPlace& p) {
    w.value(p.id);
    w.value(p.kind);
    w.text(p.seed);
    w.value(p.size);
    w.value(p.x);
    w.value(p.z);
    w.value(p.parent);
    w.value(p.depth);
    w.array(p.links);
    opt(w, p.options.bridges);
    w.value<std::uint8_t>(p.options.edges ? 1 : 0);
    if (p.options.edges) put_edges(w, *p.options.edges);
    w.value<std::uint8_t>(p.options.links ? 1 : 0);
    if (p.options.links) w.array(*p.options.links);
  });
  list(w, world.links, [&](const WorldLink& l) {
    w.value(l.id);
    w.value(l.kind);
    w.value(l.a);
    w.value(l.b);
    w.value(l.at);
    w.array(save_path(*l.path));
    w.array(l.y);
    w.value(l.seam);
    w.value(l.clearance);
  });
  return w.take();
}

CityWorld load_world(std::span<const std::uint8_t> bytes) {
  R r(bytes);
  CityWorld world;
  world.seed = r.text();
  world.places = list<WorldPlace>(r, [&] {
    WorldPlace p;
    p.id = r.value<int>();
    p.kind = r.value<PlaceKind>();
    p.seed = r.text();
    p.size = r.value<double>();
    p.x = r.value<double>();
    p.z = r.value<double>();
    p.parent = r.value<int>();
    p.depth = r.value<int>();
    p.links = r.array<int>();
    p.options.bridges = opt<int>(r);
    if (r.value<std::uint8_t>()) p.options.edges = get_edges(r);
    if (r.value<std::uint8_t>()) p.options.links = r.array<CityLink>();
    return p;
  });
  world.links = list<WorldLink>(r, [&] {
    WorldLink l;
    l.id = r.value<int>();
    l.kind = r.value<LinkKind>();
    l.a = r.value<int>();
    l.b = r.value<int>();
    l.at = r.value<std::array<int, 2>>();
    l.path = std::make_shared<const Path>(load_path(r.array<std::uint8_t>()));
    l.y = r.array<double>();
    l.seam = r.value<double>();
    l.clearance = r.value<double>();
    return l;
  });
  return world;
}

}  // namespace keel
