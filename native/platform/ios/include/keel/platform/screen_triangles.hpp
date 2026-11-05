// Triangles in the world to picture pixels, for App::drawn_screen: a perspective camera (an eye, its right, up and forward,
// and the tangent of half its height's field of view) over a picture width by height, top row 0. Each triangle is cut at
// the near plane first, so one partly behind the eye lands where the draw puts it, not mirrored through the eye.
#pragma once
#include <array>
#include <cstddef>
#include <vector>

namespace keel::platform {

struct ScreenCamera {
  std::array<double, 3> eye{}, right{1, 0, 0}, up{0, 1, 0}, forward{0, 0, 1};
  double tan_half_fov = 0.5773502691896257, near = 0.05;
  int width = 1, height = 1;

  /** Adds the triangle a, b, c (world points) to `xy`: x, y a vertex in pixels, as one triangle or two once cut. */
  void add(const std::array<double, 3>& a, const std::array<double, 3>& b, const std::array<double, 3>& c, std::vector<float>& xy) const {
    struct V { double x, y, z; };
    const auto view = [&](const std::array<double, 3>& p) {
      const double d[3] = {p[0] - eye[0], p[1] - eye[1], p[2] - eye[2]};
      return V{d[0] * right[0] + d[1] * right[1] + d[2] * right[2], d[0] * up[0] + d[1] * up[1] + d[2] * up[2], d[0] * forward[0] + d[1] * forward[1] + d[2] * forward[2]};
    };
    const V in[3] = {view(a), view(b), view(c)};
    V out[4];
    int n = 0;
    for (int i = 0; i < 3; i += 1) {
      const V& p = in[i];
      const V& q = in[(i + 1) % 3];
      const bool p_in = p.z >= near, q_in = q.z >= near;
      if (p_in) out[n++] = p;
      if (p_in != q_in) {
        const double t = (near - p.z) / (q.z - p.z);
        out[n++] = V{p.x + (q.x - p.x) * t, p.y + (q.y - p.y) * t, near};
      }
    }
    if (n < 3) return;
    const double w = width, h = height, aspect = w / h;
    const auto pixel = [&](const V& v, float* to) {
      to[0] = float(w / 2 + v.x / (v.z * tan_half_fov * aspect) * (w / 2));
      to[1] = float(h / 2 - v.y / (v.z * tan_half_fov) * (h / 2));
    };
    for (int k = 1; k + 1 < n; k += 1) {
      const std::size_t at = xy.size();
      xy.resize(at + 6);
      pixel(out[0], &xy[at]), pixel(out[k], &xy[at + 2]), pixel(out[k + 1], &xy[at + 4]);
    }
  }
};

}  // namespace keel::platform
