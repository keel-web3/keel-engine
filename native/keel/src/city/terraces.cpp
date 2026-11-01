// packages/city/src/terraces.ts: a block's ground graded to the pavements round it.
#include <algorithm>
#include <cmath>
#include <map>
#include <utility>

#include "keel/city.hpp"
#include "shared.hpp"
#include "terrace.hpp"

namespace keel {
using namespace city_detail;

namespace {

constexpr double kSpacing = 2, kBow = 24, kNear = 0.5;

struct Piece {
  const RoadEdge* e;
  bool fwd;
};
using Pieces = std::vector<Piece>;

std::optional<Pieces> roads_between(const RoadGraph& g, const TerraceIndex& ix, int a, int b) {
  const auto direct = ix.between.find({a, b});
  if (direct != ix.between.end() && !direct->second.empty()) {
    const RoadEdge* e = direct->second[0];
    for (const RoadEdge* q : direct->second) {
      if (q->path->length < e->path->length) e = q;
    }
    return Pieces{{e, e->a == a}};
  }
  std::optional<Pieces> best;
  double len = kInf;
  for (const RoadEdge& e : g.edges) {
    if (e.a != a && e.b != a) continue;
    const int m = e.a == a ? e.b : e.a;
    const auto it = ix.between.find({m, b});
    if (it == ix.between.end()) continue;
    for (const RoadEdge* f : it->second) {
      if (f == &e) continue;
      const int l = e.path->length + f->path->length;
      if (l < len) {
        len = l;
        best = Pieces{{&e, e.a == a}, {f, f->a == m}};
      }
    }
  }
  return best;
}

}  // namespace

TerraceIndex::TerraceIndex(const RoadGraph& g) {
  for (const RoadNode& n : g.nodes) node[{n.x, n.z}] = n.id;
  for (const RoadEdge& e : g.edges) {
    between[{e.a, e.b}].push_back(&e);
    between[{e.b, e.a}].push_back(&e);
  }
}

std::optional<Terrace> terrace_of(const TerraceRoads& roads, const TerraceIndex& ix, const Block& block) {
  const RoadGraph& g = *roads.graph;
  const auto& q = block.corners;
  if (q.size() < 3) return std::nullopt;
  const int count = static_cast<int>(q.size());
  double gx = 0, gz = 0;
  for (const auto& c : q) {
    gx += c[0] / count;
    gz += c[1] / count;
  }
  std::vector<std::optional<Pieces>> pieces;
  for (int k = 0; k < count; ++k) {
    const auto& A = q[idx(k)];
    const auto& B = q[idx((k + 1) % count)];
    const auto a = ix.node.find({A[0], A[1]}), b = ix.node.find({B[0], B[1]});
    pieces.push_back(a != ix.node.end() && b != ix.node.end() ? roads_between(g, ix, a->second, b->second) : std::nullopt);
  }
  const auto reach_of = [&](int k) {
    const auto& p = pieces[idx((k + count) % count)];
    if (!p) return 8.0;
    double m = -kInf;
    for (const Piece& x : *p) m = js::max(m, sidewalk_reach(x.e->cls, x.e->half));
    return m;
  };
  Terrace out;
  out.block = block.id;
  for (int k = 0; k < count; ++k) {
    const double ax = q[idx(k)][0], az = q[idx(k)][1], bx = q[idx((k + 1) % count)][0], bz = q[idx((k + 1) % count)][1];
    std::vector<double> xs, zs, ys;
    const auto push = [&](double x, double z, double y) {
      xs.push_back(x);
      zs.push_back(z);
      ys.push_back(y);
    };
    if (const auto& p = pieces[idx(k)]) {
      double total = 0;
      for (const Piece& x : *p) total += x.e->path->length - 1;
      const double clear0 = reach_of(k - 1), clear1 = reach_of(k + 1);
      double run = 0;
      for (const Piece& x : *p) {
        const RoadEdge& e = *x.e;
        const double L = e.path->length - 1, reach = sidewalk_reach(e.cls, e.half);
        const PathPoint m0 = point_at(*e.path, L / 2, reach), m1 = point_at(*e.path, L / 2, -reach);
        const double e0 = (m0.x - gx) * (m0.x - gx) + (m0.z - gz) * (m0.z - gz), e1 = (m1.x - gx) * (m1.x - gx) + (m1.z - gz) * (m1.z - gz);
        const double sign = e0 <= e1 ? 1 : -1;
        const int n = std::max(1, static_cast<int>(js_round(L / kSpacing)));
        for (int i = 0; i <= n; ++i) {
          const double along = run + (L * i) / n;
          if (along < clear0 || along > total - clear1) continue;
          const double s = x.fwd ? (L * i) / n : L - (L * i) / n;
          const PathPoint pt = point_at(*e.path, s, sign * reach);
          push(pt.x, pt.z, roads.road_at(e.id, s));
        }
        run += L;
      }
    }
    if (xs.size() < 2) {
      xs.clear();
      zs.clear();
      ys.clear();
      const double L = dhypot(bx - ax, bz - az);
      const int n = std::max(2, static_cast<int>(js_round(L / kSpacing)));
      for (int i = 1; i < n; ++i) {
        const double cx = ax + ((bx - ax) * i) / n, cz = az + ((bz - az) * i) / n;
        const auto at = roads.field->at(cx, cz);
        if (!at) continue;
        const RoadEdge& e = g.edges[idx(at->edge)];
        const double reach = sidewalk_reach(e.cls, e.half);
        const PathPoint p0 = point_at(*e.path, at->s, reach), p1 = point_at(*e.path, at->s, -reach);
        const double e0 = (p0.x - gx) * (p0.x - gx) + (p0.z - gz) * (p0.z - gz), e1 = (p1.x - gx) * (p1.x - gx) + (p1.z - gz) * (p1.z - gz);
        const PathPoint& pt = e0 <= e1 ? p0 : p1;
        push(pt.x, pt.z, roads.road_at(at->edge, at->s));
      }
    }
    if (xs.empty()) continue;
    TerraceSide side;
    side.x = std::move(xs);
    side.z = std::move(zs);
    side.y = std::move(ys);
    side.ax = ax;
    side.az = az;
    side.ex = bx - ax;
    side.ez = bz - az;
    side.l2 = or_one(side.ex * side.ex + side.ez * side.ez);
    out.sides.push_back(std::move(side));
  }
  if (out.sides.empty()) return std::nullopt;
  return out;
}

double Terrace::at(double x, double z) const {
  double sw = 0, sy = 0;
  for (const TerraceSide& S : sides) {
    const std::vector<double>& X = S.x;
    const std::vector<double>& Z = S.z;
    const std::vector<double>& Y = S.y;
    const int last = static_cast<int>(X.size()) - 1;
    const double t = js::max(0, js::min(1, ((x - S.ax) * S.ex + (z - S.az) * S.ez) / S.l2));
    int i = static_cast<int>(js_round(t * last));
    const auto dist = [&](int n) { return (X[idx(n)] - x) * (X[idx(n)] - x) + (Z[idx(n)] - z) * (Z[idx(n)] - z); };
    double best = dist(i);
    for (;;) {
      if (i > 0) {
        const double e = dist(i - 1);
        if (e < best) {
          i -= 1;
          best = e;
          continue;
        }
      }
      break;
    }
    for (;;) {
      if (i < last) {
        const double e = dist(i + 1);
        if (e < best) {
          i += 1;
          best = e;
          continue;
        }
      }
      break;
    }
    double dd = best, y = Y[idx(i)];
    for (int side = -1; side <= 1; side += 2) {
      const int j = i + side;
      if (j < 0 || j > last) continue;
      const double ux = X[idx(j)] - X[idx(i)], uz = Z[idx(j)] - Z[idx(i)], l2 = ux * ux + uz * uz;
      if (l2 <= 0) continue;
      const double f = ((x - X[idx(i)]) * ux + (z - Z[idx(i)]) * uz) / l2;
      if (f <= 0) continue;
      const double g = f < 1 ? f : 1, ex = X[idx(i)] + ux * g - x, ez = Z[idx(i)] + uz * g - z, e2 = ex * ex + ez * ez;
      if (e2 < dd) {
        dd = e2;
        y = Y[idx(i)] + (Y[idx(j)] - Y[idx(i)]) * g;
      }
    }
    const double w = 1 / (dd > kNear * kNear ? dd : kNear * kNear);
    sw += w;
    sy += w * y;
  }
  return sy / sw;
}

int lay_terrace(HeightGrid& land, LockGrid& lock, const Block& block, const Terrace& t) {
  const auto& q = block.corners;
  double x0 = kInf, z0 = kInf, x1 = -kInf, z1 = -kInf, gx = 0, gz = 0;
  const double n = static_cast<double>(q.size());
  for (const auto& c : q) {
    x0 = js::min(x0, c[0]);
    z0 = js::min(z0, c[1]);
    x1 = js::max(x1, c[0]);
    z1 = js::max(z1, c[1]);
    gx += c[0] / n;
    gz += c[1] / n;
  }
  const int i0 = static_cast<int>(js::max(0, std::floor((x0 - kBow - land.x0) / land.cell))), i1 = static_cast<int>(js::min(land.w - 1, std::ceil((x1 + kBow - land.x0) / land.cell)));
  const int j0 = static_cast<int>(js::max(0, std::floor((z0 - kBow - land.z0) / land.cell))), j1 = static_cast<int>(js::min(land.h - 1, std::ceil((z1 + kBow - land.z0) / land.cell)));
  const int ci = static_cast<int>(js_round((gx - land.x0) / land.cell)), cj = static_cast<int>(js_round((gz - land.z0) / land.cell));
  int seed = -1;
  for (int r = 0; r <= 12 && seed < 0; ++r) {
    for (int dj = -r; dj <= r && seed < 0; ++dj) {
      for (int di = -r; di <= r; ++di) {
        if (std::max(std::abs(di), std::abs(dj)) != r) continue;
        const int i = ci + di, j = cj + dj;
        if (i < i0 || i > i1 || j < j0 || j > j1) continue;
        if (!lock[idx(j * land.w + i)]) {
          seed = j * land.w + i;
          break;
        }
      }
    }
  }
  if (seed < 0) return 0;
  const int W = land.w, bw = i1 - i0 + 1, bh = j1 - j0 + 1;
  std::vector<std::uint8_t> near(idx(bw * bh));
  std::vector<int> cells, stack{seed};
  lock[idx(seed)] = 2;
  while (!stack.empty()) {
    const int k = stack.back();
    stack.pop_back();
    const int i = k % W, j = (k - i) / W;
    cells.push_back(k);
    near[idx((j - j0) * bw + (i - i0))] = 3;
    if (i > i0 && !lock[idx(k - 1)]) {
      lock[idx(k - 1)] = 2;
      stack.push_back(k - 1);
    }
    if (i < i1 && !lock[idx(k + 1)]) {
      lock[idx(k + 1)] = 2;
      stack.push_back(k + 1);
    }
    if (j > j0 && !lock[idx(k - W)]) {
      lock[idx(k - W)] = 2;
      stack.push_back(k - W);
    }
    if (j < j1 && !lock[idx(k + W)]) {
      lock[idx(k + W)] = 2;
      stack.push_back(k + W);
    }
  }
  const auto at = [&](int a, int b) { return a < 0 || b < 0 || a >= bw || b >= bh ? 0 : static_cast<int>(near[idx(b * bw + a)]); };
  for (int b = 0; b < bh; ++b) {
    for (int a = 0; a < bw; ++a) {
      const std::size_t k = idx(b * bw + a);
      if (near[k]) near[k] = static_cast<std::uint8_t>(std::min({static_cast<int>(near[k]), at(a - 1, b) + 1, at(a, b - 1) + 1, at(a - 1, b - 1) + 1, at(a + 1, b - 1) + 1}));
    }
  }
  for (int b = bh - 1; b >= 0; --b) {
    for (int a = bw - 1; a >= 0; --a) {
      const std::size_t k = idx(b * bw + a);
      if (near[k]) near[k] = static_cast<std::uint8_t>(std::min({static_cast<int>(near[k]), at(a + 1, b) + 1, at(a, b + 1) + 1, at(a + 1, b + 1) + 1, at(a - 1, b + 1) + 1}));
    }
  }
  std::vector<int> mixed;
  for (const int k : cells) {
    const int i = k % W, j = (k - i) / W;
    if (near[idx((j - j0) * bw + (i - i0))] < 3 || ((i | j) & 1) == 0) land.data[idx(k)] = static_cast<float>(t.at(cell_x(land, i), cell_z(land, j)));
    else mixed.push_back(k);
  }
  const auto cell = [&](int k) { return k >= 0 && idx(k) < land.data.size() ? static_cast<double>(land.data[idx(k)]) : kNaN; };
  for (const int k : mixed) {
    const int i = k % W, j = (k - i) / W, ia = i & ~1, ja = j & ~1, ib = i & 1 ? ia + 2 : ia, jb = j & 1 ? ja + 2 : ja;
    const double a = cell(ja * W + ia), b = cell(ja * W + ib), c = cell(jb * W + ia), e = cell(jb * W + ib);
    const double fu = (i - ia) / 2.0, fv = (j - ja) / 2.0;
    land.data[idx(k)] = static_cast<float>((a * (1 - fu) + b * fu) * (1 - fv) + (c * (1 - fu) + e * fu) * fv);
  }
  return static_cast<int>(cells.size());
}

}  // namespace keel
