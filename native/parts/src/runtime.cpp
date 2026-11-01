// keel/runtime: satisfies, the semver range check. Anything outside plain ASCII, and every refusal, answers -1: JavaScript then decides, with its own error.
#include "kp.hpp"

#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

namespace {
struct Version { double v[3] = {0, 0, 0}; };

bool space(char c) { return c == ' ' || c == '\t' || c == '\v' || c == '\f'; }
bool digit(char c) { return c >= '0' && c <= '9'; }

// What the regexes would treat differently from bytes (Unicode spaces, line ends for `.`) goes to JavaScript.
bool plain(std::string_view s) {
  for (const char c : s) if (static_cast<unsigned char>(c) >= 0x80 || c == '\n' || c == '\r') return false;
  return true;
}
std::string_view trim(std::string_view s) {
  while (!s.empty() && space(s.front())) s.remove_prefix(1);
  while (!s.empty() && space(s.back())) s.remove_suffix(1);
  return s;
}
// Number(digits): exact to 15 digits, strtod's correct rounding past that.
double number(std::string_view s) {
  if (s.size() <= 15) { double n = 0; for (const char c : s) n = n * 10 + (c - '0'); return n; }
  return std::strtod(std::string(s).c_str(), nullptr);
}
// /^v?(\d+)(?:\.(\d+))?(?:\.(\d+))?$/ on the trimmed text.
bool parse_version(std::string_view text, Version& out) {
  std::string_view s = trim(text);
  if (!s.empty() && s[0] == 'v') s.remove_prefix(1);
  out = {};
  for (int field = 0; field < 3; field += 1) {
    std::size_t n = 0;
    while (n < s.size() && digit(s[n])) n += 1;
    if (n == 0) return false;
    out.v[field] = number(s.substr(0, n));
    s.remove_prefix(n);
    if (s.empty()) return true;
    if (s[0] != '.') return false;
    s.remove_prefix(1);
  }
  return false;
}
// a[0] - b[0] || a[1] - b[1] || a[2] - b[2]: 0 and NaN are falsy, so the last term can come back NaN.
double compare(const Version& a, const Version& b) {
  double d = a.v[0] - b.v[0];
  if (d != 0 && d == d) return d;
  d = a.v[1] - b.v[1];
  if (d != 0 && d == d) return d;
  return a.v[2] - b.v[2];
}

// 1 or 0, or -1 where the part is a refusal.
int one(std::string_view part, const Version& v) {
  const std::string_view p = trim(part);
  if (p == "*" || p.empty() || p == "x") return 1;
  char sign = '=';
  bool ge = false, le = false;
  std::size_t i = 0;
  if (p.starts_with(">=")) { ge = true; i = 2; }
  else if (p.starts_with("<=")) { le = true; i = 2; }
  else if (p[0] == '^' || p[0] == '~' || p[0] == '>' || p[0] == '<' || p[0] == '=') { sign = p[0]; i = 1; }
  while (i < p.size() && space(p[i])) i += 1;
  const std::string_view body = p.substr(i);
  if (body.empty()) return -1;  // the regex backtracks to a body that is only an operator, and parseVersion refuses that

  int bits = 0, fixed = -1;
  std::string joined;
  std::size_t from = 0;
  for (;;) {
    const std::size_t dot = body.find('.', from);
    const std::string_view bit = body.substr(from, dot == std::string_view::npos ? dot : dot - from);
    const bool star = bit == "x" || bit == "*";
    if (star && fixed < 0) fixed = bits;
    if (bits) joined += '.';
    if (star) joined += '0'; else joined += bit;
    bits += 1;
    if (dot == std::string_view::npos) break;
    from = dot + 1;
  }
  Version base;
  if (!parse_version(joined, base)) return -1;
  const bool wild = bits < 3 || fixed >= 0;
  const int depth = fixed < 0 ? bits : fixed;
  if (ge) return compare(v, base) >= 0;
  if (le) return compare(v, base) <= 0;
  if (sign == '=' && wild) return (depth < 1 || v.v[0] == base.v[0]) && (depth < 2 || v.v[1] == base.v[1]) && (depth < 3 || v.v[2] == base.v[2]);
  const double c = compare(v, base);
  switch (sign) {
    case '=': return c == 0;
    case '>': return c > 0;
    case '<': return c < 0;
    case '~': return c >= 0 && v.v[0] == base.v[0] && (depth < 2 || v.v[1] == base.v[1]);
    default:
      if (base.v[0] > 0 || depth < 2) return c >= 0 && v.v[0] == base.v[0];
      if (base.v[1] > 0 || depth < 3) return c >= 0 && v.v[0] == 0 && v.v[1] == base.v[1];
      return c == 0;
  }
}

// The alternative's parts, split as /\s+(?=[\^~<>=\d*x])/ would, in order, stopping at the first that fails as `every` does.
int all_parts(std::string_view alt, const Version& v) {
  std::size_t start = 0, i = 0;
  for (;;) {
    while (i < alt.size() && !space(alt[i])) i += 1;
    if (i >= alt.size()) break;
    const std::size_t run = i;
    while (i < alt.size() && space(alt[i])) i += 1;
    if (i >= alt.size()) break;
    const char c = alt[i];
    if (c == '^' || c == '~' || c == '<' || c == '>' || c == '=' || digit(c) || c == '*' || c == 'x') {
      const int r = one(alt.substr(start, run - start), v);
      if (r <= 0) return r;
      start = i;
    }
  }
  return one(alt.substr(start), v);
}

int satisfies(const Version& v, std::string_view range) {
  std::size_t from = 0;
  for (;;) {
    const std::size_t bar = range.find("||", from);
    const int r = all_parts(trim(range.substr(from, bar == std::string_view::npos ? bar : bar - from)), v);
    if (r != 0) return r;
    if (bar == std::string_view::npos) return 0;
    from = bar + 2;
  }
}

struct Held { Version v; std::string range; };
std::vector<Held> held;
}  // namespace

/** 1 or 0, or -1 for JavaScript to answer. */
KP_EXPORT int kp_satisfies(const char* version, std::size_t version_bytes, const char* range, std::size_t range_bytes) {
  const std::string_view a = kp::text(version, version_bytes), b = kp::text(range, range_bytes);
  Version v;
  if (!plain(a) || !plain(b) || !parse_version(a, v)) return -1;
  return satisfies(v, b);
}
KP_EXPORT int kp_satisfies_tuple(double major, double minor, double patch, const char* range, std::size_t range_bytes) {
  const std::string_view b = kp::text(range, range_bytes);
  if (!plain(b)) return -1;
  Version v;
  v.v[0] = major; v.v[1] = minor; v.v[2] = patch;
  return satisfies(v, b);
}

KP_EXPORT void kp_satisfies_clear() { held.clear(); }
KP_EXPORT void kp_satisfies_hold(const char* version, std::size_t version_bytes, const char* range, std::size_t range_bytes) {
  Held h;
  parse_version(kp::text(version, version_bytes), h.v);
  h.range = kp::text(range, range_bytes);
  held.push_back(std::move(h));
}
KP_EXPORT int kp_satisfies_repeat(int n) {
  int sum = 0;
  for (int i = 0; i < n; i += 1) {
    for (const Held& h : held) {
      // A new patch each turn, or the compiler lifts the check out of the loop.
      Version v = h.v;
      v.v[2] += i & 1;
      sum += satisfies(v, h.range);
    }
  }
  return sum;
}
