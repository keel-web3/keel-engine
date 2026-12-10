// The deterministic RGBA writer used by exact captures and imported media.
// Rows are top-first. Keep filter 0 and 65,535-byte stored blocks for byte-stable exports.
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <span>
#include <stdexcept>
#include <vector>

namespace keel::media::detail {

inline std::vector<std::uint8_t> rgba_png(std::span<const std::uint8_t> rgba, int width, int height) {
  if (width < 0 || height < 0) throw std::invalid_argument("negative PNG dimensions");
  const std::uint64_t stride = std::uint64_t(width) * 4 + 1;  // row filter and pixels
  const std::uint64_t raw = stride * height;
  if (raw - height > rgba.size()) throw std::invalid_argument("short PNG pixel buffer");
  constexpr std::uint32_t block_size = 65535;
  const auto blocks = std::max<std::uint64_t>(1, (raw + block_size - 1) / block_size);
  const auto idat = 6 + raw + blocks * 5;
  constexpr std::size_t framing = 57;  // signature, IHDR, IDAT framing and IEND
  std::vector<std::uint8_t> out;
  if (raw > std::numeric_limits<std::uint32_t>::max() || idat > std::numeric_limits<std::uint32_t>::max() ||
      idat + framing > out.max_size()) throw std::length_error("PNG exceeds the chunk or output size limit");
  out.reserve(static_cast<std::size_t>(idat) + framing);
  auto put32 = [&](std::uint32_t n) {
    for (int shift = 24; shift >= 0; shift -= 8) out.push_back(static_cast<std::uint8_t>(n >> shift));
  };
  auto start_chunk = [&](std::uint32_t size, const char* type) {
    put32(size);
    const auto start = out.size();
    out.insert(out.end(), type, type + 4);
    return start;
  };
  auto finish_chunk = [&](std::size_t start) {
    static constexpr auto table = [] {
      std::array<std::uint32_t, 256> table{};
      for (std::uint32_t i = 0; i < table.size(); ++i) {
        std::uint32_t crc = i;
        for (int bit = 0; bit < 8; ++bit) crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320u : 0u);
        table[i] = crc;
      }
      return table;
    }();
    std::uint32_t crc = 0xffffffffu;
    for (const auto byte : std::span(out).subspan(start)) crc = (crc >> 8) ^ table[(crc ^ byte) & 255];
    put32(~crc);
  };

  out.insert(out.end(), {137, 80, 78, 71, 13, 10, 26, 10});
  const auto header = start_chunk(13, "IHDR");
  put32(width);
  put32(height);
  out.insert(out.end(), {8, 6, 0, 0, 0});
  finish_chunk(header);

  const auto data = start_chunk(static_cast<std::uint32_t>(idat), "IDAT");
  out.insert(out.end(), {0x78, 0x01});
  std::size_t remaining = static_cast<std::size_t>(raw), row_offset = 0, pixel_offset = 0;
  std::uint32_t a = 1, b = 0;
  do {
    const auto length = static_cast<std::uint16_t>(std::min<std::size_t>(remaining, block_size));
    remaining -= length;
    out.insert(out.end(), {static_cast<std::uint8_t>(remaining == 0), static_cast<std::uint8_t>(length),
                           static_cast<std::uint8_t>(length >> 8), static_cast<std::uint8_t>(~length),
                           static_cast<std::uint8_t>((length >> 8) ^ 255)});
    const auto begin = out.size();
    const auto end = begin + length;
    while (out.size() < end) {
      if (!row_offset) { out.push_back(0); ++row_offset; }
      const auto count = std::min<std::size_t>(end - out.size(), static_cast<std::size_t>(stride) - row_offset);
      if (count) {
        const auto pixels = rgba.subspan(pixel_offset, count);
        out.insert(out.end(), pixels.begin(), pixels.end());
        pixel_offset += count;
      }
      row_offset += count;
      if (row_offset == stride) row_offset = 0;
    }
    // Adler-32 can accumulate up to 5,552 bytes in 32 bits before reducing.
    for (auto i = begin; i < end;) {
      const auto limit = i + std::min<std::size_t>(5552, end - i);
      while (i < limit) { a += out[i++]; b += a; }
      a %= 65521;
      b %= 65521;
    }
  } while (remaining);
  put32((b << 16) | a);
  finish_chunk(data);
  const auto end = start_chunk(0, "IEND");
  finish_chunk(end);
  return out;
}

}  // namespace keel::media::detail
