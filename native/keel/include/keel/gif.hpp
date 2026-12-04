// A GIF89a writer: packages/core/src/gif.ts, byte for byte. One global colour table, delta frames and merged neighbours. Frames
// go in one at a time, so a long export can run between other work; finish() gives the same bytes however it was paced.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace keel {

inline constexpr int kGifPaletteSize = 32;

class GifWriter {
 public:
  /** `palette` is [r, g, b] per index; past 32 entries one slot stays free, so 255 at most; `loop` is the NETSCAPE count, `once` drops that block. */
  GifWriter(int width, int height, std::vector<std::array<std::uint8_t, 3>> palette, int loop = 0, bool once = false);
  /** One frame: palette indices over the whole canvas, and how long it shows in centiseconds. Returns frames written so far. */
  int add(std::span<const std::uint8_t> pixels, int delay);
  /** The complete file. Needs at least one frame. */
  std::vector<std::uint8_t> finish();

 private:
  struct Pending { std::vector<std::uint8_t> pixels; int delay; };
  void flush(const Pending& p);
  int width_, height_, loop_, written_ = 0, bits_;
  bool once_;
  std::vector<std::array<std::uint8_t, 3>> palette_;
  std::vector<std::uint8_t> body_, canvas_;
  std::optional<Pending> pending_;
  std::vector<std::int32_t> dict_;
};

}  // namespace keel
