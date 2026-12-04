// packages/shapes/src/solid.ts: solids and voxels for the bake mesh pass, physics and the voxel builder.
#include "js.hpp"
#include "keel/shapes.hpp"

namespace keel::shapes {

Voxels fill(const Node& node, double cell) {
  const Bounds b = bounds_of(node);
  const Field f = sdf_of(node);
  Voxels v;
  v.cell = cell;
  for (int i = 0; i < 3; i += 1) v.size[i] = static_cast<int>(js::max(1, js::ceil((b.max[i] - b.min[i]) / cell - 1e-9)));
  for (int i = 0; i < 3; i += 1) v.origin[i] = (b.min[i] + b.max[i] - v.size[i] * cell) / 2;
  const int nx = v.size[0], ny = v.size[1], nz = v.size[2];
  v.cells.assign(static_cast<std::size_t>(nx) * ny * nz, 0);
  for (int k = 0; k < nz; k += 1) for (int j = 0; j < ny; j += 1) for (int i = 0; i < nx; i += 1) {
    const double d = f(v.origin[0] + (i + 0.5) * cell, v.origin[1] + (j + 0.5) * cell, v.origin[2] + (k + 0.5) * cell);
    v.cells[i + j * nx + k * nx * ny] = d <= 0 ? 1 : 0;
  }
  return v;
}

std::vector<Solid> voxel_boxes(const Voxels& v) {
  const int nx = v.size[0], ny = v.size[1], nz = v.size[2];
  std::vector<std::uint8_t> used(v.cells.size(), 0);
  std::vector<Solid> out;
  const auto at = [&](int i, int j, int k) { return static_cast<std::size_t>(i + j * nx + k * nx * ny); };
  const auto free = [&](int i, int j, int k) { return v.cells[at(i, j, k)] == 1 && used[at(i, j, k)] == 0; };
  for (int j = 0; j < ny; j += 1) for (int k = 0; k < nz; k += 1) for (int i = 0; i < nx; i += 1) {
    if (!free(i, j, k)) continue;
    int w = 1;
    while (i + w < nx && free(i + w, j, k)) w += 1;
    const auto row = [&](int z) {
      for (int a = 0; a < w; a += 1) if (!free(i + a, j, z)) return false;
      return true;
    };
    int d = 1;
    while (k + d < nz && row(k + d)) d += 1;
    const auto layer = [&](int y) {
      for (int c = 0; c < d; c += 1) for (int a = 0; a < w; a += 1) if (!free(i + a, y, k + c)) return false;
      return true;
    };
    int h = 1;
    while (j + h < ny && layer(j + h)) h += 1;
    for (int y = 0; y < h; y += 1) for (int c = 0; c < d; c += 1) for (int a = 0; a < w; a += 1) used[at(i + a, j + y, k + c)] = 1;
    const V3& c0 = v.origin;
    const double s = v.cell;
    Solid box;
    box.kind = Solid::Kind::box;
    box.c = {c0[0] + (i + w / 2.0) * s, c0[1] + (j + h / 2.0) * s, c0[2] + (k + d / 2.0) * s};
    box.h = {(w * s) / 2, (h * s) / 2, (d * s) / 2};
    out.push_back(box);
  }
  return out;
}

Solids solids_of(const Node& node, double cell) {
  if (node.op == Op::none) {
    const ShapeDef& def = shape(node.shape);
    const Quat full = quat_of(node);
    const double s = node.scale.value_or(1);
    const V3 at = node.at.value_or(V3{0, 0, 0});
    const auto move = [&](const V3& p) {
      const V3 r = rotate(full, {p[0] * s, p[1] * s, p[2] * s});
      return V3{r[0] + at[0], r[1] + at[1], r[2] + at[2]};
    };
    const bool yaw_only = js::abs(full[0]) < 1e-9 && js::abs(full[2]) < 1e-9;
    const double yaw = yaw_only ? 2 * js::atan2(full[1], full[3]) : 0;
    if (def.solids) {
      std::vector<Solid> own = def.solids(params_of(node));
      bool fits = true;
      for (const Solid& o : own) fits = fits && (o.kind == Solid::Kind::capsule || yaw_only);
      if (fits) {
        for (Solid& o : own) {
          if (o.kind == Solid::Kind::capsule) {
            o.a = move(o.a);
            o.b = move(o.b);
            o.r = o.r * s;
          } else {
            o.c = move(o.c);
            o.h = {o.h[0] * s, o.h[1] * s, o.h[2] * s};
            o.yaw = yaw;
          }
        }
        return {true, own};
      }
    }
  }
  return {false, voxel_boxes(fill(node, cell))};
}

}  // namespace keel::shapes
