// keel::exact: the exact renderer, Level 3 of Pixels in docs/MOLTEN.md. Triangles are clipped in doubles, using only + - * / floor, which IEEE 754 fixes,
// then snapped to a 1/16 pixel grid and filled in integers. So a picture is a pure function of its input on any CPU, and in WebAssembly.
//
//   Image image(1280, 720);
//   image.clear();
//   Corner c[3] = ...;                      // x, y, z in view space, z forward in metres, attributes in the a[] slots
//   draw_triangle(image, camera, c, 2, [&](int x, int y, const Pixel& p) { return rgba_of(p); });
//
// Rows count from the bottom, as GL's window does, so `y` here is gl_FragCoord.y - 0.5 and row 0 of `Image::rgba` is the picture's bottom row.
// Fill rule: a pixel centre on an edge belongs to the triangle when the edge is a left or a bottom edge, in those rows.
// Only counter-clockwise triangles draw, as seen with x right and y up.
#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace keel::exact {

/** The most attribute slots a corner has. */
inline constexpr int kAttributes = 4;

struct Camera {
  int width = 0, height = 0;
  /** Picture pixels per unit of x / z. */
  double focal = 1;
  /** Nothing nearer than this draws (m). */
  double near = 0.5;
};

/** A corner in view space. An attribute is interpolated with perspective, in doubles while clipping, then as an integer. */
struct Corner {
  double x = 0, y = 0, z = 0;
  std::array<double, kAttributes> a{0, 0, 0, 0};
};

/** What a shader gets at one pixel: its attributes, each `floor(value * 256 + 0.5)` at the corners, and its depth in 1/256 m. */
struct Pixel {
  std::array<std::int64_t, kAttributes> a{0, 0, 0, 0};
  std::uint32_t depth = 0;
};

struct Image {
  int width = 0, height = 0;
  std::vector<std::uint8_t> rgba;
  std::vector<std::uint32_t> depth;
  Image(int w, int h);
  Image(int w, int h, std::uint8_t background_alpha);
  /** Every pixel opaque black, and every depth the farthest there is. */
  void clear();
  void clear(std::uint8_t background_alpha);
  /** Rows swapped, so the first in memory is the picture's top row: what a readback gives. */
  std::vector<std::uint8_t> top_first() const;
};

/** floor(x), to an integer: the one rounding here. */
std::int64_t floor_int(double x);

/** One triangle after clipping, ready to fill. */
struct Filled {
  std::array<std::int32_t, 3> x{}, y{};  // 1/16 pixels
  std::array<std::uint32_t, 3> z{};      // 1/256 m
  std::array<std::int64_t, 3> iw{};      // ratios of 1/z, under 2^18
  std::array<std::array<std::int64_t, kAttributes>, 3> a{};
};

/** Clips a triangle against the near plane and a guard band, and hands out the triangles left, in a fixed order. Returns how many. */
int clip_triangle(const Camera& camera, const Corner corners[3], int attributes, std::array<Filled, 8>& out);

/** Fills one: `shade(x, y, pixel, rgba)` runs at each pixel that lands and passes depth. Nearer wins, and a tie keeps what's there. */
template <typename Shade>
void fill_triangle(Image& image, const Filled& t, int attributes, Shade&& shade) {
  const std::int64_t x0 = t.x[0], y0 = t.y[0], x1 = t.x[1], y1 = t.y[1], x2 = t.x[2], y2 = t.y[2];
  const std::int64_t area = (x1 - x0) * (y2 - y0) - (y1 - y0) * (x2 - x0);
  if (area <= 0) return;
  std::int64_t lo_x = x0, hi_x = x0, lo_y = y0, hi_y = y0;
  if (x1 < lo_x) lo_x = x1;
  if (x2 < lo_x) lo_x = x2;
  if (x1 > hi_x) hi_x = x1;
  if (x2 > hi_x) hi_x = x2;
  if (y1 < lo_y) lo_y = y1;
  if (y2 < lo_y) lo_y = y2;
  if (y1 > hi_y) hi_y = y1;
  if (y2 > hi_y) hi_y = y2;
  // Pixel centres are at 8 mod 16.
  const auto first = [](std::int64_t v) { return v <= 8 ? std::int64_t{0} : (v - 8 + 15) >> 4; };
  const auto last = [](std::int64_t v) { return (v - 8) >> 4; };
  const std::int64_t left = first(lo_x), bottom = first(lo_y);
  std::int64_t right = last(hi_x), top = last(hi_y);
  if (right >= image.width) right = image.width - 1;
  if (top >= image.height) top = image.height - 1;
  if (left > right || bottom > top) return;
  // Edge i is opposite corner i. A bias takes one off an edge that isn't left or bottom, so a centre on it stays out.
  const auto bias = [](std::int64_t ax, std::int64_t ay, std::int64_t bx, std::int64_t by) -> std::int64_t {
    const std::int64_t dx = bx - ax, dy = by - ay;
    const bool bottom_edge = dy == 0 && dx > 0, left_edge = dy < 0;
    return bottom_edge || left_edge ? 0 : -1;
  };
  const std::int64_t b0 = bias(x1, y1, x2, y2), b1 = bias(x2, y2, x0, y0), b2 = bias(x0, y0, x1, y1);
  // Weights are kept small enough to multiply: an edge value under 2^20 against a 1/z under 2^18.
  int shift = 0;
  while ((area >> shift) >= (std::int64_t{1} << 20)) shift += 1;
  const std::int64_t sx = left * 16 + 8, sy = bottom * 16 + 8;
  std::int64_t row0 = (x2 - x1) * (sy - y1) - (y2 - y1) * (sx - x1);
  std::int64_t row1 = (x0 - x2) * (sy - y2) - (y0 - y2) * (sx - x2);
  std::int64_t row2 = (x1 - x0) * (sy - y0) - (y1 - y0) * (sx - x0);
  const std::int64_t step_x0 = -(y2 - y1) * 16, step_y0 = (x2 - x1) * 16;
  const std::int64_t step_x1 = -(y0 - y2) * 16, step_y1 = (x0 - x2) * 16;
  const std::int64_t step_x2 = -(y1 - y0) * 16, step_y2 = (x1 - x0) * 16;
  for (std::int64_t py = bottom; py <= top; py += 1) {
    std::int64_t e0 = row0, e1 = row1, e2 = row2;
    for (std::int64_t px = left; px <= right; px += 1, e0 += step_x0, e1 += step_x1, e2 += step_x2) {
      if (e0 + b0 < 0 || e1 + b1 < 0 || e2 + b2 < 0) continue;
      const std::int64_t w0 = (e0 >> shift) * t.iw[0], w1 = (e1 >> shift) * t.iw[1], w2 = (e2 >> shift) * t.iw[2];
      const std::int64_t sum = w0 + w1 + w2;
      if (sum <= 0) continue;
      const std::int64_t k0 = (w0 << 22) / sum, k1 = (w1 << 22) / sum, k2 = (1 << 22) - k0 - k1;
      const std::uint64_t z = static_cast<std::uint64_t>(k0 * t.z[0] + k1 * t.z[1] + k2 * t.z[2]) >> 22;
      const std::size_t at = static_cast<std::size_t>(py) * static_cast<std::size_t>(image.width) + static_cast<std::size_t>(px);
      if (z >= image.depth[at]) continue;
      Pixel p;
      p.depth = static_cast<std::uint32_t>(z);
      for (int i = 0; i < attributes; i += 1) {
        const std::size_t s = static_cast<std::size_t>(i);
        p.a[s] = (k0 * t.a[0][s] + k1 * t.a[1][s] + k2 * t.a[2][s]) >> 22;
      }
      image.depth[at] = p.depth;
      shade(static_cast<int>(px), static_cast<int>(py), p, image.rgba.data() + at * 4);
    }
    row0 += step_y0, row1 += step_y1, row2 += step_y2;
  }
}

/** Clip, then fill. */
template <typename Shade>
void draw_triangle(Image& image, const Camera& camera, const Corner corners[3], int attributes, Shade&& shade) {
  std::array<Filled, 8> out;
  const int n = clip_triangle(camera, corners, attributes, out);
  for (int i = 0; i < n; i += 1) fill_triangle(image, out[static_cast<std::size_t>(i)], attributes, shade);
}

/** How two pictures of the same size differ, by whichever channel differs most at a pixel. */
struct Difference {
  std::int64_t pixels = 0, differing = 0;
  /** Most any channel is off, and the mean over every channel of every pixel, in 1/1000 of a level. */
  int worst = 0;
  std::int64_t mean_milli = 0;
  /** Differing pixels whose worst channel is off by 1, 2-3, 4-15, and 16 or more. */
  std::array<std::int64_t, 4> by_size{0, 0, 0, 0};
};
Difference difference(std::span<const std::uint8_t> a, std::span<const std::uint8_t> b, int width, int height);

/** A PNG, rows as given, top row first, stored without compression. */
std::vector<std::uint8_t> png_of(std::span<const std::uint8_t> rgba, int width, int height);

}  // namespace keel::exact
