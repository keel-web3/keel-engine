// keel/rng.hpp: rng.ts line for line. JavaScript's Math.imul(a, b) >>> 0 is a 32-bit unsigned multiply, so FNV-1a here is plain
// uint32_t arithmetic.
#include "keel/rng.hpp"

#include <algorithm>
#include <stdexcept>
#include <vector>

namespace keel {
namespace {

constexpr std::uint32_t kFnvOffset = 0x811c9dc5u;
constexpr std::uint32_t kFnvPrime = 0x01000193u;

bool is_hex(char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); }
int hex_value(char c) { return c <= '9' ? c - '0' : c - 'a' + 10; }

void append_hex8(std::string& out, std::uint32_t v) {
  static const char* digits = "0123456789abcdef";
  for (int shift = 28; shift >= 0; shift -= 4) out.push_back(digits[(v >> shift) & 0xf]);
}

std::array<std::uint8_t, 32> seed_bytes(std::string_view seed) {
  const Seed clean = normalize_seed(seed);
  std::array<std::uint8_t, 32> bytes{};
  for (std::size_t at = 0; at < 32; ++at) bytes[at] = static_cast<std::uint8_t>(hex_value(clean[2 + at * 2]) * 16 + hex_value(clean[3 + at * 2]));
  return bytes;
}

// Digits of a non-negative integer written in `base`, as decimal text (BigInt's toString()). Any length.
std::string to_decimal(std::string_view digits, int base) {
  std::vector<int> dec{0};  // little-endian decimal digits
  for (char c : digits) {
    int d;
    if (c >= '0' && c <= '9') d = c - '0';
    else if (c >= 'a' && c <= 'z') d = c - 'a' + 10;
    else if (c >= 'A' && c <= 'Z') d = c - 'A' + 10;
    else throw std::invalid_argument("token id: not an integer");
    if (d >= base) throw std::invalid_argument("token id: not an integer");
    int carry = d;
    for (int& x : dec) {
      const int v = x * base + carry;
      x = v % 10;
      carry = v / 10;
    }
    while (carry > 0) {
      dec.push_back(carry % 10);
      carry /= 10;
    }
  }
  while (dec.size() > 1 && dec.back() == 0) dec.pop_back();
  std::string out;
  for (auto it = dec.rbegin(); it != dec.rend(); ++it) out.push_back(static_cast<char>('0' + *it));
  return out;
}

// JavaScript's StringToBigInt, printed back as decimal.
std::string bigint_text(std::string_view text) {
  auto ws = [](char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f'; };
  while (!text.empty() && ws(text.front())) text.remove_prefix(1);
  while (!text.empty() && ws(text.back())) text.remove_suffix(1);
  if (text.empty()) return "0";
  if (text.size() > 2 && text[0] == '0') {
    const char p = text[1];
    if (p == 'x' || p == 'X') return to_decimal(text.substr(2), 16);
    if (p == 'o' || p == 'O') return to_decimal(text.substr(2), 8);
    if (p == 'b' || p == 'B') return to_decimal(text.substr(2), 2);
  }
  bool negative = false;
  if (text[0] == '+' || text[0] == '-') {
    negative = text[0] == '-';
    text.remove_prefix(1);
  }
  if (text.empty()) throw std::invalid_argument("token id: not an integer");
  for (char c : text)
    if (c < '0' || c > '9') throw std::invalid_argument("token id: not an integer");
  const std::string dec = to_decimal(text, 10);
  if (negative && dec != "0") throw std::range_error("Token ID must not be negative.");
  return dec;
}

Seed seed_from_index(std::string_view index, std::string_view collection) {
  std::uint32_t state = kFnvOffset;
  auto feed = [&state](const std::u16string& text) {
    for (char16_t unit : text) {
      state = (state ^ unit) * kFnvPrime;
      state = state ^ (state >> 13);
    }
    return state;
  };
  std::string first(collection);
  first += ':';
  first += index;
  feed(utf16_units(first));
  Seed hex = "0x";
  for (int word = 0; word < 8; ++word) {
    std::u16string w = u":";
    w.push_back(static_cast<char16_t>(u'0' + word));
    append_hex8(hex, feed(w));
  }
  return hex;
}

}  // namespace

std::u16string utf16_units(std::string_view s) {
  std::u16string out;
  out.reserve(s.size());
  std::size_t i = 0;
  while (i < s.size()) {
    const auto b0 = static_cast<unsigned char>(s[i]);
    std::uint32_t cp = 0xfffd;
    std::size_t len = 1;
    auto cont = [&](std::size_t k) { return i + k < s.size() && (static_cast<unsigned char>(s[i + k]) & 0xc0) == 0x80; };
    if (b0 < 0x80) cp = b0;
    else if ((b0 & 0xe0) == 0xc0 && cont(1)) { cp = ((b0 & 0x1fu) << 6) | (s[i + 1] & 0x3f); len = 2; }
    else if ((b0 & 0xf0) == 0xe0 && cont(1) && cont(2)) { cp = ((b0 & 0x0fu) << 12) | ((s[i + 1] & 0x3fu) << 6) | (s[i + 2] & 0x3f); len = 3; }
    else if ((b0 & 0xf8) == 0xf0 && cont(1) && cont(2) && cont(3)) {
      cp = ((b0 & 0x07u) << 18) | ((s[i + 1] & 0x3fu) << 12) | ((s[i + 2] & 0x3fu) << 6) | (s[i + 3] & 0x3f);
      len = 4;
    }
    i += len;
    if (cp >= 0x10000) {
      cp -= 0x10000;
      out.push_back(static_cast<char16_t>(0xd800 + (cp >> 10)));
      out.push_back(static_cast<char16_t>(0xdc00 + (cp & 0x3ff)));
    } else {
      out.push_back(static_cast<char16_t>(cp));
    }
  }
  return out;
}

Seed normalize_seed(std::string_view value) {
  std::string clean(value);
  std::transform(clean.begin(), clean.end(), clean.begin(), [](char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; });
  if (clean.size() >= 2 && clean[0] == '0' && clean[1] == 'x') clean.erase(0, 2);
  if (clean.empty() || clean.size() > 64 || !std::all_of(clean.begin(), clean.end(), is_hex))
    throw std::invalid_argument("Seed must be one to sixty-four hexadecimal digits.");
  return "0x" + std::string(64 - clean.size(), '0') + clean;
}

Seed seed_from_token(std::uint64_t token_id, std::string_view collection) { return seed_from_index(std::to_string(token_id), collection); }

Seed seed_from_token(std::string_view token_id, std::string_view collection) { return seed_from_index(bigint_text(token_id), collection); }

namespace detail {
std::uint32_t expand(const std::array<std::uint8_t, 32>& bytes, std::uint32_t slot) {
  std::uint32_t state = kFnvOffset;
  for (std::uint8_t byte : bytes) state = (state ^ byte) * kFnvPrime;
  for (int shift = 0; shift < 32; shift += 8) state = (state ^ ((slot >> shift) & 0xffu)) * kFnvPrime;
  state = state ^ (state >> 15);
  return state & 0xffffu;
}
}  // namespace detail

Roll::Roll(std::string_view seed) : seed_(normalize_seed(seed)), bytes_(seed_bytes(seed)) {
  for (std::size_t at = 0; at < 16; ++at) words_[at] = static_cast<std::uint16_t>((bytes_[at * 2] << 8) | bytes_[at * 2 + 1]);
}

Seed derive_seed(std::string_view seed, std::string_view label) {
  std::string text(seed);
  text += ':';
  text += label;
  const std::u16string units = utf16_units(text);
  std::uint32_t h = kFnvOffset;
  Seed hex = "0x";
  for (std::uint32_t w = 0; w < 8; ++w) {
    for (char16_t unit : units) h = (h ^ unit) * kFnvPrime;
    h = (h ^ w) * kFnvPrime;
    append_hex8(hex, h);
  }
  return hex;
}

Seed derive_seed(std::string_view seed, std::int64_t label) { return derive_seed(seed, std::string_view(std::to_string(label))); }

}  // namespace keel
