// packages/city/src/junctions.ts: kerb returns, boxes, crossings, and the streets read at any point.
#include <algorithm>
#include <cmath>
#include <span>
#include <tuple>

#include "keel/city.hpp"
#include "shared.hpp"

namespace keel {
using namespace city_detail;

namespace {

constexpr double kKerbReturn[] = {12, 8, 6, 3, 10, 14};
constexpr int kSize[] = {3, 2, 1, 0, 3, 4};
int size_of(RoadClass c) { return kSize[static_cast<int>(c)]; }

std::vector<double> arm_line(const RoadEdge& e, bool at_start, int n = 60) {
  const Path& p = *e.path;
  const int L = p.length, m = std::min(L, n + 1);
  std::vector<double> out(idx(m * 2));
  for (int k = 0; k < m; ++k) {
    const int i = at_start ? k : L - 1 - k;
    out[idx(k * 2)] = p.x[idx(i)];
    out[idx(k * 2 + 1)] = p.z[idx(i)];
  }
  return out;
}

double line_dist(const std::vector<double>& line, double x, double z) {
  double best = kInf;
  for (std::size_t k = 2; k < line.size(); k += 2) {
    const double ax = line[k - 2], az = line[k - 1], ex = line[k] - ax, ez = line[k + 1] - az, e2 = or_one(ex * ex + ez * ez);
    const double t = js::max(0, js::min(1, ((x - ax) * ex + (z - az) * ez) / e2)), qx = x - ax - ex * t, qz = z - az - ez * t;
    const double d = qx * qx + qz * qz;
    if (d < best) best = d;
  }
  return std::sqrt(best);
}

}  // namespace

double kerb_return(RoadClass cls) { return kKerbReturn[static_cast<int>(cls)]; }

double Streets::group(const Shape& s, int g, double x, double z) const {
  double d = kInf;
  for (std::size_t i = 0; i < s.j.arms.size(); ++i) {
    if (s.j.arms[i].group == g) d = js::min(d, line_dist(s.lines[i], x, z) - s.j.arms[i].half);
  }
  return d;
}

double Streets::fillet(const Shape& s, double x, double z) const {
  const double px = x - s.j.x, pz = z - s.j.z;
  double best = kInf;
  for (const JunctionCorner& c : s.j.corners) {
    const JunctionArm& A = s.j.arms[idx(c.a)];
    const JunctionArm& B = s.j.arms[idx(c.b)];
    if (A.dx * pz - A.dz * px > 0 || px * B.dz - pz * B.dx > 0) continue;
    const double a = group(s, A.group, x, z), b = group(s, B.group, x, z), r = c.r;
    const double f = a < r && b < r ? r - std::sqrt((r - a) * (r - a) + (r - b) * (r - b)) : js::min(a, b);
    if (f < best) best = f;
  }
  return best;
}

Streets::Streets(const Network& net) : Streets(net.graph, net.field) {}

Streets::Streets(std::shared_ptr<const RoadGraph> graph, std::shared_ptr<RoadField> field) : graph_(std::move(graph)), field_(std::move(field)) {
  if (!field_) field_ = std::make_shared<RoadField>(graph_);
  build();
}

void Streets::build() {
  const RoadGraph& g = *graph_;
  for (std::size_t ni = 0; ni < g.nodes.size(); ++ni) {
    const RoadNode& n = g.nodes[ni];
    struct End {
      const RoadEdge* e;
      bool at_start;
    };
    std::vector<End> ends;
    for (const int id : g.at[ni]) {
      const RoadEdge& e = g.edges[idx(id)];
      if (e.a == e.b) {
        if (e.a == n.id) {
          ends.push_back({&e, true});
          ends.push_back({&e, false});
        }
        continue;
      }
      ends.push_back({&e, e.a == n.id});
    }
    if (ends.size() < 3) continue;
    struct Raw {
      JunctionArm arm;
      double angle = 0;
    };
    std::vector<Raw> raw;
    for (const End& end : ends) {
      const RoadEdge& e = *end.e;
      const Path& p = *e.path;
      const int L = p.length, k = std::min(L - 1, 12), i = end.at_start ? k : L - 1 - k;
      const double dx = p.x[idx(i)] - n.x, dz = p.z[idx(i)] - n.z, l = or_one(std::sqrt(dx * dx + dz * dz));
      Raw r;
      r.arm.edge = e.id;
      r.arm.at_start = end.at_start;
      r.arm.cls = e.cls;
      r.arm.half = e.half;
      r.arm.dx = dx / l;
      r.arm.dz = dz / l;
      r.angle = datan2(dx, dz);
      raw.push_back(std::move(r));
    }
    std::stable_sort(raw.begin(), raw.end(), [](const Raw& p, const Raw& q) {
      const double d = p.angle - q.angle;
      return d != 0 ? d < 0 : p.arm.edge < q.arm.edge;
    });
    using Pair = std::tuple<double, int, int>;
    std::vector<Pair> pairs;
    const int count = static_cast<int>(raw.size());
    for (int a = 0; a < count; ++a) {
      for (int b = a + 1; b < count; ++b) {
        const double dot = raw[idx(a)].arm.dx * raw[idx(b)].arm.dx + raw[idx(a)].arm.dz * raw[idx(b)].arm.dz;
        if (dot < -0.82) pairs.emplace_back(dot, a, b);
      }
    }
    std::stable_sort(pairs.begin(), pairs.end());
    int groups = 0;
    for (const auto& [dot, a, b] : pairs) {
      if (raw[idx(a)].arm.group < 0 && raw[idx(b)].arm.group < 0) {
        raw[idx(a)].arm.group = groups;
        raw[idx(b)].arm.group = groups;
        groups += 1;
      }
    }
    for (Raw& a : raw) {
      if (a.arm.group < 0) a.arm.group = groups++;
    }
    Shape shape;
    shape.j.node = n.id;
    shape.j.x = n.x;
    shape.j.z = n.z;
    for (int i = 0; i < count; ++i) {
      const int bi = (i + 1) % count;
      const Raw& A = raw[idx(i)];
      const Raw& B = raw[idx(bi)];
      if (A.arm.group == B.arm.group || bi == i) continue;
      const double gap = std::fmod(B.angle - A.angle + kPi * 4, kPi * 2);
      if (gap <= 0.05 || gap > 2.97) continue;
      const RoadClass small = size_of(A.arm.cls) < size_of(B.arm.cls) ? A.arm.cls : B.arm.cls;
      const double sn = std::fabs(A.arm.dx * B.arm.dz - A.arm.dz * B.arm.dx);
      shape.j.corners.push_back({i, bi, kerb_return(small) * js::max(0.5, js::min(1, gap > kPi / 2 ? 1 : sn))});
    }
    bool highway = false;
    double widest = -kInf;
    for (const Raw& a : raw) {
      shape.j.arms.push_back(a.arm);
      shape.lines.push_back(arm_line(g.edges[idx(a.arm.edge)], a.arm.at_start));
      highway = highway || a.arm.cls == RoadClass::highway;
      widest = js::max(widest, a.arm.half);
    }
    double top = -kInf;
    std::vector<JunctionArm> arms = shape.j.arms;
    for (int i = 0; i < count; ++i) {
      JunctionArm& A = arms[idx(i)];
      const std::vector<double>& line = shape.lines[idx(i)];
      const int L = static_cast<int>(line.size()) / 2 - 1;
      double box = 0;
      for (double s = 0; s <= L; s += 0.5) {
        const int k = std::min(L - 1, static_cast<int>(std::floor(s)));
        const double t = s - k;
        const double x0 = read(line, k * 2), z0 = read(line, k * 2 + 1), x1 = read(line, k * 2 + 2), z1 = read(line, k * 2 + 3);
        const double ex = x1 - x0, ez = z1 - z0, el = or_one(std::sqrt(ex * ex + ez * ez)), nx = ez / el, nz = -ex / el;
        const double cx = x0 + ex * t, cz = z0 + ez * t;
        bool clear = true;
        for (const double side : {-1.0, 1.0}) {
          const double kx = cx + nx * side * (A.half + 0.05), kz = cz + nz * side * (A.half + 0.05);
          if (fillet(shape, kx, kz) < 0) clear = false;
          for (int o = 0; o < groups && clear; ++o) {
            if (o != A.group && group(shape, o, kx, kz) < 0.5) clear = false;
          }
        }
        if (clear) {
          box = s;
          break;
        }
        box = s + 0.5;
      }
      box = js::max(box, std::ceil((widest + 1.5 - kCrossingGap) * 2) / 2);
      const bool crosses = !highway && A.cls != RoadClass::highway;
      A.box = box;
      if (crosses) A.crossing = std::array<double, 2>{box + kCrossingGap, box + kCrossingGap + kCrossingWidth};
      if (A.cls != RoadClass::highway) A.stop = (A.crossing ? (*A.crossing)[1] : box) + kStopGap;
      A.sight = (A.stop ? *A.stop : box) + kSight;
      top = js::max(top, js::max(A.box, A.crossing ? (*A.crossing)[1] : 0));
    }
    shape.j.arms = std::move(arms);
    shape.j.reach = top + 1;
    list_.push_back(shape.j);
    shapes_.push_back(std::move(shape));
  }
  constexpr double kCell = 64;
  for (std::size_t i = 0; i < shapes_.size(); ++i) {
    const Junction& j = shapes_[i].j;
    const double r = j.reach + 12;
    const auto x1 = static_cast<long long>(std::floor((j.x + r) / kCell)), z1 = static_cast<long long>(std::floor((j.z + r) / kCell));
    for (auto cx = static_cast<long long>(std::floor((j.x - r) / kCell)); cx <= x1; ++cx) {
      for (auto cz = static_cast<long long>(std::floor((j.z - r) / kCell)); cz <= z1; ++cz) grid_[{cx, cz}].push_back(static_cast<int>(i));
    }
  }
  for (const Junction& j : list_) {
    for (const JunctionArm& a : j.arms) {
      Ends& m = arms_of_[a.edge];
      if (a.at_start) {
        m.start_arm = a;
        m.s_node = j.node;
      } else {
        m.end_arm = a;
        m.e_node = j.node;
      }
    }
  }
}

double Streets::kerb_at(double x, double z, const std::optional<RoadAt>& at) const {
  double k = at ? std::fabs(at->d) - std::fabs(at->half) : kInf;
  constexpr double kCell = 64;
  const auto it = grid_.find({static_cast<long long>(std::floor(x / kCell)), static_cast<long long>(std::floor(z / kCell))});
  if (it == grid_.end()) return k;
  for (const int i : it->second) {
    const Shape& sh = shapes_[idx(i)];
    const double dx = x - sh.j.x, dz = z - sh.j.z, r = sh.j.reach + 12;
    if (dx * dx + dz * dz > r * r) continue;
    k = js::min(k, fillet(sh, x, z));
  }
  return k;
}

JunctionNear Streets::junction_at(int edge, double along) const {
  const auto it = arms_of_.find(edge);
  const double from_end = graph_->edges[idx(edge)].path->length - 1 - along;
  JunctionNear out;
  out.to_junction = kInf;
  if (it == arms_of_.end()) return out;
  const Ends& m = it->second;
  const std::optional<JunctionArm>& arm = m.start_arm && (!m.end_arm || along <= from_end) ? m.start_arm : m.end_arm;
  if (!arm) return out;
  out.arm = arm;
  out.node = arm->at_start ? m.s_node : m.e_node;
  out.to_junction = arm->at_start ? along : from_end;
  return out;
}

StreetAt Streets::describe(double x, double z, const RoadAt& at) const {
  const RoadEdge& e = graph_->edges[idx(at.edge)];
  const Sidewalk sw = sidewalk_of(e.cls);
  const double kerb = kerb_at(x, z, at);
  const JunctionNear near = junction_at(at.edge, at.s);
  const double along = near.to_junction, ad = std::fabs(at.d);
  const bool on_road = kerb < 0, filleted = kerb < ad - std::fabs(at.half) - 1e-6;
  const JunctionArm* arm = near.arm ? &*near.arm : nullptr;
  StreetAt out;
  out.road = at;
  out.cls = e.cls;
  out.kerb = kerb;
  out.kerb_w = sw.kerb;
  out.slab_w = sw.slab;
  out.box = arm && (along < arm->box || (filleted && on_road));
  out.crossing = arm && arm->crossing && along >= (*arm->crossing)[0] && along <= (*arm->crossing)[1] && kerb < sw.kerb + sw.slab;
  out.near_crossing = arm && arm->crossing && along >= (*arm->crossing)[0] - 2 && along <= (*arm->crossing)[1] + 2;
  const bool incoming = arm ? (arm->at_start ? at.d < 0 : at.d > 0) : false;
  out.stop = arm && arm->stop && on_road && incoming && along >= *arm->stop && along <= *arm->stop + kStopWidth;
  out.sight = arm && along < arm->sight;
  out.node = near.node;
  out.arm = near.arm;
  out.to_junction = along;
  return out;
}

std::optional<StreetAt> Streets::at(double x, double z) const {
  const auto a = field_->at(x, z);
  if (!a) return std::nullopt;
  return describe(x, z, *a);
}

std::vector<Crossing> Streets::crossings() const {
  std::vector<Crossing> out;
  for (const Junction& j : list_) {
    for (const JunctionArm& a : j.arms) {
      if (!a.crossing) continue;
      if (graph_->edges[idx(a.edge)].path->length - 1 < (*a.crossing)[1] * 2 + 6) continue;
      out.push_back({a.edge, j.node, a.at_start, (*a.crossing)[0], (*a.crossing)[1]});
    }
  }
  return out;
}

}  // namespace keel
