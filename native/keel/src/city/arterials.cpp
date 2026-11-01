// packages/city/src/arterials.ts: the lattice, streets, ring, spokes, freeway, bridges.
#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <stdexcept>
#include <tuple>

#include "keel/city.hpp"
#include "shared.hpp"

namespace keel {
using namespace city_detail;

namespace {

struct Line {
  std::vector<double> xs, zs;
};
struct Spoke {
  int node = -1;
  std::optional<int> link;
  double angle = 0;
  std::array<double, 2> end{};
  std::optional<Line> line;
};
struct Tee {
  int k = 0, node = 0;
};

const double kSpokeClear = 2 * sidewalk_reach(RoadClass::arterial, 7.3) + 6;
constexpr int kSharedMouth = 44, kTeeRoom = 60;
constexpr double kSpokeTurn = 160;
constexpr double kBeltGap = 230, kRampAlong = 230, kRampIn = 110, kSpur = 150, kBridgeOut = 260;
const double kRampAngle = (70 * kPi) / 180;
constexpr double kRampReach = 70;

using Shared = std::shared_ptr<const Path>;
Shared share(Path p) { return std::make_shared<const Path>(std::move(p)); }
std::vector<double> slice(const std::vector<double>& a, std::size_t from, std::size_t to) { return {a.begin() + static_cast<std::ptrdiff_t>(from), a.begin() + static_cast<std::ptrdiff_t>(to)}; }

std::array<Path, 2> split_at(const Path& p, int k) {
  const std::size_t K = idx(k);
  return {with_shape(slice(p.x, 0, K + 1), slice(p.z, 0, K + 1), false), with_shape(slice(p.x, K, p.x.size()), slice(p.z, K, p.z.size()), false)};
}

int nearest_sample(const Path& p, double x, double z) {
  int best = 0;
  double bd = kInf;
  for (int i = 0; i < p.length; ++i) {
    const double dx = p.x[idx(i)] - x, dz = p.z[idx(i)] - z, e = dx * dx + dz * dz;
    if (e < bd) {
      bd = e;
      best = i;
    }
  }
  return best;
}

template <class Radius>
Line spoke_line(const RoadNode& from, std::array<double, 2> dir, const Radius& radius_at) {
  double x = from.x, z = from.z, hx = dir[0], hz = dir[1];
  Line l{{x}, {z}};
  for (int t = 1; t < 4000; ++t) {
    const double r = std::sqrt(x * x + z * z), R = radius_at(datan2(x, z));
    if (r >= R) break;
    const double ox = x / r, oz = z / r, phi = datan2(hx * oz - hz * ox, hx * ox + hz * oz);
    if (R - r <= kSpokeTurn * std::fabs(phi) + 1) {
      const double a = js::max(-1 / kSpokeTurn, js::min(1 / kSpokeTurn, phi)), c = dcos(a), sn = dsin(a);
      const double nx = hx * c - hz * sn, nz = hx * sn + hz * c;
      hx = nx;
      hz = nz;
    }
    x += hx;
    z += hz;
    if (t % 20 == 0) {
      l.xs.push_back(x);
      l.zs.push_back(z);
    }
  }
  const double lx = l.xs.back() - x, lz = l.zs.back() - z;
  if (lx * lx + lz * lz < 100) {
    l.xs.pop_back();
    l.zs.pop_back();
  }
  l.xs.push_back(x);
  l.zs.push_back(z);
  return l;
}

Path spoke_path(const Line& line, const RoadNode& to) {
  std::vector<double> xs = line.xs, zs = line.zs;
  xs.back() = to.x;
  zs.back() = to.z;
  return path_through(xs, zs);
}

double ring_radius(const CitySite& site) { return js::min(site.core + 70, site.size / 2 - 40); }

double belt_radius(const CitySite& site, double a) {
  const Draws F(site.seed, "freeway");
  return (ring_radius(site) + kBeltGap + 50 * F.u("beltGap")) * (1 + 0.025 * dsin(2 * a + F.u("beltPhase") * kTau));
}

struct Freeway {
  const CitySite& site;
  std::vector<RoadNode>& nodes;
  std::vector<EdgeSpec>& specs;
  const std::vector<int>& ring_nodes;
  double R;
  const CityOptions& options;
  const std::vector<int>& link_ring;
  std::vector<int>& portals;
  int add_node(double x, double z) {
    const int id = static_cast<int>(nodes.size());
    nodes.push_back({id, x, z});
    return id;
  }
  void lay();
};

std::array<double, 2> polar(double a, double r) { return {dsin(a) * r, dcos(a) * r}; }
double norm_turn(double a) { return wrap_turn(a); }
double turn_gap(double a, double b) {
  const double d = std::fabs(norm_turn(a) - norm_turn(b));
  return js::min(d, kTau - d);
}

void Freeway::lay() {
  const Draws F(site.seed, "freeway");
  const double phase = F.u("beltPhase") * kTau;
  const double belt_gap = F.u("beltGap");
  const auto rb = [&](double a) { return (R + kBeltGap + 50 * belt_gap) * (1 + 0.025 * dsin(2 * a + phase)); };
  const auto dry_at = [&](double x, double z) {
    const Ground g = ground_at(site, x, z);
    return g.height > -1 && g.biome != Biome::ocean && g.biome != Biome::river;
  };
  const auto dry = [&](double a, double r) {
    const auto p = polar(a, r);
    return dry_at(p[0], p[1]);
  };
  static const std::vector<CityLink> none;
  const std::vector<CityLink>& links = options.links ? *options.links : none;
  struct Pick {
    int id = 0;
    double a = 0;
    std::optional<int> link;
  };
  std::vector<Pick> forced;
  for (std::size_t k = 0; k < link_ring.size(); ++k) {
    if (link_ring[k] >= 0) forced.push_back({link_ring[k], norm_turn(links[k].bearing), static_cast<int>(k)});
  }
  struct Cand {
    int id = 0;
    double a = 0, order = 0;
  };
  std::vector<Cand> cands;
  for (const int id : ring_nodes) {
    if (std::any_of(forced.begin(), forced.end(), [&](const Pick& f) { return f.id == id; })) continue;
    const double a = norm_turn(datan2(nodes[idx(id)].x, nodes[idx(id)].z));
    if (dry(a, rb(a)) && dry(a, rb(a) + kSpur) && dry(a, R + 40)) cands.push_back({id, a, F.u("exit", id)});
  }
  std::stable_sort(cands.begin(), cands.end(), [](const Cand& p, const Cand& q) { return p.order < q.order; });
  const int want = std::max(3 + static_cast<int>(std::floor(F.u("exits") * 3)), static_cast<int>(forced.size()));
  std::vector<Pick> picked = forced;
  for (const Cand& c : cands) {
    if (static_cast<int>(picked.size()) < want && std::all_of(picked.begin(), picked.end(), [&](const Pick& p) { return turn_gap(p.a, c.a) > 0.8; })) picked.push_back({c.id, c.a, std::nullopt});
  }
  if (picked.empty()) return;
  std::stable_sort(picked.begin(), picked.end(), [](const Pick& p, const Pick& q) { return p.a < q.a; });
  const int n = static_cast<int>(picked.size());
  const auto sweep = [&](int i) {
    const double a0 = picked[idx(i)].a, a1 = picked[idx((i + 1) % n)].a;
    if (n == 1) return 0.0;
    const double d = norm_turn(a1 - a0);
    return d == 0 || std::isnan(d) ? kTau : d;
  };
  std::vector<char> arc_ok(idx(n));
  for (int i = 0; i < n; ++i) {
    const double d = sweep(i);
    bool ok = !(d <= 0 || d > 2.4);
    if (ok) {
      for (double t = 0; t <= 1; t += 0.02) {
        const double a = picked[idx(i)].a + d * t;
        if (!dry(a, rb(a) - 25) || !dry(a, rb(a) + 25)) {
          ok = false;
          break;
        }
      }
    }
    arc_ok[idx(i)] = ok;
  }
  const auto arc_path = [&](double a0, double a1) {
    const int steps = std::max(2, static_cast<int>(std::ceil((std::fabs(a1 - a0) * rb(a0)) / 30)));
    std::vector<double> xs, zs;
    for (int k = 0; k <= steps; ++k) {
      const double a = a0 + ((a1 - a0) * k) / steps;
      const auto p = polar(a, rb(a));
      xs.push_back(p[0]);
      zs.push_back(p[1]);
    }
    return path_through(xs, zs);
  };
  using P2 = std::array<double, 2>;
  const auto bez = [](P2 p0, P2 p1, P2 p2, P2 p3) {
    std::vector<double> xs, zs;
    for (int k = 0; k <= 16; ++k) {
      const double t = k / 16.0, u = 1 - t, b0 = u * u * u, b1 = 3 * u * u * t, b2 = 3 * u * t * t, b3 = t * t * t;
      xs.push_back(b0 * p0[0] + b1 * p1[0] + b2 * p2[0] + b3 * p3[0]);
      zs.push_back(b0 * p0[1] + b1 * p1[1] + b2 * p2[1] + b3 * p3[1]);
    }
    return path_through(xs, zs);
  };
  const auto spec = [](int a, int b, RoadClass cls, Path path, double half, bool bridge, bool one_way) {
    EdgeSpec s;
    s.a = a;
    s.b = b;
    s.cls = cls;
    s.path = share(std::move(path));
    s.half = half;
    s.bridge = bridge;
    s.one_way = one_way;
    return s;
  };
  const auto free_road = [&](int a, int b, Path path) { specs.push_back(spec(a, b, RoadClass::freeway, std::move(path), kFreewayHalf, false, false)); };
  struct Exit {
    Pick p;
    double r = 0, da = 0;
    int J = 0, K = 0, plus = -1, minus = -1;
  };
  std::vector<Exit> ex;
  for (const Pick& p : picked) {
    Exit e;
    e.p = p;
    e.r = rb(p.a);
    const auto j = polar(p.a, e.r), k = polar(p.a, e.r - kRampIn);
    e.da = kRampAlong / e.r;
    e.J = add_node(j[0], j[1]);
    e.K = add_node(k[0], k[1]);
    ex.push_back(e);
  }
  for (int i = 0; i < n; ++i) {
    if (!arc_ok[idx(i)]) continue;
    Exit& e = ex[idx(i)];
    Exit& f = ex[idx((i + 1) % n)];
    const double a0 = e.p.a, a1 = e.p.a + sweep(i);
    const auto p = polar(a0 + e.da, rb(a0 + e.da)), q = polar(a1 - f.da, rb(a1 - f.da));
    e.plus = add_node(p[0], p[1]);
    f.minus = add_node(q[0], q[1]);
    free_road(e.J, e.plus, arc_path(a0, a0 + e.da));
    free_road(e.plus, f.minus, arc_path(a0 + e.da, a1 - f.da));
    free_road(f.minus, f.J, arc_path(a1 - f.da, a1));
  }
  for (const Exit& e : ex) {
    const RoadNode ring = nodes[idx(e.p.id)], K = nodes[idx(e.K)], J = nodes[idx(e.J)];
    const auto deck_over = [&](const Path& p) {
      if (!e.p.link || !links[idx(*e.p.link)].bridge) return false;
      for (const double t : {0.0, 0.5, 1.0}) {
        const int i = static_cast<int>(js_round((p.length - 1) * t));
        if (!dry_at(p.x[idx(i)], p.z[idx(i)])) return true;
      }
      return false;
    };
    const auto lay_road = [&](int a, int b, Path path) {
      const bool over = deck_over(path);
      specs.push_back(spec(a, b, RoadClass::freeway, std::move(path), kFreewayHalf, over, false));
    };
    {
      const double xs[] = {ring.x, K.x}, zs[] = {ring.z, K.z};
      lay_road(e.p.id, e.K, path_through(xs, zs));
    }
    {
      const double xs[] = {K.x, J.x}, zs[] = {K.z, J.z};
      lay_road(e.K, e.J, path_through(xs, zs));
    }
    const auto s = polar(e.p.a, e.r + kSpur);
    const int end = add_node(s[0], s[1]);
    {
      const double xs[] = {J.x, s[0]}, zs[] = {J.z, s[1]};
      lay_road(e.J, end, path_through(xs, zs));
    }
    if (e.p.link) portals[idx(*e.p.link)] = end;
    const P2 out{dsin(e.p.a), dcos(e.p.a)};
    const auto ramp = [&](int node, double toward, bool onto) {
      const RoadNode M = nodes[idx(node)];
      const double am = e.p.a + toward * e.da;
      const P2 tang{dcos(am) * toward, -dsin(am) * toward};
      const P2 side{dcos(e.p.a) * toward, -dsin(e.p.a) * toward};
      const double ca = dcos(kRampAngle), sa = dsin(kRampAngle);
      const P2 out_m{dsin(am), dcos(am)};
      const P2 d1{out[0] * ca + side[0] * sa, out[1] * ca + side[1] * sa};
      const P2 d2{tang[0] * ca + out_m[0] * sa, tang[1] * ca + out_m[1] * sa};
      const P2 k0{K.x, K.z}, k1{K.x + d1[0] * kRampReach, K.z + d1[1] * kRampReach};
      const P2 m0{M.x, M.z}, m1{M.x - d2[0] * kRampReach, M.z - d2[1] * kRampReach};
      if (onto) specs.push_back(spec(e.K, node, RoadClass::ramp, bez(k0, k1, m1, m0), kRampHalf, false, true));
      else specs.push_back(spec(node, e.K, RoadClass::ramp, bez(m0, m1, k1, k0), kRampHalf, false, true));
    };
    if (e.plus >= 0) ramp(e.plus, 1, true);
    if (e.minus >= 0) ramp(e.minus, -1, false);
  }

  const int count = options.bridges ? *options.bridges : (F.u("bridge") < 0.18 ? 1 : 0);
  if (count <= 0 || n < 2) return;
  std::vector<int> wet_arcs;
  for (int i = 0; i < n; ++i) {
    if (!arc_ok[idx(i)] && sweep(i) > 0.4 && sweep(i) <= 3.9) wet_arcs.push_back(i);
  }
  std::stable_sort(wet_arcs.begin(), wet_arcs.end(), [&](int p, int q) {
    const double d = sweep(p) - sweep(q);
    return d != 0 ? d < 0 : p < q;
  });
  const auto over = [&](double a0, double d, double t) {
    const double a = a0 + d * t, b = dsin(kPi * t);
    return polar(a, rb(a) + kBridgeOut * b * b);
  };
  const auto span = [&](double a0, double d, double t0, double t1) {
    const int steps = std::max(2, static_cast<int>(std::ceil((d * (t1 - t0) * (rb(a0) + kBridgeOut)) / 30)));
    std::vector<double> xs, zs;
    for (int k = 0; k <= steps; ++k) {
      const auto p = over(a0, d, t0 + ((t1 - t0) * k) / steps);
      xs.push_back(p[0]);
      zs.push_back(p[1]);
    }
    return path_through(xs, zs);
  };
  const auto deck = [&](int a, int b, Path path) { specs.push_back(spec(a, b, RoadClass::freeway, std::move(path), kFreewayHalf, true, false)); };
  int made = 0;
  for (const int i : wet_arcs) {
    if (made >= count) break;
    const Exit& e = ex[idx(i)];
    const Exit& f = ex[idx((i + 1) % n)];
    const double a0 = e.p.a, d = sweep(i);
    if (d > 2.2 && count - made >= 2) {
      struct Mid {
        int id;
        double a;
      };
      std::vector<Mid> mids;
      for (const int id : ring_nodes) {
        if (std::any_of(picked.begin(), picked.end(), [&](const Pick& p) { return p.id == id; })) continue;
        mids.push_back({id, norm_turn(datan2(nodes[idx(id)].x, nodes[idx(id)].z))});
      }
      std::stable_sort(mids.begin(), mids.end(), [&](const Mid& p, const Mid& q) {
        const double g = turn_gap(p.a, a0 + d / 2) - turn_gap(q.a, a0 + d / 2);
        return g != 0 ? g < 0 : p.id < q.id;
      });
      if (mids.empty()) continue;
      const Mid mid = mids[0];
      const double tm = norm_turn(mid.a - a0) / d;
      if (tm < 0.25 || tm > 0.75) continue;
      const auto j = over(a0, d, tm);
      const int jm = add_node(j[0], j[1]);
      const RoadNode ring = nodes[idx(mid.id)];
      deck(e.J, jm, span(a0, d, 0, tm));
      deck(jm, f.J, span(a0, d, tm, 1));
      const double xs[] = {ring.x, j[0]}, zs[] = {ring.z, j[1]};
      deck(mid.id, jm, path_through(xs, zs));
      made += 2;
    } else {
      deck(e.J, f.J, span(a0, d, 0, 1));
      made += 1;
    }
  }
}

}  // namespace

double portal_radius(const CitySite& site, double bearing) { return belt_radius(site, bearing) + kSpur; }

double city_reach(const CitySite& site) {
  const Draws F(site.seed, "freeway");
  return (ring_radius(site) + kBeltGap + 50 * F.u("beltGap")) * 1.025 + js::max(kSpur, kBridgeOut);
}

Network lay_roads(const CitySite& site, const CityOptions& options) {
  const Draws D(site.seed, "roads");
  const double s = site.spacing, cy = dcos(site.yaw), sy = dsin(site.yaw);
  const auto world = [&](double gx, double gz) { return std::array<double, 2>{gx * cy + gz * sy, -gx * sy + gz * cy}; };
  std::vector<RoadNode> nodes;
  const auto add_node = [&](double x, double z) {
    const int id = static_cast<int>(nodes.size());
    nodes.push_back({id, x, z});
    return id;
  };

  const int n = static_cast<int>(std::ceil(site.core / s));
  using IJ = std::pair<int, int>;
  std::map<IJ, int> lattice;
  std::vector<LatticeNode> lattice_list;
  std::map<IJ, std::array<double, 2>> pos;
  for (int j = -n; j <= n; ++j) {
    for (int i = -n; i <= n; ++i) {
      const auto p = world(i * s + D.flat("jx", i, j) * s * 0.14, j * s + D.flat("jz", i, j) * s * 0.14);
      if (std::sqrt(p[0] * p[0] + p[1] * p[1]) > site.core - 30) continue;
      pos[{i, j}] = p;
    }
  }
  const auto has = [&](int i, int j) { return pos.count({i, j}) > 0; };
  for (int j = -n; j <= n; ++j) {
    for (int i = -n; i <= n; ++i) {
      if (!has(i, j) || !(has(i + 1, j) || has(i - 1, j) || has(i, j + 1) || has(i, j - 1))) continue;
      const auto p = pos[{i, j}];
      const int id = add_node(p[0], p[1]);
      lattice[{i, j}] = id;
      lattice_list.push_back({i, j, id});
    }
  }
  const auto node_at = [&](int i, int j) -> std::optional<RoadNode> {
    const auto it = lattice.find({i, j});
    if (it == lattice.end()) return std::nullopt;
    return nodes[idx(it->second)];
  };

  std::vector<LatticeCell> streets;
  using Mid = std::tuple<int, int, int>;
  std::set<Mid> want_mid;
  const auto street_ends = [](int i, int j, char along) {
    return along == 'j' ? std::array<Mid, 2>{Mid{i, j, 0}, Mid{i, j + 1, 0}} : std::array<Mid, 2>{Mid{i, j, 1}, Mid{i + 1, j, 1}};
  };
  for (int j = -n; j < n; ++j) {
    for (int i = -n; i < n; ++i) {
      if (!node_at(i, j) || !node_at(i + 1, j) || !node_at(i + 1, j + 1) || !node_at(i, j + 1)) continue;
      if (D.u("street", i, j) > 0.78) {
        streets.push_back({i, j, std::nullopt});
        continue;
      }
      const char along = D.u("streetAlong", i, j) < 0.5 ? 'i' : 'j';
      for (const Mid& e : street_ends(i, j, along)) want_mid.insert(e);
      streets.push_back({i, j, CellStreet{along, -1, -1}});
    }
  }

  std::vector<EdgeSpec> specs;
  std::map<Mid, int> mids;
  const auto arterial = [&](int a, int b, Path path) {
    EdgeSpec e;
    e.a = a;
    e.b = b;
    e.cls = RoadClass::arterial;
    e.path = share(std::move(path));
    specs.push_back(std::move(e));
  };
  for (int j = -n; j <= n; ++j) {
    for (int i = -n; i <= n; ++i) {
      for (int d = 0; d <= 1; ++d) {
        const auto a = node_at(i, j), b = d == 0 ? node_at(i + 1, j) : node_at(i, j + 1);
        if (!a || !b) continue;
        const double dx = b->x - a->x, dz = b->z - a->z, len = std::sqrt(dx * dx + dz * dz);
        const double bend = D.flat("bend", i * 2 + d, j) * s * 0.05;
        const double mx = (a->x + b->x) / 2 + (dz / len) * bend, mz = (a->z + b->z) / 2 - (dx / len) * bend;
        const double xs[] = {a->x, mx, b->x}, zs[] = {a->z, mz, b->z};
        Path path = path_through(xs, zs);
        const Mid k{i, j, d};
        if (!want_mid.count(k)) {
          arterial(a->id, b->id, std::move(path));
          continue;
        }
        int best = 0;
        double bd = kInf;
        for (int q = 0; q < path.length; ++q) {
          const double ex = path.x[idx(q)] - mx, ez = path.z[idx(q)] - mz, e = ex * ex + ez * ez;
          if (e < bd) {
            bd = e;
            best = q;
          }
        }
        const int m = add_node(path.x[idx(best)], path.z[idx(best)]);
        mids[k] = m;
        auto parts = split_at(path, best);
        arterial(a->id, m, std::move(parts[0]));
        arterial(m, b->id, std::move(parts[1]));
      }
    }
  }
  for (LatticeCell& c : streets) {
    if (!c.street) continue;
    const auto ends = street_ends(c.i, c.j, c.street->along);
    const int from = mids.at(ends[0]), to = mids.at(ends[1]);
    const RoadNode a = nodes[idx(from)], b = nodes[idx(to)];
    const double wob = D.flat("streetBend", c.i, c.j) * s * 0.06;
    const double dx = b.x - a.x, dz = b.z - a.z, len = std::sqrt(dx * dx + dz * dz);
    const double mx = (a.x + b.x) / 2 + (dz / len) * wob, mz = (a.z + b.z) / 2 - (dx / len) * wob;
    const double xs[] = {a.x, mx, b.x}, zs[] = {a.z, mz, b.z};
    EdgeSpec e;
    e.a = from;
    e.b = to;
    e.cls = RoadClass::street;
    e.half = D.u("streetWidth", c.i, c.j) < 0.18 ? 4.5 : 6.2;
    e.path = share(path_through(xs, zs));
    specs.push_back(std::move(e));
    c.street->from = from;
    c.street->to = to;
  }

  const double R = ring_radius(site);
  const double ring1 = D.u("ring1"), ring2 = D.u("ring2");
  const auto radius_at = [&](double a) { return R * (1 + 0.035 * dsin(a * 3 + ring1 * 6.28) + 0.02 * dsin(a * 5 + ring2 * 6.28)); };
  std::vector<Spoke> spokes;
  const auto out = [&](const RoadNode& from, double dx, double dz) {
    Line line = spoke_line(from, {dx, dz}, radius_at);
    const double ex = line.xs.back(), ez = line.zs.back();
    Spoke sp;
    sp.node = from.id;
    sp.angle = datan2(ex, ez);
    sp.end = {ex, ez};
    sp.line = std::move(line);
    spokes.push_back(std::move(sp));
  };
  const auto r_dir = world(1, 0), f_dir = world(0, 1);
  for (int j = -n; j <= n; ++j) {
    std::vector<int> row;
    for (int q = -n; q <= n; ++q) {
      if (node_at(q, j)) row.push_back(q);
    }
    if (row.size() < 2) continue;
    out(*node_at(row.front(), j), -r_dir[0], -r_dir[1]);
    out(*node_at(row.back(), j), r_dir[0], r_dir[1]);
  }
  for (int i = -n; i <= n; ++i) {
    std::vector<int> col;
    for (int q = -n; q <= n; ++q) {
      if (node_at(i, q)) col.push_back(q);
    }
    if (col.size() < 2) continue;
    out(*node_at(i, col.front()), -f_dir[0], -f_dir[1]);
    out(*node_at(i, col.back()), f_dir[0], f_dir[1]);
  }
  std::vector<Spoke> gate_spokes;
  if (site.cell) {
    for (const Gate& g : gates_of(*site.cell, site.size)) {
      const double a = datan2(g.x, g.z), r = radius_at(a);
      Spoke sp;
      sp.node = add_node(g.x, g.z);
      sp.angle = a;
      sp.end = {dsin(a) * r, dcos(a) * r};
      gate_spokes.push_back(std::move(sp));
    }
  }
  const auto gap = [](double a, double b) {
    const double d = std::fmod(std::fabs(a - b), kPi * 2);
    return js::min(d, kPi * 2 - d);
  };
  std::vector<Spoke> kept;
  const auto clear_of = [&](double angle, double by) {
    return std::all_of(kept.begin(), kept.end(), [&](const Spoke& k) { return gap(k.angle, angle) > by; });
  };
  for (const Spoke& sp : gate_spokes) {
    if (clear_of(sp.angle, 0.1)) kept.push_back(sp);
  }
  if (!site.cell && options.links) {
    for (std::size_t k = 0; k < options.links->size(); ++k) {
      const double b = (*options.links)[k].bearing, r = radius_at(b);
      Spoke sp;
      sp.link = static_cast<int>(k);
      sp.angle = datan2(dsin(b), dcos(b));
      sp.end = {dsin(b) * r, dcos(b) * r};
      if (clear_of(sp.angle, 0.1)) kept.push_back(sp);
    }
  }
  std::stable_sort(spokes.begin(), spokes.end(), [](const Spoke& p, const Spoke& q) {
    const double d = p.angle - q.angle;
    return d != 0 ? d < 0 : p.node < q.node;
  });
  for (const Spoke& sp : spokes) {
    if (clear_of(sp.angle, 0.14)) kept.push_back(sp);
  }

  std::vector<std::optional<Path>> lines;
  for (const Spoke& sp : kept) {
    if (sp.line) lines.push_back(path_through(sp.line->xs, sp.line->zs));
    else lines.push_back(std::nullopt);
  }
  std::map<int, std::vector<Tee>> tees;
  std::vector<std::pair<int, int>> stub_list;
  std::map<int, int> stub;
  std::vector<int> laid;
  std::vector<int> grid;
  for (int q = 0; q < static_cast<int>(kept.size()); ++q) {
    if (lines[idx(q)]) grid.push_back(q);
  }
  std::stable_sort(grid.begin(), grid.end(), [&](int p, int q) {
    const int d = lines[idx(p)]->length - lines[idx(q)]->length;
    return d != 0 ? d < 0 : kept[idx(p)].node < kept[idx(q)].node;
  });
  for (const int q : grid) {
    const Path& p = *lines[idx(q)];
    const RoadNode from = nodes[idx(kept[idx(q)].node)];
    struct Hit {
      int h = 0, s = 0, k = 0;
      double d = 0;
    };
    std::optional<Hit> hit;
    for (int si = 0; si < p.length && !hit; si += 2) {
      for (const int h : laid) {
        const Path& other = *lines[idx(h)];
        const bool shared = kept[idx(h)].node == kept[idx(q)].node;
        const int k = nearest_sample(other, p.x[idx(si)], p.z[idx(si)]);
        const double ex = other.x[idx(k)] - p.x[idx(si)], ez = other.z[idx(k)] - p.z[idx(si)], d = std::sqrt(ex * ex + ez * ez);
        if (shared && si < kSharedMouth && k < kSharedMouth) continue;
        if (d < kSpokeClear) {
          hit = Hit{h, si, k, d};
          break;
        }
      }
    }
    if (!hit) {
      laid.push_back(q);
      continue;
    }
    const Path& other = *lines[idx(hit->h)];
    int best_s = hit->s, best_k = hit->k;
    double best_d = hit->d;
    for (int si = hit->s; si < p.length; ++si) {
      const int k = nearest_sample(other, p.x[idx(si)], p.z[idx(si)]);
      const double ex = other.x[idx(k)] - p.x[idx(si)], ez = other.z[idx(k)] - p.z[idx(si)], d = std::sqrt(ex * ex + ez * ez);
      if (d < best_d) {
        best_s = si;
        best_k = k;
        best_d = d;
      }
    }
    std::vector<Tee>& host = tees[hit->h];
    const bool square = std::fabs(dcos(p.yaw[idx(best_s)] - other.yaw[idx(best_k)])) < 0.5;
    const bool clean = best_d < 2 && square && !stub.count(hit->h) && best_s > kTeeRoom && best_k > kTeeRoom && other.length - best_k > kTeeRoom &&
                       std::all_of(host.begin(), host.end(), [&](const Tee& t) { return std::abs(t.k - best_k) > kTeeRoom; });
    if (!clean) continue;
    const int node = add_node(other.x[idx(best_k)], other.z[idx(best_k)]);
    host.push_back({best_k, node});
    stub[q] = node;
    stub_list.push_back({q, node});
    const double xs[] = {from.x, nodes[idx(node)].x}, zs[] = {from.z, nodes[idx(node)].z};
    lines[idx(q)] = path_through(xs, zs);
    laid.push_back(q);
  }
  struct Full {
    const Spoke* sp;
    int q;
  };
  std::vector<Full> full;
  for (int q = 0; q < static_cast<int>(kept.size()); ++q) {
    const Spoke& sp = kept[idx(q)];
    if (!sp.line || (std::find(laid.begin(), laid.end(), q) != laid.end() && !stub.count(q))) full.push_back({&sp, q});
  }
  std::stable_sort(full.begin(), full.end(), [](const Full& p, const Full& q) {
    const double d = p.sp->angle - q.sp->angle;
    return d != 0 ? d < 0 : p.sp->node < q.sp->node;
  });
  std::vector<int> ring_nodes;
  for (const Full& f : full) ring_nodes.push_back(add_node(f.sp->end[0], f.sp->end[1]));
  std::vector<double> xs, zs;
  for (std::size_t q = 0; q < full.size(); ++q) {
    const Spoke& sp = *full[q].sp;
    const Spoke& nx = *full[(q + 1) % full.size()].sp;
    double a1 = nx.angle;
    if (a1 <= sp.angle) a1 += kPi * 2;
    const int steps = std::max(2, static_cast<int>(std::ceil(((a1 - sp.angle) * R) / 40)));
    for (int k = 0; k < steps; ++k) {
      const double a = sp.angle + ((a1 - sp.angle) * k) / steps;
      if (k == 0) {
        xs.push_back(nodes[idx(ring_nodes[q])].x);
        zs.push_back(nodes[idx(ring_nodes[q])].z);
      } else {
        xs.push_back(dsin(a) * radius_at(a));
        zs.push_back(dcos(a) * radius_at(a));
      }
    }
  }
  PathOptions closed;
  closed.closed = true;
  const Path loop = path_through(xs, zs, closed);
  std::vector<int> at;
  for (const int id : ring_nodes) {
    const int best = nearest_sample(loop, nodes[idx(id)].x, nodes[idx(id)].z);
    nodes[idx(id)] = {id, loop.x[idx(best)], loop.z[idx(best)]};
    at.push_back(best);
  }
  for (std::size_t q = 0; q < at.size(); ++q) {
    const int from = at[q], to = at[(q + 1) % at.size()], L = loop.length;
    int span = (to - from + L) % L;
    if (span == 0) span = L;
    std::vector<double> px(idx(span + 1)), pz(idx(span + 1));
    for (int k = 0; k <= span; ++k) {
      px[idx(k)] = loop.x[idx((from + k) % L)];
      pz[idx(k)] = loop.z[idx((from + k) % L)];
    }
    EdgeSpec e;
    e.a = ring_nodes[q];
    e.b = ring_nodes[(q + 1) % at.size()];
    e.cls = RoadClass::highway;
    e.path = share(with_shape(std::move(px), std::move(pz), false));
    specs.push_back(std::move(e));
  }
  for (std::size_t q = 0; q < full.size(); ++q) {
    const Spoke& sp = *full[q].sp;
    const int kq = full[q].q;
    if (sp.link) continue;
    const RoadNode from = nodes[idx(sp.node)], to = nodes[idx(ring_nodes[q])];
    const double ax = to.x - from.x, az = to.z - from.z;
    if (ax * ax + az * az <= 9) continue;
    if (!sp.line) {
      const double nx = std::fabs(from.x) >= std::fabs(from.z) ? -sign(from.x) : 0, nz = nx == 0 ? -sign(from.z) : 0;
      const double lx[] = {from.x, from.x + nx * 40, to.x}, lz[] = {from.z, from.z + nz * 40, to.z};
      EdgeSpec e;
      e.a = sp.node;
      e.b = ring_nodes[q];
      e.cls = RoadClass::highway;
      e.path = share(path_through(lx, lz));
      specs.push_back(std::move(e));
      continue;
    }
    const Path line = spoke_path(*sp.line, to);
    int prev = 0, prev_node = sp.node;
    std::vector<Tee> on = tees.count(kq) ? tees[kq] : std::vector<Tee>{};
    std::stable_sort(on.begin(), on.end(), [](const Tee& p, const Tee& r) { return p.k < r.k; });
    for (const Tee& t : on) {
      nodes[idx(t.node)] = {t.node, line.x[idx(t.k)], line.z[idx(t.k)]};
      arterial(prev_node, t.node, with_shape(slice(line.x, idx(prev), idx(t.k + 1)), slice(line.z, idx(prev), idx(t.k + 1)), false));
      prev = t.k;
      prev_node = t.node;
    }
    arterial(prev_node, ring_nodes[q], prev ? with_shape(slice(line.x, idx(prev), line.x.size()), slice(line.z, idx(prev), line.z.size()), false) : line);
  }
  for (const auto& [q, node] : stub_list) {
    const RoadNode from = nodes[idx(kept[idx(q)].node)], to = nodes[idx(node)];
    const double lx[] = {from.x, to.x}, lz[] = {from.z, to.z};
    arterial(from.id, node, path_through(lx, lz));
  }

  std::vector<int> portals;
  if (options.links) portals.assign(options.links->size(), -1);
  if (!site.cell) {
    std::vector<int> link_ring;
    for (std::size_t k = 0; k < portals.size(); ++k) {
      int ring = -1;
      for (std::size_t q = 0; q < full.size(); ++q) {
        if (full[q].sp->link && *full[q].sp->link == static_cast<int>(k)) {
          ring = ring_nodes[q];
          break;
        }
      }
      link_ring.push_back(ring);
    }
    Freeway way{site, nodes, specs, ring_nodes, R, options, link_ring, portals};
    way.lay();
  }

  Network net;
  auto graph = std::make_shared<const RoadGraph>(road_graph(std::move(nodes), specs));
  net.field = std::make_shared<RoadField>(graph);
  net.graph = std::move(graph);
  net.lattice = std::move(lattice_list);
  net.streets = std::move(streets);
  net.portals = std::move(portals);
  return net;
}

}  // namespace keel
