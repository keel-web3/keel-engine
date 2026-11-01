// A city, its ground, its region and its world as plain bytes: everything packages/city returns, with no pointers, the same bits back.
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

}  // namespace keel
