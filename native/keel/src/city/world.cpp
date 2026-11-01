// packages/city/src/world.ts: a world of places from one seed. Laid out without building a city: a place's site and portals are pure
// functions of its seed and size, so a place's city is one call on that layout, and no other place is built.
#include <algorithm>
#include <cmath>
#include <deque>
#include <map>
#include <string>

#include "keel/city.hpp"
#include "keel/noise.hpp"
#include "shared.hpp"

namespace keel {
using namespace city_detail;

namespace {

constexpr double kLandGap[][2] = {{2400, 2000}, {2000, 2400}, {900, 900}, {1200, 1600}, {1000, 1400}};
constexpr double kSizes[][2] = {{3400, 1000}, {2300, 700}, {1500, 500}, {1100, 400}, {1300, 400}};
constexpr double kWaterGap[] = {950, 650}, kStrait[] = {1300, 700};
constexpr double kBridgeOdds = 0.1, kBridgeOddsIsland = 0.2, kLinkApart = 0.95, kOffTheSea = 0.9, kMainClear = 42, kBridgeClear = 24, kPortalDeck = kSeaLevel + 16, kGrade = 0.045;

std::array<double, 2> dir(double a) { return {dsin(a), dcos(a)}; }
int pick_weighted(double u, std::span<const double> w) {
  double total = 0;
  for (const double v : w) total += v;
  double x = u * total;
  for (std::size_t i = 0; i < w.size(); ++i) {
    x -= w[i];
    if (x < 0) return static_cast<int>(i);
  }
  return static_cast<int>(w.size()) - 1;
}
SettlementKind settlement_of(PlaceKind k) {
  switch (k) {
    case PlaceKind::metro: return SettlementKind::metro;
    case PlaceKind::city: return SettlementKind::city;
    case PlaceKind::industrial: return SettlementKind::industrial;
    default: return SettlementKind::town;
  }
}

struct Out {
  int link;
  double bearing;
  bool bridge;
};
struct Draft {
  int id = 0;
  PlaceKind kind = PlaceKind::city;
  std::string seed;
  double size = 0, x = 0, z = 0;
  int parent = -1, depth = 0;
  CitySite site;
  double reach = 0;
  std::vector<SiteEdge> edges;
  std::vector<Out> out;
};
struct LinkDraft {
  int id;
  LinkKind kind;
  int a, b;
  double ba, bb;
};

WorldLink lay_link(const std::string& seed, const LinkDraft& l, const Draft& a, const Draft& b) {
  const Draws L(seed, "link|" + std::to_string(l.id));
  const bool bridge = l.kind == LinkKind::bridge;
  const double ra = portal_radius(a.site, l.ba), rb = portal_radius(b.site, l.bb);
  const auto [adx, adz] = dir(l.ba);
  const auto [bdx, bdz] = dir(l.bb);
  const double ax = a.x + adx * ra, az = a.z + adz * ra, bx = b.x + bdx * rb, bz = b.z + bdz * rb;
  const double span = dhypot(bx - ax, bz - az), lead = js::min(320, span / 4);
  const double nx = -(bz - az) / span, nz = (bx - ax) / span;
  const double bend = L.flat("bend") * js::min(span * (bridge ? 0.05 : 0.14), bridge ? 110 : 600);
  const std::vector<double> xs{ax, ax + adx * lead, (ax + bx) / 2 + nx * bend, bx + bdx * lead, bx};
  const std::vector<double> zs{az, az + adz * lead, (az + bz) / 2 + nz * bend, bz + bdz * lead, bz};
  PathOptions o;
  o.smooth = 8;
  auto path = std::make_shared<const Path>(path_through(xs, zs, o));
  const int n = path->length;
  std::vector<double> y(idx(n));
  const auto end_y = [&](const Draft& p, double x, double z) {
    if (bridge) return kPortalDeck;
    CitySite s = p.site;
    s.edges = p.edges;
    return js::max(0.5, ground_at(s, x - p.x, z - p.z).height);
  };
  const double y0 = end_y(a, ax, az), y1 = end_y(b, bx, bz);
  const double clearance = bridge ? (l.id == 0 ? kMainClear : kBridgeClear) : 0;
  const double seed_n = L.u("roll") * 1e6;
  for (int i = 0; i < n; ++i) {
    const double t = i / js::max(1, n - 1);
    if (bridge) {
      y[idx(i)] = js::min(kSeaLevel + clearance, js::min(y0 + kGrade * i, y1 + kGrade * (n - 1 - i)));
      continue;
    }
    const double roll = js::min(12, n * 0.004) * dsin(kPi * t) * (fbm2((t * n) / 900, 0.5, to_int32(seed_n), 2) * 2 - 1);
    y[idx(i)] = y0 + (y1 - y0) * t + roll;
  }
  std::vector<double> smooth = y;
  for (int i = 1; i < n - 1; ++i) {
    const int w = std::min({40, i, n - 1 - i});
    double s = 0;
    for (int k = i - w; k <= i + w; ++k) s += y[idx(k)];
    smooth[idx(i)] = s / (2 * w + 1);
  }
  const double g = kGrade * 0.98;
  for (int i = 1; i < n - 1; ++i) smooth[idx(i)] = js::min(js::max(smooth[idx(i)], smooth[idx(i - 1)] - g), smooth[idx(i - 1)] + g);
  for (int i = n - 2; i > 0; --i) smooth[idx(i)] = js::min(js::max(smooth[idx(i)], smooth[idx(i + 1)] - g), smooth[idx(i + 1)] + g);
  const auto index_in = [&](const Draft& d) {
    for (std::size_t i = 0; i < d.out.size(); ++i) {
      if (d.out[i].link == l.id) return static_cast<int>(i);
    }
    return -1;
  };
  WorldLink out;
  out.id = l.id;
  out.kind = l.kind;
  out.a = l.a;
  out.b = l.b;
  out.at = {index_in(a), index_in(b)};
  out.path = std::move(path);
  out.y = std::move(smooth);
  out.seam = std::floor(n / 2.0);
  out.clearance = clearance;
  return out;
}

struct PlaceGround {
  double core, land;
};
PlaceGround place_ground(const WorldPlace& p) {
  const CitySite site = city_site(p.seed, p.size, std::nullopt, p.options);
  return {site.core, city_reach(site) + 60};
}

}  // namespace

std::string_view name_of(PlaceKind k) {
  static constexpr std::string_view kNames[] = {"metro", "city", "suburb", "town", "industrial"};
  return kNames[static_cast<int>(k)];
}
std::string_view name_of(LinkKind k) { return k == LinkKind::bridge ? "bridge" : "freeway"; }

CityWorld generate_city_world(std::string_view seed_in, std::optional<int> options_places) {
  const std::string seed(seed_in);
  const Draws W(seed, "world");
  static constexpr double kCountWeights[] = {6, 20, 26, 20, 12, 8, 5, 3};
  const int want = static_cast<int>(js::max(2, js::min(9, options_places ? *options_places : 2 + pick_weighted(W.u("count"), kCountWeights))));
  std::deque<Draft> places;
  std::vector<LinkDraft> links;

  const auto draft = [&](int id, PlaceKind kind, double size, double x, double z, int parent) {
    Draft d;
    d.id = id;
    d.kind = kind;
    d.seed = seed + "|place|" + std::to_string(id);
    d.size = size;
    d.x = x;
    d.z = z;
    d.parent = parent;
    d.depth = parent < 0 ? 0 : places[idx(parent)].depth + 1;
    d.site = city_site(d.seed, size);
    d.reach = city_reach(d.site);
    d.edges = d.site.edges;
    return d;
  };
  const auto size_of = [&](PlaceKind kind, const char* tag, int i) {
    const auto& s = kSizes[static_cast<int>(kind)];
    return s[0] + s[1] * W.u(tag, i);
  };
  const auto clear = [&](double x, double z, double reach) {
    for (const Draft& o : places) {
      if (!(dhypot(o.x - x, o.z - z) > o.reach + reach + 700)) return false;
    }
    return true;
  };
  const auto road_clear = [&](double ax, double az, double bx, double bz, int skip0, int skip1) {
    for (const Draft& o : places) {
      if (o.id == skip0 || o.id == skip1) continue;
      const double dx = bx - ax, dz = bz - az, l2 = or_one(dx * dx + dz * dz), t = js::max(0, js::min(1, ((o.x - ax) * dx + (o.z - az) * dz) / l2));
      if (!(dhypot(ax + dx * t - o.x, az + dz * t - o.z) > o.reach + 300)) return false;
    }
    return true;
  };
  const auto free_way = [&](const Draft& p, double b, bool bridge) {
    for (const Out& o : p.out) {
      if (!(apart(o.bearing, b) > kLinkApart)) return false;
    }
    if (bridge) return true;
    for (const SiteEdge& e : p.edges) {
      if (!(e.trait != EdgeTrait::ocean || apart(e.bearing, b) > kOffTheSea)) return false;
    }
    return true;
  };
  const auto join = [&](Draft& p, Draft& q, LinkKind kind, double bp, double bq) {
    const int id = static_cast<int>(links.size());
    const bool bridge = kind == LinkKind::bridge;
    bp = wrap_turn(bp);
    bq = wrap_turn(bq);
    links.push_back({id, kind, p.id, q.id, bp, bq});
    const auto held = [&](const Draft& r, double bearing) {
      for (const Out& o : r.out) {
        if (o.bridge && o.link != id && apart(o.bearing, bearing) < 0.3) return true;
      }
      return false;
    };
    for (int end = 0; end < 2; ++end) {
      Draft& r = end ? q : p;
      const double b = end ? bq : bp;
      r.out.push_back({id, b, bridge});
      if (bridge) {
        SiteEdge* coast = nullptr;
        for (SiteEdge& e : r.edges) {
          if (e.trait == EdgeTrait::ocean && apart(e.bearing, b) < 1.2 && !held(r, e.bearing)) {
            coast = &e;
            break;
          }
        }
        if (coast) coast->bearing = b;
        else r.edges.push_back({EdgeTrait::ocean, b});
      }
      for (int i = static_cast<int>(r.edges.size()) - 1; i >= 0; --i) {
        const SiteEdge& e = r.edges[idx(i)];
        if (apart(e.bearing, b) > kOffTheSea || (bridge && e.trait == EdgeTrait::ocean && e.bearing == b)) continue;
        if (e.trait == EdgeTrait::ocean && held(r, e.bearing)) continue;
        r.edges.erase(r.edges.begin() + i);
      }
    }
  };
  const auto across = [&](const Draft& p, const CitySite& site, double b, double gap) -> std::array<double, 2> {
    const double d = portal_radius(p.site, b) + gap + portal_radius(site, b + kPi);
    const auto [dx, dz] = dir(b);
    return {p.x + dx * d, p.z + dz * d};
  };

  places.push_back(draft(0, PlaceKind::metro, size_of(PlaceKind::metro, "size", 0), 0, 0, -1));
  Draft& first = places[0];
  double coast = 0;
  {
    bool found = false;
    for (const SiteEdge& e : first.edges) {
      if (e.trait == EdgeTrait::ocean) {
        coast = e.bearing;
        found = true;
        break;
      }
    }
    if (!found) coast = W.u("coast") * kTau;
  }
  {
    const double size = js::min(size_of(PlaceKind::city, "size", 1), first.size - 600), b = coast + W.flat("coastTurn") * 0.15;
    Draft second = draft(1, PlaceKind::city, size, 0, 0, 0);
    const auto xz = across(first, second.site, b, kStrait[0] + kStrait[1] * W.u("gap", 1));
    second.x = xz[0];
    second.z = xz[1];
    places.push_back(std::move(second));
    join(first, places[1], LinkKind::bridge, b, b + kPi);
  }

  static constexpr PlaceKind kKinds[] = {PlaceKind::suburb, PlaceKind::town, PlaceKind::industrial, PlaceKind::city};
  static constexpr double kKindWeights[] = {34, 26, 20, 20};
  for (int id = 2, tries = 0; id < want && tries < 160; ++tries) {
    const PlaceKind kind = kKinds[pick_weighted(W.u("kind", id, tries), kKindWeights)];
    std::vector<Draft*> parents;
    std::vector<double> parent_w;
    for (Draft& p : places) {
      if (p.depth < 3 && p.out.size() < 4) {
        parents.push_back(&p);
        parent_w.push_back(p.id == 0 ? 4 : p.id == 1 ? 2.5 : 1.2);
      }
    }
    if (parents.empty()) break;
    Draft& p = *parents[idx(pick_weighted(W.u("parent", id, tries), parent_w))];
    bool island = false;
    for (const Out& o : p.out) island = island || o.bridge;
    const bool bridge = W.u("bridge", id, tries) < (island ? kBridgeOddsIsland : kBridgeOdds);
    double b;
    if (bridge) {
      double base = 0;
      bool found = false;
      for (const SiteEdge& e : p.edges) {
        if (e.trait == EdgeTrait::ocean && free_way(p, e.bearing, true)) {
          base = e.bearing;
          found = true;
          break;
        }
      }
      if (!found) base = W.u("bearing", id, tries) * kTau;
      b = base + W.flat("turn", id, tries) * 0.2;
    } else {
      b = W.u("bearing", id, tries) * kTau;
    }
    if (!free_way(p, b, bridge)) continue;
    const double size = kind == PlaceKind::city ? js::min(size_of(kind, "size", id), first.size - 600) : size_of(kind, "size", id);
    Draft next = draft(id, kind, size, 0, 0, p.id);
    const auto& land = kLandGap[static_cast<int>(kind)];
    const double gap = bridge ? kWaterGap[0] + kWaterGap[1] * W.u("gap", id, tries) : land[0] + land[1] * W.u("gap", id, tries);
    const auto xz = across(p, next.site, b, gap);
    const double x = xz[0], z = xz[1];
    if (!clear(x, z, next.reach)) continue;
    const auto [pdx, pdz] = dir(b);
    const double pr = portal_radius(p.site, b), nr = portal_radius(next.site, b + kPi);
    if (!road_clear(p.x + pdx * pr, p.z + pdz * pr, x - pdx * nr, z - pdz * nr, p.id, p.id)) continue;
    next.x = x;
    next.z = z;
    places.push_back(std::move(next));
    join(p, places.back(), bridge ? LinkKind::bridge : LinkKind::freeway, b, b + kPi);
    id += 1;
  }

  const int extras = W.u("extras") < 0.45 ? 1 + (W.u("extras2") < 0.3 ? 1 : 0) : 0;
  for (int k = 0, tries = 0; k < extras && tries < 60 && places.size() > 2; ++tries) {
    const double count = static_cast<double>(places.size());
    const int i = static_cast<int>(std::floor(W.u("ei", tries) * count)), j = static_cast<int>(std::floor(W.u("ej", tries) * count));
    Draft& p = places[idx(i)];
    Draft& q = places[idx(j)];
    bool linked = false;
    for (const LinkDraft& l : links) linked = linked || (l.a == i && l.b == j) || (l.a == j && l.b == i);
    if (i == j || linked || p.out.size() >= 4 || q.out.size() >= 4) continue;
    const double bp = datan2(q.x - p.x, q.z - p.z), bq = bp + kPi;
    if (!free_way(p, bp, false) || !free_way(q, bq, false)) continue;
    const auto [dx, dz] = dir(bp);
    const double ap = portal_radius(p.site, bp), aq = portal_radius(q.site, bq), d = dhypot(q.x - p.x, q.z - p.z);
    if (d - ap - aq < 900 || d - ap - aq > 7000) continue;
    if (!road_clear(p.x + dx * ap, p.z + dz * ap, q.x - dx * aq, q.z - dz * aq, i, j)) continue;
    join(p, q, LinkKind::freeway, bp, bq);
    k += 1;
  }

  CityWorld out;
  out.seed = seed;
  for (const Draft& p : places) {
    WorldPlace w;
    w.id = p.id;
    w.kind = p.kind;
    w.seed = p.seed;
    w.size = p.size;
    w.x = p.x;
    w.z = p.z;
    w.parent = p.parent;
    w.depth = p.depth;
    std::vector<CityLink> city_links;
    for (const Out& o : p.out) {
      w.links.push_back(o.link);
      city_links.push_back({o.bearing, o.bridge});
    }
    w.options.edges = p.edges;
    w.options.links = std::move(city_links);
    out.places.push_back(std::move(w));
  }
  for (const LinkDraft& l : links) out.links.push_back(lay_link(seed, l, places[idx(l.a)], places[idx(l.b)]));
  return out;
}

City world_city(const CityWorld& world, int place, std::span<const LandmarkWant> wants, CityOptions options) {
  const WorldPlace& p = world.places[idx(place)];
  if (p.options.edges) options.edges = p.options.edges;
  if (p.options.links) options.links = p.options.links;
  return generate_city(p.seed, p.size, std::nullopt, wants, options);
}

RegionAround region_around(const CityWorld& world, int place, double reach) {
  const WorldPlace& me = world.places[idx(place)];
  RegionAround out;
  for (const WorldPlace& p : world.places) {
    if (p.id == place || !(dhypot(p.x - me.x, p.z - me.z) < reach + 4000)) continue;
    const PlaceGround g = place_ground(p);
    const Draws D(p.seed, "skyline");
    const double u = D.u("top");
    const double top = p.kind == PlaceKind::metro ? 200 + 120 * u : p.kind == PlaceKind::city ? 90 + 70 * u : p.kind == PlaceKind::industrial ? 20 + 12 * u : 16 + 14 * u;
    out.places.push_back({p.id, settlement_of(p.kind), p.x - me.x, p.z - me.z, g.core, g.land, top, p.seed});
  }
  for (const WorldLink& l : world.links) {
    const Path& path = *l.path;
    bool within = false;
    for (int i = 0; i < path.length && !within; i += 50) within = dhypot(path.x[idx(i)] - me.x, path.z[idx(i)] - me.z) < reach;
    if (!within) continue;
    const bool back = l.b == place;
    const int n = path.length;
    AroundRoad r;
    r.x.resize(idx(n));
    r.z.resize(idx(n));
    r.y.resize(idx(n));
    for (int i = 0; i < n; ++i) {
      const int k = back ? n - 1 - i : i;
      r.x[idx(i)] = path.x[idx(k)] - me.x;
      r.z[idx(i)] = path.z[idx(k)] - me.z;
      r.y[idx(i)] = l.y[idx(k)];
    }
    r.link = l.id;
    r.portal = l.a == place ? l.at[0] : l.b == place ? l.at[1] : -1;
    r.bridge = l.kind == LinkKind::bridge;
    out.roads.push_back(std::move(r));
  }
  return out;
}

int place_at(const CityWorld& world, double x, double z) {
  int best = -1;
  double bd = kInf;
  for (const WorldPlace& p : world.places) {
    const double d = dhypot(x - p.x, z - p.z) / (place_ground(p).land + 600);
    if (d < 1 && d < bd) {
      bd = d;
      best = p.id;
    }
  }
  return best;
}

}  // namespace keel
