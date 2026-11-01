// keel/view: a rectangle of terrain as triangles. Links core only, so the few lines of terrain's cliffs it reads are ported here.
#include "keel/dmath.hpp"
#include "keel/js_math.hpp"
#include "kp.hpp"

#include <cmath>
#include <limits>

namespace {
inline void keep(const void* p) { __asm__ volatile("" : : "r"(p) : "memory"); }

const int DX4[4] = {0, 1, 0, -1}, DZ4[4] = {1, 0, -1, 0};
const int EDGE[4][2] = {{2, 3}, {1, 3}, {0, 1}, {0, 2}};
const int RAMP = 1, BLOCKED = 4, WATER_NONE = -32768;
const double INF = std::numeric_limits<double>::infinity();

inline double noise(int i, int j) {
  uint32_t h = static_cast<uint32_t>(i) * 73856093u ^ static_cast<uint32_t>(j) * 19349663u;
  h = (h ^ (h >> 13)) * 0x5bd1e995u;
  return ((h ^ (h >> 15)) & 0xffff) / 32767.5 - 1;
}
inline int terrainId(int level) { return 1 + (((level % 40) + 40) % 40); }

struct Grid {
  const int16_t* height; const uint8_t* type; const uint8_t* flags; const uint8_t* dir; const int16_t* water;
  int width, depth;
  double ts, sh, drop, floor;
  int hasFloor, i0, j0, i1, j1;
};
struct Mesh {
  std::vector<float> P, N, L;
  double y0 = INF, y1 = -INF;
  int tops = 0, faces = 0, water = 0, skirts = 0;
};

inline void corners(const Grid& t, int i, int j, int* c) {
  const int k = j * t.width + i, h = t.height[k];
  c[0] = c[1] = c[2] = c[3] = h;
  if (!(t.flags[k] & RAMP)) return;
  switch (t.dir[k]) {
    case 0: c[2] = c[3] = h + 1; break;
    case 1: c[1] = c[3] = h + 1; break;
    case 2: c[0] = c[1] = h + 1; break;
    default: c[0] = c[2] = h + 1; break;
  }
}
inline void edgeLevels(const Grid& t, int i, int j, int d, double* out) {
  int c[4];
  corners(t, i, j, c);
  out[0] = c[EDGE[d][0]];
  out[1] = c[EDGE[d][1]];
}
inline bool inside(const Grid& t, int i, int j) { return i >= 0 && j >= 0 && i < t.width && j < t.depth; }

/** Every look's first number is a material code here: type * 2, plus 1 for a face, or -1 for water. The glue swaps it for the material. */
inline void tri(Mesh& m, const double* a, const double* b, const double* c, const double* look, const double* n, const double* shades) {
  double nx, ny, nz;
  if (n) { nx = n[0]; ny = n[1]; nz = n[2]; } else {
    const double ux = b[0] - a[0], uy = b[1] - a[1], uz = b[2] - a[2], vx = c[0] - a[0], vy = c[1] - a[1], vz = c[2] - a[2];
    nx = uy * vz - uz * vy; ny = uz * vx - ux * vz; nz = ux * vy - uy * vx;
    double l = keel::dhypot(nx, ny, nz);
    if (l == 0 || std::isnan(l)) l = 1;
    nx /= l; ny /= l; nz /= l;
    if (ny < 0) { nx = -nx; ny = -ny; nz = -nz; }
  }
  const double* v[3] = {a, b, c};
  for (int q = 0; q < 3; q += 1) {
    const double* p = v[q];
    m.P.push_back(static_cast<float>(p[0])); m.P.push_back(static_cast<float>(p[1])); m.P.push_back(static_cast<float>(p[2]));
    m.N.push_back(static_cast<float>(nx)); m.N.push_back(static_cast<float>(ny)); m.N.push_back(static_cast<float>(nz));
    m.L.push_back(static_cast<float>(look[0])); m.L.push_back(static_cast<float>(look[1]));
    m.L.push_back(static_cast<float>(look[2] + (shades ? shades[q] : 0.0))); m.L.push_back(static_cast<float>(look[3]));
    m.y0 = keel::js::min(m.y0, p[1]);
    m.y1 = keel::js::max(m.y1, p[1]);
  }
}

void rectMesh(const Grid& t, Mesh& m) {
  const double ts = t.ts, sh = t.sh;
  const double up[3] = {0, 1, 0};
  for (int j = t.j0; j < t.j1; j += 1) for (int i = t.i0; i < t.i1; i += 1) {
    const int k = j * t.width + i, type = t.type[k];
    int c[4];
    corners(t, i, j, c);
    const double x0 = i * static_cast<double>(ts), x1 = (i + 1) * ts, z0 = j * ts, z1 = (j + 1) * ts;
    const double shade = noise(i, j) * 0.035;
    const int id = terrainId(t.height[k]);
    const double top[4] = {static_cast<double>(type * 2), -1, shade, static_cast<double>(id)};
    const double a[3] = {x0, c[0] * sh, z0}, b[3] = {x1, c[1] * sh, z0}, cc[3] = {x0, c[2] * sh, z1}, d[3] = {x1, c[3] * sh, z1};
    tri(m, a, cc, b, top, nullptr, nullptr);
    tri(m, b, cc, d, top, nullptr, nullptr);
    m.tops += 1;
    for (int dir = 0; dir < 4; dir += 1) {
      const int ni = i + DX4[dir], nj = j + DZ4[dir];
      const bool in = inside(t, ni, nj);
      if (!in && !t.hasFloor) continue;
      double high[2], low[2];
      edgeLevels(t, i, j, dir, high);
      if (in) edgeLevels(t, ni, nj, (dir + 2) & 3, low);
      else if (t.floor == -INF) continue;
      else low[0] = low[1] = t.floor;
      if (high[0] < low[0] || high[1] < low[1]) continue;
      if (!(keel::js::max(high[0] - low[0], high[1] - low[1]) > 0)) continue;
      double e0x, e0z, e1x, e1z;
      if (dir == 0) { e0x = x0; e0z = z1; e1x = x1; e1z = z1; }
      else if (dir == 1) { e0x = x1; e0z = z0; e1x = x1; e1z = z1; }
      else if (dir == 2) { e0x = x0; e0z = z0; e1x = x1; e1z = z0; }
      else { e0x = x0; e0z = z0; e1x = x0; e1z = z1; }
      const double look[4] = {static_cast<double>(type * 2 + 1), -1, shade * 0.5 - 0.04, static_cast<double>(id)};
      const double n[3] = {static_cast<double>(DX4[dir]), 0, static_cast<double>(DZ4[dir])};
      const double p0[3] = {e0x, low[0] * sh, e0z}, p1[3] = {e1x, low[1] * sh, e1z}, p2[3] = {e1x, high[1] * sh, e1z}, p3[3] = {e0x, high[0] * sh, e0z};
      const double s0[3] = {-0.07, -0.07, 0.02}, s1[3] = {-0.07, 0.02, 0.02};
      tri(m, p0, p1, p2, look, n, s0);
      tri(m, p0, p2, p3, look, n, s1);
      if (in) m.faces += 1; else m.skirts += 1;
    }
    const int wl = t.water[k];
    if (wl != WATER_NONE && !(t.flags[k] & BLOCKED)) {
      const double y = wl * sh - t.drop;
      const double look[4] = {-1, -1, noise(j, i) * 0.02, 45};
      const double q0[3] = {x0, y, z0}, q1[3] = {x0, y, z1}, q2[3] = {x1, y, z0}, q3[3] = {x1, y, z1};
      tri(m, q0, q1, q2, look, up, nullptr);
      tri(m, q2, q1, q3, look, up, nullptr);
      m.water += 1;
    }
  }
}

double meta[7];
bool holdNext = false;
struct {
  std::vector<int16_t> height, water;
  std::vector<uint8_t> type, flags, dir;
  Grid g;
} held;
}  // namespace

KP_EXPORT void kp_view_hold() { holdNext = true; }

KP_EXPORT int kp_terrain_rect(const int16_t* height, const uint8_t* type, const uint8_t* flags, const uint8_t* dir, const int16_t* water, int width, int depth, double ts, double sh, double drop, int hasFloor, double floor, int i0, int j0, int i1, int j1) {
  KP_GUARD(
      const Grid g{height, type, flags, dir, water, width, depth, ts, sh, drop, floor, hasFloor, i0, j0, i1, j1};
      if (holdNext) {
        const std::size_t n = static_cast<std::size_t>(width) * depth;
        held.height.assign(height, height + n); held.water.assign(water, water + n);
        held.type.assign(type, type + n); held.flags.assign(flags, flags + n); held.dir.assign(dir, dir + n);
        held.g = g;
        held.g.height = held.height.data(); held.g.water = held.water.data();
        held.g.type = held.type.data(); held.g.flags = held.flags.data(); held.g.dir = held.dir.data();
        holdNext = false;
      }
      Mesh m;
      rectMesh(g, m);
      const std::size_t vertices = m.P.size() / 3;
      meta[0] = m.y0; meta[1] = m.y1; meta[2] = m.tops; meta[3] = m.faces; meta[4] = m.water; meta[5] = m.skirts; meta[6] = static_cast<double>(vertices);
      std::vector<float> all;
      all.reserve(vertices * 10);
      all.insert(all.end(), m.P.begin(), m.P.end());
      all.insert(all.end(), m.N.begin(), m.N.end());
      all.insert(all.end(), m.L.begin(), m.L.end());
      kp::out(all);)
}
KP_EXPORT double kp_terrain_meta(int i) { return meta[i]; }
KP_EXPORT double kp_terrain_repeat(int n) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) {
    keep(held.height.data());
    Mesh m;
    rectMesh(held.g, m);
    keep(m.P.data());
    sum += m.P.size();
  }
  return sum;
}
