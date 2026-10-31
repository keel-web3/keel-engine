// keel/mesh.hpp: mesh.ts's Builder, face, boxMesh, wedgeMesh, capsuleTemplate, capsuleMesh, appendWorld, lookMesh, meshBounds,
// worldsBounds, bodySpace, mergeMeshes, and clean-triangles.ts -- in the TypeScript's operation order, so every double rounds
// the same way before it becomes a float32.
#include "keel/mesh.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

#include "keel/dmath.hpp"
#include "keel/js_math.hpp"

namespace keel {
namespace {

using D3 = std::array<double, 3>;
constexpr double kInf = std::numeric_limits<double>::infinity();

// JavaScript's `x || 1` for a number: 0 and NaN become 1.
double or_one(double x) { return (x == 0 || std::isnan(x)) ? 1 : x; }
using js::max;
using js::min;

struct Builder {
  std::vector<double> p, n, a;
  std::vector<std::uint32_t> i;
  int part = 0;
  bool bounds_only = false;
  Bounds bounds{kInf, kInf, kInf, -kInf, -kInf, -kInf};

  std::uint32_t vert(const D3& pos, const D3& nrm, int slot, double u, double v) {
    if (bounds_only) {
      // Match the uploaded float32 positions exactly.
      for (int k = 0; k < 3; ++k) {
        const double q = static_cast<float>(pos[k]);
        bounds[k] = min(bounds[k], q);
        bounds[k + 3] = max(bounds[k + 3], q);
      }
      return 0;
    }
    p.insert(p.end(), pos.begin(), pos.end());
    n.insert(n.end(), nrm.begin(), nrm.end());
    a.push_back(slot);
    a.push_back(u);
    a.push_back(v);
    a.push_back(part);
    return static_cast<std::uint32_t>(p.size() / 3 - 1);
  }
  void quad(std::uint32_t qa, std::uint32_t qb, std::uint32_t qc, std::uint32_t qd) {
    if (bounds_only) return;
    i.insert(i.end(), {qa, qb, qc, qa, qc, qd});
  }
};

using Rotation = std::array<double, 2>;  // [cos yaw, sin yaw]

// A box's frame -> the world: x = c lx + s lz, z = -s lx + c lz.
D3 turn(const Rotation& r, double x, double y, double z) { return {r[0] * x + r[1] * z, y, -r[1] * x + r[0] * z}; }

// A face's surface coordinate: by the axis it faces, the other two local coordinates over the half extents.
std::array<double, 2> face_uv(int axis, const D3& l, const D3& h) {
  const D3 r{l[0] / max(1e-4, h[0]), l[1] / max(1e-4, h[1]), l[2] / max(1e-4, h[2])};
  const std::array<double, 2> f = axis == 0 ? std::array<double, 2>{r[2], r[1]} : axis == 1 ? std::array<double, 2>{r[0], r[2]} : std::array<double, 2>{r[0], r[1]};
  return {max(0, min(1, f[0] * 0.5 + 0.5)), max(0, min(1, f[1] * 0.5 + 0.5))};
}

// A convex polygon face (local corners, counter-clockwise from outside) with a flat normal.
template <std::size_t N>
void face(Builder& B, const BakeBox& box, const std::array<D3, N>& corners, const D3& local_normal, int axis, const Rotation& rotation) {
  const int slot = box.mat;
  const D3& c = box.c;
  const D3& h = box.h;
  const D3 n = B.bounds_only ? D3{} : turn(rotation, local_normal[0], local_normal[1], local_normal[2]);
  std::array<std::uint32_t, N> ids{};
  for (std::size_t k = 0; k < N; ++k) {
    const D3& l = corners[k];
    const D3 w = turn(rotation, l[0], l[1], l[2]);
    const D3 pos{w[0] + c[0], w[1] + c[1], w[2] + c[2]};
    if (B.bounds_only) {
      ids[k] = B.vert(pos, n, slot, 0, 0);
      continue;
    }
    const auto uv = face_uv(axis, l, h);
    ids[k] = B.vert(pos, n, slot, uv[0], uv[1]);
  }
  if (!B.bounds_only)
    for (std::size_t k = 1; k + 1 < N; ++k) B.i.insert(B.i.end(), {ids[0], ids[k], ids[k + 1]});
}

void box_mesh(Builder& B, const BakeBox& b) {
  const Rotation rotation{dcos(b.yaw), dsin(b.yaw)};
  const double x = b.h[0], y = b.h[1], z = b.h[2];
  using Q = std::array<D3, 4>;
  face(B, b, Q{{{x, -y, z}, {x, -y, -z}, {x, y, -z}, {x, y, z}}}, {1, 0, 0}, 0, rotation);
  face(B, b, Q{{{-x, -y, -z}, {-x, -y, z}, {-x, y, z}, {-x, y, -z}}}, {-1, 0, 0}, 0, rotation);
  face(B, b, Q{{{-x, y, z}, {x, y, z}, {x, y, -z}, {-x, y, -z}}}, {0, 1, 0}, 1, rotation);
  face(B, b, Q{{{-x, -y, -z}, {x, -y, -z}, {x, -y, z}, {-x, -y, z}}}, {0, -1, 0}, 1, rotation);
  face(B, b, Q{{{-x, -y, z}, {x, -y, z}, {x, y, z}, {-x, y, z}}}, {0, 0, 1}, 2, rotation);
  face(B, b, Q{{{x, -y, -z}, {-x, -y, -z}, {-x, y, -z}, {x, y, -z}}}, {0, 0, -1}, 2, rotation);
}

// A wedge: its section in (z, y), the foot at +z (lo x its height), rising to full height at -z.
void wedge_mesh(Builder& B, const BakeBox& b) {
  const Rotation rotation{dcos(b.yaw), dsin(b.yaw)};
  const double x = b.h[0], y = b.h[1], z = b.h[2];
  const double lo = max(0, min(0.98, b.lo));
  const double yf = -y + 2 * y * lo;  // (the foot's top)
  const double back_bottom = b.skin != 0 ? max(-y, y - b.skin) : -y;
  const double front_bottom = b.skin != 0 ? max(-y, yf - b.skin) : -y;
  const std::array<std::array<double, 2>, 4> sec{{{-z, back_bottom}, {z, front_bottom}, {z, yf}, {-z, y}}};
  const double t0 = b.top ? max(-1, min((*b.top)[0], (*b.top)[1])) : -1;
  const double t1 = b.top ? min(1, max((*b.top)[0], (*b.top)[1])) : 1;
  const double rb = x * t1, lb = x * t0;
  auto R = [&](double zz) { return zz < 0 ? rb : x; };
  auto L = [&](double zz) { return zz < 0 ? lb : -x; };
  const bool tapered = t0 != -1 || t1 != 1;
  const double sr = or_one(dhypot(2 * z, x - rb)), sl = or_one(dhypot(2 * z, lb + x));
  using Q = std::array<D3, 4>;
  {
    Q q;
    const int order[4] = {0, 3, 2, 1};
    for (int k = 0; k < 4; ++k) q[k] = {R(sec[order[k]][0]), sec[order[k]][1], sec[order[k]][0]};
    face(B, b, q, tapered ? D3{2 * z / sr, 0, (rb - x) / sr} : D3{1, 0, 0}, 0, rotation);
  }
  {
    Q q;
    for (int k = 0; k < 4; ++k) q[k] = {L(sec[k][0]), sec[k][1], sec[k][0]};
    face(B, b, q, tapered ? D3{-2 * z / sl, 0, (-lb - x) / sl} : D3{-1, 0, 0}, 0, rotation);
  }
  const double slope = (front_bottom - back_bottom) / or_one(2 * z), nl = std::sqrt(1 + slope * slope);
  face(B, b, Q{{{lb, back_bottom, -z}, {rb, back_bottom, -z}, {x, front_bottom, z}, {-x, front_bottom, z}}}, {0, -1 / nl, slope / nl}, 1, rotation);
  face(B, b, Q{{{rb, back_bottom, -z}, {lb, back_bottom, -z}, {lb, y, -z}, {rb, y, -z}}}, {0, 0, -1}, 2, rotation);
  if (yf > -y + 1e-4) face(B, b, Q{{{-x, front_bottom, z}, {x, front_bottom, z}, {x, yf, z}, {-x, yf, z}}}, {0, 0, 1}, 2, rotation);
  // The slope, from the full height at -z down to the foot at +z.
  const double dy = yf - y, dz = 2 * z, len = or_one(dhypot(dy, dz));
  face(B, b, Q{{{lb, y, -z}, {-x, yf, z}, {x, yf, z}, {rb, y, -z}}}, {0, dz / len, -dy / len}, 1, rotation);
}

// Tessellation depends only on resolution: a circle of (cos, sin) and the hemispheres' [axial, radial, normal-radial] profile,
// in double (as the TypeScript's templates; it caches them, which changes nothing).
struct CapsuleTemplate {
  std::vector<std::array<double, 2>> circle;
  std::vector<D3> profile;
};

CapsuleTemplate capsule_template(int around, int rings) {
  CapsuleTemplate t;
  for (int i = 0; i <= around; ++i) {
    const double th = (static_cast<double>(i) / around) * kPi * 2 - kPi;
    t.circle.push_back({dcos(th), dsin(th)});
  }
  for (int end = 0; end < 2; ++end)
    for (int k = 0; k <= rings; ++k) {
      const double phi = (end ? 0 : -kPi / 2) + (static_cast<double>(k) / rings) * (kPi / 2);
      const double s = dsin(phi);
      t.profile.push_back({s, dcos(phi), std::sqrt(max(0, 1 - s * s))});
    }
  return t;
}

D3 cross(const D3& p, const D3& q) { return {p[1] * q[2] - p[2] * q[1], p[2] * q[0] - p[0] * q[2], p[0] * q[1] - p[1] * q[0]}; }

void capsule_mesh(Builder& B, const BakeCapsule& cap, int around, int rings) {
  const D3& A = cap.a;
  const D3& Bp = cap.b;
  const double r = cap.r;
  const int slot = cap.mat;
  D3 ax{Bp[0] - A[0], Bp[1] - A[1], Bp[2] - A[2]};
  const double len = dhypot(ax[0], ax[1], ax[2]);
  if (len > 1e-6) ax = {ax[0] / len, ax[1] / len, ax[2] / len};
  else ax = {0, 1, 0};
  // (The surface coordinate's frame: e1 across the axis, e2 = axis x e1.)
  D3 e1 = std::fabs(ax[1]) < 0.9 ? cross(ax, {0, 1, 0}) : cross(ax, {1, 0, 0});
  const double el = or_one(dhypot(e1[0], e1[1], e1[2]));
  e1 = {e1[0] / el, e1[1] / el, e1[2] / el};
  const D3 e2 = cross(ax, e1);
  const CapsuleTemplate tpl = capsule_template(around, rings);
  std::vector<D3> directions;
  directions.reserve(tpl.circle.size());
  for (const auto& [c, s] : tpl.circle) directions.push_back({e1[0] * c + e2[0] * s, e1[1] * c + e2[1] * s, e1[2] * c + e2[2] * s});
  const auto start = static_cast<std::uint32_t>(B.p.size() / 3);
  for (std::size_t k = 0; k < tpl.profile.size(); ++k) {
    const auto [na, rad, nr] = tpl.profile[k];
    const double h = (static_cast<int>(k) > rings ? len : 0) + r * na;
    for (int i = 0; i <= around; ++i) {
      const D3& dir = directions[static_cast<std::size_t>(i)];
      const D3 pos{A[0] + ax[0] * h + dir[0] * r * rad, A[1] + ax[1] * h + dir[1] * r * rad, A[2] + ax[2] * h + dir[2] * r * rad};
      if (B.bounds_only) {
        B.vert(pos, {}, slot, 0, 0);
        continue;
      }
      const D3 n{dir[0] * nr + ax[0] * na, dir[1] * nr + ax[1] * na, dir[2] * nr + ax[2] * na};
      B.vert(pos, n, slot, static_cast<double>(i) / around, max(0, min(1, (h + r) / (len + 2 * r))));
    }
  }
  if (B.bounds_only) return;
  const auto row = static_cast<std::uint32_t>(around + 1);
  for (std::size_t k = 0; k + 1 < tpl.profile.size(); ++k)
    for (int i = 0; i < around; ++i) {
      const std::uint32_t a = start + static_cast<std::uint32_t>(k) * row + static_cast<std::uint32_t>(i), b = a + 1, c = a + row + 1, d = a + row;
      B.quad(a, d, c, b);
    }
}

void append_world(Builder& B, const BakeWorld& world, int around, int rings, double chord_error) {
  for (const BakeBox& b : world.boxes) {
    if (b.wedge) wedge_mesh(B, b);
    else box_mesh(B, b);
    B.part += 1;
  }
  for (const BakeBox& w : world.wedges) {
    wedge_mesh(B, w);
    B.part += 1;
  }
  for (const BakeCapsule& c : world.capsules) {
    int sides = around, arcs = rings;
    if (chord_error > 0 && c.r > 0) {
      // Circle sagitta: error = r * (1 - cos(angle / 2)). Share the error between the two surface axes.
      const double angle = dacos(max(-1, min(1, 1 - chord_error / (2 * c.r))));
      sides = static_cast<int>(min(around, max(4, std::ceil(kPi / angle))));
      arcs = static_cast<int>(min(rings, max(1, std::ceil(kPi / (4 * angle)))));
    }
    capsule_mesh(B, c, sides, arcs);
    B.part += 1;
  }
}

template <class T>
std::vector<float> to_float(const std::vector<T>& v) {
  std::vector<float> out(v.size());
  for (std::size_t k = 0; k < v.size(); ++k) out[k] = static_cast<float>(v[k]);
  return out;
}

}  // namespace

LookMesh look_mesh(const BakeWorld& world, const LookMeshOptions& options) {
  Builder B;
  append_world(B, world, options.around, options.rings, options.chord_error);
  LookMesh mesh;
  mesh.positions = to_float(B.p);
  mesh.attrs = to_float(B.a);
  mesh.normals = to_float(B.n);
  mesh.bodies = body_space(mesh.positions, options.bounds ? *options.bounds : mesh_bounds(mesh.positions));
  mesh.indices = clean_triangles(mesh.positions, B.i, mesh.attrs);
  return mesh;
}

Bounds mesh_bounds(std::span<const float> positions) {
  Bounds b{kInf, kInf, kInf, -kInf, -kInf, -kInf};
  for (std::size_t v = 0; v + 2 < positions.size(); v += 3)
    for (int a = 0; a < 3; ++a) {
      const double q = positions[v + static_cast<std::size_t>(a)];
      if (q < b[a]) b[a] = q;
      if (q > b[a + 3]) b[a + 3] = q;
    }
  return b;
}

Bounds worlds_bounds(std::span<const BakeWorld> worlds, const LookMeshOptions& options) {
  Builder B;
  B.bounds_only = true;
  for (const BakeWorld& w : worlds) append_world(B, w, options.around, options.rings, options.chord_error);
  return B.bounds;
}

std::vector<float> body_space(std::span<const float> positions, const Bounds& b) {
  std::vector<float> out(positions.size());
  const double span[3] = {max(1e-4, b[3] - b[0]), max(1e-4, b[4] - b[1]), max(1e-4, b[5] - b[2])};
  for (std::size_t v = 0; v + 2 < positions.size(); v += 3)
    for (int a = 0; a < 3; ++a) out[v + a] = static_cast<float>(max(0, min(1, (positions[v + a] - b[a]) / span[a])));
  return out;
}

LookMesh merge_meshes(std::span<const LookMesh> meshes) {
  std::size_t nv = 0, ni = 0;
  for (const LookMesh& m : meshes) {
    nv += m.positions.size() / 3;
    ni += m.indices.size();
  }
  LookMesh out;
  out.positions.resize(nv * 3);
  out.normals.resize(nv * 3);
  out.attrs.resize(nv * 4);
  out.bodies.resize(nv * 3);
  out.indices.resize(ni);
  std::size_t v = 0, i = 0;
  double part = 0;
  for (const LookMesh& m : meshes) {
    const std::size_t n = m.positions.size() / 3;
    std::copy(m.positions.begin(), m.positions.end(), out.positions.begin() + static_cast<std::ptrdiff_t>(v * 3));
    std::copy(m.normals.begin(), m.normals.end(), out.normals.begin() + static_cast<std::ptrdiff_t>(v * 3));
    std::copy(m.bodies.begin(), m.bodies.end(), out.bodies.begin() + static_cast<std::ptrdiff_t>(v * 3));
    std::copy(m.attrs.begin(), m.attrs.end(), out.attrs.begin() + static_cast<std::ptrdiff_t>(v * 4));
    double top = 0;
    for (std::size_t k = 0; k < n; ++k) {
      out.attrs[(v + k) * 4 + 3] = static_cast<float>(m.attrs[k * 4 + 3] + part);
      top = max(top, m.attrs[k * 4 + 3] + 1.0);
    }
    for (std::size_t k = 0; k < m.indices.size(); ++k) out.indices[i + k] = m.indices[k] + static_cast<std::uint32_t>(v);
    v += n;
    i += m.indices.size();
    part += top;
  }
  return out;
}

std::vector<std::uint32_t> clean_triangles(std::span<const float> positions, std::span<const std::uint32_t> indices, std::span<const float> parts) {
  auto equal = [&](std::uint32_t a, std::uint32_t b) {
    return parts[a * 4 + 3] == parts[b * 4 + 3] && positions[a * 3] == positions[b * 3] && positions[a * 3 + 1] == positions[b * 3 + 1] &&
           positions[a * 3 + 2] == positions[b * 3 + 2];
  };
  std::vector<std::uint32_t> out;
  out.reserve(indices.size());
  for (std::size_t i = 0; i + 2 < indices.size(); i += 3) {
    const std::uint32_t a = indices[i], b = indices[i + 1], c = indices[i + 2];
    if (equal(a, b) || equal(b, c) || equal(c, a)) continue;
    out.insert(out.end(), {a, b, c});
  }
  return out;
}

}  // namespace keel
