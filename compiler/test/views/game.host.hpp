// What the views game draws when it runs with no engine behind it: each box painted into a canvas, the stand-in host's
// picture (view_host.cpp). The field is 1000 by 1000, so a box lands where it should at any size a view draws at.
#pragma once
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace views_canvas {
inline int width = 1000, height = 1000;
inline std::vector<uint8_t> rgba;  // Top row first.
// The editor's Scene camera, as the stand-in draws it: the field face on, +y up, centred on (cx, cy), `half` of it across
// half the picture's height. Off, the field fills the picture as the game's own camera does.
inline bool cam = false;
inline double cx = 500, cy = 500, half = 500;
// `cam frame`'s gathering (App::drawn_box): each box is two triangles at z 0, and while `boxing` the draw only grows lo to
// hi around their corners, measured along `axes`.
inline bool boxing = false;
inline int boxed = 0;
inline double axes[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1}, lo[3], hi[3];
inline void clear(int w, int h) {
  width = w, height = h;
  rgba.assign(std::size_t(w) * std::size_t(h) * 4, 0);
  for (std::size_t i = 3; i < rgba.size(); i += 4) rgba[i] = 255;
}
inline void fill(int x0, int y0, int x1, int y1, uint32_t colour) {
  for (int y = std::max(0, y0); y < std::min(height, y1); y += 1) {
    for (int x = std::max(0, x0); x < std::min(width, x1); x += 1) {
      uint8_t* p = &rgba[(std::size_t(y) * std::size_t(width) + std::size_t(x)) * 4];
      p[0] = uint8_t(colour >> 16), p[1] = uint8_t(colour >> 8), p[2] = uint8_t(colour);
    }
  }
}
}  // namespace views_canvas

namespace stubs {
namespace draw {
Art box(int32_t x, int32_t y, int32_t size, uint32_t colour) {
  using namespace views_canvas;
  if (boxing) {
    const double corners[4][3] = {{double(x), double(y), 0}, {double(x) + size, double(y), 0}, {double(x), double(y) + size, 0}, {double(x) + size, double(y) + size, 0}};
    for (const auto& c : corners) {
      for (int i = 0; i < 3; i += 1) {
        const double d = axes[i * 3] * c[0] + axes[i * 3 + 1] * c[1] + axes[i * 3 + 2] * c[2];
        lo[i] = boxed ? std::min(lo[i], d) : d, hi[i] = boxed ? std::max(hi[i], d) : d;
      }
      boxed += 1;
    }
    return {};
  }
  if (cam) {
    const auto px = [&](double v) { return int(std::floor((v - cx) / (2 * half) * height + width / 2.0)); };
    const auto py = [&](double v) { return int(std::floor(height / 2.0 - (v - cy) / (2 * half) * height)); };
    fill(px(x), py(y + size), px(x + size), py(y), colour);
    return {};
  }
  fill(x * width / 1000, y * height / 1000, (x + size) * width / 1000, (y + size) * height / 1000, colour);
  return {};
}
}  // namespace draw
namespace ui {
// A screen's title: a band across the top eighth.
inline void title(const std::string&) { views_canvas::fill(0, 0, views_canvas::width, views_canvas::height / 8, 0x406080); }
}  // namespace ui
}  // namespace stubs
