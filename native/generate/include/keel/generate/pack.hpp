// What `build` mode ships: every result made ahead, by cache key, in one file with no timestamps, so a build is byte-identical on repeat.
//
//   "KGPK" u32 count, then per entry in key order: 32 key bytes, 32 digest bytes, u64 offset, u64 length. Then the bytes. Little-endian.
//
// The file itself is an `assets` part in an envelope, which is where its bytes are checked before use. Each entry's digest is checked too.
#pragma once

#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "keel/generate/store.hpp"

namespace keel::generate {

Bytes write_pack(const std::map<std::string, Bytes>& entries);

class Pack {
 public:
  Pack() = default;
  /** Keeps a copy. Refuses (GEN206) a file that's short, unmarked or whose entries don't hash to what it says. */
  explicit Pack(std::span<const std::uint8_t> file);
  std::optional<std::span<const std::uint8_t>> find(std::string_view key) const;
  std::size_t size() const { return index_.size(); }

 private:
  Bytes file_;
  std::map<std::string, std::pair<std::size_t, std::size_t>, std::less<>> index_;
};

}  // namespace keel::generate
