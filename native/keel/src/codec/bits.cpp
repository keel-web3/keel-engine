// The bit stream (see keel/bits.hpp), after packages/codec/src/bits.ts.
#include "keel/bits.hpp"

#include <bit>
#include <cmath>

#include "keel/json.hpp"

namespace keel {

namespace {
/** A JavaScript number as String() prints it (for messages: counts can pass 2^53). */
std::string js_num(double x) {
  if (std::isnan(x)) return "NaN";
  if (std::isinf(x)) return x > 0 ? "Infinity" : "-Infinity";
  return json::number_text(x);
}
}  // namespace

int bits_for(std::uint64_t n) {
  if (n <= 1) return 0;
  return 64 - std::countl_zero(n - 1);
}

std::uint16_t to_half(double v) {
  const std::uint32_t x = std::bit_cast<std::uint32_t>(static_cast<float>(v));
  const std::uint32_t sign = (x >> 16) & 0x8000;
  const std::uint32_t exp = (x >> 23) & 0xff;
  std::uint32_t mant = x & 0x7fffff;
  if (exp == 0xff) return static_cast<std::uint16_t>(sign | 0x7c00 | (mant ? 0x200 : 0));
  const int e = static_cast<int>(exp) - 127 + 15;
  if (e >= 0x1f) return static_cast<std::uint16_t>(sign | 0x7c00);
  if (e <= 0) {
    if (e < -10) return static_cast<std::uint16_t>(sign);
    mant |= 0x800000;
    const int shift = 14 - e;
    std::uint32_t h = mant >> shift;
    const std::uint32_t rem = mant & ((1u << shift) - 1);
    const std::uint32_t half = 1u << (shift - 1);
    if (rem > half || (rem == half && (h & 1))) h += 1;
    return static_cast<std::uint16_t>(sign | h);
  }
  std::uint32_t h = (static_cast<std::uint32_t>(e) << 10) | (mant >> 13);
  const std::uint32_t rem = mant & 0x1fff;
  // (A carry out of the mantissa rolls into the exponent: the right answer, up to infinity.)
  if (rem > 0x1000 || (rem == 0x1000 && (h & 1))) h += 1;
  return static_cast<std::uint16_t>(sign | h);
}

double from_half(std::uint16_t h) {
  const double sign = (h & 0x8000) ? -1 : 1;
  const int exp = (h >> 10) & 0x1f;
  const int mant = h & 0x3ff;
  if (exp == 0) return sign * mant * std::ldexp(1.0, -24);
  if (exp == 0x1f) return mant ? NAN : sign * INFINITY;
  return sign * (1 + mant / 1024.0) * std::ldexp(1.0, exp - 15);
}

// ---------------------------------------------------------------- writing

void BitWriter::bits(std::uint64_t v, int n) {
  while (n > 0) {
    if (bit_ == 0) bytes_.push_back(0);
    const int free = 8 - bit_;
    const int take = n < free ? n : free;
    const auto part = static_cast<std::uint8_t>((v >> (n - take)) & ((1u << take) - 1));
    bytes_.back() = static_cast<std::uint8_t>(bytes_.back() | (part << (free - take)));
    n -= take;
    bit_ = (bit_ + take) & 7;
  }
}

void BitWriter::golomb(std::uint64_t v, int k) {
  const std::uint64_t x = v + (std::uint64_t{1} << k);
  const int len = 64 - std::countl_zero(x);
  bits(0, len - 1 - k);
  bits(x, len);
}

void BitWriter::groups(std::uint64_t v, int g) {
  const std::uint64_t span = std::uint64_t{1} << g;
  do {
    const std::uint64_t part = v % span;
    v /= span;
    bits(part, g);
    boolean(v > 0);
  } while (v > 0);
}

void BitWriter::f32(double v) { bits(std::bit_cast<std::uint32_t>(static_cast<float>(v)), 32); }

void BitWriter::f64(double v) { bits(std::bit_cast<std::uint64_t>(v), 64); }

void BitWriter::bytes(std::span<const std::uint8_t> b) {
  if (bit_ == 0) {
    bytes_.insert(bytes_.end(), b.begin(), b.end());
    return;
  }
  for (std::uint8_t x : b) bits(x, 8);
}

void BitWriter::append(const BitWriter& other) {
  const std::size_t n = other.length();
  const std::size_t full = n / 8;
  if (bit_ == 0) bytes_.insert(bytes_.end(), other.bytes_.begin(), other.bytes_.begin() + static_cast<std::ptrdiff_t>(full));
  else
    for (std::size_t k = 0; k < full; ++k) bits(other.bytes_[k], 8);
  const int rest = static_cast<int>(n & 7);
  if (rest) bits(other.bytes_[full] >> (8 - rest), rest);
}

// ---------------------------------------------------------------- reading

BitReader::BitReader(std::span<const std::uint8_t> buf, std::size_t start_byte, std::size_t end_byte) : buf_(buf), pos_(start_byte), end_(end_byte) {
  if (end_ > buf_.size()) end_ = buf_.size();
  if (pos_ > end_) pos_ = end_;
}

void BitReader::short_of(double n) const {
  // (TypeScript's BitError says " at bit N" in the middle; its CodecError moves that to the end, as here.)
  throw CodecError("The data ends early: wanted " + js_num(n) + " more bit" + (n == 1 ? "" : "s") + ", " + std::to_string(left()) + " left.", at());
}

void BitReader::limit(std::size_t end_byte) {
  if (end_byte < pos_ || end_byte > end_)
    throw CodecError("Can't end the bits at byte " + std::to_string(end_byte) + " (reading byte " + std::to_string(pos_) + " of " + std::to_string(end_) + ").", at());
  end_ = end_byte;
}

std::uint64_t BitReader::bits(int n) {
  if (n == 0) return 0;
  if (n > left()) short_of(n);
  std::uint64_t out = 0;
  while (n > 0) {
    const int avail = 8 - bit_;
    const std::uint8_t b = buf_[pos_];
    if (n >= avail) {
      out = (out << avail) | (b & ((1u << avail) - 1));
      n -= avail;
      ++pos_;
      bit_ = 0;
    } else {
      out = (out << n) | ((b >> (avail - n)) & ((1u << n) - 1));
      bit_ += n;
      n = 0;
    }
  }
  return out;
}

bool BitReader::boolean() { return bits(1) == 1; }

double BitReader::golomb(int k) {
  const long long start = at();
  int zeros = 0;
  for (;;) {
    if (pos_ >= end_) short_of(1);
    const int avail = 8 - bit_;
    const unsigned b = buf_[pos_] & ((1u << avail) - 1);
    if (b == 0) {
      zeros += avail;
      ++pos_;
      bit_ = 0;
    } else {
      const int lead = std::countl_zero(static_cast<std::uint8_t>(b)) - bit_;
      zeros += lead;
      bit_ += lead + 1;
      if (bit_ == 8) {
        bit_ = 0;
        ++pos_;
      }
      break;
    }
    if (zeros > 53 - k) throw CodecError("A variable-length number is longer than 53 bits.", start);
  }
  if (zeros > 53 - k) throw CodecError("A variable-length number is longer than 53 bits.", start);
  const int len = zeros + k;
  const double rest = static_cast<double>(bits(len));
  return std::ldexp(1.0, len) + rest - std::ldexp(1.0, k);
}

double BitReader::groups(int g) {
  double v = 0, scale = 1;
  for (;;) {
    v += static_cast<double>(bits(g)) * scale;
    scale *= std::ldexp(1.0, g);
    if (!boolean()) return v;
    if (scale > 9007199254740992.0) throw CodecError("A grouped number is longer than 53 bits.", at());
  }
}

double BitReader::f32() { return static_cast<double>(std::bit_cast<float>(static_cast<std::uint32_t>(bits(32)))); }

double BitReader::f64() {
  const std::uint64_t hi = bits(32);
  const std::uint64_t lo = bits(32);
  return std::bit_cast<double>((hi << 32) | lo);
}

std::vector<std::uint8_t> BitReader::bytes(double n) {
  if (n * 8 > static_cast<double>(left())) short_of(n * 8);
  const auto count = static_cast<std::size_t>(n);
  std::vector<std::uint8_t> out(count);
  if (bit_ == 0) {
    for (std::size_t k = 0; k < count; ++k) out[k] = buf_[pos_ + k];
    pos_ += count;
    return out;
  }
  for (std::size_t k = 0; k < count; ++k) out[k] = static_cast<std::uint8_t>(bits(8));
  return out;
}

void BitReader::skip(double n) {
  if (n > static_cast<double>(left())) short_of(n);
  const long long to = at() + static_cast<long long>(n);
  pos_ = static_cast<std::size_t>(to / 8);
  bit_ = static_cast<int>(to % 8);
}

void BitReader::align() {
  if (bit_ == 0) return;
  const long long start = at();
  if (bits(8 - bit_) != 0) throw CodecError("Padding bits aren't zero (not canonical data).", start);
}

}  // namespace keel
