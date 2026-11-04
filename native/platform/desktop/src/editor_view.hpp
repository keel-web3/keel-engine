// The editor's class views: inside the editor a play build can draw as one device class draws (KEEL_EDITOR_CLASS, or
// --class C): tiles-8, tiles-16, early-3d, fixed-gpu, early-shaders or modern, or a machine molten.json enables. The game
// plays the same tape and ticks as every other view, so its digest is the modern one; only the picture changes. The play
// build's molten_view_link.hpp says, from `molten support`, which lines the class drops and how big and how many colours
// its picture is, and this cuts the picture to those colours. MOLTEN.md, "Class views (EW)".
//   A size of 0 is the editor's own (`s W H`); any other is the class's machine's screen, and the frame file carries it.
//   Colour: each channel keeps depth / 3 bits (16 is 5, 6 and 5; 2 is four greys), and a frame with more colours than the
//   machine shows at once keeps the ones it uses most, each other pixel taking the nearest of those.
// `? X Y` names what's at a pixel of the picture a view draws (its own size and layout): pick_call finds the draw call.
// No SDL here, so the suite's stand-in host draws its views with this same code.
#pragma once
#include <algorithm>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace keel_editor {

/** Bits each channel keeps at a depth, and whether it's grey. */
struct Depth {
  int r = 8, g = 8, b = 8;
  bool grey = false;
};
inline Depth depth_of(int depth) {
  if (depth <= 0 || depth >= 24) return {};
  if (depth == 2) return {2, 2, 2, true};
  if (depth == 16) return {5, 6, 5, false};
  const int each = std::max(1, depth / 3);
  return {each, each, each, false};
}

inline std::uint8_t keep_bits(int v, int bits) {
  if (bits >= 8) return std::uint8_t(v);
  const int top = (1 << bits) - 1;
  const int level = (v * top + 127) / 255;
  return std::uint8_t((level * 255 + top / 2) / top);
}

/** Cuts an RGBA picture to a depth and to the colours most used. Alpha stays as it is. */
inline void cut_colours(std::vector<std::uint8_t>& rgba, int depth, int colours) {
  const Depth d = depth_of(depth);
  const std::size_t n = rgba.size() / 4;
  if (d.r < 8 || d.g < 8 || d.b < 8 || d.grey) {
    for (std::size_t i = 0; i < n; i += 1) {
      std::uint8_t* p = &rgba[i * 4];
      if (d.grey) {
        const std::uint8_t y = keep_bits((p[0] * 299 + p[1] * 587 + p[2] * 114 + 500) / 1000, 2);
        p[0] = p[1] = p[2] = y;
      } else {
        p[0] = keep_bits(p[0], d.r), p[1] = keep_bits(p[1], d.g), p[2] = keep_bits(p[2], d.b);
      }
    }
  }
  if (colours <= 0) return;
  std::unordered_map<std::uint32_t, std::uint32_t> used;
  const auto colour = [&](std::size_t i) { return std::uint32_t(rgba[i * 4]) << 16 | std::uint32_t(rgba[i * 4 + 1]) << 8 | rgba[i * 4 + 2]; };
  for (std::size_t i = 0; i < n; i += 1) used[colour(i)] += 1;
  if (used.size() <= std::size_t(colours)) return;
  std::vector<std::pair<std::uint32_t, std::uint32_t>> most(used.begin(), used.end());
  // Most used first; a tie goes to the lower colour, so the same picture always keeps the same ones.
  std::sort(most.begin(), most.end(), [](const auto& a, const auto& b) { return a.second != b.second ? a.second > b.second : a.first < b.first; });
  most.resize(std::size_t(colours));
  std::unordered_map<std::uint32_t, std::uint32_t> nearest;
  for (std::size_t i = 0; i < n; i += 1) {
    const std::uint32_t c = colour(i);
    auto it = nearest.find(c);
    if (it == nearest.end()) {
      std::uint32_t best = most[0].first;
      long long best_d = -1;
      for (const auto& [k, count] : most) {
        (void)count;
        const long long dr = long(c >> 16) - long(k >> 16), dg = long(c >> 8 & 255) - long(k >> 8 & 255), db = long(c & 255) - long(k & 255);
        const long long dd = dr * dr + dg * dg + db * db;
        if (best_d < 0 || dd < best_d) best_d = dd, best = k;
      }
      it = nearest.emplace(c, best).first;
    }
    rgba[i * 4] = std::uint8_t(it->second >> 16), rgba[i * 4 + 1] = std::uint8_t(it->second >> 8), rgba[i * 4 + 2] = std::uint8_t(it->second);
  }
}

/** What's at a pixel: the call, of the `calls` one draw made, without which the pixel isn't `full`, or -1 for none.
    `without(from, to)` draws again leaving out the calls from `from` up to `to`, and gives the pixel. A pick draws about
    log2(calls) + 2 times, all within one frame. It halves the calls each time, the later half first: what's drawn later is
    on top (a screen over the world, a shield over its ship). With depth, only the call that's seen changes the pixel. */
template <class Without>
long long pick_call(long long calls, std::uint32_t full, Without&& without) {
  if (calls <= 0 || without(0, calls) == full) return -1;
  long long lo = 0, hi = calls;
  while (hi - lo > 1) {
    const long long mid = lo + (hi - lo) / 2;
    if (without(mid, hi) != full) lo = mid;
    else hi = mid;
  }
  return without(lo, lo + 1) != full ? lo : -1;
}

/** A pixel of an RGBA picture, top row first, as 0xRRGGBB. */
inline std::uint32_t pixel_at(const std::vector<std::uint8_t>& rgba, int width, int x, int y) {
  const std::size_t i = (std::size_t(y) * std::size_t(width) + std::size_t(x)) * 4;
  return std::uint32_t(rgba[i]) << 16 | std::uint32_t(rgba[i + 1]) << 8 | rgba[i + 2];
}

/** The reply to `? X Y`, after `at X Y `: the frame and tick it was answered in, the picture's size, and the thing's fields
    (keel_view_thing), or `"table": null` and why not. */
inline std::string picked(long long frame, long long tick, int width, int height, const std::string& thing, const std::string& why) {
  std::string out = "{\"frame\": " + std::to_string(frame) + ", \"tick\": " + std::to_string(tick) + ", \"width\": " + std::to_string(width) + ", \"height\": " + std::to_string(height) + ", ";
  if (!thing.empty()) return out + thing + "}";
  return out + "\"table\": null, \"why\": \"" + why + "\"}";
}

}  // namespace keel_editor
