// packages/shapes/src/facets.ts: low-poly on purpose. A point is a corner of the welded mesh, numbered in the order the
// mesh first reaches it; moves change the triangles only.
#include <charconv>
#include <cstdint>
#include <limits>
#include <map>
#include <stdexcept>

#include "js.hpp"
#include "keel/shapes.hpp"

namespace keel::shapes {
namespace {

// (The TypeScript keys a point by its rounded coordinates as text: -0 is "0", and every NaN is one "NaN".)
std::int64_t key_of(double c) {
  if (std::isnan(c)) return std::numeric_limits<std::int64_t>::min();
  if (c == js::INF) return std::numeric_limits<std::int64_t>::max();
  if (c == -js::INF) return std::numeric_limits<std::int64_t>::min() + 1;
  return static_cast<std::int64_t>(c);
}
// (As String(x) writes the numbers a move can name: whole ones under 1e21 in full, others shortest.)
std::string number_text(double x) {
  if (std::isnan(x)) return "NaN";
  char buf[32];
  if (std::isfinite(x) && std::trunc(x) == x && std::fabs(x) < 1e21) {
    const auto r = std::to_chars(buf, buf + sizeof buf, x, std::chars_format::fixed, 0);
    return std::string(buf, r.ptr);
  }
  const auto r = std::to_chars(buf, buf + sizeof buf, x);
  return std::string(buf, r.ptr);
}
V3 sub(const V3& a, const V3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
V3 cross(const V3& a, const V3& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
V3 at(const std::vector<float>& a, std::size_t v) { return {a[v * 3], a[v * 3 + 1], a[v * 3 + 2]}; }

}  // namespace

Welded weld(const Mesh& mesh, double tolerance) {
  std::map<std::array<std::int64_t, 3>, std::uint32_t> ids;
  Welded out;
  const std::size_t n = mesh.positions.size() / 3;
  out.point_of.resize(n);
  for (std::size_t v = 0; v < n; v += 1) {
    const V3 p = at(mesh.positions, v);
    const std::array<std::int64_t, 3> key = {key_of(js::round(p[0] / tolerance)), key_of(js::round(p[1] / tolerance)), key_of(js::round(p[2] / tolerance))};
    const auto [it, fresh] = ids.try_emplace(key, static_cast<std::uint32_t>(out.points.size()));
    if (fresh) out.points.push_back(p);
    out.point_of[v] = it->second;
  }
  return out;
}

std::vector<V3> moved_points(const Welded& welded, const std::vector<PointMove>& moves) {
  std::vector<V3> out = welded.points;
  for (const PointMove& m : moves) {
    const bool whole = std::isfinite(m.point) && std::trunc(m.point) == m.point;
    if (!whole || m.point < 0 || m.point >= static_cast<double>(out.size())) {
      throw std::range_error("No point " + number_text(m.point) + " (this mesh has " + std::to_string(out.size()) + ")");
    }
    V3& p = out[static_cast<std::size_t>(m.point)];
    for (int i = 0; i < 3; i += 1) p[i] += m.by[i];
  }
  return out;
}

double reach_of(const Facets& facets) {
  std::vector<std::pair<double, V3>> sum;
  for (const PointMove& m : facets.moves) {
    auto it = sum.begin();
    while (it != sum.end() && !(it->first == m.point)) ++it;
    if (it == sum.end()) {
      sum.push_back({m.point, {0, 0, 0}});
      it = sum.end() - 1;
    }
    const V3 s = it->second;
    it->second = {s[0] + m.by[0], s[1] + m.by[1], s[2] + m.by[2]};
  }
  double out = 0;
  for (const auto& [_, v] : sum) out = js::max(out, js::hypot(v[0], v[1], v[2]));
  return out;
}

Mesh facet_mesh(const Mesh& base, const Facets& facets) {
  const Welded welded = weld(base);
  const std::vector<V3> points = moved_points(welded, facets.moves);
  const auto& point_of = welded.point_of;
  std::vector<std::uint32_t> tris;
  for (std::size_t t = 0; t < base.indices.size(); t += 3) {
    const auto a = base.indices[t], b = base.indices[t + 1], c = base.indices[t + 2];
    const auto pa = point_of[a], pb = point_of[b], pc = point_of[c];
    if (pa != pb && pb != pc && pa != pc) tris.insert(tris.end(), {a, b, c});
  }
  const auto face_normal = [&](std::size_t t) {
    const V3 &a = points[point_of[tris[t]]], &b = points[point_of[tris[t + 1]]], &c = points[point_of[tris[t + 2]]];
    return cross(sub(b, a), sub(c, a));
  };
  Mesh out;
  if (facets.flat.value_or(true)) {
    const std::size_t n = tris.size();
    out.positions.resize(n * 3);
    out.normals.resize(n * 3);
    out.indices.resize(n);
    for (std::size_t t = 0; t < n; t += 3) {
      const V3 f = face_normal(t);
      const double l = js::or1(js::hypot(f[0], f[1], f[2]));
      for (std::size_t k = 0; k < 3; k += 1) {
        const V3& p = points[point_of[tris[t + k]]];
        for (int i = 0; i < 3; i += 1) {
          out.positions[(t + k) * 3 + i] = static_cast<float>(p[i]);
          out.normals[(t + k) * 3 + i] = static_cast<float>(f[i] / l);
        }
        out.indices[t + k] = static_cast<std::uint32_t>(t + k);
      }
    }
    return out;
  }
  // (Smooth: each vertex sums the faces round its point that face the way its own normal did, area-weighted.)
  std::vector<std::vector<std::size_t>> round(points.size());
  for (std::size_t t = 0; t < tris.size(); t += 3) for (std::size_t k = 0; k < 3; k += 1) round[point_of[tris[t + k]]].push_back(t);
  const std::size_t nv = base.positions.size() / 3;
  out.positions.resize(nv * 3);
  out.normals.resize(nv * 3);
  for (std::size_t v = 0; v < nv; v += 1) {
    const V3 own = at(base.normals, v);
    V3 sum = {0, 0, 0};
    for (const std::size_t t : round[point_of[v]]) {
      const V3 f = face_normal(t);
      const double l = js::or1(js::hypot(f[0], f[1], f[2]));
      if ((f[0] * own[0] + f[1] * own[1] + f[2] * own[2]) / l > 0.5) for (int i = 0; i < 3; i += 1) sum[i] += f[i];
    }
    const double l = js::hypot(sum[0], sum[1], sum[2]);
    const V3& p = points[point_of[v]];
    const bool use = l != 0 && !std::isnan(l);
    for (int i = 0; i < 3; i += 1) {
      out.positions[v * 3 + i] = static_cast<float>(p[i]);
      out.normals[v * 3 + i] = static_cast<float>(use ? sum[i] / l : own[i]);
    }
  }
  out.indices = tris;
  return out;
}

}  // namespace keel::shapes
