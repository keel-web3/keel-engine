// keel/city: a whole city and a world of places, and groundAt, the small one. keel_city has no JSON in it, so what goes in is flat and what comes out is written here.
#include "keel/city.hpp"
#include "keel/js_number.hpp"
#include "kp.hpp"

#include <cmath>
#include <cstring>
#include <string>
#include <vector>

namespace {
void num(std::string& s, double x) {
  if (x == 0 && std::signbit(x)) s += "-0";
  else s += keel::js::number_text(x);
}
void str(std::string& s, std::string_view t) {
  s += '"';
  for (const char c : t) {
    if (c == '"' || c == '\\') { s += '\\'; s += c; }
    else if (static_cast<unsigned char>(c) < 0x20) { char b[8]; std::snprintf(b, sizeof b, "\\u%04x", c); s += b; }
    else s += c;
  }
  s += '"';
}
template <class List, class Each>
void list(std::string& s, const List& items, Each each) {
  s += '[';
  bool first = true;
  for (const auto& x : items) { if (!first) s += ','; first = false; each(x); }
  s += ']';
}
void obb(std::string& s, const keel::Obb& o) {
  s += "{\"x\":"; num(s, o.x); s += ",\"z\":"; num(s, o.z); s += ",\"hw\":"; num(s, o.hw); s += ",\"hd\":"; num(s, o.hd); s += ",\"yaw\":"; num(s, o.yaw); s += '}';
}
void edges_text(std::string& s, const std::vector<keel::SiteEdge>& edges) {
  list(s, edges, [&s](const keel::SiteEdge& e) { s += "{\"trait\":"; str(s, keel::name_of(e.trait)); s += ",\"bearing\":"; num(s, e.bearing); s += '}'; });
}

// The u32 text length, the text, padding to 8, then the doubles.
std::vector<unsigned char> buffer;
void send(const std::string& text, const std::vector<double>& data) {
  const auto n = static_cast<std::uint32_t>(text.size());
  const std::size_t at = (4 + text.size() + 7) & ~std::size_t{7};
  buffer.assign(at + data.size() * 8, 0);
  std::memcpy(buffer.data(), &n, 4);
  std::memcpy(buffer.data() + 4, text.data(), text.size());
  if (!data.empty()) std::memcpy(buffer.data() + at, data.data(), data.size() * 8);
  kp::out(buffer);
}
void path_data(std::vector<double>& d, const keel::Path& p) {
  d.insert(d.end(), p.x.begin(), p.x.end());
  d.insert(d.end(), p.z.begin(), p.z.end());
  d.insert(d.end(), p.yaw.begin(), p.yaw.end());
  d.insert(d.end(), p.curve.begin(), p.curve.end());
}

std::string city_text(const keel::City& c, std::vector<double>& d) {
  const keel::CitySite& t = c.site();
  std::string s;
  s.reserve(1 << 20);
  s += "{\"site\":{\"seed\":"; str(s, t.seed);
  s += ",\"size\":"; num(s, t.size); s += ",\"core\":"; num(s, t.core); s += ",\"yaw\":"; num(s, t.yaw); s += ",\"spacing\":"; num(s, t.spacing);
  s += ",\"edges\":"; edges_text(s, t.edges);
  s += ",\"cell\":";
  if (t.cell) { s += "{\"world\":"; str(s, t.cell->world); s += ",\"x\":"; num(s, t.cell->x); s += ",\"z\":"; num(s, t.cell->z); s += '}'; } else s += "null";
  s += "},\"nodes\":";
  const keel::RoadGraph& g = c.graph();
  list(s, g.nodes, [&s](const keel::RoadNode& n) { s += "{\"id\":"; num(s, n.id); s += ",\"x\":"; num(s, n.x); s += ",\"z\":"; num(s, n.z); s += '}'; });
  s += ",\"edges\":";
  list(s, g.edges, [&](const keel::RoadEdge& e) {
    s += "{\"id\":"; num(s, e.id); s += ",\"a\":"; num(s, e.a); s += ",\"b\":"; num(s, e.b); s += ",\"cls\":"; str(s, keel::name_of(e.cls));
    s += ",\"n\":"; num(s, e.path->length); s += ",\"closed\":"; s += e.path->closed ? "true" : "false";
    s += ",\"half\":"; num(s, e.half); s += ",\"lanes\":"; num(s, e.lanes); s += ",\"oneWay\":"; s += e.one_way ? "true" : "false";
    if (e.bridge) s += ",\"bridge\":true";
    s += '}';
    path_data(d, *e.path);
  });
  s += ",\"at\":";
  list(s, g.at, [&s](const std::vector<int>& a) { list(s, a, [&s](int e) { num(s, e); }); });
  s += ",\"bounds\":";
  list(s, g.bounds, [&s](double b) { num(s, b); });
  s += ",\"lattice\":";
  list(s, c.plan->net->lattice, [&s](const keel::LatticeNode& n) { s += '"'; num(s, n.i); s += ','; num(s, n.j); s += "\","; num(s, n.node); });
  s += ",\"blocks\":";
  list(s, c.plan->blocks, [&s](const keel::Block& b) {
    s += "{\"id\":"; num(s, b.id); s += ",\"corners\":";
    list(s, b.corners, [&s](const std::array<double, 2>& q) { s += '['; num(s, q[0]); s += ','; num(s, q[1]); s += ']'; });
    s += ",\"cell\":["; num(s, b.cell[0]); s += ','; num(s, b.cell[1]); s += "]}";
  });
  s += ",\"lots\":";
  list(s, c.lots, [&s](const keel::Lot& l) {
    s += "{\"obb\":"; obb(s, l.obb);
    s += ",\"height\":["; num(s, l.height[0]); s += ','; num(s, l.height[1]); s += "],\"use\":"; str(s, keel::name_of(l.use));
    s += ",\"frontage\":"; num(s, l.frontage); s += ",\"block\":"; num(s, l.block); s += ",\"key\":"; str(s, l.key); s += ",\"district\":"; num(s, l.district);
    s += ",\"fronts\":";
    list(s, l.fronts, [&s](const keel::LotFront& f) { s += "{\"edge\":"; num(s, f.edge); s += ",\"face\":"; num(s, f.face); s += ",\"cls\":"; str(s, keel::name_of(f.cls)); s += '}'; });
    s += ",\"left\":"; if (l.left) str(s, *l.left); else s += "null";
    s += ",\"right\":"; if (l.right) str(s, *l.right); else s += "null";
    s += '}';
  });
  s += ",\"districts\":";
  list(s, c.plan->districts, [&s](const keel::District& t) {
    s += "{\"id\":"; num(s, t.id); s += ",\"kind\":"; str(s, keel::name_of(t.kind));
    s += ",\"blocks\":"; list(s, t.blocks, [&s](int b) { num(s, b); });
    s += ",\"hues\":"; list(s, t.hues, [&s](double h) { num(s, h); });
    s += ",\"density\":"; num(s, t.density); s += ",\"wealth\":"; num(s, t.wealth); s += ",\"decay\":"; num(s, t.decay); s += '}';
  });
  s += ",\"landmarks\":";
  list(s, c.plan->landmarks, [&s](const keel::Landmark& m) {
    s += "{\"kind\":"; str(s, m.kind); s += ",\"name\":"; str(s, m.name); s += ",\"obb\":"; obb(s, m.obb); s += ",\"block\":"; num(s, m.block);
    s += ",\"gate\":{\"edge\":"; num(s, m.gate.edge); s += ",\"x\":"; num(s, m.gate.x); s += ",\"z\":"; num(s, m.gate.z); s += ",\"yaw\":"; num(s, m.gate.yaw); s += "}}";
  });
  s += ",\"portals\":";
  list(s, c.plan->net->portals, [&s](int p) { num(s, p); });
  return s + '}';
}

std::string world_text(const keel::CityWorld& w, std::vector<double>& d) {
  std::string s;
  s += "{\"seed\":"; str(s, w.seed);
  s += ",\"places\":";
  list(s, w.places, [&s](const keel::WorldPlace& p) {
    s += "{\"id\":"; num(s, p.id); s += ",\"kind\":"; str(s, keel::name_of(p.kind)); s += ",\"seed\":"; str(s, p.seed);
    s += ",\"size\":"; num(s, p.size); s += ",\"x\":"; num(s, p.x); s += ",\"z\":"; num(s, p.z); s += ",\"parent\":"; num(s, p.parent); s += ",\"depth\":"; num(s, p.depth);
    s += ",\"links\":"; list(s, p.links, [&s](int l) { num(s, l); });
    s += ",\"options\":{\"edges\":"; edges_text(s, p.options.edges.value_or(std::vector<keel::SiteEdge>{}));
    s += ",\"links\":";
    list(s, p.options.links.value_or(std::vector<keel::CityLink>{}), [&s](const keel::CityLink& l) { s += "{\"bearing\":"; num(s, l.bearing); s += ",\"bridge\":"; s += l.bridge ? "true" : "false"; s += '}'; });
    s += "}}";
  });
  s += ",\"links\":";
  list(s, w.links, [&](const keel::WorldLink& l) {
    s += "{\"id\":"; num(s, l.id); s += ",\"kind\":"; str(s, keel::name_of(l.kind)); s += ",\"a\":"; num(s, l.a); s += ",\"b\":"; num(s, l.b);
    s += ",\"at\":["; num(s, l.at[0]); s += ','; num(s, l.at[1]); s += "],\"n\":"; num(s, l.path->length); s += ",\"closed\":"; s += l.path->closed ? "true" : "false";
    s += ",\"seam\":"; num(s, l.seam); s += ",\"clearance\":"; num(s, l.clearance); s += '}';
    path_data(d, *l.path);
    d.insert(d.end(), l.y.begin(), l.y.end());
  });
  return s + '}';
}

// What a generateCity call takes past its seed and size. nums and strs are the glue's, in the order read here; strs are NUL-separated.
struct Args {
  std::optional<keel::CellRef> cell;
  std::vector<keel::LandmarkWant> wants;
  keel::CityOptions options;
};
Args args_of(const double* n, const char* strs, std::size_t strs_len) {
  std::vector<std::string> text;
  for (std::size_t a = 0; a <= strs_len;) {
    std::size_t b = a;
    while (b < strs_len && strs[b] != 0) b += 1;
    text.emplace_back(strs + a, b - a);
    a = b + 1;
  }
  std::size_t t = 0;
  Args r;
  if (*n++ != 0) { keel::CellRef c; c.world = text[t++]; c.x = *n++; c.z = *n++; r.cell = std::move(c); }
  if (*n != -1) r.options.bridges = static_cast<int>(*n);
  n += 1;
  if (const int e = static_cast<int>(*n++); e >= 0) {
    std::vector<keel::SiteEdge> list(static_cast<std::size_t>(e));
    for (keel::SiteEdge& x : list) { x.trait = static_cast<keel::EdgeTrait>(static_cast<int>(*n++)); x.bearing = *n++; }
    r.options.edges = std::move(list);
  }
  if (const int l = static_cast<int>(*n++); l >= 0) {
    std::vector<keel::CityLink> list(static_cast<std::size_t>(l));
    for (keel::CityLink& x : list) { x.bearing = *n++; x.bridge = *n++ != 0; }
    r.options.links = std::move(list);
  }
  for (int w = static_cast<int>(*n++); w > 0; w -= 1) {
    keel::LandmarkWant x;
    x.kind = text[t++]; x.name = text[t++];
    x.half_l = *n++; x.half_d = *n++;
    if (const int k = static_cast<int>(*n++); k >= 0) {
      std::vector<keel::DistrictKind> kinds(static_cast<std::size_t>(k));
      for (auto& q : kinds) q = static_cast<keel::DistrictKind>(static_cast<int>(*n++));
      x.districts = std::move(kinds);
    }
    if (*n++ != 0) x.road = keel::road_class_named(text[t++]);
    r.wants.push_back(std::move(x));
  }
  return r;
}

keel::CitySite ground_site;
std::array<double, 2> ground;
std::string held_seed;
double held_size = 0;
int held_places = 0;
}  // namespace

/** edges: trait, bearing pairs. Held until the next call: a site's ground is read many times over. */
KP_EXPORT void kp_ground_site(double core, const double* edges, int n) {
  ground_site.core = core;
  ground_site.edges.resize(static_cast<std::size_t>(n));
  for (int i = 0; i < n; i += 1) { ground_site.edges[static_cast<std::size_t>(i)].trait = static_cast<keel::EdgeTrait>(static_cast<int>(edges[i * 2])); ground_site.edges[static_cast<std::size_t>(i)].bearing = edges[i * 2 + 1]; }
}
KP_EXPORT const double* kp_ground_at(double x, double z) {
  const keel::Ground g = keel::ground_at(ground_site, x, z);
  ground = {g.height, static_cast<double>(g.biome)};
  return ground.data();
}
KP_EXPORT double kp_ground_repeat(int n, double x, double z) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) sum += keel::ground_at(ground_site, x + i * 1e-9, z).height;
  return sum;
}

KP_EXPORT int kp_generate_city(const char* seed, std::size_t seed_len, double size, const double* nums, const char* strs, std::size_t strs_len) {
  KP_GUARD(
      const Args a = args_of(nums, strs, strs_len);
      const keel::City c = keel::generate_city(kp::text(seed, seed_len), size, a.cell, a.wants, a.options);
      std::vector<double> d;
      send(city_text(c, d), d);)
}
KP_EXPORT void kp_city_prepare(const char* seed, std::size_t seed_len, double size) { held_seed.assign(seed, seed_len); held_size = size; }
KP_EXPORT double kp_city_repeat(int n) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) sum += static_cast<double>(keel::generate_city(held_seed, held_size).lots.size());
  return sum;
}

/** places < 0: the seed decides. */
KP_EXPORT int kp_generate_world(const char* seed, std::size_t seed_len, int places) {
  KP_GUARD(
      const keel::CityWorld w = keel::generate_city_world(kp::text(seed, seed_len), places < 0 ? std::nullopt : std::optional<int>(places));
      std::vector<double> d;
      send(world_text(w, d), d);)
}
KP_EXPORT void kp_world_prepare(const char* seed, std::size_t seed_len, int places) { held_seed.assign(seed, seed_len); held_places = places; }
KP_EXPORT double kp_world_repeat(int n) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) sum += static_cast<double>(keel::generate_city_world(held_seed, held_places < 0 ? std::nullopt : std::optional<int>(held_places)).links.size());
  return sum;
}
