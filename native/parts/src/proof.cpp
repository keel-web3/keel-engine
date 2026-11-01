// keel/proof: keccak256. The TypeScript works in 32-bit halves to avoid BigInt; here the lanes are plain 64-bit words, the same permutation.
#include <cstring>
#include <vector>

#include "kp.hpp"

namespace {

constexpr std::uint64_t RC[24] = {
    0x0000000000000001, 0x0000000000008082, 0x800000000000808a, 0x8000000080008000, 0x000000000000808b, 0x0000000080000001,
    0x8000000080008081, 0x8000000000008009, 0x000000000000008a, 0x0000000000000088, 0x0000000080008009, 0x000000008000000a,
    0x000000008000808b, 0x800000000000008b, 0x8000000000008089, 0x8000000000008003, 0x8000000000008002, 0x8000000000000080,
    0x000000000000800a, 0x800000008000000a, 0x8000000080008081, 0x8000000000008080, 0x0000000080000001, 0x8000000080008008};
constexpr int ROT[25] = {0, 1, 62, 28, 27, 36, 44, 6, 55, 20, 3, 10, 43, 25, 39, 41, 45, 15, 21, 8, 18, 2, 61, 56, 14};
constexpr int PI_[25] = {0, 10, 20, 5, 15, 16, 1, 11, 21, 6, 7, 17, 2, 12, 22, 23, 8, 18, 3, 13, 14, 24, 9, 19, 4};
constexpr std::size_t RATE = 136;

inline std::uint64_t rotl(std::uint64_t v, int r) { return r == 0 ? v : (v << r) | (v >> (64 - r)); }

void permute(std::uint64_t* s) {
  std::uint64_t c[5], b[25];
  for (int round = 0; round < 24; round += 1) {
    for (int x = 0; x < 5; x += 1) c[x] = s[x] ^ s[x + 5] ^ s[x + 10] ^ s[x + 15] ^ s[x + 20];
    for (int x = 0; x < 5; x += 1) {
      const std::uint64_t d = c[(x + 4) % 5] ^ rotl(c[(x + 1) % 5], 1);
      for (int y = 0; y < 25; y += 5) s[x + y] ^= d;
    }
    for (int i = 0; i < 25; i += 1) b[PI_[i]] = rotl(s[i], ROT[i]);
    for (int y = 0; y < 25; y += 5) for (int x = 0; x < 5; x += 1) s[x + y] = b[x + y] ^ (~b[(x + 1) % 5 + y] & b[(x + 2) % 5 + y]);
    s[0] ^= RC[round];
  }
}

void keccak256(const std::uint8_t* data, std::size_t n, std::uint8_t* out) {
  std::uint64_t s[25] = {};
  const auto absorb = [&s](const std::uint8_t* block) {
    std::uint64_t lanes[RATE / 8];
    std::memcpy(lanes, block, RATE);
    for (std::size_t i = 0; i < RATE / 8; i += 1) s[i] ^= lanes[i];
    permute(s);
  };
  std::size_t at = 0;
  for (; n - at >= RATE; at += RATE) absorb(data + at);
  std::uint8_t last[RATE] = {};
  if (n > at) std::memcpy(last, data + at, n - at);
  last[n - at] ^= 0x01;
  last[RATE - 1] ^= 0x80;
  absorb(last);
  std::memcpy(out, s, 32);
}

std::vector<std::uint8_t> held;

}  // namespace

KP_EXPORT void kp_keccak256(const std::uint8_t* data, std::size_t n) {
  std::uint8_t digest[32];
  keccak256(data, n, digest);
  kp::out(digest, 32);
}
KP_EXPORT void kp_keccak_prepare(const std::uint8_t* data, std::size_t n) { held.assign(data, data + n); }
/** A different first byte each turn, or the compiler could lift the hash out of the loop. */
KP_EXPORT double kp_keccak_repeat(int n) {
  double sum = 0;
  std::uint8_t digest[32];
  for (int i = 0; i < n; i += 1) {
    held[0] = static_cast<std::uint8_t>(held[0] ^ i);
    keccak256(held.data(), held.size(), digest);
    sum += digest[31];
  }
  return sum;
}
