// packages/shapes/src/mesh.ts: the builders every shape is made from. C++ doesn't promise the order of arguments in
// one call, so where the TypeScript makes vertices inside an argument list they are made into names first, in its order.
#include <algorithm>

#include "js.hpp"
#include "keel/shapes.hpp"

namespace keel::shapes {

int sides_at(Detail detail) {
  if (!detail.sides) return DETAIL_SIDES[static_cast<std::size_t>(js::max(0, js::min(MAX_DETAIL, js::round(detail.value))))];
  return static_cast<int>(js::max(3, js::min(256, js::round(detail.value))));
}
int sides_part(Detail detail, double over) { return static_cast<int>(js::max(1, js::round(sides_at(detail) / over))); }

std::uint32_t MeshBuilder::vert(double x, double y, double z, double nx, double ny, double nz) {
  const double l = js::or1(js::hypot(nx, ny, nz));
  p.insert(p.end(), {x, y, z});
  n.insert(n.end(), {nx / l, ny / l, nz / l});
  return static_cast<std::uint32_t>(p.size() / 3 - 1);
}
void MeshBuilder::tri(std::uint32_t a, std::uint32_t b, std::uint32_t c) {
  if (a != b && b != c && a != c) i.insert(i.end(), {a, b, c});
}
void MeshBuilder::quad(std::uint32_t a, std::uint32_t b, std::uint32_t c, std::uint32_t d) {
  tri(a, b, c);
  tri(a, c, d);
}
Mesh MeshBuilder::done() const {
  Mesh m;
  m.positions.assign(p.begin(), p.end());
  m.normals.assign(n.begin(), n.end());
  m.indices = i;
  return m;
}

// ---------------------------------------------------------------- profiles turned round y

Profile line(V2 a, V2 b, int steps) {
  const double dr = b[0] - a[0], dy = b[1] - a[1], l = js::or1(js::hypot(dr, dy));
  Profile out;
  for (int s = 0; s <= steps; s += 1) out.push_back({a[0] + (dr * s) / steps, a[1] + (dy * s) / steps, dy / l, -dr / l});
  return out;
}

Profile arc(double cr, double cy, double radius, double a0, double a1, int steps, bool inward) {
  Profile out;
  const double k = inward ? -1 : 1;
  for (int s = 0; s <= steps; s += 1) {
    const double a = a0 + ((a1 - a0) * s) / steps, c = js::cos(a), sn = js::sin(a);
    out.push_back({js::max(0, cr + radius * c), cy + radius * sn, k * c, k * sn});
  }
  return out;
}

void revolve(MeshBuilder& b, const std::vector<Profile>& segments, int sides) {
  for (const Profile& seg : segments) {
    std::vector<std::uint32_t> prev;
    for (const auto& [r, y, nr, ny] : seg) {
      std::vector<std::uint32_t> ring;
      if (r < 1e-9) {
        const std::uint32_t v = b.vert(0, y, 0, 0, ny >= 0 ? 1 : -1, 0);
        ring.assign(static_cast<std::size_t>(sides) + 1, v);
      } else {
        for (int k = 0; k <= sides; k += 1) {
          const double t = (static_cast<double>(k) / sides) * js::PI * 2, c = js::cos(t), s = js::sin(t);
          ring.push_back(b.vert(r * c, y, r * s, nr * c, ny, nr * s));
        }
      }
      if (!prev.empty()) for (int k = 0; k < sides; k += 1) b.quad(prev[k], ring[k], ring[k + 1], prev[k + 1]);
      prev = std::move(ring);
    }
  }
}

// ---------------------------------------------------------------- boxes

void rounded_box(MeshBuilder& b, double hx, double hy, double hz, double round, int steps) {
  const double r = js::max(0, js::min({round, hx, hy, hz}));
  const int n = r > 0 ? std::max(2, steps) : 1;
  const V3 half = {hx, hy, hz}, core = {hx - r, hy - r, hz - r};
  static constexpr int FACES[6][3] = {{0, 1, 2}, {0, 2, 1}, {1, 0, 2}, {1, 2, 0}, {2, 0, 1}, {2, 1, 0}};
  for (const auto& [axis, u, v] : FACES) {
    for (const double sign : {1.0, -1.0}) {
      std::vector<std::uint32_t> grid;
      for (int j = 0; j <= n; j += 1) {
        for (int i = 0; i <= n; i += 1) {
          V3 q = {0, 0, 0};
          q[axis] = sign * half[axis];
          q[u] = (-1 + (2.0 * i) / n) * half[u];
          q[v] = (-1 + (2.0 * j) / n) * half[v];
          V3 inner, d, nrm, pos;
          for (int k = 0; k < 3; k += 1) inner[k] = js::max(-core[k], js::min(core[k], q[k]));
          for (int k = 0; k < 3; k += 1) d[k] = q[k] - inner[k];
          const double dl = js::or1(js::hypot(d[0], d[1], d[2]));
          for (int k = 0; k < 3; k += 1) nrm[k] = r > 0 ? d[k] / dl : (k == axis ? sign : 0);
          for (int k = 0; k < 3; k += 1) pos[k] = r > 0 ? inner[k] + nrm[k] * r : q[k];
          grid.push_back(b.vert(pos[0], pos[1], pos[2], nrm[0], nrm[1], nrm[2]));
        }
      }
      // (u x v is +axis for an even permutation; flip the winding to keep it outward.)
      const bool even = (axis + 1) % 3 == u;
      const bool flip = (sign > 0) != even;
      for (int j = 0; j < n; j += 1) {
        for (int i = 0; i < n; i += 1) {
          const auto a = grid[j * (n + 1) + i], c = grid[j * (n + 1) + i + 1], d = grid[(j + 1) * (n + 1) + i + 1], e = grid[(j + 1) * (n + 1) + i];
          if (flip) b.quad(a, e, d, c);
          else b.quad(a, c, d, e);
        }
      }
    }
  }
}

// ---------------------------------------------------------------- polygons extruded

double area2(const std::vector<V2>& poly) {
  double s = 0;
  for (std::size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i, i += 1) s += poly[j][0] * poly[i][1] - poly[i][0] * poly[j][1];
  return s;
}

std::vector<std::uint32_t> triangulate(const std::vector<V2>& poly) {
  std::vector<std::uint32_t> left, out;
  for (std::uint32_t k = 0; k < poly.size(); k += 1) left.push_back(k);
  const auto cross = [](const V2& a, const V2& b, const V2& c) { return (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]); };
  const auto inside = [&](const V2& p, const V2& a, const V2& b, const V2& c) { return cross(a, b, p) >= 0 && cross(b, c, p) >= 0 && cross(c, a, p) >= 0; };
  std::size_t guard = 0;
  while (left.size() > 3 && guard < poly.size() * poly.size()) {
    guard += 1;
    for (std::size_t k = 0; k < left.size(); k += 1) {
      const auto ia = left[(k + left.size() - 1) % left.size()], ib = left[k], ic = left[(k + 1) % left.size()];
      const V2 &a = poly[ia], &b2 = poly[ib], &c = poly[ic];
      if (cross(a, b2, c) <= 1e-12) continue;
      if (std::any_of(left.begin(), left.end(), [&](std::uint32_t m) { return m != ia && m != ib && m != ic && inside(poly[m], a, b2, c); })) continue;
      out.insert(out.end(), {ia, ib, ic});
      left.erase(left.begin() + static_cast<std::ptrdiff_t>(k));
      break;
    }
  }
  if (left.size() == 3) out.insert(out.end(), {left[0], left[1], left[2]});
  return out;
}

namespace {

V3 avg(const V3& a, const V3& b) {
  const double la = js::or1(js::hypot(a[0], a[1], a[2])), lb = js::or1(js::hypot(b[0], b[1], b[2]));
  return {a[0] / la + b[0] / lb, a[1] / la + b[1] / lb, a[2] / la + b[2] / lb};
}

}  // namespace

void extrude(MeshBuilder& b, const std::vector<V2>& polygon, double h, double taper, bool smooth) {
  std::vector<V2> poly = polygon;
  if (area2(polygon) < 0) std::reverse(poly.begin(), poly.end());
  const std::size_t n = poly.size();
  // (Polygon x, y is world x, -z here, so counter-clockwise in the polygon is counter-clockwise seen from +y.)
  const auto at = [&](std::size_t k, bool top) -> V3 {
    const double s = top ? taper : 1;
    return {poly[k % n][0] * s, top ? h : -h, -poly[k % n][1] * s};
  };
  const auto side_normal = [&](std::size_t k) -> V3 {
    const V3 a = at(k, false), c = at(k + 1, false), t = at(k, true);
    const V3 e1 = {c[0] - a[0], c[1] - a[1], c[2] - a[2]}, e2 = {t[0] - a[0], t[1] - a[1], t[2] - a[2]};
    double nx = e1[1] * e2[2] - e1[2] * e2[1], ny = e1[2] * e2[0] - e1[0] * e2[2], nz = e1[0] * e2[1] - e1[1] * e2[0];
    if (taper == 0 || js::hypot(nx, ny, nz) < 1e-12) {
      const double o0 = poly[k % n][0] + poly[(k + 1) % n][0], o1 = -(poly[k % n][1] + poly[(k + 1) % n][1]);
      nx = o0;
      ny = h * 0.5;
      nz = o1;
    }
    return {nx, ny, nz};
  };
  for (std::size_t k = 0; k < n; k += 1) {
    const V3 a = at(k, false), c = at(k + 1, false), d = at(k + 1, true), e = at(k, true);
    const V3 na = smooth ? avg(side_normal(k - 1 + n), side_normal(k)) : side_normal(k);
    const V3 nc = smooth ? avg(side_normal(k), side_normal(k + 1)) : na;
    const auto ia = b.vert(a[0], a[1], a[2], na[0], na[1], na[2]);
    const auto ic = b.vert(c[0], c[1], c[2], nc[0], nc[1], nc[2]);
    if (taper == 0) {
      const V3 m = avg(na, nc);
      const auto apex = b.vert(0, h, 0, m[0], m[1], m[2]);
      b.tri(ia, ic, apex);
    } else {
      const auto id = b.vert(d[0], d[1], d[2], nc[0], nc[1], nc[2]);
      const auto ie = b.vert(e[0], e[1], e[2], na[0], na[1], na[2]);
      b.quad(ia, ic, id, ie);
    }
  }
  const auto tris = triangulate(poly);
  std::vector<std::uint32_t> bottom;
  for (std::size_t k = 0; k < n; k += 1) {
    const V3 p = at(k, false);
    bottom.push_back(b.vert(p[0], p[1], p[2], 0, -1, 0));
  }
  for (std::size_t t = 0; t < tris.size(); t += 3) b.tri(bottom[tris[t]], bottom[tris[t + 2]], bottom[tris[t + 1]]);
  if (taper == 0) return;
  std::vector<std::uint32_t> top;
  for (std::size_t k = 0; k < n; k += 1) {
    const V3 p = at(k, true);
    top.push_back(b.vert(p[0], p[1], p[2], 0, 1, 0));
  }
  for (std::size_t t = 0; t < tris.size(); t += 3) b.tri(top[tris[t]], top[tris[t + 1]], top[tris[t + 2]]);
}

// ---------------------------------------------------------------- swept tubes and parametric surfaces

void sweep(MeshBuilder& b, const std::vector<CurvePoint>& curve, double r, int sides) {
  const auto tangent = [](const CurvePoint& c) -> V3 {
    const V3 &u = c.u, &v = c.v;
    return {u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]};
  };
  const int caps = static_cast<int>(js::max(2, js::round(sides / 4.0)));
  struct Ring {
    V3 p, u, v, t;
    double radius, lean;
  };
  std::vector<Ring> rings;
  const CurvePoint &first = curve.front(), &last = curve.back();
  for (int s = caps; s >= 1; s -= 1) {
    const double a = (static_cast<double>(s) / caps) * (js::PI / 2);
    V3 t = tangent(first);
    for (double& c : t) c = -c;
    V3 p;
    for (int i = 0; i < 3; i += 1) p[i] = first.p[i] + t[i] * r * js::sin(a);
    rings.push_back({p, first.u, first.v, t, r * js::cos(a), js::sin(a)});
  }
  for (const CurvePoint& c : curve) rings.push_back({c.p, c.u, c.v, tangent(c), r, 0});
  for (int s = 1; s <= caps; s += 1) {
    const double a = (static_cast<double>(s) / caps) * (js::PI / 2);
    const V3 t = tangent(last);
    V3 p;
    for (int i = 0; i < 3; i += 1) p[i] = last.p[i] + t[i] * r * js::sin(a);
    rings.push_back({p, last.u, last.v, t, r * js::cos(a), js::sin(a)});
  }
  std::vector<std::uint32_t> prev;
  for (const Ring& g : rings) {
    std::vector<std::uint32_t> ring;
    const bool pole = g.radius < 1e-9;
    const std::uint32_t pv = pole ? b.vert(g.p[0], g.p[1], g.p[2], g.t[0], g.t[1], g.t[2]) : 0;
    for (int k = 0; k <= sides; k += 1) {
      if (pole) {
        ring.push_back(pv);
        continue;
      }
      const double a = (static_cast<double>(k) / sides) * js::PI * 2, c = js::cos(a), s = js::sin(a), w = js::sqrt(1 - g.lean * g.lean);
      V3 d, nn;
      for (int i = 0; i < 3; i += 1) d[i] = g.u[i] * c + g.v[i] * s;
      for (int i = 0; i < 3; i += 1) nn[i] = d[i] * w + g.t[i] * g.lean;
      ring.push_back(b.vert(g.p[0] + d[0] * g.radius, g.p[1] + d[1] * g.radius, g.p[2] + d[2] * g.radius, nn[0], nn[1], nn[2]));
    }
    if (!prev.empty()) for (int k = 0; k < sides; k += 1) b.quad(prev[k], prev[k + 1], ring[k + 1], ring[k]);
    prev = std::move(ring);
  }
}

void parametric(MeshBuilder& b, const std::function<SurfacePoint(double, double)>& at, int rows, int sides) {
  std::vector<std::uint32_t> prev;
  for (int j = 0; j <= rows; j += 1) {
    const double lat = -js::PI / 2 + (js::PI * j) / rows;
    std::vector<std::uint32_t> ring;
    for (int k = 0; k <= sides; k += 1) {
      const SurfacePoint q = at(lat, (static_cast<double>(k) / sides) * js::PI * 2);
      ring.push_back(b.vert(q.p[0], q.p[1], q.p[2], q.n[0], q.n[1], q.n[2]));
    }
    if (!prev.empty()) for (int k = 0; k < sides; k += 1) b.quad(prev[k], ring[k], ring[k + 1], prev[k + 1]);
    prev = std::move(ring);
  }
}

}  // namespace keel::shapes
