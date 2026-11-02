// JSON value, parser and writer. Objects keep sorted keys, so sorted output is the only output. [private]
// Numbers normalise on the way in: an integral value within 2^53 is an Int, so 1, 1.0 and 1e0 are the same value.
#pragma once
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

class Json {
public:
  using Array = std::vector<Json>;
  using Object = std::map<std::string, Json>;

  Json() = default;
  Json(std::nullptr_t) {}
  Json(bool b) : v(b) {}
  Json(int n) : v(int64_t(n)) {}
  Json(int64_t n) : v(n) {}
  Json(double d);
  Json(const char* s) : v(std::string(s)) {}
  Json(std::string s) : v(std::move(s)) {}
  Json(Array a) : v(std::move(a)) {}
  Json(Object o) : v(std::move(o)) {}

  bool isNull() const { return std::holds_alternative<std::monostate>(v); }
  bool isBool() const { return std::holds_alternative<bool>(v); }
  bool isInt() const { return std::holds_alternative<int64_t>(v); }
  bool isNumber() const { return isInt() || std::holds_alternative<double>(v); }
  bool isString() const { return std::holds_alternative<std::string>(v); }
  bool isArray() const { return std::holds_alternative<Array>(v); }
  bool isObject() const { return std::holds_alternative<Object>(v); }

  bool asBool() const { return std::get<bool>(v); }
  int64_t asInt() const { return std::get<int64_t>(v); }
  double asDouble() const { return isInt() ? double(asInt()) : std::get<double>(v); }
  const std::string& asString() const { return std::get<std::string>(v); }
  const Array& asArray() const { return std::get<Array>(v); }
  Array& asArray() { return std::get<Array>(v); }
  const Object& asObject() const { return std::get<Object>(v); }
  Object& asObject() { return std::get<Object>(v); }

  /** Member of an object, or null when absent or not an object. */
  const Json* find(const std::string& key) const;
  /** Object member for building; turns a null into an object first. */
  Json& operator[](const std::string& key);
  bool operator==(const Json& o) const { return v == o.v; }

  std::string dump() const;   // canonical: no whitespace, sorted keys
  std::string pretty() const; // two spaces, sorted keys, no trailing newline

  /** Strict RFC 8259 with valid UTF-8. Duplicate keys and non-finite numbers are errors. */
  static bool parse(std::string_view text, Json& out, std::string* err = nullptr, int maxDepth = 1024);

private:
  void write(std::string& out, int indent, int depth) const;
  std::variant<std::monostate, bool, int64_t, double, std::string, Array, Object> v;
};
