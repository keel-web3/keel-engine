// keel/handheld: a domed key's lathe. Links nothing, so the glue hands over the profile and the cosines and sines it works out with Math, and
// Math.hypot is ported here from V8's algorithm.
#include "kp.hpp"

#include <cmath>
#include <cstring>
#include <limits>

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

struct Mesh { std::vector<float> p, n, t; std::vector<uint32_t> i; };

/** prof: x, y pairs. table: cos, sin for each of segments + 1 steps. hard: the one crease a key has. */
void lathe(const double* prof, int count, int segments, const double* table, int hard, Mesh& b) {
  b.p.clear(); b.n.clear(); b.t.clear(); b.i.clear();
  const auto push = [](std::vector<float>& v, double a, double c, double d) { v.push_back(static_cast<float>(a)); v.push_back(static_cast<float>(c)); v.push_back(static_cast<float>(d)); };
  const int cut = hard < count - 1 ? hard : count - 1;
  for (int part = 0; part < (hard < count - 1 ? 2 : 1); part += 1) {
    const int from = part ? cut : 0, to = hard < count - 1 ? (part ? count - 1 : cut) : count - 1;
    const uint32_t base = static_cast<uint32_t>(b.p.size() / 3);
    const int size = to - from + 1;
    for (int k = from; k <= to; k += 1) {
      const double px = prof[k * 2], pz = prof[k * 2 + 1];
      const int r = k - from;
      const int pi = from + (r > 0 ? r - 1 : 0), ni = from + (r + 1 < size ? r + 1 : size - 1);
      double tr = prof[ni * 2] - prof[pi * 2], tz = prof[ni * 2 + 1] - prof[pi * 2 + 1];
      double l = hypot2(tr, tz);
      if (l == 0 || std::isnan(l)) l = 1;
      tr /= l; tz /= l;
      const double nr = tz, nz = -tr;
      for (int s = 0; s <= segments; s += 1) {
        const double c = table[s * 2], sn = table[s * 2 + 1];
        push(b.p, px * c, px * sn, pz);
        push(b.n, nr * c, nr * sn, nz);
        b.t.push_back(static_cast<float>(static_cast<double>(s) / segments));
        b.t.push_back(static_cast<float>(static_cast<double>(k) / (count - 1)));
      }
    }
    const uint32_t W = segments + 1;
    for (int r = 0; r < size - 1; r += 1) for (int s = 0; s < segments; s += 1) {
      const uint32_t a = base + r * W + s, c = base + (r + 1) * W + s;
      for (const uint32_t v : {a, a + 1, c + 1, a, c + 1, c}) b.i.push_back(v);
    }
  }
}

void send(const Mesh& m) {
  std::vector<uint32_t> all(2 + m.p.size() * 2 + m.t.size() + m.i.size());
  all[0] = static_cast<uint32_t>(m.p.size()); all[1] = static_cast<uint32_t>(m.i.size());
  char* at = reinterpret_cast<char*>(all.data() + 2);
  const auto copy = [&](const void* from, std::size_t bytes) { if (bytes) std::memcpy(at, from, bytes); at += bytes; };
  copy(m.p.data(), m.p.size() * 4); copy(m.n.data(), m.n.size() * 4); copy(m.t.data(), m.t.size() * 4); copy(m.i.data(), m.i.size() * 4);
  kp::out(all);
}

struct {
  std::vector<double> prof, table;
  int segments = 0;
  Mesh mesh;
} held;
}  // namespace

KP_EXPORT int kp_dome(const double* prof, int count, int segments, const double* table) {
  KP_GUARD(
      Mesh m;
      lathe(prof, count, segments, table, 1, m);
      send(m);)
}
KP_EXPORT void kp_dome_prepare(const double* prof, int count, int segments, const double* table) {
  held.prof.assign(prof, prof + count * 2);
  held.table.assign(table, table + (static_cast<std::size_t>(segments) + 1) * 2);
  held.segments = segments;
}
KP_EXPORT double kp_dome_repeat(int n) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) {
    keep(held.prof.data());
    lathe(held.prof.data(), static_cast<int>(held.prof.size() / 2), held.segments, held.table.data(), 1, held.mesh);
    keep(held.mesh.p.data());
    sum += held.mesh.p[i % held.mesh.p.size()];
  }
  return sum;
}
