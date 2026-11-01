// keel/ui: the polygon rasteriser that fonts, icons and cursors all go through, and the crisp pass after it.
#include "keel/js_math.hpp"
#include "kp.hpp"

#include <cmath>

namespace {
inline void keep(const void* p) { __asm__ volatile("" : : "r"(p) : "memory"); }

struct Edge { double x0, y0, x1, y1; int dir; };

void span(float* cov, int w, int py, double a, double b, double share) {
  if (b <= 0 || a >= w) return;
  a = keel::js::max(a, 0);
  b = keel::js::min(b, w);
  const int ia = static_cast<int>(std::floor(a)), ib = static_cast<int>(std::floor(b));
  const int row = py * w;
  const auto add = [&](int at, double v) { cov[at] = static_cast<float>(static_cast<double>(cov[at]) + v); };
  if (ia == ib) { add(row + ia, (b - a) * share); return; }
  add(row + ia, (ia + 1 - a) * share);
  for (int x = ia + 1; x < ib; x += 1) add(row + x, share);
  if (ib < w) add(row + ib, (b - ib) * share);
}

/** coords: every contour's numbers end to end. lens: how many numbers each contour has. */
void rasterize(const double* coords, const int* lens, int contours, int w, int h, bool evenodd, double sub, std::vector<float>& cov, std::vector<Edge>& edges, std::vector<double>& xs, std::vector<int>& ds, std::vector<int>& order) {
  cov.assign(static_cast<std::size_t>(w) * h, 0.f);
  edges.clear();
  const double* c = coords;
  for (int q = 0; q < contours; q += 1) {
    const int n = lens[q] >> 1;
    for (int i = 0; i < n; i += 1) {
      const double ax = c[i * 2], ay = c[i * 2 + 1];
      const int j = (i + 1) % n;
      const double bx = c[j * 2], by = c[j * 2 + 1];
      if (ay == by) continue;
      if (ay < by) edges.push_back({ax, ay, bx, by, 1});
      else edges.push_back({bx, by, ax, ay, -1});
    }
    c += lens[q];
  }
  if (edges.empty()) return;
  const double share = 1 / sub;
  for (int py = 0; py < h; py += 1) {
    for (int s = 0; s < sub; s += 1) {
      const double y = py + (s + 0.5) * share;
      xs.clear(); ds.clear();
      for (const Edge& e : edges) {
        if (y < e.y0 || y >= e.y1) continue;
        xs.push_back(e.x0 + ((y - e.y0) / (e.y1 - e.y0)) * (e.x1 - e.x0));
        ds.push_back(e.dir);
      }
      if (xs.size() < 2) continue;
      // Stable, as Array.prototype.sort is.
      order.clear();
      for (int i = 0; i < static_cast<int>(xs.size()); i += 1) {
        int k = i;
        order.push_back(i);
        while (k > 0 && xs[i] < xs[order[k - 1]]) { order[k] = order[k - 1]; k -= 1; }
        order[k] = i;
      }
      int wind = 0;
      for (std::size_t k = 0; k + 1 < order.size(); k += 1) {
        const int i = order[k];
        wind = evenodd ? wind ^ 1 : wind + ds[i];
        if (wind == 0) continue;
        span(cov.data(), w, py, xs[i], xs[order[k + 1]], share);
      }
    }
  }
  for (float& v : cov) if (v > 1) v = 1;
}

void crisp(const float* cov, int w, int h, double threshold, double touch, double keepAt, std::vector<uint8_t>& out) {
  const std::size_t total = static_cast<std::size_t>(w) * h;
  out.resize(total);
  for (std::size_t i = 0; i < total; i += 1) out[i] = static_cast<double>(cov[i]) >= threshold ? 1 : 0;
  const auto pass = [&](int count, int len, auto at) {
    for (int l = 0; l < count; l += 1) {
      int k = 0;
      while (k < len) {
        if (static_cast<double>(cov[at(l, k)]) <= touch) { k += 1; continue; }
        int best = -1, run = 0;
        double bestCov = 0;
        bool any = false;
        while (k < len && static_cast<double>(cov[at(l, k)]) > touch) {
          const int i = at(l, k);
          if (out[i]) any = true;
          if (static_cast<double>(cov[i]) > bestCov) { bestCov = cov[i]; best = i; }
          k += 1;
          run += 1;
        }
        if (!any && run <= 2 && best >= 0 && bestCov >= keepAt) out[best] = 1;
      }
    }
  };
  pass(h, w, [w](int y, int x) { return y * w + x; });
  pass(w, h, [w](int x, int y) { return y * w + x; });
}

struct Work {
  std::vector<float> cov;
  std::vector<Edge> edges;
  std::vector<double> xs, coords;
  std::vector<int> ds, order, lens;
  std::vector<uint8_t> bits;
  int w = 0, h = 0;
  bool evenodd = false;
  double sub = 5, threshold = 0.5, touch = 0.08, at = 0.22;
} held;
}  // namespace

KP_EXPORT int kp_rasterize(const double* coords, const int* lens, int contours, int w, int h, int evenodd, double sub) {
  KP_GUARD(
      Work k;
      rasterize(coords, lens, contours, w, h, evenodd != 0, sub, k.cov, k.edges, k.xs, k.ds, k.order);
      kp::out(k.cov);)
}
KP_EXPORT int kp_crisp(const float* cov, int w, int h, double threshold, double touch, double at) {
  KP_GUARD(
      std::vector<uint8_t> out;
      crisp(cov, w, h, threshold, touch, at, out);
      kp::out(out);)
}

KP_EXPORT void kp_raster_prepare(const double* coords, std::size_t numbers, const int* lens, int contours, int w, int h, int evenodd, double sub) {
  held.coords.assign(coords, coords + numbers);
  held.lens.assign(lens, lens + contours);
  held.w = w; held.h = h; held.evenodd = evenodd != 0; held.sub = sub;
}
KP_EXPORT double kp_raster_repeat(int n) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) {
    keep(held.coords.data());
    rasterize(held.coords.data(), held.lens.data(), static_cast<int>(held.lens.size()), held.w, held.h, held.evenodd, held.sub, held.cov, held.edges, held.xs, held.ds, held.order);
    keep(held.cov.data());
    sum += held.cov[i % held.cov.size()];
  }
  return sum;
}
KP_EXPORT void kp_crisp_prepare(const float* cov, int w, int h) {
  held.cov.assign(cov, cov + static_cast<std::size_t>(w) * h);
  held.w = w; held.h = h;
}
KP_EXPORT int kp_crisp_repeat(int n) {
  int sum = 0;
  for (int i = 0; i < n; i += 1) {
    keep(held.cov.data());
    crisp(held.cov.data(), held.w, held.h, held.threshold, held.touch, held.at, held.bits);
    keep(held.bits.data());
    sum += held.bits[i % held.bits.size()];
  }
  return sum;
}
