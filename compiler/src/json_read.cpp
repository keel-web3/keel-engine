#include "json_read.hpp"

#include <cstdlib>

#include "json.hpp"

namespace molten {

JsonValue::JsonValue() noexcept = default;
JsonValue::JsonValue(const JsonValue&) = default;
JsonValue::JsonValue(JsonValue&&) noexcept = default;
JsonValue& JsonValue::operator=(const JsonValue&) = default;
JsonValue& JsonValue::operator=(JsonValue&&) noexcept = default;
JsonValue::~JsonValue() = default;

namespace {

class Reader {
 public:
  explicit Reader(const std::string& s) : s_(s) {}
  bool bad = false;

  JsonValue value() {
    space();
    JsonValue j;
    if (i_ >= s_.size()) {
      bad = true;
      return j;
    }
    char c = s_[i_];
    if (c == '{') {
      j.kind = JsonValue::Obj;
      i_ += 1;
      space();
      if (peek('}')) {
        i_ += 1;
        return j;
      }
      while (!bad) {
        space();
        std::string name = string_text();
        space();
        if (!peek(':')) {
          bad = true;
          break;
        }
        i_ += 1;
        j.fields.emplace_back(name, value());
        space();
        if (peek(',')) {
          i_ += 1;
          continue;
        }
        if (!peek('}')) bad = true;
        i_ += 1;
        break;
      }
    } else if (c == '[') {
      j.kind = JsonValue::Arr;
      i_ += 1;
      space();
      if (peek(']')) {
        i_ += 1;
        return j;
      }
      while (!bad) {
        j.items.push_back(value());
        space();
        if (peek(',')) {
          i_ += 1;
          continue;
        }
        if (!peek(']')) bad = true;
        i_ += 1;
        break;
      }
    } else if (c == '"') {
      j.kind = JsonValue::Str;
      j.text = string_text();
    } else if (s_.compare(i_, 4, "true") == 0) {
      j.kind = JsonValue::Bool;
      j.yes = true;
      i_ += 4;
    } else if (s_.compare(i_, 5, "false") == 0) {
      j.kind = JsonValue::Bool;
      i_ += 5;
    } else if (s_.compare(i_, 4, "null") == 0) {
      i_ += 4;
    } else {
      size_t from = i_;
      while (i_ < s_.size() && std::string("+-0123456789.eE").find(s_[i_]) != std::string::npos) i_ += 1;
      if (from == i_) bad = true;
      j.kind = JsonValue::Num;
      j.text = s_.substr(from, i_ - from);
    }
    return j;
  }

 private:
  bool peek(char c) const { return i_ < s_.size() && s_[i_] == c; }
  void space() {
    while (i_ < s_.size() && std::string(" \n\r\t").find(s_[i_]) != std::string::npos) i_ += 1;
  }
  std::string string_text() {
    std::string out;
    if (!peek('"')) {
      bad = true;
      return out;
    }
    i_ += 1;
    while (i_ < s_.size() && s_[i_] != '"') {
      if (s_[i_] == '\\' && i_ + 1 < s_.size()) {
        i_ += 1;
        char c = s_[i_];
        out += c == 'n' ? '\n' : c == 't' ? '\t' : c == 'r' ? '\r' : c;
      } else {
        out += s_[i_];
      }
      i_ += 1;
    }
    i_ += 1;
    return out;
  }
  const std::string& s_;
  size_t i_ = 0;
};

}  // namespace

const JsonValue* JsonValue::find(const std::string& name) const {
  for (const auto& f : fields) {
    if (f.first == name) return &f.second;
  }
  return nullptr;
}

JsonValue& JsonValue::set(const std::string& name) {
  kind = Obj;
  if (fields.capacity() == 0) fields.reserve(32);  // A reference from set stays good while a report fills in.
  for (auto& f : fields) {
    if (f.first == name) return f.second;
  }
  fields.emplace_back(name, JsonValue{});
  return fields.back().second;
}

double JsonValue::number() const { return std::strtod(text.c_str(), nullptr); }
long long JsonValue::whole() const { return std::strtoll(text.c_str(), nullptr, 10); }

std::string JsonValue::str(const std::string& name) const {
  const JsonValue* v = find(name);
  return v != nullptr ? v->text : "";
}

long long JsonValue::num(const std::string& name, long long otherwise) const {
  const JsonValue* v = find(name);
  return v != nullptr && v->kind == Num ? v->whole() : otherwise;
}

bool parse_json(const std::string& text, JsonValue& out) {
  Reader r(text);
  out = r.value();
  return !r.bad;
}

std::string write_json(const JsonValue& v, bool pretty, int depth) {
  std::string pad = pretty ? "\n" + std::string(size_t(depth + 1) * 2, ' ') : "";
  std::string end = pretty ? "\n" + std::string(size_t(depth) * 2, ' ') : "";
  switch (v.kind) {
    case JsonValue::Null: return "null";
    case JsonValue::Bool: return v.yes ? "true" : "false";
    case JsonValue::Num: return v.text;
    case JsonValue::Str: return json_string(v.text);
    case JsonValue::Arr: {
      if (v.items.empty()) return "[]";
      std::string out = "[";
      for (size_t i = 0; i < v.items.size(); i += 1) out += (i > 0 ? "," : "") + pad + write_json(v.items[i], pretty, depth + 1);
      return out + end + "]";
    }
    case JsonValue::Obj: {
      if (v.fields.empty()) return "{}";
      std::string out = "{";
      for (size_t i = 0; i < v.fields.size(); i += 1) out += (i > 0 ? "," : "") + pad + json_string(v.fields[i].first) + (pretty ? ": " : ":") + write_json(v.fields[i].second, pretty, depth + 1);
      return out + end + "}";
    }
  }
  return "null";
}

JsonValue json_text(const std::string& s) {
  JsonValue v;
  v.kind = JsonValue::Str;
  v.text = s;
  return v;
}

JsonValue json_number(long long n) {
  JsonValue v;
  v.kind = JsonValue::Num;
  v.text = std::to_string(n);
  return v;
}

}  // namespace molten
