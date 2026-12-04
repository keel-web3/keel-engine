// packages/core/src/gif.ts.
#include "keel/gif.hpp"

#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <string_view>

namespace keel {
namespace {

using Sink = std::vector<std::uint8_t>;
constexpr int kBits = 5;

void u8(Sink& s, int v) { s.push_back(static_cast<std::uint8_t>(v & 0xff)); }
void u16(Sink& s, int v) {
  u8(s, v);
  u8(s, v >> 8);
}
void ascii(Sink& s, std::string_view text) { s.insert(s.end(), text.begin(), text.end()); }

struct Box {
  int left, top, width, height;
};

void lzw(std::span<const std::uint8_t> indices, Sink& sink, int min_code_size, std::vector<std::int32_t>& dict) {
  const int clear_code = 1 << min_code_size, eoi_code = clear_code + 1;
  Sink packed;
  std::uint32_t bit_buffer = 0;
  int bit_count = 0, code_size = min_code_size + 1, next_code = eoi_code + 1;
  std::vector<std::uint32_t> touched;
  const auto forget = [&] {
    for (const std::uint32_t key : touched) dict[key] = -1;
    touched.clear();
  };
  const auto emit = [&](int code) {
    bit_buffer |= static_cast<std::uint32_t>(code) << bit_count;
    bit_count += code_size;
    while (bit_count >= 8) {
      packed.push_back(static_cast<std::uint8_t>(bit_buffer & 0xff));
      bit_buffer >>= 8;
      bit_count -= 8;
    }
  };
  emit(clear_code);
  int run = indices[0];
  for (std::size_t at = 1; at < indices.size(); ++at) {
    const int next = indices[at];
    const auto key = static_cast<std::uint32_t>((run << min_code_size) | next);
    const std::int32_t found = dict[key];
    if (found >= 0) {
      run = found;
      continue;
    }
    emit(run);
    if (next_code == 4096) {
      emit(clear_code);
      forget();
      next_code = eoi_code + 1;
      code_size = min_code_size + 1;
    } else {
      if (next_code >= (1 << code_size)) ++code_size;
      dict[key] = next_code;
      touched.push_back(key);
      ++next_code;
    }
    run = next;
  }
  emit(run);
  emit(eoi_code);
  if (bit_count > 0) packed.push_back(static_cast<std::uint8_t>(bit_buffer & 0xff));
  forget();

  u8(sink, min_code_size);
  for (std::size_t at = 0; at < packed.size(); at += 255) {
    const std::size_t end = std::min(at + 255, packed.size());
    u8(sink, static_cast<int>(end - at));
    sink.insert(sink.end(), packed.begin() + static_cast<std::ptrdiff_t>(at), packed.begin() + static_cast<std::ptrdiff_t>(end));
  }
  u8(sink, 0);
}

std::optional<Box> changed_box(std::span<const std::uint8_t> previous, std::span<const std::uint8_t> current, int width, int height) {
  int left = width, top = height, right = -1, bottom = -1;
  for (int y = 0; y < height; ++y) {
    const int row = y * width;
    for (int x = 0; x < width; ++x) {
      if (previous[static_cast<std::size_t>(row + x)] == current[static_cast<std::size_t>(row + x)]) continue;
      left = std::min(left, x);
      right = std::max(right, x);
      top = std::min(top, y);
      bottom = std::max(bottom, y);
    }
  }
  if (right < 0) return std::nullopt;
  return Box{left, top, right - left + 1, bottom - top + 1};
}

void write_frame(Sink& sink, std::span<const std::uint8_t> pixels, const Box& box, int delay, bool transparent, int bits, std::vector<std::int32_t>& dict) {
  u8(sink, 0x21);
  u8(sink, 0xf9);
  u8(sink, 0x04);
  u8(sink, (1 << 2) | (transparent ? 1 : 0));
  u16(sink, delay);
  u8(sink, transparent ? (1 << bits) - 1 : 0);
  u8(sink, 0);
  u8(sink, 0x2c);
  u16(sink, box.left);
  u16(sink, box.top);
  u16(sink, box.width);
  u16(sink, box.height);
  u8(sink, 0);
  lzw(pixels, sink, bits, dict);
}

}  // namespace

GifWriter::GifWriter(int width, int height, std::vector<std::array<std::uint8_t, 3>> palette, int loop, bool once)
    : width_(width), height_(height), loop_(loop), once_(once), palette_(std::move(palette)) {
  const int size = static_cast<int>(palette_.size());
  const int need = std::max(2, size + (size > kGifPaletteSize ? 1 : 0));
  bits_ = kBits;
  while ((1 << bits_) < need) ++bits_;  // ceil(log2(need)), past the five bits every table has.
  if (bits_ > 8) throw std::range_error("The colour table holds 256 entries at most.");
  dict_.assign(std::size_t{1} << (12 + bits_), -1);
}

void GifWriter::flush(const Pending& p) {
  const Box full{0, 0, width_, height_};
  if (!written_) {
    write_frame(body_, p.pixels, full, std::max(2, p.delay), false, bits_, dict_);
  } else {
    const Box box = changed_box(canvas_, p.pixels, width_, height_).value_or(full);
    const int clear = (1 << bits_) - 1;
    std::vector<std::uint8_t> patch(static_cast<std::size_t>(box.width * box.height));
    for (int y = 0; y < box.height; ++y) {
      const int source = (box.top + y) * width_ + box.left, target = y * box.width;
      for (int x = 0; x < box.width; ++x) {
        const std::uint8_t value = p.pixels[static_cast<std::size_t>(source + x)];
        patch[static_cast<std::size_t>(target + x)] = value == canvas_[static_cast<std::size_t>(source + x)] ? static_cast<std::uint8_t>(clear) : value;
      }
    }
    write_frame(body_, patch, box, std::max(2, p.delay), true, bits_, dict_);
  }
  canvas_ = p.pixels;
  ++written_;
}

int GifWriter::add(std::span<const std::uint8_t> pixels, int delay) {
  if (pending_ && pending_->pixels.size() == pixels.size() && std::equal(pixels.begin(), pixels.end(), pending_->pixels.begin())) {
    pending_->delay += delay;
    return written_;
  }
  if (pending_) flush(*pending_);
  pending_ = Pending{{pixels.begin(), pixels.end()}, delay};
  return written_;
}

std::vector<std::uint8_t> GifWriter::finish() {
  if (!pending_) throw std::range_error("A GIF needs at least one frame.");
  flush(*pending_);
  pending_.reset();
  Sink sink;
  ascii(sink, "GIF89a");
  u16(sink, width_);
  u16(sink, height_);
  u8(sink, 0x80 | ((bits_ - 1) << 4) | (bits_ - 1));
  u8(sink, 0);
  u8(sink, 0);
  for (std::size_t slot = 0; slot < std::size_t{1} << bits_; ++slot) {
    const std::array<std::uint8_t, 3> colour = slot < palette_.size() ? palette_[slot] : std::array<std::uint8_t, 3>{0, 0, 0};
    sink.insert(sink.end(), colour.begin(), colour.end());
  }
  if (written_ > 1 && !once_) {
    u8(sink, 0x21);
    u8(sink, 0xff);
    u8(sink, 0x0b);
    ascii(sink, "NETSCAPE2.0");
    u8(sink, 0x03);
    u8(sink, 0x01);
    u16(sink, loop_);
    u8(sink, 0);
  }
  sink.insert(sink.end(), body_.begin(), body_.end());
  u8(sink, 0x3b);
  return sink;
}

}  // namespace keel
