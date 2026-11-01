// keel/studio: loft, its ear-clipped caps, and transformMesh. Links nothing: Math.hypot is the only Math they need, ported here from V8's algorithm.
#include "kp.hpp"

#include <cmath>
#include <cstring>
#include <limits>
#include <utility>

namespace {
inline void keep(const void* p) { __asm__ volatile("" : : "r"(p) : "memory"); }

const double INF = std::numeric_limits<double>::infinity();
inline double hypot2(double a, double b) {
  const double x = std::fabs(a), y = std::fabs(b);
  if (x == INF || y == INF) return INF;
  if (std::isnan(x) || std::isnan(y)) return std::numeric_limits<double>::quiet_NaN();
  const double max = x > y ? x : y;
  if (max == 0) return 0;
  double n = x / max;
  const double sum = n * n;
  n = y / max;
  return std::sqrt(sum + n * n) * max;
}
inline double hypot3(double a, double b, double c) {
  const double x = std::fabs(a), y = std::fabs(b), z = std::fabs(c);
  if (x == INF || y == INF || z == INF) return INF;
  if (std::isnan(x) || std::isnan(y) || std::isnan(z)) return std::numeric_limits<double>::quiet_NaN();
  double max = x > y ? x : y;
  if (z > max) max = z;
  if (max == 0) return 0;
  double n = x / max;
  double sum = n * n;
  double comp = 0;
  n = y / max;
  double summand = n * n - comp;
  double pre = sum + summand;
  comp = (pre - sum) - summand;
  sum = pre;
  n = z / max;
  summand = n * n - comp;
  sum = sum + summand;
  return std::sqrt(sum) * max;
}
inline double orOne(double v) { return v == 0 || std::isnan(v) ? 1 : v; }

struct Mesh {
  std::vector<float> p, n, t, a;
  std::vector<uint32_t> i;
  uint32_t count() const { return static_cast<uint32_t>(p.size() / 3); }
  void vertex(double x, double y, double z, double nx, double ny, double nz, double u, double v) {
    p.push_back(static_cast<float>(x)); p.push_back(static_cast<float>(y)); p.push_back(static_cast<float>(z));
    n.push_back(static_cast<float>(nx)); n.push_back(static_cast<float>(ny)); n.push_back(static_cast<float>(nz));
    t.push_back(static_cast<float>(u)); t.push_back(static_cast<float>(v));
    a.push_back(1.f);
  }
  void tri(uint32_t x, uint32_t y, uint32_t z) { i.push_back(x); i.push_back(y); i.push_back(z); }
  void clear() { p.clear(); n.clear(); t.clear(); a.clear(); i.clear(); }
};

inline double signedAreaOf(const double* pts, const std::vector<int>* idx, int n) {
  double s = 0;
  for (int i = 0; i < n; i += 1) {
    const int a = idx ? (*idx)[i] : i, b = idx ? (*idx)[(i + 1) % n] : (i + 1) % n;
    s += pts[a * 2] * pts[b * 2 + 1] - pts[b * 2] * pts[a * 2 + 1];
  }
  return s;
}
inline bool inTri(const double* p, const double* a, const double* b, const double* c) {
  const double d1 = (p[0] - b[0]) * (a[1] - b[1]) - (a[0] - b[0]) * (p[1] - b[1]);
  const double d2 = (p[0] - c[0]) * (b[1] - c[1]) - (b[0] - c[0]) * (p[1] - c[1]);
  const double d3 = (p[0] - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (p[1] - a[1]);
  return !((d1 < 0 || d2 < 0 || d3 < 0) && (d1 > 0 || d2 > 0 || d3 > 0));
}

void triangulate(const double* pts, int count, std::vector<int>& out) {
  std::vector<int> V;
  out.clear();
  for (int i = 0; i < count; i += 1) {
    if (V.empty()) { V.push_back(i); continue; }
    const int q = V.back();
    if (hypot2(pts[i * 2] - pts[q * 2], pts[i * 2 + 1] - pts[q * 2 + 1]) > 1e-9) V.push_back(i);
  }
  if (V.size() > 2) { const int f = V.front(), l = V.back(); if (hypot2(pts[f * 2] - pts[l * 2], pts[f * 2 + 1] - pts[l * 2 + 1]) <= 1e-9) V.pop_back(); }
  const bool ccw = signedAreaOf(pts, &V, static_cast<int>(V.size())) > 0;
  if (!ccw) { for (std::size_t a = 0, b = V.size(); a + 1 < b; a += 1) { b -= 1; std::swap(V[a], V[b]); } }
  long long guard = static_cast<long long>(V.size()) * static_cast<long long>(V.size());
  while (V.size() > 3 && guard-- > 0) {
    bool cut = false;
    const int L = static_cast<int>(V.size());
    for (int k = 0; k < L; k += 1) {
      const int i0 = V[(k + L - 1) % L], i1 = V[k], i2 = V[(k + 1) % L];
      const double* a = pts + i0 * 2; const double* b = pts + i1 * 2; const double* c = pts + i2 * 2;
      const double cr = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]);
      if (cr <= 1e-14) continue;
      bool inside = false;
      for (const int j : V) {
        if (j == i0 || j == i1 || j == i2) continue;
        if (inTri(pts + j * 2, a, b, c)) { inside = true; break; }
      }
      if (inside) continue;
      out.push_back(i0); out.push_back(i1); out.push_back(i2);
      V.erase(V.begin() + k);
      cut = true;
      break;
    }
    if (!cut) break;
  }
  if (V.size() == 3) { out.push_back(V[0]); out.push_back(V[1]); out.push_back(V[2]); }
  if (!ccw) for (std::size_t k = 0; k + 2 < out.size(); k += 3) std::swap(out[k + 1], out[k + 2]);
}

/** pts: rings * n points of x, y, ring after ring. */
void loft(const double* pts, const double* z, const uint8_t* hard, int rings, int n, bool capStart, bool capEnd, Mesh& b) {
  b.clear();
  const bool ccw = signedAreaOf(pts, nullptr, n) > 0;
  std::vector<std::vector<int>> bands(1, std::vector<int>(1, 0));
  for (int k = 1; k < rings; k += 1) {
    bands.back().push_back(k);
    if (hard[k] && k < rings - 1) bands.emplace_back(1, k);
  }
  std::vector<double> len(n + 1, 0.0);
  for (int i = 1; i <= n; i += 1) {
    const double* p = pts + (i - 1) * 2; const double* q = pts + (i % n) * 2;
    len[i] = len[i - 1] + hypot2(q[0] - p[0], q[1] - p[1]);
  }
  const double total = orOne(len[n]);
  std::vector<float> acc;
  for (const std::vector<int>& band : bands) {
    const int R = static_cast<int>(band.size());
    acc.assign(static_cast<std::size_t>(R) * n * 3, 0.f);
    const auto P = [&](int r, int i, double* o) {
      const int ring = band[r];
      const double* p = pts + (static_cast<std::size_t>(ring) * n + (((i % n) + n) % n)) * 2;
      o[0] = p[0]; o[1] = p[1]; o[2] = z[ring];
    };
    double a[3], bb[3], c[3], d[3];
    for (int r = 0; r < R - 1; r += 1) for (int i = 0; i < n; i += 1) {
      P(r, i, a); P(r, i + 1, bb); P(r + 1, i + 1, c); P(r + 1, i, d);
      const double e10 = c[0] - a[0], e11 = c[1] - a[1], e12 = c[2] - a[2], e20 = d[0] - bb[0], e21 = d[1] - bb[1], e22 = d[2] - bb[2];
      double nx = e11 * e22 - e12 * e21, ny = e12 * e20 - e10 * e22, nz = e10 * e21 - e11 * e20;
      if (!ccw) { nx = -nx; ny = -ny; nz = -nz; }
      const double l = hypot3(nx, ny, nz);
      if (l < 1e-14) continue;
      nx /= l; ny /= l; nz /= l;
      const int corners[4][2] = {{r, i}, {r, i + 1}, {r + 1, i + 1}, {r + 1, i}};
      for (const auto& rc : corners) {
        const std::size_t k = (static_cast<std::size_t>(rc[0]) * n + (rc[1] % n)) * 3;
        acc[k] = static_cast<float>(static_cast<double>(acc[k]) + nx);
        acc[k + 1] = static_cast<float>(static_cast<double>(acc[k + 1]) + ny);
        acc[k + 2] = static_cast<float>(static_cast<double>(acc[k + 2]) + nz);
      }
    }
    const uint32_t base = b.count();
    for (int r = 0; r < R; r += 1) for (int i = 0; i <= n; i += 1) {
      const std::size_t k = (static_cast<std::size_t>(r) * n + (i % n)) * 3;
      double p[3];
      P(r, i, p);
      double nx = acc[k], ny = acc[k + 1], nz = acc[k + 2];
      const double l = orOne(hypot3(nx, ny, nz));
      nx /= l; ny /= l; nz /= l;
      b.vertex(p[0], p[1], p[2], nx, ny, nz, len[i] / total, p[2]);
    }
    const uint32_t W = n + 1;
    for (int r = 0; r < R - 1; r += 1) for (int i = 0; i < n; i += 1) {
      const uint32_t x = base + r * W + i, y = base + (r + 1) * W + i;
      if (ccw) { b.tri(x, x + 1, y + 1); b.tri(x, y + 1, y); } else { b.tri(x, y + 1, x + 1); b.tri(x, y, y + 1); }
    }
  }
  std::vector<int> tris;
  const auto cap = [&](int ring, int facing) {
    const double* at = pts + static_cast<std::size_t>(ring) * n * 2;
    triangulate(at, n, tris);
    const uint32_t base = b.count();
    for (int i = 0; i < n; i += 1) b.vertex(at[i * 2], at[i * 2 + 1], z[ring], 0, 0, facing, at[i * 2], at[i * 2 + 1]);
    for (std::size_t k = 0; k + 2 < tris.size(); k += 3) {
      if (facing > 0) b.tri(base + tris[k], base + tris[k + 1], base + tris[k + 2]);
      else b.tri(base + tris[k], base + tris[k + 2], base + tris[k + 1]);
    }
  };
  if (capStart) cap(0, -1);
  if (capEnd) cap(rings - 1, 1);
}

/** The upper part of invert(), as normalMatrix takes it: the float results, rows then columns of the 3 by 3. */
void normalMatrix(const float* f, float* n3) {
  double a[16];
  for (int i = 0; i < 16; i += 1) a[i] = f[i];
  const double b00 = a[0] * a[5] - a[1] * a[4], b01 = a[0] * a[6] - a[2] * a[4], b02 = a[0] * a[7] - a[3] * a[4];
  const double b03 = a[1] * a[6] - a[2] * a[5], b04 = a[1] * a[7] - a[3] * a[5], b05 = a[2] * a[7] - a[3] * a[6];
  const double b06 = a[8] * a[13] - a[9] * a[12], b07 = a[8] * a[14] - a[10] * a[12], b08 = a[8] * a[15] - a[11] * a[12];
  const double b09 = a[9] * a[14] - a[10] * a[13], b10 = a[9] * a[15] - a[11] * a[13], b11 = a[10] * a[15] - a[11] * a[14];
  const double det = b00 * b11 - b01 * b10 + b02 * b09 + b03 * b08 - b04 * b07 + b05 * b06;
  if (det == 0 || std::isnan(det)) { const float id[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1}; for (int i = 0; i < 9; i += 1) n3[i] = id[i]; return; }
  const double d = 1 / det;
  n3[0] = static_cast<float>((a[5] * b11 - a[6] * b10 + a[7] * b09) * d);
  n3[3] = static_cast<float>((a[2] * b10 - a[1] * b11 - a[3] * b09) * d);
  n3[6] = static_cast<float>((a[13] * b05 - a[14] * b04 + a[15] * b03) * d);
  n3[1] = static_cast<float>((a[6] * b08 - a[4] * b11 - a[7] * b07) * d);
  n3[4] = static_cast<float>((a[0] * b11 - a[2] * b08 + a[3] * b07) * d);
  n3[7] = static_cast<float>((a[14] * b02 - a[12] * b05 - a[15] * b01) * d);
  n3[2] = static_cast<float>((a[4] * b10 - a[5] * b08 + a[7] * b06) * d);
  n3[5] = static_cast<float>((a[1] * b08 - a[0] * b10 - a[3] * b06) * d);
  n3[8] = static_cast<float>((a[12] * b04 - a[13] * b02 + a[15] * b00) * d);
}

/** out: n positions numbers, then n normal numbers. */
void transform(const float* pos, const float* nor, std::size_t n, const float* mat, float* out) {
  float n3[9];
  normalMatrix(mat, n3);
  double m[16], N[9];
  for (int i = 0; i < 16; i += 1) m[i] = mat[i];
  for (int i = 0; i < 9; i += 1) N[i] = n3[i];
  float* o = out + n;
  for (std::size_t k = 0; k + 2 < n; k += 3) {
    const double x = pos[k], y = pos[k + 1], z = pos[k + 2];
    const double w = m[3] * x + m[7] * y + m[11] * z + m[15];
    out[k] = static_cast<float>((m[0] * x + m[4] * y + m[8] * z + m[12]) / w);
    out[k + 1] = static_cast<float>((m[1] * x + m[5] * y + m[9] * z + m[13]) / w);
    out[k + 2] = static_cast<float>((m[2] * x + m[6] * y + m[10] * z + m[14]) / w);
    const double a = nor[k], b = nor[k + 1], c = nor[k + 2];
    const double nx = N[0] * a + N[3] * b + N[6] * c, ny = N[1] * a + N[4] * b + N[7] * c, nz = N[2] * a + N[5] * b + N[8] * c;
    const double l = orOne(hypot3(nx, ny, nz));
    o[k] = static_cast<float>(nx / l); o[k + 1] = static_cast<float>(ny / l); o[k + 2] = static_cast<float>(nz / l);
  }
}

void send(const Mesh& m) {
  std::vector<uint32_t> all(4);
  all[0] = static_cast<uint32_t>(m.p.size()); all[1] = static_cast<uint32_t>(m.t.size()); all[2] = static_cast<uint32_t>(m.a.size()); all[3] = static_cast<uint32_t>(m.i.size());
  const std::size_t head = 4;
  all.resize(head + m.p.size() * 2 + m.t.size() + m.a.size() + m.i.size());
  char* at = reinterpret_cast<char*>(all.data() + head);
  const auto copy = [&](const void* from, std::size_t bytes) { if (bytes) std::memcpy(at, from, bytes); at += bytes; };
  copy(m.p.data(), m.p.size() * 4); copy(m.n.data(), m.n.size() * 4); copy(m.t.data(), m.t.size() * 4); copy(m.a.data(), m.a.size() * 4); copy(m.i.data(), m.i.size() * 4);
  kp::out(all);
}

struct {
  std::vector<double> pts, z;
  std::vector<uint8_t> hard;
  int rings = 0, n = 0;
  bool capStart = false, capEnd = false;
  Mesh mesh;
  std::vector<float> pos, nor, out;
  float mat[16];
} held;
}  // namespace

KP_EXPORT int kp_triangulate(const double* pts, int n) {
  KP_GUARD(
      std::vector<int> out;
      triangulate(pts, n, out);
      kp::out(out);)
}
KP_EXPORT int kp_loft(const double* pts, const double* z, const uint8_t* hard, int rings, int n, int capStart, int capEnd) {
  KP_GUARD(
      Mesh m;
      loft(pts, z, hard, rings, n, capStart != 0, capEnd != 0, m);
      send(m);)
}
KP_EXPORT int kp_transform(const float* pos, const float* nor, std::size_t n, const float* mat) {
  KP_GUARD(
      std::vector<float> out(n * 2);
      transform(pos, nor, n, mat, out.data());
      kp::out(out);)
}

KP_EXPORT void kp_loft_prepare(const double* pts, const double* z, const uint8_t* hard, int rings, int n, int capStart, int capEnd) {
  held.pts.assign(pts, pts + static_cast<std::size_t>(rings) * n * 2);
  held.z.assign(z, z + rings);
  held.hard.assign(hard, hard + rings);
  held.rings = rings; held.n = n; held.capStart = capStart != 0; held.capEnd = capEnd != 0;
}
KP_EXPORT double kp_loft_repeat(int n) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) {
    keep(held.pts.data());
    loft(held.pts.data(), held.z.data(), held.hard.data(), held.rings, held.n, held.capStart, held.capEnd, held.mesh);
    keep(held.mesh.p.data());
    sum += held.mesh.n[i % held.mesh.n.size()];
  }
  return sum;
}
KP_EXPORT void kp_transform_prepare(const float* pos, const float* nor, std::size_t n, const float* mat) {
  held.pos.assign(pos, pos + n);
  held.nor.assign(nor, nor + n);
  held.out.resize(n * 2);
  std::memcpy(held.mat, mat, sizeof held.mat);
}
KP_EXPORT double kp_transform_repeat(int n) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) {
    keep(held.pos.data());
    transform(held.pos.data(), held.nor.data(), held.pos.size(), held.mat, held.out.data());
    keep(held.out.data());
    sum += held.out[i % held.out.size()];
  }
  return sum;
}
