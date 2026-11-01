// keel/arena: the settlement tree and the entrant chain, sha256 all the way down.
#include <cstring>
#include <vector>

#include "keel/sha256.hpp"
#include "kp.hpp"

namespace {

std::vector<std::uint8_t> up, held_leaves, held_records;
std::uint8_t held_match[8];

constexpr std::size_t RECORD = 112;

inline void node(const std::uint8_t* l, const std::uint8_t* r, std::uint8_t* out) {
  std::uint8_t b[65];
  b[0] = 1;
  std::memcpy(b + 1, l, 32);
  std::memcpy(b + 33, r, 32);
  const keel::Digest d = keel::sha256(std::span<const std::uint8_t>(b, 65));
  std::memcpy(out, d.data(), 32);
}

/** Every level above the leaves, left to right, into `up`: an odd last node is promoted unchanged. */
void build(const std::uint8_t* leaves, std::size_t n) {
  std::size_t total = 0;
  for (std::size_t w = n; w > 1; w = (w + 1) / 2) total += (w + 1) / 2;
  up.resize(total * 32);
  const std::uint8_t* cur = leaves;
  std::uint8_t* at = up.data();
  for (std::size_t w = n; w > 1; w = (w + 1) / 2) {
    const std::uint8_t* next = at;
    for (std::size_t i = 0; i < w; i += 2, at += 32) {
      if (i + 1 < w) node(cur + i * 32, cur + (i + 1) * 32, at);
      else std::memcpy(at, cur + i * 32, 32);
    }
    cur = next;
  }
}

keel::Digest chain(const std::uint8_t* match, const std::uint8_t* records, std::size_t n) {
  std::uint8_t head[12] = {'H', 'S', 'M', 'E'};
  std::memcpy(head + 4, match, 8);
  keel::Digest d = keel::sha256(std::span<const std::uint8_t>(head, 12));
  std::uint8_t b[32 + RECORD];
  for (std::size_t i = 0; i < n; i += 1) {
    std::memcpy(b, d.data(), 32);
    std::memcpy(b + 32, records + i * RECORD, RECORD);
    d = keel::sha256(std::span<const std::uint8_t>(b, 32 + RECORD));
  }
  return d;
}

}  // namespace

KP_EXPORT void kp_settlement_tree(const std::uint8_t* leaves, std::size_t n) {
  build(leaves, n);
  kp::out(up);
}
KP_EXPORT void kp_tree_prepare(const std::uint8_t* leaves, std::size_t n) { held_leaves.assign(leaves, leaves + n * 32); }
KP_EXPORT double kp_tree_repeat(int n) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) {
    held_leaves[0] = static_cast<std::uint8_t>(i);
    build(held_leaves.data(), held_leaves.size() / 32);
    sum += up[up.size() - 1];
  }
  return sum;
}

KP_EXPORT void kp_entrants_digest(const std::uint8_t* match, const std::uint8_t* records, std::size_t n) {
  const keel::Digest d = chain(match, records, n);
  kp::out(d.data(), d.size());
}
KP_EXPORT void kp_entrants_prepare(const std::uint8_t* match, const std::uint8_t* records, std::size_t n) {
  std::memcpy(held_match, match, 8);
  held_records.assign(records, records + n * RECORD);
}
KP_EXPORT double kp_entrants_repeat(int n) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) {
    held_records[0] = static_cast<std::uint8_t>(i);
    sum += chain(held_match, held_records.data(), held_records.size() / RECORD)[0];
  }
  return sum;
}
