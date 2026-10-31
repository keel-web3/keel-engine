// packages/elevation/src/grid.ts.
#include <cmath>
#include <limits>
#include <stdexcept>

#include "keel/elevation.hpp"
#include "keel/js_math.hpp"
#include "keel/plain.hpp"

namespace keel {

HeightGrid create_grid(double x0, double z0, double cell, int w, int h, double height) {
  if (!(cell > 0 && w >= 2 && h >= 2)) throw std::range_error("A height grid needs a positive cell and at least 2x2 whole cells");
  return {x0, z0, cell, w, h, std::vector<float>(static_cast<std::size_t>(w) * h, static_cast<float>(height))};
}

HeightGrid grid_over(double x0, double z0, double width, double depth, double cell) {
  return create_grid(x0, z0, cell, static_cast<int>(js::max(2, std::ceil(width / cell) + 1)), static_cast<int>(js::max(2, std::ceil(depth / cell) + 1)));
}

std::vector<std::uint8_t> save_grid(const HeightGrid& g) {
  PlainWriter w;
  w.value(g.x0);
  w.value(g.z0);
  w.value(g.cell);
  w.value(g.w);
  w.value(g.h);
  w.array(g.data);
  return w.take();
}

HeightGrid load_grid(std::span<const std::uint8_t> bytes) {
  PlainReader r(bytes);
  HeightGrid g;
  g.x0 = r.value<double>();
  g.z0 = r.value<double>();
  g.cell = r.value<double>();
  g.w = r.value<int>();
  g.h = r.value<int>();
  g.data = r.array<float>();
  return g;
}

double sample(const HeightGrid& g, double x, double z) {
  const double u = js::max(0, js::min(g.w - 1, (x - g.x0) / g.cell)), v = js::max(0, js::min(g.h - 1, (z - g.z0) / g.cell));
  const int i = static_cast<int>(js::min(g.w - 2, std::floor(u))), j = static_cast<int>(js::min(g.h - 2, std::floor(v)));
  const double fu = u - i, fv = v - j;
  const float* d = g.data.data();
  const std::size_t k = static_cast<std::size_t>(j) * g.w + i;
  const double a = d[k], b = d[k + 1], c = d[k + g.w], e = d[k + g.w + 1];
  return (a * (1 - fu) + b * fu) * (1 - fv) + (c * (1 - fu) + e * fu) * fv;
}

std::array<double, 3> Elevation::normal_at(double x, double z) const {
  const double e = grid->cell * 0.5;
  const double dx = sample(*grid, x + e, z) - sample(*grid, x - e, z), dz = sample(*grid, x, z + e) - sample(*grid, x, z - e);
  const double nx = -dx / (2 * e), nz = -dz / (2 * e), l = std::sqrt(nx * nx + 1 + nz * nz);
  return {nx / l, 1 / l, nz / l};
}

Elevation elevation_of(const HeightGrid& g) {
  double lo = std::numeric_limits<double>::infinity(), hi = -lo, slope = 0;
  for (int j = 0; j < g.h; ++j) {
    for (int i = 0; i < g.w; ++i) {
      const std::size_t k = static_cast<std::size_t>(j) * g.w + i;
      const double v = g.data[k];
      if (v < lo) lo = v;
      if (v > hi) hi = v;
      if (i + 1 < g.w) slope = js::max(slope, std::fabs(g.data[k + 1] - v) / g.cell);
      if (j + 1 < g.h) slope = js::max(slope, std::fabs(g.data[k + g.w] - v) / g.cell);
    }
  }
  return {&g, lo, hi, slope};
}

std::array<double, 2> range_under(const HeightGrid& g, double x, double z, double hw, double hd, double c, double s) {
  double lo = std::numeric_limits<double>::infinity(), hi = -lo;
  const auto take = [&](double px, double pz) {
    const double y = sample(g, px, pz);
    if (y < lo) lo = y;
    if (y > hi) hi = y;
  };
  const double step = g.cell / 4;
  const double edges[4][4] = {{-hw, -hd, hw, -hd}, {hw, -hd, hw, hd}, {hw, hd, -hw, hd}, {-hw, hd, -hw, -hd}};
  for (const auto& e : edges) {
    const double ax = e[0], az = e[1], bx = e[2], bz = e[3];
    const int n = static_cast<int>(js::max(1, std::ceil(std::sqrt((bx - ax) * (bx - ax) + (bz - az) * (bz - az)) / step)));
    for (int k = 0; k < n; ++k) {
      const double u = ax + ((bx - ax) * k) / n, v = az + ((bz - az) * k) / n;
      take(x + u * c + v * s, z - u * s + v * c);
    }
  }
  const double r = std::sqrt(hw * hw + hd * hd);
  const int i0 = static_cast<int>(js::max(0, std::floor((x - r - g.x0) / g.cell))), i1 = static_cast<int>(js::min(g.w - 1, std::ceil((x + r - g.x0) / g.cell)));
  const int j0 = static_cast<int>(js::max(0, std::floor((z - r - g.z0) / g.cell))), j1 = static_cast<int>(js::min(g.h - 1, std::ceil((z + r - g.z0) / g.cell)));
  for (int j = j0; j <= j1; ++j) {
    for (int i = i0; i <= i1; ++i) {
      const double px = g.x0 + i * g.cell - x, pz = g.z0 + j * g.cell - z, u = px * c - pz * s, v = px * s + pz * c;
      if (std::fabs(u) <= hw && std::fabs(v) <= hd) {
        const double y = g.data[static_cast<std::size_t>(j) * g.w + i];
        if (y < lo) lo = y;
        if (y > hi) hi = y;
      }
    }
  }
  return {lo, hi};
}

}  // namespace keel
