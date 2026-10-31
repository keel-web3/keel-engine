// JSON: the value type, the parser, and canonicalJson's writer (see keel/json.hpp).
#include "keel/json.hpp"

#include <algorithm>
#include <charconv>
#include <clocale>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace keel::json {

// ---------------------------------------------------------------- the value

namespace {
[[noreturn]] void wrong(const char* want, Type have) {
  static const char* names[] = {"null", "a boolean", "a number", "a string", "an array", "an object"};
  throw Error(std::string("JSON: expected ") + want + ", got " + names[static_cast<int>(have)]);
}
}  // namespace

bool Value::as_bool() const {
  if (!is_bool()) wrong("a boolean", type());
  return std::get<bool>(v_);
}
double Value::as_number() const {
  if (!is_number()) wrong("a number", type());
  return std::get<double>(v_);
}
const std::string& Value::as_string() const {
  if (!is_string()) wrong("a string", type());
  return std::get<std::string>(v_);
}
const Array& Value::as_array() const {
  if (!is_array()) wrong("an array", type());
  return std::get<Array>(v_);
}
Array& Value::as_array() {
  if (!is_array()) wrong("an array", type());
  return std::get<Array>(v_);
}
const Object& Value::as_object() const {
  if (!is_object()) wrong("an object", type());
  return std::get<Object>(v_);
}
Object& Value::as_object() {
  if (!is_object()) wrong("an object", type());
  return std::get<Object>(v_);
}

const Value* Value::find(std::string_view key) const {
  if (!is_object()) return nullptr;
  for (const auto& [k, v] : std::get<Object>(v_))
    if (k == key) return &v;
  return nullptr;
}

const Value& Value::operator[](std::string_view key) const {
  const Value* v = find(key);
  if (!v) {
    if (!is_object()) wrong("an object", type());
    throw Error("JSON: no member \"" + std::string(key) + "\"");
  }
  return *v;
}

const Value& Value::operator[](std::size_t index) const {
  const Array& a = as_array();
  if (index >= a.size()) throw Error("JSON: index " + std::to_string(index) + " is past the array's " + std::to_string(a.size()) + " items");
  return a[index];
}

Value& Value::set(std::string key, Value value) {
  Object& o = as_object();
  for (auto& [k, v] : o)
    if (k == key) {
      v = std::move(value);
      return v;
    }
  o.emplace_back(std::move(key), std::move(value));
  return o.back().second;
}

bool operator==(const Value& a, const Value& b) { return a.v_ == b.v_; }

// ---------------------------------------------------------------- UTF-8

namespace {

void put_utf8(std::string& out, std::uint32_t cp) {
  // (Surrogates are written as their 3-byte WTF-8 form: a lone \uD800 escape survives a round trip.)
  if (cp < 0x80) {
    out += static_cast<char>(cp);
  } else if (cp < 0x800) {
    out += static_cast<char>(0xC0 | (cp >> 6));
    out += static_cast<char>(0x80 | (cp & 0x3F));
  } else if (cp < 0x10000) {
    out += static_cast<char>(0xE0 | (cp >> 12));
    out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
    out += static_cast<char>(0x80 | (cp & 0x3F));
  } else {
    out += static_cast<char>(0xF0 | (cp >> 18));
    out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
    out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
    out += static_cast<char>(0x80 | (cp & 0x3F));
  }
}

/**
 * The next code point of (WTF-8) text at `i`, advancing `i`. Lenient about surrogates (WTF-8), strict otherwise: returns
 * 0xFFFFFFFF for a malformed sequence.
 */
std::uint32_t next_cp(std::string_view s, std::size_t& i) {
  const auto b0 = static_cast<unsigned char>(s[i]);
  if (b0 < 0x80) {
    i += 1;
    return b0;
  }
  int len = 0;
  std::uint32_t cp = 0, min = 0;
  if ((b0 & 0xE0) == 0xC0) len = 2, cp = b0 & 0x1F, min = 0x80;
  else if ((b0 & 0xF0) == 0xE0) len = 3, cp = b0 & 0x0F, min = 0x800;
  else if ((b0 & 0xF8) == 0xF0) len = 4, cp = b0 & 0x07, min = 0x10000;
  else return 0xFFFFFFFF;
  if (i + len > s.size()) return 0xFFFFFFFF;
  for (int k = 1; k < len; ++k) {
    const auto b = static_cast<unsigned char>(s[i + k]);
    if ((b & 0xC0) != 0x80) return 0xFFFFFFFF;
    cp = (cp << 6) | (b & 0x3F);
  }
  if (cp < min || cp > 0x10FFFF) return 0xFFFFFFFF;
  i += len;
  return cp;
}

const char HEX[] = "0123456789abcdef";

}  // namespace

// ---------------------------------------------------------------- parsing

namespace {

class Parser {
 public:
  explicit Parser(std::string_view t) : t_(t) {}

  Value document() {
    ws();
    Value v = value(0);
    ws();
    if (p_ != t_.size()) fail("unexpected text after the value");
    return v;
  }

 private:
  std::string_view t_;
  std::size_t p_ = 0;

  [[noreturn]] void fail(const std::string& why) const { throw Error("JSON: " + why + " at byte " + std::to_string(p_)); }

  void ws() {
    while (p_ < t_.size() && (t_[p_] == ' ' || t_[p_] == '\t' || t_[p_] == '\n' || t_[p_] == '\r')) ++p_;
  }
  bool eat(char c) {
    if (p_ < t_.size() && t_[p_] == c) {
      ++p_;
      return true;
    }
    return false;
  }
  void expect(char c) {
    if (!eat(c)) fail(std::string("expected '") + c + "'");
  }
  void word(std::string_view w) {
    if (t_.substr(p_, w.size()) != w) fail("unexpected text");
    p_ += w.size();
  }

  Value value(int depth) {
    if (depth > 512) fail("nesting is too deep");
    if (p_ >= t_.size()) fail("unexpected end");
    switch (t_[p_]) {
      case '{': return object(depth);
      case '[': return array(depth);
      case '"': return Value(string());
      case 't': word("true"); return Value(true);
      case 'f': word("false"); return Value(false);
      case 'n': word("null"); return Value(nullptr);
      default: return Value(number());
    }
  }

  Value object(int depth) {
    expect('{');
    Value out{Object{}};
    ws();
    if (eat('}')) return out;
    for (;;) {
      ws();
      if (p_ >= t_.size() || t_[p_] != '"') fail("expected a key");
      std::string key = string();
      ws();
      expect(':');
      ws();
      // (A repeated key keeps its last value, as JSON.parse does.)
      out.set(std::move(key), value(depth + 1));
      ws();
      if (eat('}')) return out;
      expect(',');
    }
  }

  Value array(int depth) {
    expect('[');
    Array out;
    ws();
    if (eat(']')) return Value(std::move(out));
    for (;;) {
      ws();
      out.push_back(value(depth + 1));
      ws();
      if (eat(']')) return Value(std::move(out));
      expect(',');
    }
  }

  unsigned hex4() {
    if (p_ + 4 > t_.size()) fail("a short \\u escape");
    unsigned v = 0;
    for (int k = 0; k < 4; ++k) {
      const char c = t_[p_++];
      v <<= 4;
      if (c >= '0' && c <= '9') v |= static_cast<unsigned>(c - '0');
      else if (c >= 'a' && c <= 'f') v |= static_cast<unsigned>(c - 'a' + 10);
      else if (c >= 'A' && c <= 'F') v |= static_cast<unsigned>(c - 'A' + 10);
      else fail("a bad \\u escape");
    }
    return v;
  }

  std::string string() {
    expect('"');
    std::string out;
    for (;;) {
      if (p_ >= t_.size()) fail("an unterminated string");
      const auto c = static_cast<unsigned char>(t_[p_]);
      if (c == '"') {
        ++p_;
        return out;
      }
      if (c < 0x20) fail("a control character in a string");
      if (c == '\\') {
        ++p_;
        if (p_ >= t_.size()) fail("an unterminated escape");
        const char e = t_[p_++];
        switch (e) {
          case '"': out += '"'; break;
          case '\\': out += '\\'; break;
          case '/': out += '/'; break;
          case 'b': out += '\b'; break;
          case 'f': out += '\f'; break;
          case 'n': out += '\n'; break;
          case 'r': out += '\r'; break;
          case 't': out += '\t'; break;
          case 'u': {
            std::uint32_t u = hex4();
            if (u >= 0xD800 && u <= 0xDBFF && p_ + 6 <= t_.size() && t_[p_] == '\\' && t_[p_ + 1] == 'u') {
              const std::size_t save = p_;
              p_ += 2;
              const std::uint32_t lo = hex4();
              if (lo >= 0xDC00 && lo <= 0xDFFF) u = 0x10000 + ((u - 0xD800) << 10) + (lo - 0xDC00);
              else p_ = save;  // (a lone high surrogate, then another escape)
            }
            put_utf8(out, u);
            break;
          }
          default: fail("an unknown escape");
        }
        continue;
      }
      if (c < 0x80) {
        out += static_cast<char>(c);
        ++p_;
        continue;
      }
      const std::size_t start = p_;
      const std::uint32_t cp = next_cp(t_, p_);
      if (cp == 0xFFFFFFFF || (cp >= 0xD800 && cp <= 0xDFFF)) fail("malformed UTF-8 in a string");
      out.append(t_.substr(start, p_ - start));
    }
  }

  double number() {
    const std::size_t start = p_;
    eat('-');
    if (eat('0')) {
    } else if (p_ < t_.size() && t_[p_] >= '1' && t_[p_] <= '9') {
      while (p_ < t_.size() && t_[p_] >= '0' && t_[p_] <= '9') ++p_;
    } else {
      fail("unexpected character");
    }
    if (eat('.')) {
      if (!(p_ < t_.size() && t_[p_] >= '0' && t_[p_] <= '9')) fail("a number with no digits after '.'");
      while (p_ < t_.size() && t_[p_] >= '0' && t_[p_] <= '9') ++p_;
    }
    if (eat('e') || eat('E')) {
      if (!eat('+')) eat('-');
      if (!(p_ < t_.size() && t_[p_] >= '0' && t_[p_] <= '9')) fail("a number with no exponent digits");
      while (p_ < t_.size() && t_[p_] >= '0' && t_[p_] <= '9') ++p_;
    }
    // (strtod rounds correctly; it reads the C locale's decimal point, so swap '.' for whatever the locale uses.)
    std::string text(t_.substr(start, p_ - start));
    if (const char* dp = std::localeconv()->decimal_point; dp && std::strcmp(dp, ".") != 0) {
      if (const auto at = text.find('.'); at != std::string::npos) text.replace(at, 1, dp);
    }
    return std::strtod(text.c_str(), nullptr);
  }
};

}  // namespace

Value parse(std::string_view text) { return Parser(text).document(); }

// ---------------------------------------------------------------- canonical writing

std::string number_text(double x) {
  if (!std::isfinite(x)) throw Error("canonicalJson: a number that isn't finite");
  if (x == 0) return "0";  // (and -0)
  std::string out;
  if (x < 0) {
    out += '-';
    x = -x;
  }
  // The shortest round-trip digits (to_chars picks the nearest when several are as short, as JavaScript does), then
  // Number::toString's layout: s the digits, k their count, n the decimal exponent (value = 0.s * 10^n).
  char buf[40];
  const auto r = std::to_chars(buf, buf + sizeof buf, x, std::chars_format::scientific);
  const std::string_view sci(buf, static_cast<std::size_t>(r.ptr - buf));
  const std::size_t e = sci.find('e');
  std::string digits;
  for (char c : sci.substr(0, e))
    if (c != '.') digits += c;
  int exp10 = 0;
  {
    const std::string_view es = sci.substr(e + 1);
    const bool neg = es[0] == '-';
    for (char c : es.substr(1)) exp10 = exp10 * 10 + (c - '0');
    if (neg) exp10 = -exp10;
  }
  const int k = static_cast<int>(digits.size());
  const int n = exp10 + 1;
  if (k <= n && n <= 21) {
    out += digits;
    out.append(static_cast<std::size_t>(n - k), '0');
  } else if (0 < n && n <= 21) {
    out.append(digits, 0, static_cast<std::size_t>(n));
    out += '.';
    out.append(digits, static_cast<std::size_t>(n));
  } else if (-6 < n && n <= 0) {
    out += "0.";
    out.append(static_cast<std::size_t>(-n), '0');
    out += digits;
  } else {
    out += digits[0];
    if (k > 1) {
      out += '.';
      out.append(digits, 1);
    }
    out += 'e';
    out += n - 1 >= 0 ? '+' : '-';
    out += std::to_string(n - 1 >= 0 ? n - 1 : -(n - 1));
  }
  return out;
}

void write_quoted(std::string& out, std::string_view s) {
  out += '"';
  std::size_t i = 0;
  while (i < s.size()) {
    const auto c = static_cast<unsigned char>(s[i]);
    if (c >= 0x80) {
      const std::size_t start = i;
      const std::uint32_t cp = next_cp(s, i);
      if (cp == 0xFFFFFFFF) throw Error("canonicalJson: a string that isn't UTF-8");
      if (cp >= 0xD800 && cp <= 0xDFFF) {
        // (A lone surrogate, kept as WTF-8: JSON.stringify writes it as an escape.)
        out += "\\u";
        for (int sh = 12; sh >= 0; sh -= 4) out += HEX[(cp >> sh) & 0xF];
      } else {
        out.append(s.substr(start, i - start));
      }
      continue;
    }
    ++i;
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\b': out += "\\b"; break;
      case '\f': out += "\\f"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default:
        if (c < 0x20) {
          out += "\\u00";
          out += HEX[c >> 4];
          out += HEX[c & 0xF];
        } else {
          out += static_cast<char>(c);
        }
    }
  }
  out += '"';
}

std::string quote(std::string_view s) {
  std::string out;
  write_quoted(out, s);
  return out;
}

bool js_less(std::string_view a, std::string_view b) {
  // (UTF-8 bytes order by code point; JavaScript orders by UTF-16 code unit. They differ only when one side is a
  // supplementary character (a surrogate pair, 0xD800..) and the other is in U+E000..U+FFFF.)
  std::size_t i = 0, j = 0;
  while (i < a.size() && j < b.size()) {
    if (a[i] == b[j] && static_cast<unsigned char>(a[i]) < 0x80) {
      ++i, ++j;
      continue;
    }
    // (A malformed byte orders after every code point, by its value.)
    auto take = [](std::string_view s, std::size_t& k) -> std::uint32_t {
      const std::uint32_t cp = next_cp(s, k);
      if (cp != 0xFFFFFFFF) return cp;
      return 0x110000 + static_cast<unsigned char>(s[k++]);
    };
    const std::uint32_t x = take(a, i), y = take(b, j);
    if (x == y) continue;
    auto unit = [](std::uint32_t cp) -> std::uint32_t { return cp >= 0x10000 && cp < 0x110000 ? 0xD800 + ((cp - 0x10000) >> 10) : cp; };
    const std::uint32_t ux = unit(x), uy = unit(y);
    if (ux != uy) return ux < uy;
    // (Same high surrogate: the low surrogates decide.)
    return x < y;
  }
  return a.size() - i == 0 && b.size() - j > 0;
}

void write_canonical(std::string& out, const Value& v) {
  switch (v.type()) {
    case Type::null: out += "null"; return;
    case Type::boolean: out += v.as_bool() ? "true" : "false"; return;
    case Type::number: out += number_text(v.as_number()); return;
    case Type::string: write_quoted(out, v.as_string()); return;
    case Type::array: {
      out += '[';
      bool first = true;
      for (const Value& x : v.as_array()) {
        if (!first) out += ',';
        first = false;
        write_canonical(out, x);
      }
      out += ']';
      return;
    }
    case Type::object: {
      const Object& o = v.as_object();
      std::vector<const std::pair<std::string, Value>*> order;
      order.reserve(o.size());
      for (const auto& m : o) order.push_back(&m);
      std::stable_sort(order.begin(), order.end(), [](auto* x, auto* y) { return js_less(x->first, y->first); });
      out += '{';
      bool first = true;
      for (std::size_t k = 0; k < order.size(); ++k) {
        // (Keys are unique in an object built through set() or parse(); a hand-built duplicate keeps its last value.)
        if (k + 1 < order.size() && order[k + 1]->first == order[k]->first) continue;
        if (!first) out += ',';
        first = false;
        write_quoted(out, order[k]->first);
        out += ':';
        write_canonical(out, order[k]->second);
      }
      out += '}';
      return;
    }
  }
}

std::string canonical(const Value& v) {
  std::string out;
  write_canonical(out, v);
  return out;
}

}  // namespace keel::json
