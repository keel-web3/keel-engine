// keel/pipeline: canonicalJson. The glue checks the value and hands over JSON.stringify's text: numbers and strings are already their canonical tokens,
// so this only sorts each object's keys by UTF-16 code unit and copies. A depth past kDepth goes back to JavaScript.
#include "kp.hpp"

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace {
constexpr int kDepth = 400;
struct Deep {};

int hex(char c) { return c <= '9' ? c - '0' : (c | 32) - 'a' + 10; }

// The key a string token spells, as UTF-16 code units. JSON.stringify's output, so well formed.
std::u16string decode(std::string_view token) {
  std::u16string out;
  out.reserve(token.size());
  for (std::size_t i = 0; i < token.size();) {
    const unsigned char c = token[i];
    if (c == '\\') {
      const char e = token[i + 1];
      i += 2;
      switch (e) {
        case 'b': out += u'\b'; break;
        case 'f': out += u'\f'; break;
        case 'n': out += u'\n'; break;
        case 'r': out += u'\r'; break;
        case 't': out += u'\t'; break;
        case 'u':
          out += static_cast<char16_t>(hex(token[i]) << 12 | hex(token[i + 1]) << 8 | hex(token[i + 2]) << 4 | hex(token[i + 3]));
          i += 4;
          break;
        default: out += static_cast<char16_t>(e);
      }
    } else if (c < 0x80) {
      out += static_cast<char16_t>(c);
      i += 1;
    } else if (c < 0xe0) {
      out += static_cast<char16_t>((c & 0x1f) << 6 | (token[i + 1] & 0x3f));
      i += 2;
    } else if (c < 0xf0) {
      out += static_cast<char16_t>((c & 0x0f) << 12 | (token[i + 1] & 0x3f) << 6 | (token[i + 2] & 0x3f));
      i += 3;
    } else {
      const std::uint32_t u = ((c & 0x07u) << 18 | (token[i + 1] & 0x3fu) << 12 | (token[i + 2] & 0x3fu) << 6 | (token[i + 3] & 0x3fu)) - 0x10000;
      out += static_cast<char16_t>(0xd800 + (u >> 10));
      out += static_cast<char16_t>(0xdc00 + (u & 0x3ff));
      i += 4;
    }
  }
  return out;
}

struct Member {
  std::u16string key;
  std::string_view token;
  std::size_t from, to;  // the value's text in the output so far
};

struct Writer {
  std::string_view in;
  std::size_t at = 0;
  std::string out;

  std::string_view string_token() {
    const std::size_t start = at;
    at += 1;
    while (in[at] != '"') at += in[at] == '\\' ? 2 : 1;
    at += 1;
    return in.substr(start, at - start);
  }
  void value(int depth) {
    if (depth > kDepth) throw Deep{};
    const char c = in[at];
    if (c == '"') { out += string_token(); return; }
    if (c == '[') {
      out += '[';
      at += 1;
      if (in[at] == ']') at += 1;
      else for (;;) {
        value(depth + 1);
        const char next = in[at++];
        if (next == ']') break;
        out += ',';
      }
      out += ']';
      return;
    }
    if (c == '{') { object(depth); return; }
    const std::size_t start = at;
    while (at < in.size() && in[at] != ',' && in[at] != ']' && in[at] != '}') at += 1;
    out += in.substr(start, at - start);
  }
  void object(int depth) {
    const std::size_t start = out.size();
    at += 1;
    std::vector<Member> members;
    if (in[at] == '}') { at += 1; out += "{}"; return; }
    for (;;) {
      const std::string_view token = string_token();
      at += 1;  // the colon
      const std::size_t from = out.size();
      value(depth + 1);
      members.push_back({decode(token.substr(1, token.size() - 2)), token, from, out.size()});
      if (in[at++] == '}') break;
    }
    std::sort(members.begin(), members.end(), [](const Member& a, const Member& b) { return a.key < b.key; });
    std::string sorted = "{";
    sorted.reserve(out.size() - start + members.size() * 16);
    for (std::size_t i = 0; i < members.size(); i += 1) {
      if (i) sorted += ',';
      sorted += members[i].token;
      sorted += ':';
      sorted.append(out, members[i].from, members[i].to - members[i].from);
    }
    sorted += '}';
    out.resize(start);
    out += sorted;
  }
};

std::string held;
std::size_t sink = 0;
}  // namespace

/** 1 with the canonical text as the result, 0 for JavaScript to answer. */
KP_EXPORT int kp_canonical_json(const char* json, std::size_t bytes) {
  try {
    Writer w{kp::text(json, bytes)};
    w.out.reserve(bytes);
    w.value(0);
    kp::out(std::string_view(w.out));
    return 1;
  } catch (const Deep&) {
    return 0;
  }
}

KP_EXPORT void kp_canonical_prepare(const char* json, std::size_t bytes) { held.assign(json, bytes); }
KP_EXPORT std::size_t kp_canonical_repeat(int n) {
  for (int i = 0; i < n; i += 1) {
    // The first digit of the text changes each turn, or the compiler lifts the work out of the loop.
    const std::size_t digit = held.find_first_of("0123456789");
    if (digit != std::string::npos) held[digit] = static_cast<char>('0' + i % 10);
    Writer w{held};
    w.out.reserve(held.size());
    w.value(0);
    sink += w.out.size() + static_cast<unsigned char>(w.out[w.out.size() / 2]);
  }
  return sink;
}
