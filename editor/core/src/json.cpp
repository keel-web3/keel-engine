// JSON parser and writer, no dependencies. [private]
#include "json.hpp"
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <cstring>

Json::Json(double d) {
  if (std::floor(d) == d && std::fabs(d) <= 9007199254740992.0) v = int64_t(d);
  else v = d;
}

const Json* Json::find(const std::string& key) const {
  if (!isObject()) return nullptr;
  auto& o = asObject();
  auto it = o.find(key);
  return it == o.end() ? nullptr : &it->second;
}

Json& Json::operator[](const std::string& key) {
  if (isNull()) v = Object{};
  return asObject()[key];
}

static void writeString(std::string& out, const std::string& s) {
  static const char hex[] = "0123456789abcdef";
  out += '"';
  for (unsigned char c : s) {
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default:
        if (c < 0x20) { out += "\\u00"; out += hex[c >> 4]; out += hex[c & 15]; }
        else out += char(c);
    }
  }
  out += '"';
}

void Json::write(std::string& out, int indent, int depth) const {
  auto nl = [&](int d) { if (indent) { out += '\n'; out.append(size_t(indent * d), ' '); } };
  if (isNull()) out += "null";
  else if (isBool()) out += asBool() ? "true" : "false";
  else if (isInt()) out += std::to_string(asInt());
  else if (isNumber()) {
    char buf[40];
    auto r = std::to_chars(buf, buf + sizeof buf, std::get<double>(v)); // shortest form that round-trips
    out.append(buf, r.ptr);
  }
  else if (isString()) writeString(out, asString());
  else if (isArray()) {
    auto& a = asArray();
    if (a.empty()) { out += "[]"; return; }
    out += '[';
    bool first = true;
    for (auto& e : a) {
      if (!first) out += ',';
      first = false;
      nl(depth + 1);
      e.write(out, indent, depth + 1);
    }
    nl(depth);
    out += ']';
  } else {
    auto& o = asObject();
    if (o.empty()) { out += "{}"; return; }
    out += '{';
    bool first = true;
    for (auto& [k, e] : o) {
      if (!first) out += ',';
      first = false;
      nl(depth + 1);
      writeString(out, k);
      out += ':';
      if (indent) out += ' ';
      e.write(out, indent, depth + 1);
    }
    nl(depth);
    out += '}';
  }
}

std::string Json::dump() const { std::string s; write(s, 0, 0); return s; }
std::string Json::pretty() const { std::string s; write(s, 2, 0); return s; }

namespace {
struct Parser {
  std::string_view t;
  size_t i = 0;
  int maxDepth;
  std::string err;

  bool fail(const char* m) {
    if (err.empty()) err = std::string(m) + " at byte " + std::to_string(i);
    return false;
  }
  void ws() { while (i < t.size() && (t[i] == ' ' || t[i] == '\n' || t[i] == '\r' || t[i] == '\t')) i++; }

  bool literal(const char* w) {
    size_t n = strlen(w);
    if (t.compare(i, n, w) != 0) return fail("bad literal");
    i += n;
    return true;
  }

  static void utf8(std::string& s, uint32_t c) {
    if (c < 0x80) s += char(c);
    else if (c < 0x800) { s += char(0xC0 | c >> 6); s += char(0x80 | (c & 63)); }
    else if (c < 0x10000) { s += char(0xE0 | c >> 12); s += char(0x80 | (c >> 6 & 63)); s += char(0x80 | (c & 63)); }
    else { s += char(0xF0 | c >> 18); s += char(0x80 | (c >> 12 & 63)); s += char(0x80 | (c >> 6 & 63)); s += char(0x80 | (c & 63)); }
  }

  bool hex4(uint32_t& out) {
    if (i + 4 > t.size()) return fail("short escape");
    out = 0;
    for (int k = 0; k < 4; k++) {
      char c = t[i++];
      out <<= 4;
      if (c >= '0' && c <= '9') out |= uint32_t(c - '0');
      else if (c >= 'a' && c <= 'f') out |= uint32_t(c - 'a' + 10);
      else if (c >= 'A' && c <= 'F') out |= uint32_t(c - 'A' + 10);
      else return fail("bad escape");
    }
    return true;
  }

  // One raw multi-byte UTF-8 sequence, rejecting overlong forms, surrogates and anything past U+10FFFF.
  bool rawUtf8(std::string& s) {
    unsigned char c = (unsigned char)t[i];
    int n = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC2 ? 1 : -1;
    if (n < 0 || c > 0xF4 || i + size_t(n) >= t.size()) return fail("bad UTF-8");
    uint32_t cp = c & (0x3F >> n);
    for (int k = 1; k <= n; k++) {
      unsigned char d = (unsigned char)t[i + size_t(k)];
      if ((d & 0xC0) != 0x80) return fail("bad UTF-8");
      cp = cp << 6 | (d & 63);
    }
    if ((n == 2 && cp < 0x800) || (n == 3 && cp < 0x10000) || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
      return fail("bad UTF-8");
    s.append(t.substr(i, size_t(n) + 1));
    i += size_t(n) + 1;
    return true;
  }

  bool string(std::string& s) {
    i++; // opening quote
    for (;;) {
      size_t run = i;
      while (run < t.size() && t[run] != '"' && t[run] != '\\' && (unsigned char)t[run] >= 0x20 && (unsigned char)t[run] < 0x80) run++;
      s.append(t.substr(i, run - i));
      i = run;
      if (i >= t.size()) return fail("unterminated string");
      unsigned char c = (unsigned char)t[i];
      if (c == '"') { i++; return true; }
      if (c < 0x20) return fail("control character in string");
      if (c >= 0x80) { if (!rawUtf8(s)) return false; continue; }
      i++; // backslash
      if (i >= t.size()) return fail("unterminated string");
      char e = t[i++];
      switch (e) {
        case '"': s += '"'; break;
        case '\\': s += '\\'; break;
        case '/': s += '/'; break;
        case 'b': s += '\b'; break;
        case 'f': s += '\f'; break;
        case 'n': s += '\n'; break;
        case 'r': s += '\r'; break;
        case 't': s += '\t'; break;
        case 'u': {
          uint32_t cp;
          if (!hex4(cp)) return false;
          if (cp >= 0xDC00 && cp <= 0xDFFF) return fail("lone surrogate");
          if (cp >= 0xD800 && cp <= 0xDBFF) {
            uint32_t lo;
            if (t.compare(i, 2, "\\u") != 0) return fail("lone surrogate");
            i += 2;
            if (!hex4(lo)) return false;
            if (lo < 0xDC00 || lo > 0xDFFF) return fail("lone surrogate");
            cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
          }
          utf8(s, cp);
          break;
        }
        default: return fail("bad escape");
      }
    }
  }

  bool number(Json& out) {
    size_t b = i;
    bool integer = true;
    if (t[i] == '-') i++;
    if (i >= t.size() || t[i] < '0' || t[i] > '9') return fail("bad number");
    if (t[i] == '0') i++;
    else while (i < t.size() && t[i] >= '0' && t[i] <= '9') i++;
    if (i < t.size() && t[i] == '.') {
      integer = false;
      i++;
      if (i >= t.size() || t[i] < '0' || t[i] > '9') return fail("bad number");
      while (i < t.size() && t[i] >= '0' && t[i] <= '9') i++;
    }
    if (i < t.size() && (t[i] == 'e' || t[i] == 'E')) {
      integer = false;
      i++;
      if (i < t.size() && (t[i] == '+' || t[i] == '-')) i++;
      if (i >= t.size() || t[i] < '0' || t[i] > '9') return fail("bad number");
      while (i < t.size() && t[i] >= '0' && t[i] <= '9') i++;
    }
    if (integer) {
      int64_t n;
      auto r = std::from_chars(t.data() + b, t.data() + i, n);
      if (r.ec == std::errc()) { out = Json(n); return true; }
    }
    std::string text(t.substr(b, i - b));
    double d = std::strtod(text.c_str(), nullptr); // Core never calls setlocale, so this stays in the C locale
    if (!std::isfinite(d)) return fail("number out of range");
    out = Json(d);
    return true;
  }

  bool value(Json& out, int depth) {
    if (depth > maxDepth) return fail("nested too deep");
    ws();
    if (i >= t.size()) return fail("unexpected end");
    char c = t[i];
    if (c == '{') {
      i++;
      Json::Object o;
      ws();
      if (i < t.size() && t[i] == '}') { i++; out = Json(std::move(o)); return true; }
      for (;;) {
        ws();
        if (i >= t.size() || t[i] != '"') return fail("expected key");
        std::string k;
        if (!string(k)) return false;
        ws();
        if (i >= t.size() || t[i] != ':') return fail("expected colon");
        i++;
        Json e;
        if (!value(e, depth + 1)) return false;
        if (!o.emplace(std::move(k), std::move(e)).second) return fail("duplicate key");
        ws();
        if (i >= t.size()) return fail("unexpected end");
        if (t[i] == ',') { i++; continue; }
        if (t[i] == '}') { i++; break; }
        return fail("expected comma");
      }
      out = Json(std::move(o));
      return true;
    }
    if (c == '[') {
      i++;
      Json::Array a;
      ws();
      if (i < t.size() && t[i] == ']') { i++; out = Json(std::move(a)); return true; }
      for (;;) {
        Json e;
        if (!value(e, depth + 1)) return false;
        a.push_back(std::move(e));
        ws();
        if (i >= t.size()) return fail("unexpected end");
        if (t[i] == ',') { i++; continue; }
        if (t[i] == ']') { i++; break; }
        return fail("expected comma");
      }
      out = Json(std::move(a));
      return true;
    }
    if (c == '"') {
      std::string s;
      if (!string(s)) return false;
      out = Json(std::move(s));
      return true;
    }
    if (c == 't') { if (!literal("true")) return false; out = Json(true); return true; }
    if (c == 'f') { if (!literal("false")) return false; out = Json(false); return true; }
    if (c == 'n') { if (!literal("null")) return false; out = Json(); return true; }
    return number(out);
  }
};
} // namespace

bool Json::parse(std::string_view text, Json& out, std::string* err, int maxDepth) {
  Parser p{text, 0, maxDepth, {}};
  Json v;
  bool ok = p.value(v, 0);
  if (ok) {
    p.ws();
    if (p.i != text.size()) ok = p.fail("trailing data");
  }
  if (!ok) { if (err) *err = p.err; return false; }
  out = std::move(v);
  return true;
}
