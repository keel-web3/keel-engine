// The chase game's stand-in picture (../view_host.cpp draws it): as the space app's GameView does, a draw lists its boxes
// and its eye, and only then paints them, from the camera the eye gives (a 300-wide window of the field centred on it). A
// draw with no eye in it (keel_view_only leaves the show line out, as the outline's draws do) is from no camera at all: the
// window at the field's corner. game_camera / view_from are App's: the camera the last draw used, and one to hold.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#define VIEWS_CANVAS_DEFERRED 1

namespace views_canvas {
inline int width = 1000, height = 1000;
inline std::vector<uint8_t> rgba;  // Top row first.
// The editor's Scene camera (as ../game.host.hpp has it): the field face on, centred on (cx, cy), `half` across half the height.
inline bool cam = false;
inline double cx = 500, cy = 500, half = 500;
inline bool boxing = false;
inline int boxed = 0;
inline double axes[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1}, lo[3], hi[3];
// This draw's eye (show eye), the camera held for a frame's other draws (view_from), and the camera the last draw used.
inline bool eyed = false, held = false;
inline double ex = 0, ey = 0, hx = 0, hy = 0, last_x = 0, last_y = 0;
constexpr double chase_half = 150;
struct Box { int x, y, size; uint32_t colour; };
inline std::vector<Box> boxes;
inline void clear(int w, int h) {
  width = w, height = h;
  rgba.assign(std::size_t(w) * std::size_t(h) * 4, 0);
  for (std::size_t i = 3; i < rgba.size(); i += 4) rgba[i] = 255;
  boxes.clear(), eyed = false;
}
inline void fill(int x0, int y0, int x1, int y1, uint32_t colour) {
  for (int y = std::max(0, y0); y < std::min(height, y1); y += 1) {
    for (int x = std::max(0, x0); x < std::min(width, x1); x += 1) {
      uint8_t* p = &rgba[(std::size_t(y) * std::size_t(width) + std::size_t(x)) * 4];
      p[0] = uint8_t(colour >> 16), p[1] = uint8_t(colour >> 8), p[2] = uint8_t(colour);
    }
  }
}
/** The draw's end: its boxes painted from its camera, the editor's, the held one, else its eye's (none: the corner). */
inline void flush() {
  double x = cx, y = cy, hw = half;
  if (!cam) x = held ? hx : (eyed ? ex : 0), y = held ? hy : (eyed ? ey : 0), hw = chase_half;
  last_x = x, last_y = y;
  const auto px = [&](double v) { return int(std::floor((v - x) / (2 * hw) * height + width / 2.0)); };
  const auto py = [&](double v) { return int(std::floor(height / 2.0 - (v - y) / (2 * hw) * height)); };
  for (const Box& b : boxes) fill(px(b.x), py(b.y + b.size), px(b.x + b.size), py(b.y), b.colour);
}
/** App::drawn_screen's, for this draw's boxes (listed, not painted): two triangles a box, in picture pixels, from the camera
    the last draw used. A box covers the pixels fill paints: their middles are inside its corners. */
inline void trace(std::vector<float>& xy) {
  const double x = last_x, y = last_y, hw = cam ? half : chase_half;
  const auto px = [&](double v) { return float(std::floor((v - x) / (2 * hw) * height + width / 2.0)); };
  const auto py = [&](double v) { return float(std::floor(height / 2.0 - (v - y) / (2 * hw) * height)); };
  xy.clear();
  for (const Box& b : boxes) {
    const float x0 = px(b.x), x1 = px(b.x + b.size), y0 = py(b.y + b.size), y1 = py(b.y);
    const float t[12] = {x0, y0, x1, y0, x1, y1, x0, y0, x1, y1, x0, y1};
    xy.insert(xy.end(), t, t + 12);
  }
}
}  // namespace views_canvas

namespace stubs {
namespace draw {
inline Art box(int32_t x, int32_t y, int32_t size, uint32_t colour) {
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
  boxes.push_back({x, y, size, colour});
  return {};
}
}  // namespace draw
namespace show {
inline Art eye(int32_t x, int32_t y) {
  views_canvas::eyed = true, views_canvas::ex = x, views_canvas::ey = y;
  return {};
}
}  // namespace show
}  // namespace stubs
