// keel/render: screenTile, a screen's thresholds as a tile of bytes, over core's maps.
#include "keel/dither.hpp"
#include "keel/jsmath.hpp"
#include "kp.hpp"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace {
std::vector<keel::ScreenId> held_ids;
int held_tile = 0;
std::vector<std::uint8_t> held_out;

void fill(keel::ScreenId id, int tile, int phase, std::uint8_t* to) {
  for (int y = 0; y < tile; y += 1) {
    for (int x = 0; x < tile; x += 1) {
      const double v = keel::jsmath::round(keel::screen_at(id, x + phase, y) * 255);
      to[y * tile + x] = static_cast<std::uint8_t>(std::max(0.0, std::min(255.0, v)));
    }
  }
}
}  // namespace

/** 0 when no screen has that name: JavaScript refuses it. */
KP_EXPORT int kp_screen_tile(const char* name, std::size_t bytes, int tile) {
  const auto id = keel::screen_named(kp::text(name, bytes));
  if (!id) return 0;
  std::vector<std::uint8_t> out(static_cast<std::size_t>(tile) * tile);
  fill(*id, tile, 0, out.data());
  kp::out(out);
  return 1;
}

KP_EXPORT void kp_screen_prepare(int tile) { held_ids.clear(); held_tile = tile; held_out.resize(static_cast<std::size_t>(tile) * tile); }
KP_EXPORT void kp_screen_hold(const char* name, std::size_t bytes) { held_ids.push_back(*keel::screen_named(kp::text(name, bytes))); }
KP_EXPORT int kp_screen_repeat(int n) {
  int sum = 0;
  for (int i = 0; i < n; i += 1) {
    // A new phase each turn, or the compiler lifts the maps out of the loop.
    for (const keel::ScreenId id : held_ids) { fill(id, held_tile, i & 63, held_out.data()); sum += held_out[static_cast<std::size_t>(i) % held_out.size()]; }
  }
  return sum;
}
