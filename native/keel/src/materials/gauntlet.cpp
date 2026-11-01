// packages/materials/src/gauntlet.ts: does a generated sheet still look like the exact one it came from?
#include <algorithm>
#include <cmath>
#include <limits>

#include "keel/js_math.hpp"
#include "keel/jsmath.hpp"
#include "keel/materials.hpp"

namespace keel::materials {

const GauntletLimits kGauntletLimits{13, 8, {0.9, 1.5}, {0.9, 1.6}, {0.9, 1.15}, {0.8, 1.3}, {0.65, 1.5}};
const GauntletLimits kFidelityLimits{2, 3, {0.95, 1.05}, {0.95, 1.05}, {0.95, 1.05}, {0.95, 1.05}, {0.95, 1.05}};

namespace {

struct Stats {
  std::vector<double> mean;
  std::array<std::array<double, 21>, 3> quantiles{};
  double edge = 0, fine = 0, coarse = 0, spread = 0, cellStd = 0;
};

Stats stats_of(const Raster& art, const MaterialLayout& layout, int family) {
  const int C = layout.columns, N = layout.pixels, Q = C * N;
  const int ox = (family % layout.blocks) * Q, oy = family / layout.blocks * Q;
  const auto at = [&](int x, int y, int k) { return static_cast<double>(art.rgba[(static_cast<std::size_t>(oy + y) * art.width + ox + x) * 4 + k]); };
  std::vector<double> L(static_cast<std::size_t>(Q) * Q);
  for (int y = 0; y < Q; y += 1)
    for (int x = 0; x < Q; x += 1) L[y * Q + x] = luminance(at(x, y, 0), at(x, y, 1), at(x, y, 2));
  Stats out;
  out.mean.assign(static_cast<std::size_t>(N) * N * 3, 0);
  std::vector<double> sq(static_cast<std::size_t>(N) * N, 0), cellL;
  std::array<std::vector<double>, 3> channels;
  const double cc = C * C;
  double edge = 0;
  for (int c = 0; c < C * C; c += 1) {
    double s = 0;
    for (int y = 0; y < N; y += 1) {
      for (int x = 0; x < N; x += 1) {
        const int X = (c % C) * N + x, Y = c / C * N + y;
        const double l = L[Y * Q + X];
        for (int k = 0; k < 3; k += 1) {
          out.mean[(y * N + x) * 3 + k] += at(X, Y, k) / cc;
          channels[k].push_back(at(X, Y, k));
        }
        sq[y * N + x] += (l * l) / cc;
        s += l;
        if (x + 1 < N) edge += std::fabs(L[Y * Q + X + 1] - l);
        if (y + 1 < N) edge += std::fabs(L[(Y + 1) * Q + X] - l);
      }
    }
    cellL.push_back(s / (N * N));
  }
  double spread = 0;
  for (int i = 0; i < N * N; i += 1) {
    const double m = luminance(out.mean[i * 3], out.mean[i * 3 + 1], out.mean[i * 3 + 2]);
    spread += std::sqrt(js::max(0, sq[i] - m * m)) / (N * N);
  }
  double total = 0;
  for (const double v : cellL) total = total + v;
  const double count = static_cast<double>(cellL.size()), m = total / count;
  double var = 0;
  for (const double v : cellL) var = var + jsmath::pow(v - m, 2);
  out.cellStd = std::sqrt(var / count);
  for (int k = 0; k < 3; k += 1) {
    auto& v = channels[k];
    std::sort(v.begin(), v.end());
    const double size = static_cast<double>(v.size());
    for (int i = 0; i < 21; i += 1) out.quantiles[k][i] = v[static_cast<std::size_t>(js::min(size - 1, std::floor((i / 20.0) * size)))];
  }
  const auto box = [&](int r) {
    std::vector<double> o(static_cast<std::size_t>(Q) * Q);
    for (int y = 0; y < Q; y += 1)
      for (int x = 0; x < Q; x += 1) {
        double s = 0;
        int c = 0;
        for (int dy = -r; dy <= r; dy += 1)
          for (int dx = -r; dx <= r; dx += 1) {
            const int X = x + dx, Y = y + dy;
            if (X < 0 || Y < 0 || X >= Q || Y >= Q) continue;
            s += L[Y * Q + X];
            c += 1;
          }
        o[y * Q + x] = s / c;
      }
    return o;
  };
  const std::vector<double> b1 = box(1), b3 = box(3);
  double fine = 0, coarse = 0;
  for (std::size_t i = 0; i < L.size(); i += 1) {
    fine += std::fabs(L[i] - b1[i]);
    coarse += std::fabs(b1[i] - b3[i]);
  }
  out.edge = edge / cc;
  out.fine = fine / (Q * Q);
  out.coarse = coarse / (Q * Q);
  out.spread = spread;
  return out;
}

double ratio(double a, double b) { return b == 0 ? (a == 0 ? 1 : std::numeric_limits<double>::infinity()) : a / b; }

}  // namespace

Raster to_art(const Raster& image, const MaterialLayout& layout) {
  check_raster(image);
  const int side = layout.columns * layout.pixels, count = static_cast<int>(layout.families.size());
  const int rows = (count + layout.blocks - 1) / layout.blocks;
  const int w = layout.blocks * side, h = rows * side;
  return image.width == w && image.height == h ? image : resample_area(image, w, h);
}

GauntletScore score_material(const Raster& reference, const Raster& candidate, const MaterialLayout& layout, const GauntletLimits& limits) {
  const Raster ref = to_art(reference, layout), cand = to_art(candidate, layout);
  GauntletScore out;
  out.pass = true;
  for (int f = 0; f < static_cast<int>(layout.families.size()); f += 1) {
    const Stats o = stats_of(ref, layout, f), s = stats_of(cand, layout, f);
    double mc = 0;
    for (std::size_t i = 0; i < o.mean.size(); i += 1) mc += jsmath::pow(o.mean[i] - s.mean[i], 2);
    double palette = 0;
    for (int k = 0; k < 3; k += 1)
      for (int i = 0; i < 21; i += 1) palette += std::fabs(o.quantiles[k][i] - s.quantiles[k][i]) / 63;
    FamilyScore score;
    score.name = layout.families[f];
    score.meanCell = std::sqrt(mc / static_cast<double>(o.mean.size()));
    score.palette = palette;
    score.edge = ratio(s.edge, o.edge);
    score.fine = ratio(s.fine, o.fine);
    score.coarse = ratio(s.coarse, o.coarse);
    score.spread = ratio(s.spread, o.spread);
    score.cellStd = ratio(s.cellStd, o.cellStd);
    if (score.meanCell > limits.meanCell) score.failures.push_back("meanCell");
    if (score.palette > limits.palette) score.failures.push_back("palette");
    const auto within = [&](const char* name, double v, const std::array<double, 2>& range) {
      if (!(v >= range[0] && v <= range[1])) score.failures.push_back(name);
    };
    within("edge", score.edge, limits.edge);
    within("fine", score.fine, limits.fine);
    within("coarse", score.coarse, limits.coarse);
    within("spread", score.spread, limits.spread);
    within("cellStd", score.cellStd, limits.cellStd);
    score.pass = score.failures.empty();
    out.pass = out.pass && score.pass;
    out.families.push_back(std::move(score));
  }
  return out;
}

}  // namespace keel::materials
