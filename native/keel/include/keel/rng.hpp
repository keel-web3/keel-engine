// Seeds and streams: KEEL's packages/core/src/rng.ts, exactly. All integer work (FNV-1a over bytes and UTF-16 code units, 16-bit
// draws), so every value matches the TypeScript to the bit on every machine.
//
// A seed is bytes32 -- "0x" + 64 lower-case hex digits -- read as sixteen big-endian 16-bit words. A trait reads a FIXED SLOT,
// never "the next word", so adding a trait later cannot reshuffle what already exists: slots 0..15 are the seed's words, higher
// slots are expanded with FNV-1a over the seed bytes and the slot index. A Roll reads slots; sub(slot) is a private integer
// sequence hanging off one slot; stream(roll, slot) is the float stream every generator draws from (f() = a 16-bit draw / 65536,
// so it is exact everywhere).
//
// Text fed to the hashes (seedFromToken's collection, deriveSeed's label) is hashed as JavaScript sees it: UTF-16 code units.
// C++ strings here are UTF-8; they are decoded to code units first, so non-ASCII text hashes the same as in the TypeScript.
#pragma once

#include <stdexcept>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

namespace keel {

/** "0x" + 64 lower-case hex digits (bytes32). */
using Seed = std::string;

/** One to sixty-four hex digits, with or without 0x, any case -> a Seed. Throws std::invalid_argument otherwise. */
Seed normalize_seed(std::string_view value);

/** Local gallery seeds: FNV-1a over "<collection>:<token id>" and then ":0".. ":7" (seedFromToken). */
Seed seed_from_token(std::uint64_t token_id, std::string_view collection = "nocturnes-v0");
/**
 * seedFromToken with the token id as text, read as JavaScript's BigInt(text) reads it: surrounding whitespace ignored, "" is 0,
 * decimal with an optional sign, or 0x / 0o / 0b digits; any size. Throws std::invalid_argument for text BigInt rejects and
 * std::range_error for a negative id.
 */
Seed seed_from_token(std::string_view token_id, std::string_view collection = "nocturnes-v0");

/** A child seed named by a label (deriveSeed): one seed, many independent assets. */
Seed derive_seed(std::string_view seed, std::string_view label);
/** deriveSeed with a numeric label (JavaScript prints an integer as its decimal digits). */
Seed derive_seed(std::string_view seed, std::int64_t label);
inline Seed derive_seed(std::string_view seed, int label) { return derive_seed(seed, static_cast<std::int64_t>(label)); }
inline Seed derive_seed(std::string_view seed, const char* label) { return derive_seed(seed, std::string_view(label)); }

/** A weighted entry: [value, weight] (the catalogue's only shape). */
template <class T>
using WeightedEntry = std::pair<T, double>;

namespace detail {
std::uint32_t expand(const std::array<std::uint8_t, 32>& bytes, std::uint32_t slot);
// Shared by every weighted draw: the ticket walks the weights in order. `Entries` is any list of [value, weight] pairs.
template <class Entries>
const auto& draw(const Entries& entries, double ticket) {
  for (const auto& e : entries) {
    if (ticket < e.second) return e.first;
    ticket -= e.second;
  }
  return entries[entries.size() - 1].first;
}
template <class Entries>
double total_of(const Entries& entries) {
  double total = 0;
  for (const auto& e : entries) total += e.second;
  return total;
}
// JavaScript's % on non-negative numbers (fmod: exact).
inline double js_mod(double a, double b) { return std::fmod(a, b); }
}  // namespace detail

/** An integer stream hanging off one slot: each draw is 16 bits. */
class SubStream {
 public:
  SubStream(const std::array<std::uint8_t, 32>& bytes, std::uint32_t base) : bytes_(bytes), base_(base) {}
  std::uint32_t next() { return detail::expand(bytes_, base_ + cursor_++); }
  std::uint32_t index(std::uint32_t length) { return next() % length; }
  /** Any random-access list (vector, array, span). */
  template <class List>
  const auto& pick(const List& list) { return list[next() % list.size()]; }
  /** Inclusive at both ends. */
  std::int64_t range(std::int64_t low, std::int64_t high) { return low + static_cast<std::int64_t>(next()) % (high - low + 1); }
  bool chance(std::uint32_t numerator, std::uint32_t denominator = 100) { return next() % denominator < numerator; }
  /** Any list of [value, weight] pairs (e.g. std::vector<WeightedEntry<T>>). */
  template <class Entries>
  const auto& weighted(const Entries& entries) {
    return detail::draw(entries, detail::js_mod(next(), detail::total_of(entries)));
  }

 private:
  std::array<std::uint8_t, 32> bytes_;
  std::uint32_t base_;
  std::uint32_t cursor_ = 0;
};

/** A reader over one seed: fixed slots, and private sub-streams. */
class Roll {
 public:
  explicit Roll(std::string_view seed);
  const Seed& seed() const { return seed_; }
  const std::array<std::uint8_t, 32>& bytes() const { return bytes_; }
  /** A 16-bit draw, stable forever: slots 0..15 are the seed's words, higher ones are hashed. */
  std::uint32_t at(std::uint32_t slot) const { return slot < 16 ? words_[slot] : detail::expand(bytes_, slot); }
  template <class List>
  const auto& pick(std::uint32_t slot, const List& list) const { return list[at(slot) % list.size()]; }
  std::uint32_t index(std::uint32_t slot, std::uint32_t length) const { return at(slot) % length; }
  /** Inclusive at both ends. */
  std::int64_t range(std::uint32_t slot, std::int64_t low, std::int64_t high) const { return low + static_cast<std::int64_t>(at(slot)) % (high - low + 1); }
  bool chance(std::uint32_t slot, std::uint32_t numerator, std::uint32_t denominator = 100) const { return at(slot) % denominator < numerator; }
  template <class Entries>
  const auto& weighted(std::uint32_t slot, const Entries& entries) const {
    return detail::draw(entries, detail::js_mod(at(slot), detail::total_of(entries)));
  }
  /** A private stream off one slot: sub(slot).next() walks its own words (0x10000 + slot * 4096 onward). */
  SubStream sub(std::uint32_t slot) const { return SubStream(bytes_, 0x10000u + slot * 4096u); }

 private:
  Seed seed_;
  std::array<std::uint8_t, 32> bytes_{};
  std::array<std::uint16_t, 16> words_{};
};

inline Roll create_roll(std::string_view seed) { return Roll(seed); }

/** The float stream every generator draws from (stream(roll, slot)). */
class Stream {
 public:
  Stream(const Roll& roll, std::uint32_t slot) : sub_(roll.sub(slot)) {}
  /** A 16-bit draw over 65536: exact. */
  double f() { return static_cast<double>(sub_.next()) / 65536; }
  double between(double a, double b) { return a + (b - a) * f(); }
  /** Inclusive at both ends (the TypeScript's `int`). */
  double integer(double a, double b) { return a + std::floor(f() * (b - a + 1)); }
  template <class List>
  const auto& pick(const List& list) { return list[static_cast<std::size_t>(std::floor(f() * static_cast<double>(list.size())))]; }
  bool chance(double p) { return f() < p; }
  /** (The total is summed before the draw, as the original does: the draw order is part of the stream.) */
  template <class Entries>
  const auto& weighted(const Entries& entries) {
    const double total = detail::total_of(entries);
    return detail::draw(entries, f() * total);
  }

 private:
  SubStream sub_;
};

inline Stream stream(const Roll& roll, std::uint32_t slot) { return Stream(roll, slot); }

/** UTF-8 text as JavaScript's UTF-16 code units (what charCodeAt walks). Invalid UTF-8 bytes become U+FFFD. */
std::u16string utf16_units(std::string_view utf8);

}  // namespace keel
