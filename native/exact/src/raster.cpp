#include "keel/exact/raster.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace keel::exact {

Image::Image(int w, int h) : Image(w, h, 255) {}

Image::Image(int w, int h, std::uint8_t background_alpha) : width(w), height(h), rgba(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4), depth(static_cast<std::size_t>(w) * static_cast<std::size_t>(h)) { clear(background_alpha); }

void Image::clear() { clear(255); }

void Image::clear(std::uint8_t background_alpha) {
  if (background_alpha == 0) {
    std::fill(rgba.begin(), rgba.end(), 0);
  } else {
    for (std::size_t i = 0; i < rgba.size(); i += 4) {
      rgba[i] = rgba[i + 1] = rgba[i + 2] = 0;
      rgba[i + 3] = background_alpha;
    }
  }
  std::fill(depth.begin(), depth.end(), 0xffffffffu);
}

std::vector<std::uint8_t> Image::top_first() const {
  std::vector<std::uint8_t> out(rgba.size());
  const std::size_t row = static_cast<std::size_t>(width) * 4;
  for (int y = 0; y < height; y += 1) std::copy_n(rgba.data() + static_cast<std::size_t>(height - 1 - y) * row, row, out.data() + static_cast<std::size_t>(y) * row);
  return out;
}

std::int64_t floor_int(double x) { return static_cast<std::int64_t>(std::floor(x)); }

namespace {

/** How far past the picture a corner may land, in picture widths, before it's clipped: what keeps 1/16 pixels inside 32 bits. */
constexpr double kGuard = 8;

struct Polygon {
  std::array<Corner, 10> at;
  int n = 0;
};

/** Keeps the side of a plane where `distance` is at least 0. */
template <typename Distance>
void clip_plane(Polygon& polygon, int attributes, Distance&& distance) {
  Polygon out;
  for (int i = 0; i < polygon.n; i += 1) {
    const Corner& a = polygon.at[static_cast<std::size_t>(i)];
    const Corner& b = polygon.at[static_cast<std::size_t>(i + 1 == polygon.n ? 0 : i + 1)];
    const double da = distance(a), db = distance(b);
    if (da >= 0) out.at[static_cast<std::size_t>(out.n++)] = a;
    if ((da >= 0) != (db >= 0)) {
      const double t = da / (da - db);
      Corner c;
      c.x = a.x + (b.x - a.x) * t;
      c.y = a.y + (b.y - a.y) * t;
      c.z = a.z + (b.z - a.z) * t;
      for (int k = 0; k < attributes; k += 1) c.a[static_cast<std::size_t>(k)] = a.a[static_cast<std::size_t>(k)] + (b.a[static_cast<std::size_t>(k)] - a.a[static_cast<std::size_t>(k)]) * t;
      out.at[static_cast<std::size_t>(out.n++)] = c;
    }
  }
  polygon = out;
}

Filled ready(const Camera& camera, const Corner& a, const Corner& b, const Corner& c, int attributes) {
  Filled t;
  const Corner* corners[3] = {&a, &b, &c};
  std::int64_t iw[3];
  for (int i = 0; i < 3; i += 1) {
    const Corner& p = *corners[i];
    const std::size_t s = static_cast<std::size_t>(i);
    t.x[s] = static_cast<std::int32_t>(floor_int(p.x * camera.focal * 16 / p.z + 0.5) + camera.width * 8);
    t.y[s] = static_cast<std::int32_t>(floor_int(p.y * camera.focal * 16 / p.z + 0.5) + camera.height * 8);
    t.z[s] = static_cast<std::uint32_t>(std::min<std::int64_t>(floor_int(p.z * 256), 0xfffffffeLL));
    iw[i] = floor_int(1099511627776.0 / p.z);  // 2^40 / z
    if (iw[i] < 1) iw[i] = 1;
    for (int k = 0; k < attributes; k += 1) t.a[s][static_cast<std::size_t>(k)] = floor_int(p.a[static_cast<std::size_t>(k)] * 256 + 0.5);
  }
  std::int64_t top = std::max(iw[0], std::max(iw[1], iw[2]));
  int shift = 0;
  while ((top >> shift) >= (std::int64_t{1} << 18)) shift += 1;
  for (int i = 0; i < 3; i += 1) {
    const std::int64_t v = iw[i] >> shift;
    t.iw[static_cast<std::size_t>(i)] = v < 1 ? 1 : v;
  }
  return t;
}

}  // namespace

int clip_triangle(const Camera& camera, const Corner corners[3], int attributes, std::array<Filled, 8>& out) {
  const double near = camera.near, gx = camera.width * kGuard / camera.focal, gy = camera.height * kGuard / camera.focal;
  const auto inside = [&](const Corner& p) { return p.z >= near && p.x <= p.z * gx && -p.x <= p.z * gx && p.y <= p.z * gy && -p.y <= p.z * gy; };
  if (inside(corners[0]) && inside(corners[1]) && inside(corners[2])) {
    out[0] = ready(camera, corners[0], corners[1], corners[2], attributes);
    return 1;
  }
  Polygon p;
  p.n = 3, p.at[0] = corners[0], p.at[1] = corners[1], p.at[2] = corners[2];
  clip_plane(p, attributes, [&](const Corner& c) { return c.z - near; });
  clip_plane(p, attributes, [&](const Corner& c) { return c.z * gx - c.x; });
  clip_plane(p, attributes, [&](const Corner& c) { return c.z * gx + c.x; });
  clip_plane(p, attributes, [&](const Corner& c) { return c.z * gy - c.y; });
  clip_plane(p, attributes, [&](const Corner& c) { return c.z * gy + c.y; });
  int n = 0;
  for (int i = 2; i < p.n; i += 1) out[static_cast<std::size_t>(n++)] = ready(camera, p.at[0], p.at[static_cast<std::size_t>(i - 1)], p.at[static_cast<std::size_t>(i)], attributes);
  return n;
}

Difference difference(std::span<const std::uint8_t> a, std::span<const std::uint8_t> b, int width, int height) {
  Difference out;
  out.pixels = static_cast<std::int64_t>(width) * height;
  std::int64_t sum = 0;
  for (std::int64_t i = 0; i < out.pixels; i += 1) {
    int most = 0;
    for (int c = 0; c < 3; c += 1) {
      const std::size_t at = static_cast<std::size_t>(i * 4 + c);
      const int d = std::abs(static_cast<int>(a[at]) - static_cast<int>(b[at]));
      sum += d;
      most = std::max(most, d);
    }
    if (!most) continue;
    out.differing += 1;
    out.worst = std::max(out.worst, most);
    out.by_size[most == 1 ? 0 : most <= 3 ? 1 : most <= 15 ? 2 : 3] += 1;
  }
  out.mean_milli = out.pixels ? sum * 1000 / (out.pixels * 3) : 0;
  return out;
}

}  // namespace keel::exact
