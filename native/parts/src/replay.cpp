// keel/replay: the transcript link, a tape's decoding, and a state checksum's list of doubles.
#include <cmath>
#include <cstring>
#include <vector>

#include "keel/sha256.hpp"
#include "kp.hpp"

namespace {

std::vector<std::uint8_t> link_bytes;
std::vector<double> runs;

inline void put_be(std::uint8_t* at, std::uint32_t v) {
  at[0] = static_cast<std::uint8_t>(v >> 24); at[1] = static_cast<std::uint8_t>(v >> 16); at[2] = static_cast<std::uint8_t>(v >> 8); at[3] = static_cast<std::uint8_t>(v);
}
keel::Digest transcript(const std::uint8_t* prev, std::size_t prevLen, std::uint32_t tick, std::uint32_t checksum, const std::uint32_t* words, std::size_t n) {
  link_bytes.resize(prevLen + 8 + n * 4);
  if (prevLen) std::memcpy(link_bytes.data(), prev, prevLen);
  std::uint8_t* at = link_bytes.data() + prevLen;
  put_be(at, tick); put_be(at + 4, checksum);
  for (std::size_t i = 0; i < n; i += 1) put_be(at + 8 + i * 4, words[i]);
  return keel::sha256(std::span<const std::uint8_t>(link_bytes.data(), link_bytes.size()));
}

constexpr int b64_value(char c) {
  if (c >= 'A' && c <= 'Z') return c - 'A';
  if (c >= 'a' && c <= 'z') return c - 'a' + 26;
  if (c >= '0' && c <= '9') return c - '0' + 52;
  if (c == '-') return 62;
  if (c == '_') return 63;
  return -1;
}

/** False on anything the JavaScript throws for: the glue hands those back, so the message is the same. */
bool read_varint(const std::uint8_t* bytes, std::size_t n, std::size_t& i, double& out) {
  double v = 0, mul = 1;
  for (;;) {
    if (i >= n) return false;
    const std::uint8_t b = bytes[i++];
    v += (b & 0x7f) * mul;
    if (b < 0x80) { out = v; return true; }
    mul *= 0x80;
    if (mul > 562949953421312.0) return false;
  }
}
bool decode_runs(const std::uint8_t* bytes, std::size_t n) {
  runs.clear();
  std::size_t i = 0;
  while (i < n) {
    double w = 0, c = 0;
    if (!read_varint(bytes, n, i, w) || !read_varint(bytes, n, i, c)) return false;
    if (c < 1 || w > 4294967295.0) return false;
    runs.push_back(w);
    runs.push_back(c);
  }
  return true;
}

std::uint32_t hash_doubles(std::uint32_t h, const double* list, std::size_t n) {
  const auto word = [&h](std::uint32_t w) {
    for (int s = 0; s < 32; s += 8) h = (h ^ ((w >> s) & 0xff)) * 0x01000193u;
  };
  word(static_cast<std::uint32_t>(n));
  for (std::size_t i = 0; i < n; i += 1) {
    std::uint64_t b;
    std::memcpy(&b, &list[i], 8);
    if (std::isnan(list[i])) b = 0x7ff8000000000000ull;
    word(static_cast<std::uint32_t>(b));
    word(static_cast<std::uint32_t>(b >> 32));
  }
  return h;
}

std::vector<std::uint8_t> held_prev, held_tape;
std::vector<std::uint32_t> held_words;
std::vector<double> held_doubles;

}  // namespace

KP_EXPORT void kp_transcript_next(const std::uint8_t* prev, std::size_t prevLen, std::uint32_t tick, std::uint32_t checksum, const std::uint32_t* words, std::size_t n) {
  const keel::Digest d = transcript(prev, prevLen, tick, checksum, words, n);
  kp::out(d.data(), d.size());
}
KP_EXPORT void kp_transcript_prepare(const std::uint8_t* prev, std::size_t prevLen, const std::uint32_t* words, std::size_t n) {
  held_prev.assign(prev, prev + prevLen);
  held_words.assign(words, words + n);
}
KP_EXPORT double kp_transcript_repeat(int n) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) sum += transcript(held_prev.data(), held_prev.size(), static_cast<std::uint32_t>(i), 7, held_words.data(), held_words.size())[0];
  return sum;
}

/** 1 and the runs as (word, ticks) doubles, or 0 for the glue to hand back. text is base64url when `isText`, else the varints. */
KP_EXPORT int kp_tape_decode(const std::uint8_t* at, std::size_t n, int isText) {
  static std::vector<std::uint8_t> bytes;
  const std::uint8_t* from = at;
  std::size_t count = n;
  if (isText) {
    bytes.clear();
    std::uint32_t acc = 0;
    int bits = 0;
    for (std::size_t i = 0; i < n; i += 1) {
      const int v = b64_value(static_cast<char>(at[i]));
      if (v < 0) return 0;
      acc = ((acc << 6) | static_cast<std::uint32_t>(v)) & 0xffffff;
      bits += 6;
      if (bits >= 8) { bits -= 8; bytes.push_back(static_cast<std::uint8_t>((acc >> bits) & 0xff)); }
    }
    from = bytes.data();
    count = bytes.size();
  }
  if (!decode_runs(from, count)) return 0;
  kp::out(runs);
  return 1;
}
KP_EXPORT void kp_tape_prepare(const std::uint8_t* at, std::size_t n) { held_tape.assign(at, at + n); }
KP_EXPORT double kp_tape_repeat(int n) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) {
    // (A different first word each turn.)
    held_tape[0] = static_cast<std::uint8_t>(i & 0x7f);
    decode_runs(held_tape.data(), held_tape.size());
    sum += runs[0] + runs.back();
  }
  return sum;
}

KP_EXPORT std::uint32_t kp_hash_doubles(std::uint32_t h, const double* list, std::size_t n) { return hash_doubles(h, list, n); }
KP_EXPORT void kp_hash_prepare(const double* list, std::size_t n) { held_doubles.assign(list, list + n); }
KP_EXPORT double kp_hash_repeat(int n) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) sum += hash_doubles(0x811c9dc5u + static_cast<std::uint32_t>(i), held_doubles.data(), held_doubles.size());
  return sum;
}
