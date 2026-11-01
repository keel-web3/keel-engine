#include "keel/generate/pack.hpp"

#include <algorithm>

#include "keel/generate/error.hpp"
#include "keel/sha256.hpp"

namespace keel::generate {
namespace {
constexpr std::size_t kHead = 8, kRow = 32 + 32 + 8 + 8;

void le(Bytes& out, std::uint64_t v, int n) {
  for (int i = 0; i < n; i += 1) out.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
}
std::uint64_t read_le(const std::uint8_t* p, int n) {
  std::uint64_t v = 0;
  for (int i = 0; i < n; i += 1) v |= static_cast<std::uint64_t>(p[i]) << (8 * i);
  return v;
}
std::uint8_t nibble(char c) { return static_cast<std::uint8_t>(c <= '9' ? c - '0' : c - 'a' + 10); }
}  // namespace

Bytes write_pack(const std::map<std::string, Bytes>& entries) {
  Bytes out{'K', 'G', 'P', 'K'};
  le(out, entries.size(), 4);
  std::uint64_t at = kHead + entries.size() * kRow;
  for (const auto& [key, bytes] : entries) {
    if (key.size() != 64) fail("GEN206", key);
    for (int i = 0; i < 32; i += 1) out.push_back(static_cast<std::uint8_t>(nibble(key[2 * i]) << 4 | nibble(key[2 * i + 1])));
    const Digest d = sha256(std::span<const std::uint8_t>(bytes));
    out.insert(out.end(), d.begin(), d.end());
    le(out, at, 8);
    le(out, bytes.size(), 8);
    at += bytes.size();
  }
  for (const auto& [key, bytes] : entries) out.insert(out.end(), bytes.begin(), bytes.end());
  return out;
}

Pack::Pack(std::span<const std::uint8_t> file) : file_(file.begin(), file.end()) {
  if (file_.size() < kHead || !std::equal(file_.begin(), file_.begin() + 4, "KGPK")) fail("GEN206", "mark");
  const std::uint64_t count = read_le(file_.data() + 4, 4);
  if (count > (file_.size() - kHead) / kRow) fail("GEN206", "count");
  for (std::uint64_t i = 0; i < count; i += 1) {
    const std::uint8_t* row = file_.data() + kHead + i * kRow;
    const std::uint64_t at = read_le(row + 64, 8), length = read_le(row + 72, 8);
    if (at > file_.size() || length > file_.size() - at) fail("GEN206", "entry");
    const Digest d = sha256(std::span<const std::uint8_t>(file_.data() + at, length));
    if (!std::equal(d.begin(), d.end(), row + 32)) fail("GEN206", "entry digest");
    index_.emplace(to_hex(std::span<const std::uint8_t>(row, 32)), std::pair{static_cast<std::size_t>(at), static_cast<std::size_t>(length)});
  }
}

std::optional<std::span<const std::uint8_t>> Pack::find(std::string_view key) const {
  const auto it = index_.find(key);
  if (it == index_.end()) return std::nullopt;
  return std::span<const std::uint8_t>(file_.data() + it->second.first, it->second.second);
}

}  // namespace keel::generate
