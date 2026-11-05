#include "editor_scene.hpp"
#include <cassert>
#include <random>

// ring_of as it was first written: each pixel's 5 x 5 square looked at whole.
static keel_editor::Ring slow_ring(const std::vector<std::uint8_t>& mask, int w, int h, const int box[4]) {
  keel_editor::Ring ring;
  const auto at = [&](int x, int y) { return x >= 0 && y >= 0 && x < w && y < h ? mask[std::size_t(y) * std::size_t(w) + std::size_t(x)] : std::uint8_t(0); };
  for (int y = std::max(0, box[1] - 2); y <= std::min(h - 1, box[3] + 2); y += 1)
    for (int x = std::max(0, box[0] - 2); x <= std::min(w - 1, box[2] + 2); x += 1) {
      if (at(x, y) != 0) continue;
      std::uint8_t near = 0;
      for (int dy = -2; dy <= 2; dy += 1)
        for (int dx = -2; dx <= 2; dx += 1) near = std::max(near, at(x + dx, y + dy));
      if (near != 0) (near == 2 ? ring.full : ring.half).push_back(std::uint32_t(y * w + x));
    }
  return ring;
}

int main() {
  keel_editor::OutlineWork work;
  keel_editor::OutlinePace pace;
  pace.drawn(keel_editor::OutlinePace::whole, "old", "ship 8x8", 0, true);
  assert(pace.due("moving", "ship 8x8", 251) == keel_editor::OutlinePace::quick);
  work.alone.assign(8 * 8 * 4, 0);
  work.alone[(3 * 8 + 3) * 4] = 255;
  work.begin("moving", "ship 8x8", "scene-a", 251);
  assert(work.pending() && pace.has && pace.key == "old"); // Frame N keeps the old ring.
  assert(work.valid("moving-again", "scene-a")); // Camera/tick motion is expected.
  std::vector<std::uint8_t> bare(8 * 8 * 4), mask, none;
  int box[4];
  assert(keel_editor::mask_alone(none, none, work.alone, bare, 8, 8, mask, box));
  assert(!keel_editor::ring_of(mask, 8, 8, box).full.empty());
  pace.drawn(keel_editor::OutlinePace::quick, work.key, work.ident, work.at, true);
  work.cancel();
  assert(!work.pending() && pace.key == "moving" && pace.has); // Frame N+1 replaces it.
  for (const char* stale : {"selection-b", "scene-b", "viewport-b"}) {
    work.alone.assign(4, 1);
    work.begin("moving", "ship 8x8", "scene-a", 500);
    assert(!work.valid("next", stale) && !work.pending() && work.alone.empty());
    assert(pace.key == "moving" && pace.has);
  }
  work.begin("moving", "ship 8x8", "scene-a", 500);
  assert(!work.valid("", "scene-a"));

  // Traced: a moving key with triangles is traced every frame, not quick; a new ident or a still key is whole.
  keel_editor::OutlinePace tp;
  assert(tp.due("k1", "ship", 0, true) == keel_editor::OutlinePace::whole);
  tp.drawn(keel_editor::OutlinePace::whole, "k1", "ship", 0, true);
  assert(tp.due("k2", "ship", 16, true) == keel_editor::OutlinePace::trace);
  tp.drawn(keel_editor::OutlinePace::trace, "k2", "ship", 16, true);
  assert(tp.due("k3", "ship", 33, true) == keel_editor::OutlinePace::trace);
  tp.drawn(keel_editor::OutlinePace::trace, "k3", "ship", 33, true);
  assert(tp.due("k3", "ship", 50, true) == keel_editor::OutlinePace::keep);
  assert(tp.due("k3", "ship", 140, true) == keel_editor::OutlinePace::whole);

  // The fast ring is the slow one, pixel for pixel, on random masks (edges of the picture too).
  std::mt19937 rng(7);
  for (int round = 0; round < 200; round += 1) {
    const int w = 3 + int(rng() % 40), h = 3 + int(rng() % 40);
    std::vector<std::uint8_t> m(std::size_t(w) * std::size_t(h), 0);
    int b[4] = {w, h, -1, -1};
    for (int k = 0, n = int(rng() % 12); k < n; k += 1) {
      const int x = int(rng() % unsigned(w)), y = int(rng() % unsigned(h));
      m[std::size_t(y * w + x)] = std::uint8_t(1 + rng() % 2);
      b[0] = std::min(b[0], x), b[1] = std::min(b[1], y), b[2] = std::max(b[2], x), b[3] = std::max(b[3], y);
    }
    if (b[2] < 0) continue;
    const keel_editor::Ring fast = keel_editor::ring_of(m, w, h, b), slow = slow_ring(m, w, h, b);
    assert(fast.full == slow.full && fast.half == slow.half);
  }

  // Triangles: two making the square 2..6 x 1..5 cover exactly the pixels whose middles are in it, either winding.
  std::vector<std::uint8_t> tm;
  int tb[4];
  const std::vector<float> square = {2, 1, 6, 1, 6, 5, 2, 1, 2, 5, 6, 5};
  assert(keel_editor::mask_triangles(square, 10, 8, tm, tb));
  assert(tb[0] == 2 && tb[1] == 1 && tb[2] == 5 && tb[3] == 4);
  int in = 0;
  for (const std::uint8_t v : tm) in += v == 2;
  assert(in == 16);
  // Partly off the picture: cut to it. Wholly off: none.
  assert(keel_editor::mask_triangles({-5, -5, 8, -5, -5, 8}, 10, 8, tm, tb) && tb[0] == 0 && tb[1] == 0);
  assert(!keel_editor::mask_triangles({20, 20, 30, 20, 20, 30}, 10, 8, tm, tb));
  // The row runs are the pixel-by-pixel test of each middle against the three edges, on random triangles of either winding.
  for (int round = 0; round < 300; round += 1) {
    const int w = 4 + int(rng() % 60), h = 4 + int(rng() % 60);
    std::vector<float> xy;
    for (int k = 0, n = 1 + int(rng() % 4) * 3; k < n * 2; k += 1) xy.push_back(float(int(rng() % 1000)) / 10.0f - 10.0f);
    xy.resize(xy.size() / 6 * 6);
    std::vector<std::uint8_t> want(std::size_t(w) * std::size_t(h), 0);
    for (std::size_t t = 0; t + 5 < xy.size(); t += 6) {
      double ax = xy[t], ay = xy[t + 1], bx = xy[t + 2], by = xy[t + 3], cx = xy[t + 4], cy = xy[t + 5];
      const double area = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
      if (!(std::fabs(area) > 1e-12)) continue;
      if (area < 0) std::swap(bx, cx), std::swap(by, cy);
      const auto e = [](double px, double py, double qx, double qy, double x, double y) { return (qx - px) * (y - py) - (qy - py) * (x - px); };
      for (int y = 0; y < h; y += 1)
        for (int x = 0; x < w; x += 1) {
          const double mx = x + 0.5, my = y + 0.5;
          // A middle within a hair of an edge may fall either way in floating point; those are left out of the count.
          const double d0 = e(ax, ay, bx, by, mx, my), d1 = e(bx, by, cx, cy, mx, my), d2 = e(cx, cy, ax, ay, mx, my);
          if (std::fabs(d0) < 1e-6 || std::fabs(d1) < 1e-6 || std::fabs(d2) < 1e-6) want[std::size_t(y * w + x)] = 9;
          else if (d0 > 0 && d1 > 0 && d2 > 0 && want[std::size_t(y * w + x)] != 9) want[std::size_t(y * w + x)] = 2;
        }
    }
    std::vector<std::uint8_t> got;
    int gb[4];
    keel_editor::mask_triangles(xy, w, h, got, gb);
    for (std::size_t i = 0; i < want.size(); i += 1) assert(want[i] == 9 || want[i] == got[i]);
  }
  // Kept from frame to frame: clearing only the last box leaves the same mask as a fresh one.
  {
    std::vector<std::uint8_t> kept, fresh;
    int kb[4], fb[4], was[4] = {0, 0, -1, -1};
    for (int round = 0; round < 50; round += 1) {
      std::vector<float> xy;
      for (int k = 0; k < 6; k += 1) xy.push_back(float(int(rng() % 700)) / 10.0f - 10.0f);
      const bool a = keel_editor::mask_triangles(xy, 50, 40, kept, kb, was), b = keel_editor::mask_triangles(xy, 50, 40, fresh, fb);
      assert(a == b && kept == fresh);
    }
  }
  // Covered: where the frame without the object is the same, the mask says 1 (behind), else 2 (shows).
  assert(keel_editor::mask_triangles(square, 10, 8, tm, tb));
  std::vector<std::uint8_t> full(10 * 8 * 4, 9), without(10 * 8 * 4, 9);
  for (int y = 1; y < 5; y += 1)
    for (int x = 2; x < 4; x += 1) full[std::size_t(y * 10 + x) * 4] = 200;  // The left half shows; the right half is covered.
  assert(keel_editor::mark_covered(full, without, 10, 8, tm, tb));
  assert(tm[1 * 10 + 2] == 2 && tm[1 * 10 + 3] == 2 && tm[1 * 10 + 4] == 1 && tm[1 * 10 + 5] == 1);
  const keel_editor::Ring r = keel_editor::ring_of(tm, 10, 8, tb);
  assert(!r.full.empty() && !r.half.empty());
  return 0;
}
