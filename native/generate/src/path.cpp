#include "keel/generate/path.hpp"

#include <algorithm>
#include <charconv>

#include "keel/generate/error.hpp"
#include "keel/json.hpp"
#include "keel/sha256.hpp"

namespace keel::generate {
namespace {

bool name_char(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-'; }
std::string_view trim(std::string_view s) {
  while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
  while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.remove_suffix(1);
  return s;
}

class Reader {
 public:
  explicit Reader(std::string_view text) : text_(text) {}
  bool done() const { return at_ >= text_.size(); }
  char peek() const { return done() ? '\0' : text_[at_]; }
  void take() { at_ += 1; }
  std::string name() {
    const std::size_t from = at_;
    while (!done() && name_char(text_[at_])) at_ += 1;
    if (at_ == from) bad();
    return std::string(text_.substr(from, at_ - from));
  }
  std::string_view until(std::string_view stops) {
    const std::size_t from = at_;
    while (!done() && stops.find(text_[at_]) == std::string_view::npos) at_ += 1;
    return text_.substr(from, at_ - from);
  }
  [[noreturn]] void bad() const { fail("GEN201", std::string(text_)); }

 private:
  std::string_view text_;
  std::size_t at_ = 0;
};

void segment_into(Reader& r, Path& p) {
  Segment s;
  s.name = r.name();
  if (r.peek() == '[') {
    r.take();
    s.index = std::string(trim(r.until("]")));
    if (r.peek() != ']' || s.index.empty()) r.bad();
    r.take();
  }
  p.segments.push_back(std::move(s));
}

}  // namespace

Path parse_path(std::string_view text) {
  Reader r(trim(text));
  Path p;
  p.thing = r.name();
  std::vector<std::string> head;
  while (r.peek() == '.') {
    r.take();
    head.push_back(r.name());
    if (r.peek() == '[' || r.peek() == '(') break;
  }
  if (r.peek() == '(') {
    // Everything so far named the thing: flora.plant(type: boxwood).
    for (const std::string& word : head) p.thing += "." + word;
    head.clear();
    r.take();
    while (r.peek() != ')') {
      if (r.peek() == ' ') { r.take(); continue; }
      const std::string name = r.name();
      if (r.peek() != ':') r.bad();
      r.take();
      const std::string value(trim(r.until(",)")));
      if (value.empty() || !p.args.emplace(name, value).second) r.bad();
      if (r.peek() == ',') r.take();
      else if (r.peek() != ')') r.bad();
    }
    r.take();
  }
  for (std::size_t i = 0; i < head.size(); i += 1) {
    Segment s;
    s.name = head[i];
    if (i + 1 == head.size() && r.peek() == '[') {
      r.take();
      s.index = std::string(trim(r.until("]")));
      if (r.peek() != ']' || s.index.empty()) r.bad();
      r.take();
    }
    p.segments.push_back(std::move(s));
  }
  while (!r.done()) {
    if (r.peek() != '.') r.bad();
    r.take();
    segment_into(r, p);
  }
  return p;
}

std::string segments_text(const Path& path) {
  std::string out;
  for (const Segment& s : path.segments) {
    if (!out.empty()) out += '.';
    out += s.name;
    if (!s.index.empty()) out += "[" + s.index + "]";
  }
  return out;
}

std::string path_text(const Path& path) {
  std::string out = path.thing;
  if (!path.args.empty()) {
    out += '(';
    bool first = true;
    for (const auto& [name, value] : path.args) {
      if (!first) out += ',';
      first = false;
      out += name + ":" + value;
    }
    out += ')';
  }
  const std::string rest = segments_text(path);
  if (!rest.empty()) out += "." + rest;
  return out;
}

bool parse_range(std::string_view value, long long& lo, long long& hi) {
  const std::size_t dots = value.find("..");
  if (dots == std::string_view::npos) return false;
  const std::string_view a = value.substr(0, dots), b = value.substr(dots + 2);
  const auto ra = std::from_chars(a.data(), a.data() + a.size(), lo);
  const auto rb = std::from_chars(b.data(), b.data() + b.size(), hi);
  return ra.ec == std::errc() && rb.ec == std::errc() && ra.ptr == a.data() + a.size() && rb.ptr == b.data() + b.size() && lo <= hi;
}

bool arg_matches(std::string_view wanted, std::string_view value) {
  if (wanted == "each" || wanted == value) return true;
  long long lo = 0, hi = 0, v = 0;
  if (!parse_range(wanted, lo, hi)) return false;
  const auto r = std::from_chars(value.data(), value.data() + value.size(), v);
  return r.ec == std::errc() && r.ptr == value.data() + value.size() && v >= lo && v <= hi;
}

bool selects(const Path& selector, const Path& path) {
  if (selector.thing != path.thing) return false;
  for (const auto& [name, wanted] : selector.args) {
    const auto it = path.args.find(name);
    if (it == path.args.end() || !arg_matches(wanted, it->second)) return false;
  }
  if (selector.segments.size() > path.segments.size()) return false;
  return std::equal(selector.segments.begin(), selector.segments.end(), path.segments.begin());
}

long long specificity(const Path& selector) {
  long long pinned = 0, ranged = 0;
  for (const auto& [name, wanted] : selector.args) {
    long long lo = 0, hi = 0;
    if (wanted == "each") continue;
    if (parse_range(wanted, lo, hi)) ranged += 1;
    else pinned += 1;
  }
  return static_cast<long long>(selector.segments.size()) * 10000 + pinned * 100 + ranged;
}

std::string cache_key(const Path& path, const std::map<std::string, std::string>& args, std::string_view engine_digest) {
  json::Object list;
  for (const auto& [name, value] : args) list.emplace_back(name, value);
  Path bare = path;
  bare.args.clear();
  return sha256_hex(json::canonical(json::Object{{"args", json::Value(std::move(list))}, {"engine", std::string(engine_digest)}, {"path", path_text(bare)}}));
}

}  // namespace keel::generate
