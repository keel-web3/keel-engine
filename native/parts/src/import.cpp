// keel/import: voxelize's per-node work: the triangle-box test, flood fill, thinning, depth, merge and the source sample. The part takes untextured,
// unskinned scenes with fill "flood" or "none"; the glue leaves the rest to JavaScript.
#include "keel/js_math.hpp"
#include "kp.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace {
inline void keep(const void* p) { __asm__ volatile("" : : "r"(p) : "memory"); }

using keel::js::max;
using keel::js::min;
const float FINF = std::numeric_limits<float>::infinity();
const double INF = std::numeric_limits<double>::infinity();

struct In {
  const float* P; const int32_t* node; const int32_t* mesh; const int32_t* material; const float* colours; const double* matColours;
  int count, nMat, sx, sy, sz;
  double unit, ox, oy, oz;
  int fillNone, thin;
};
struct Out {
  std::vector<float> colour;
  std::vector<int32_t> node, mesh, material;
  std::vector<uint16_t> depth;
  std::vector<uint8_t> occ;
  int surface = 0, interior = 0;
};

inline bool axis(double ax, double ay, double az, double h, double v0x, double v0y, double v0z, double v1x, double v1y, double v1z, double v2x, double v2y, double v2z) {
  const double p0 = ax * v0x + ay * v0y + az * v0z, p1 = ax * v1x + ay * v1y + az * v1z, p2 = ax * v2x + ay * v2y + az * v2z;
  const double rad = h * (std::fabs(ax) + std::fabs(ay) + std::fabs(az));
  return !(min(p0, p1, p2) > rad || max(p0, p1, p2) < -rad);
}

bool triBox(const double* c, double h, const float* t) {
  const double v0x = t[0] - c[0], v0y = t[1] - c[1], v0z = t[2] - c[2];
  const double v1x = t[3] - c[0], v1y = t[4] - c[1], v1z = t[5] - c[2];
  const double v2x = t[6] - c[0], v2y = t[7] - c[1], v2z = t[8] - c[2];
  if (min(v0x, v1x, v2x) > h || max(v0x, v1x, v2x) < -h) return false;
  if (min(v0y, v1y, v2y) > h || max(v0y, v1y, v2y) < -h) return false;
  if (min(v0z, v1z, v2z) > h || max(v0z, v1z, v2z) < -h) return false;
  const double e0x = v1x - v0x, e0y = v1y - v0y, e0z = v1z - v0z;
  const double e1x = v2x - v1x, e1y = v2y - v1y, e1z = v2z - v1z;
  const double e2x = v0x - v2x, e2y = v0y - v2y, e2z = v0z - v2z;
  const double nx = e0y * e1z - e0z * e1y, ny = e0z * e1x - e0x * e1z, nz = e0x * e1y - e0y * e1x;
  const double d = nx * v0x + ny * v0y + nz * v0z;
  const double r = h * (std::fabs(nx) + std::fabs(ny) + std::fabs(nz));
  if (d > r || d < -r) return false;
  const double es[3][3] = {{e0x, e0y, e0z}, {e1x, e1y, e1z}, {e2x, e2y, e2z}};
  for (const auto& e : es) {
    const double ex = e[0], ey = e[1], ez = e[2];
    if (!axis(0, -ez, ey, h, v0x, v0y, v0z, v1x, v1y, v1z, v2x, v2y, v2z) || !axis(ez, 0, -ex, h, v0x, v0y, v0z, v1x, v1y, v1z, v2x, v2y, v2z) || !axis(-ey, ex, 0, h, v0x, v0y, v0z, v1x, v1y, v1z, v2x, v2y, v2z)) return false;
  }
  return true;
}

struct Near { double u, v, w, d2; };

Near closest(const double* p, const float* t) {
  const double ax = t[0], ay = t[1], az = t[2];
  const double abx = t[3] - ax, aby = t[4] - ay, abz = t[5] - az;
  const double acx = t[6] - ax, acy = t[7] - ay, acz = t[8] - az;
  const double apx = p[0] - ax, apy = p[1] - ay, apz = p[2] - az;
  const double d1 = abx * apx + aby * apy + abz * apz, d2 = acx * apx + acy * apy + acz * apz;
  const auto at = [&](double u, double v, double w) {
    const double qx = ax * u + (ax + abx) * v + (ax + acx) * w, qy = ay * u + (ay + aby) * v + (ay + acy) * w, qz = az * u + (az + abz) * v + (az + acz) * w;
    const double dx = p[0] - qx, dy = p[1] - qy, dz = p[2] - qz;
    return Near{u, v, w, dx * dx + dy * dy + dz * dz};
  };
  if (d1 <= 0 && d2 <= 0) return at(1, 0, 0);
  const double bpx = p[0] - (ax + abx), bpy = p[1] - (ay + aby), bpz = p[2] - (az + abz);
  const double d3 = abx * bpx + aby * bpy + abz * bpz, d4 = acx * bpx + acy * bpy + acz * bpz;
  if (d3 >= 0 && d4 <= d3) return at(0, 1, 0);
  const double vc = d1 * d4 - d3 * d2;
  if (vc <= 0 && d1 >= 0 && d3 <= 0) { const double v = d1 / (d1 - d3); return at(1 - v, v, 0); }
  const double cpx = p[0] - (ax + acx), cpy = p[1] - (ay + acy), cpz = p[2] - (az + acz);
  const double d5 = abx * cpx + aby * cpy + abz * cpz, d6 = acx * cpx + acy * cpy + acz * cpz;
  if (d6 >= 0 && d5 <= d6) return at(0, 0, 1);
  const double vb = d5 * d2 - d1 * d6;
  if (vb <= 0 && d2 >= 0 && d6 <= 0) { const double w = d2 / (d2 - d6); return at(1 - w, 0, w); }
  const double va = d3 * d6 - d5 * d4;
  if (va <= 0 && d4 - d3 >= 0 && d5 - d6 >= 0) { const double w = (d4 - d3) / (d4 - d3 + (d5 - d6)); return at(0, 1 - w, w); }
  const double den = 1 / (va + vb + vc);
  const double v = vb * den, w = vc * den;
  return at(1 - v - w, v, w);
}

void voxelize(const In& s, Out& g) {
  const int sx = s.sx, sy = s.sy, sz = s.sz;
  const std::size_t cells = static_cast<std::size_t>(sx) * sy * sz;
  const double unit = s.unit, origin[3] = {s.ox, s.oy, s.oz};
  const int size[3] = {sx, sy, sz};
  g.colour.assign(cells * 3, 0.f);
  g.node.assign(cells, -1); g.mesh.assign(cells, -1); g.material.assign(cells, -1);
  g.depth.assign(cells, 0);
  g.occ.assign(cells, 0);
  std::vector<float> rank(cells, FINF);
  std::vector<int32_t> srcTri(cells, -1), srcCell(cells, -1);
  const float* P = s.P;
  std::vector<std::pair<int, int>> order(s.count);
  for (int t = 0; t < s.count; t += 1) order[t] = {s.node[t], t};
  std::stable_sort(order.begin(), order.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
  const double half = unit / 2;
  const double h = half * 1.0001;
  const auto cell = [&](double v, int a) { return static_cast<int>(max(0, min(size[a] - 1, std::floor((v - origin[a]) / unit)))); };
  std::vector<uint8_t> surf, inside, out;
  std::vector<float> best;
  std::vector<int32_t> bestTri, from, stack, frontier, next, drop;
  std::vector<uint16_t> depth;
  for (std::size_t first = 0; first < order.size();) {
    const int node = order[first].first;
    std::size_t last = first;
    while (last < order.size() && order[last].first == node) last += 1;
    double x0 = INF, y0 = INF, z0 = INF, x1 = -INF, y1 = -INF, z1 = -INF;
    for (std::size_t q = first; q < last; q += 1) for (int c = 0; c < 3; c += 1) {
      const std::size_t o = (static_cast<std::size_t>(order[q].second) * 3 + c) * 3;
      x0 = min(x0, P[o]); x1 = max(x1, P[o]); y0 = min(y0, P[o + 1]); y1 = max(y1, P[o + 1]); z0 = min(z0, P[o + 2]); z1 = max(z1, P[o + 2]);
    }
    const int bx0 = cell(x0, 0) - 1, by0 = cell(y0, 1) - 1, bz0 = cell(z0, 2) - 1;
    const int lx = cell(x1, 0) + 1 - bx0 + 1, ly = cell(y1, 1) + 1 - by0 + 1, lz = cell(z1, 2) + 1 - bz0 + 1;
    const int L = lx * ly * lz;
    const auto li = [&](int x, int y, int z) { return x + lx * (y + ly * z); };
    surf.assign(L, 0); best.assign(L, FINF); bestTri.assign(L, -1);
    for (std::size_t q = first; q < last; q += 1) {
      const int t = order[q].second;
      const float* tv = P + static_cast<std::size_t>(t) * 9;
      const int mnx = cell(min(tv[0], tv[3], tv[6]), 0), mxx = cell(max(tv[0], tv[3], tv[6]), 0);
      const int mny = cell(min(tv[1], tv[4], tv[7]), 1), mxy = cell(max(tv[1], tv[4], tv[7]), 1);
      const int mnz = cell(min(tv[2], tv[5], tv[8]), 2), mxz = cell(max(tv[2], tv[5], tv[8]), 2);
      for (int z = mnz; z <= mxz; z += 1) for (int y = mny; y <= mxy; y += 1) for (int x = mnx; x <= mxx; x += 1) {
        const double c[3] = {origin[0] + (x + 0.5) * unit, origin[1] + (y + 0.5) * unit, origin[2] + (z + 0.5) * unit};
        if (!triBox(c, h, tv)) continue;
        const int k = li(x - bx0, y - by0, z - bz0);
        surf[k] = 1;
        const double d2 = closest(c, tv).d2;
        if (d2 < static_cast<double>(best[k])) { best[k] = static_cast<float>(d2); bestTri[k] = t; }
      }
    }
    inside.assign(L, 0);
    if (!s.fillNone) {
      out.assign(L, 0);
      stack.clear();
      for (int z = 0; z < lz; z += 1) for (int y = 0; y < ly; y += 1) for (int x = 0; x < lx; x += 1) {
        if (x && y && z && x < lx - 1 && y < ly - 1 && z < lz - 1) continue;
        const int k = li(x, y, z);
        if (!surf[k] && !out[k]) { out[k] = 1; stack.push_back(k); }
      }
      while (!stack.empty()) {
        const int k = stack.back();
        stack.pop_back();
        const int x = k % lx, y = (k / lx) % ly, z = k / (lx * ly);
        const auto go = [&](int nx, int ny, int nz) {
          if (nx < 0 || ny < 0 || nz < 0 || nx >= lx || ny >= ly || nz >= lz) return;
          const int q = li(nx, ny, nz);
          if (surf[q] || out[q]) return;
          out[q] = 1;
          stack.push_back(q);
        };
        go(x + 1, y, z); go(x - 1, y, z); go(x, y + 1, z); go(x, y - 1, z); go(x, y, z + 1); go(x, y, z - 1);
      }
      for (int k = 0; k < L; k += 1) if (!surf[k] && !out[k]) inside[k] = 1;
    }
    if (s.thin && !s.fillNone) {
      const double lim = (unit * 0.5) * (unit * 0.5) * 1.0001;
      drop.clear();
      for (int z = 1; z < lz - 1; z += 1) for (int y = 1; y < ly - 1; y += 1) for (int x = 1; x < lx - 1; x += 1) {
        const int k = li(x, y, z);
        if (!surf[k] || static_cast<double>(best[k]) <= lim) continue;
        const auto outside = [&](int q) { return !surf[q] && !inside[q]; };
        if (outside(k + 1) || outside(k - 1) || outside(k + lx) || outside(k - lx) || outside(k + lx * ly) || outside(k - lx * ly)) drop.push_back(k);
      }
      for (const int k : drop) surf[k] = 0;
    }
    depth.assign(L, 0);
    from.assign(L, -1);
    frontier.clear();
    for (int k = 0; k < L; k += 1) if (surf[k]) { frontier.push_back(k); from[k] = k; }
    for (int dd = 1; !frontier.empty(); dd += 1) {
      next.clear();
      for (const int k : frontier) {
        const int x = k % lx, y = (k / lx) % ly, z = k / (lx * ly);
        const auto go = [&](int nx, int ny, int nz) {
          if (nx < 0 || ny < 0 || nz < 0 || nx >= lx || ny >= ly || nz >= lz) return;
          const int q = li(nx, ny, nz);
          if (!inside[q] || from[q] >= 0) return;
          from[q] = from[k]; depth[q] = static_cast<uint16_t>(std::min(65535, dd));
          next.push_back(q);
        };
        go(x + 1, y, z); go(x - 1, y, z); go(x, y + 1, z); go(x, y - 1, z); go(x, y, z + 1); go(x, y, z - 1);
      }
      frontier.swap(next);
    }
    for (int z = 0; z < lz; z += 1) for (int y = 0; y < ly; y += 1) for (int x = 0; x < lx; x += 1) {
      const int k = li(x, y, z);
      if (!surf[k] && !inside[k]) continue;
      const int gx = x + bx0, gy = y + by0, gz = z + bz0;
      if (gx < 0 || gy < 0 || gz < 0 || gx >= sx || gy >= sy || gz >= sz) continue;
      const int gi = gx + sx * (gy + sy * gz);
      const double r = surf[k] ? std::sqrt(static_cast<double>(best[k])) / unit : 1 + static_cast<double>(depth[k]);
      if (r >= static_cast<double>(rank[gi])) continue;
      rank[gi] = static_cast<float>(r);
      const int src = from[k];
      g.occ[gi] = surf[k] ? 1 : 2;
      g.depth[gi] = surf[k] ? 0 : depth[k];
      g.node[gi] = node;
      srcTri[gi] = bestTri[src >= 0 ? src : k];
      srcCell[gi] = -1;
      if (!surf[k] && src >= 0) {
        const int sx2 = src % lx + bx0, sy2 = (src / lx) % ly + by0, sz2 = src / (lx * ly) + bz0;
        if (sx2 >= 0 && sy2 >= 0 && sz2 >= 0 && sx2 < sx && sy2 < sy && sz2 < sz) srcCell[gi] = sx2 + sx * (sy2 + sy * sz2);
      }
    }
    first = last;
  }
  g.surface = 0; g.interior = 0;
  for (std::size_t gi = 0; gi < cells; gi += 1) {
    const int t = srcTri[gi];
    if (g.occ[gi] && t >= 0) {
      const int si = srcCell[gi] >= 0 ? srcCell[gi] : static_cast<int>(gi);
      const int ax = si % sx, ay = (si / sx) % sy, az = si / (sx * sy);
      const double c[3] = {origin[0] + (ax + 0.5) * unit, origin[1] + (ay + 0.5) * unit, origin[2] + (az + 0.5) * unit};
      const Near b = closest(c, P + static_cast<std::size_t>(t) * 9);
      const int mat = s.material[t];
      g.mesh[gi] = s.mesh[t];
      g.material[gi] = mat;
      const bool has = mat >= 0 && mat < s.nMat;
      double r = has ? s.matColours[mat * 3] : 0.8, gg = has ? s.matColours[mat * 3 + 1] : 0.8, bb = has ? s.matColours[mat * 3 + 2] : 0.8;
      const double w[3] = {b.u, b.v, b.w};
      double vr = 0, vg = 0, vb = 0;
      for (int k = 0; k < 3; k += 1) {
        const std::size_t o = (static_cast<std::size_t>(t) * 3 + k) * 4;
        vr += s.colours[o] * w[k]; vg += s.colours[o + 1] * w[k]; vb += s.colours[o + 2] * w[k];
      }
      r *= vr; gg *= vg; bb *= vb;
      g.colour[gi * 3] = static_cast<float>(r); g.colour[gi * 3 + 1] = static_cast<float>(gg); g.colour[gi * 3 + 2] = static_cast<float>(bb);
    }
    if (g.occ[gi] == 1) g.surface += 1; else if (g.occ[gi] == 2) g.interior += 1;
  }
}

template <class T>
void addBytes(std::vector<uint8_t>& to, const std::vector<T>& from) {
  const auto* b = reinterpret_cast<const uint8_t*>(from.data());
  to.insert(to.end(), b, b + from.size() * sizeof(T));
}

int counts[2];
bool holdNext = false;
struct {
  std::vector<float> P, colours;
  std::vector<int32_t> node, mesh, material;
  std::vector<double> matColours;
  In in;
} held;
}  // namespace

KP_EXPORT void kp_voxelize_hold() { holdNext = true; }

/** The result buffer: colour (f32 * 3), node, mesh, material (i32), depth (u16), occ (u8), each `cells` long. */
KP_EXPORT int kp_voxelize(const float* P, const int32_t* node, const int32_t* mesh, const int32_t* material, const float* colours, const double* matColours, int count, int nMat, int sx, int sy, int sz, double unit, double ox, double oy, double oz, int fillNone, int thin) {
  KP_GUARD(
      const In in{P, node, mesh, material, colours, matColours, count, nMat, sx, sy, sz, unit, ox, oy, oz, fillNone, thin};
      if (holdNext) {
        const std::size_t t = count;
        held.P.assign(P, P + t * 9); held.colours.assign(colours, colours + t * 12);
        held.node.assign(node, node + t); held.mesh.assign(mesh, mesh + t); held.material.assign(material, material + t);
        held.matColours.assign(matColours, matColours + nMat * 3);
        held.in = in;
        held.in.P = held.P.data(); held.in.colours = held.colours.data(); held.in.node = held.node.data(); held.in.mesh = held.mesh.data(); held.in.material = held.material.data(); held.in.matColours = held.matColours.data();
        holdNext = false;
      }
      Out g;
      voxelize(in, g);
      counts[0] = g.surface; counts[1] = g.interior;
      std::vector<uint8_t> all;
      addBytes(all, g.colour); addBytes(all, g.node); addBytes(all, g.mesh); addBytes(all, g.material); addBytes(all, g.depth); addBytes(all, g.occ);
      kp::out(all);)
}
KP_EXPORT int kp_voxelize_count(int i) { return counts[i]; }
KP_EXPORT double kp_voxelize_repeat(int n) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) {
    keep(held.P.data());
    Out g;
    voxelize(held.in, g);
    keep(g.occ.data());
    sum += g.surface;
  }
  return sum;
}
