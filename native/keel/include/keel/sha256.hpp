// SHA-256 (FIPS 180-4): item hashes (sha256 of an item's canonical JSON), the .kcat bundle's trailing checksum, and the golden
// vectors' digests of large arrays. Streaming (update/finish) or one call; hex is lower case, as the TypeScript toHex writes it.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace keel {

using Digest = std::array<std::uint8_t, 32>;

class Sha256 {
 public:
  Sha256();
  Sha256& update(std::span<const std::uint8_t> bytes);
  Sha256& update(std::string_view text);
  /** The digest; the hasher is spent afterwards (make another for the next message). */
  Digest finish();

 private:
  void block(const std::uint8_t* p);
  std::array<std::uint32_t, 8> h_;
  std::array<std::uint8_t, 64> buf_{};
  std::size_t fill_ = 0;
  std::uint64_t length_ = 0;  // bytes
};

Digest sha256(std::span<const std::uint8_t> bytes);
Digest sha256(std::string_view text);

/** Lower-case hex of any bytes. */
std::string to_hex(std::span<const std::uint8_t> bytes);
inline std::string to_hex(const Digest& d) { return to_hex(std::span<const std::uint8_t>(d)); }
/** sha256 as 64 lower-case hex digits. */
std::string sha256_hex(std::string_view text);
std::string sha256_hex(std::span<const std::uint8_t> bytes);

}  // namespace keel
