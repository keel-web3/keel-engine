// packages/shapes/src/nets.ts: surface nets, one vertex per cell the surface crosses, normals from the gradient.
#include <stdexcept>

#include "js.hpp"
#include "keel/shapes.hpp"

namespace keel::shapes {
namespace {

constexpr int CORNERS[8][3] = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {1, 1, 0}, {0, 0, 1}, {1, 0, 1}, {0, 1, 1}, {1, 1, 1}};
constexpr int EDGES[12][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7}, {0, 2}, {1, 3}, {4, 6}, {5, 7}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};

void face(MeshBuilder& b, const std::array<int, 4>& q, bool inside) {
  for (const int v : q) if (v < 0) return;
  const auto u = [&](int k) { return static_cast<std::uint32_t>(q[k]); };
  if (inside) b.quad(u(0), u(1), u(2), u(3));
  else b.quad(u(0), u(3), u(2), u(1));
}

}  // namespace

Mesh surface_nets(const Field& field, const V3& min, const V3& max, double cell) {
  for (int k = 0; k < 3; ++k) {
    if (!std::isfinite(min[k]) || !std::isfinite(max[k])) throw std::range_error("non-finite surface bounds");
    if (max[k] <= min[k]) return {};
  }
  if (!(cell > 0 && std::isfinite(cell))) throw std::range_error("invalid surface cell size");
  const V3 o = {min[0] - cell, min[1] - cell, min[2] - cell};
  std::array<int, 3> n{};
  for (int k = 0; k < 3; k += 1) n[k] = static_cast<int>(js::max(1, js::ceil((max[k] + cell - o[k]) / cell)));
  const int nx = n[0], ny = n[1], nz = n[2];
  const std::size_t sx = nx + 1, sxy = sx * (ny + 1);
  std::vector<double> values(sxy * (nz + 1));
  for (int k = 0; k <= nz; k += 1) for (int j = 0; j <= ny; j += 1) for (int i = 0; i <= nx; i += 1) {
    values[i + j * sx + k * sxy] = field(o[0] + i * cell, o[1] + j * cell, o[2] + k * cell);
  }
  MeshBuilder b;
  std::vector<int> cell_vert(static_cast<std::size_t>(nx) * ny * nz, -1);
  const double e = cell * 0.5;
  const auto at = [&](int i, int j, int k) { return values[i + j * sx + k * sxy]; };
  for (int k = 0; k < nz; k += 1) for (int j = 0; j < ny; j += 1) for (int i = 0; i < nx; i += 1) {
    double v[8];
    for (int c = 0; c < 8; c += 1) v[c] = at(i + CORNERS[c][0], j + CORNERS[c][1], k + CORNERS[c][2]);
    V3 sum = {0, 0, 0};
    int hits = 0;
    for (const auto& [a, c] : EDGES) {
      if ((v[a] < 0) == (v[c] < 0)) continue;
      const double t = v[a] / (v[a] - v[c]);
      for (int q = 0; q < 3; q += 1) sum[q] = sum[q] + CORNERS[a][q] + (CORNERS[c][q] - CORNERS[a][q]) * t;
      hits += 1;
    }
    if (!hits) continue;
    const double px = o[0] + (i + sum[0] / hits) * cell, py = o[1] + (j + sum[1] / hits) * cell, pz = o[2] + (k + sum[2] / hits) * cell;
    const double gx = field(px + e, py, pz) - field(px - e, py, pz);
    const double gy = field(px, py + e, pz) - field(px, py - e, pz);
    const double gz = field(px, py, pz + e) - field(px, py, pz - e);
    cell_vert[i + j * nx + k * nx * ny] = static_cast<int>(b.vert(px, py, pz, gx, gy, gz));
  }
  const auto cv = [&](int i, int j, int k) { return cell_vert[i + j * nx + k * nx * ny]; };
  // (Each grid edge the surface crosses joins the four cells round it; the sign along the edge picks the winding.)
  for (int k = 1; k < nz; k += 1) for (int j = 1; j < ny; j += 1) for (int i = 0; i < nx; i += 1) {
    const bool a = at(i, j, k) < 0, c = at(i + 1, j, k) < 0;
    if (a == c) continue;
    face(b, {cv(i, j - 1, k - 1), cv(i, j, k - 1), cv(i, j, k), cv(i, j - 1, k)}, a);
  }
  for (int k = 1; k < nz; k += 1) for (int j = 0; j < ny; j += 1) for (int i = 1; i < nx; i += 1) {
    const bool a = at(i, j, k) < 0, c = at(i, j + 1, k) < 0;
    if (a == c) continue;
    face(b, {cv(i - 1, j, k - 1), cv(i - 1, j, k), cv(i, j, k), cv(i, j, k - 1)}, a);
  }
  for (int k = 0; k < nz; k += 1) for (int j = 1; j < ny; j += 1) for (int i = 1; i < nx; i += 1) {
    const bool a = at(i, j, k) < 0, c = at(i, j, k + 1) < 0;
    if (a == c) continue;
    face(b, {cv(i - 1, j - 1, k), cv(i, j - 1, k), cv(i, j, k), cv(i - 1, j, k)}, a);
  }
  return b.done();
}

}  // namespace keel::shapes
