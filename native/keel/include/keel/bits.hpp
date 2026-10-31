// The bit stream under KEEL's codec (packages/codec/src/bits.ts): a writer and a reader over bytes, most significant bit first
// (the first bit written is bit 7 of byte 0), plus the few codings the specimen schema uses: fixed-width unsigned integers,
// Exp-Golomb (a ref's new string length), float64 (fixed()'s off-grid escape), raw bytes, and zero padding to a byte.
//
// Everything here throws keel::CodecError. Its message is the TypeScript BitError's ("The data ends early: ..."), so a C++ and a
// TypeScript reader refuse the same bytes with the same complaint.
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace keel {

/**
 * An encode or decode failure, as the TypeScript CodecError reports it: the path to the field ("parts[3].kind(box).h[1]"), why,
 * and (decoding) the bit it happened at, or -1. what() is "path: why (at bit N)".
 */
class CodecError : public std::runtime_error {
 public:
  explicit CodecError(const std::string& why, long long bit = -1, const std::string& path = {})
      : std::runtime_error(format(why, path, bit)), why_(why), path_(path), bit_(bit) {}
  const std::string& why() const { return why_; }
  const std::string& path() const { return path_; }
  long long bit() const { return bit_; }
  /** The same error seen from one level up: `label` (a field name, or an index) in front of its path. */
  CodecError under(const std::string& label) const {
    return CodecError(why_, bit_, path_.empty() ? label : path_[0] == '[' ? label + path_ : label + "." + path_);
  }
  /** The same error, placed at `bit` when it has no bit yet. */
  CodecError at_bit(long long bit) const { return bit_ >= 0 ? *this : CodecError(why_, bit, path_); }
  CodecError under(std::size_t index) const {
    const std::string label = "[" + std::to_string(index) + "]";
    return CodecError(why_, bit_, label + (path_.empty() || path_[0] == '[' ? "" : ".") + path_);
  }

 private:
  static std::string format(const std::string& why, const std::string& path, long long bit) {
    return (path.empty() ? "" : path + ": ") + why + (bit >= 0 ? " (at bit " + std::to_string(bit) + ")" : "");
  }
  std::string why_, path_;
  long long bit_;
};

/** Bits needed to hold every integer 0..n-1 (0 for n <= 1): bitsFor(). */
int bits_for(std::uint64_t n);

/** toHalf / fromHalf: a number as the IEEE half it rounds to (through float32, as the TypeScript does), and back. */
std::uint16_t to_half(double v);
double from_half(std::uint16_t h);

class BitWriter {
 public:
  /** Bits written so far. */
  std::size_t length() const { return bytes_.size() * 8 - (bit_ ? 8 - bit_ : 0); }
  /** Write the low `n` bits of `v` (0 <= n <= 64). */
  void bits(std::uint64_t v, int n);
  void boolean(bool b) { bits(b ? 1 : 0, 1); }
  /** Exp-Golomb of order k (k = 0: Elias-gamma of v + 1). */
  void golomb(std::uint64_t v, int k);
  /** LEB-style groups: `g` bits of the number then a "more" bit, least significant group first. */
  void groups(std::uint64_t v, int g);
  /** IEEE half, float and double, big-endian. A double's bits are written as they are (a NaN keeps its payload, as a
   *  DataView keeps it); a float is the double rounded to float32. */
  void f16(double v) { bits(to_half(v), 16); }
  void f32(double v);
  void f64(double v);
  /** Raw bytes. */
  void bytes(std::span<const std::uint8_t> b);
  /** Another writer's bits, appended. */
  void append(const BitWriter& other);
  /** Pad with zero bits to the next byte. */
  void align() { bit_ = 0; }
  /** The bytes, zero-padded to a whole byte. */
  const std::vector<std::uint8_t>& data() const { return bytes_; }

 private:
  std::vector<std::uint8_t> bytes_;
  int bit_ = 0;  // bits used in the last byte (0: it is full, or there is none)
};

class BitReader {
 public:
  explicit BitReader(std::span<const std::uint8_t> buf, std::size_t start_byte = 0) : BitReader(buf, start_byte, buf.size()) {}
  BitReader(std::span<const std::uint8_t> buf, std::size_t start_byte, std::size_t end_byte);

  /** The bit the next read starts at. */
  long long at() const { return static_cast<long long>(pos_) * 8 + bit_; }
  /** Bits left. */
  long long left() const { return static_cast<long long>(end_ - pos_) * 8 - bit_; }
  std::size_t end_byte() const { return end_; }
  /** Stop earlier: at this byte (a body's bits end where its text begins). */
  void limit(std::size_t end_byte);

  /** `n` bits (0 <= n <= 64) as an unsigned number. */
  std::uint64_t bits(int n);
  bool boolean();
  /** Exp-Golomb of order k, as the TypeScript computes it (in doubles: exact below 2^53). */
  double golomb(int k);
  double groups(int g);
  double f16() { return from_half(static_cast<std::uint16_t>(bits(16))); }
  double f32();
  double f64();
  /** `n` raw bytes (n from the data: a count too big for what is left is a short read). */
  std::vector<std::uint8_t> bytes(double n);
  void skip(double n);
  /** Skip the zero padding to the next byte (throws if a padding bit is set: canonical data pads with zeros). */
  void align();

 private:
  [[noreturn]] void short_of(double n) const;
  std::span<const std::uint8_t> buf_;
  std::size_t pos_;
  int bit_ = 0;
  std::size_t end_;
};

}  // namespace keel
