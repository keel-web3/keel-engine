// A PNG with stored deflate blocks: no compression, so no dependency, and the same bytes everywhere.
#include "keel/exact/raster.hpp"
#include <algorithm>

namespace keel::exact {
namespace {

std::uint32_t crc_of(const std::uint8_t* data, std::size_t size, std::uint32_t crc = 0xffffffffu) {
  for (std::size_t i = 0; i < size; i += 1) {
    crc ^= data[i];
    for (int k = 0; k < 8; k += 1) crc = crc & 1 ? (crc >> 1) ^ 0xedb88320u : crc >> 1;
  }
  return crc;
}

void put32(std::vector<std::uint8_t>& out, std::uint32_t v) {
  out.push_back(static_cast<std::uint8_t>(v >> 24)), out.push_back(static_cast<std::uint8_t>(v >> 16)), out.push_back(static_cast<std::uint8_t>(v >> 8)), out.push_back(static_cast<std::uint8_t>(v));
}

void chunk(std::vector<std::uint8_t>& out, const char* tag, const std::vector<std::uint8_t>& body) {
  put32(out, static_cast<std::uint32_t>(body.size()));
  const std::size_t start = out.size();
  for (int i = 0; i < 4; i += 1) out.push_back(static_cast<std::uint8_t>(tag[i]));
  out.insert(out.end(), body.begin(), body.end());
  put32(out, ~crc_of(out.data() + start, out.size() - start));
}

}  // namespace

std::vector<std::uint8_t> png_of(std::span<const std::uint8_t> rgba, int width, int height) {
  std::vector<std::uint8_t> out{0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a}, head;
  put32(head, static_cast<std::uint32_t>(width)), put32(head, static_cast<std::uint32_t>(height));
  head.insert(head.end(), {8, 6, 0, 0, 0});
  chunk(out, "IHDR", head);
  std::vector<std::uint8_t> raw;
  const std::size_t row = static_cast<std::size_t>(width) * 4;
  raw.reserve((row + 1) * static_cast<std::size_t>(height));
  for (int y = 0; y < height; y += 1) {
    raw.push_back(0);
    raw.insert(raw.end(), rgba.begin() + static_cast<std::ptrdiff_t>(static_cast<std::size_t>(y) * row), rgba.begin() + static_cast<std::ptrdiff_t>((static_cast<std::size_t>(y) + 1) * row));
  }
  std::vector<std::uint8_t> z{0x78, 0x01};
  std::uint32_t a = 1, b = 0;
  for (std::uint8_t v : raw) a = (a + v) % 65521, b = (b + a) % 65521;
  for (std::size_t at = 0; at < raw.size() || at == 0;) {
    const std::size_t n = std::min<std::size_t>(raw.size() - at, 65535);
    z.push_back(at + n >= raw.size() ? 1 : 0);
    z.push_back(static_cast<std::uint8_t>(n)), z.push_back(static_cast<std::uint8_t>(n >> 8));
    z.push_back(static_cast<std::uint8_t>(~n)), z.push_back(static_cast<std::uint8_t>(~n >> 8));
    z.insert(z.end(), raw.begin() + static_cast<std::ptrdiff_t>(at), raw.begin() + static_cast<std::ptrdiff_t>(at + n));
    at += n;
  }
  put32(z, (b << 16) | a);
  chunk(out, "IDAT", z);
  chunk(out, "IEND", {});
  return out;
}

}  // namespace keel::exact
