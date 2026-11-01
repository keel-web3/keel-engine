// JSON for KEEL native: a small value type, a parser, and the canonical writer that item hashes are made from.
//
// The canonical writer is @keel-engine/replay's canonicalJson (packages/replay/src/run.ts), byte for byte: object keys sorted
// the way JavaScript's Array.prototype.sort orders strings (by UTF-16 code unit), no whitespace, strings escaped exactly as
// JSON.stringify escapes them, and numbers printed exactly as JavaScript's Number.prototype.toString prints them (shortest
// round-trip digits, exponent form from 1e21 up and below 1e-6, "-0" as "0"). An item's hash is sha256 of this text, so a
// single differing character anywhere is a different object.
//
// The parser is enough for the golden vectors and catalogue metadata: RFC 8259 JSON, numbers as doubles. Strings are UTF-8 in
// memory. A lone surrogate written as a \u escape (legal JSON, not legal UTF-8) is kept as its WTF-8 bytes and written back as
// the same escape, as JSON.stringify does. Errors are thrown as keel::json::Error.
#pragma once

#include <cstddef>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace keel::json {

class Error : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

class Value;
using Array = std::vector<Value>;
/** Members in insertion order. Keys are unique (set() replaces); the canonical writer sorts them. */
using Object = std::vector<std::pair<std::string, Value>>;

enum class Type { null, boolean, number, string, array, object };

class Value {
 public:
  Value() = default;  // null
  Value(std::nullptr_t) {}
  Value(bool b) : v_(b) {}
  Value(double d) : v_(d) {}
  Value(int i) : v_(static_cast<double>(i)) {}
  Value(const char* s) : v_(std::string(s)) {}
  Value(std::string s) : v_(std::move(s)) {}
  Value(std::string_view s) : v_(std::string(s)) {}
  Value(Array a) : v_(std::move(a)) {}
  Value(Object o) : v_(std::move(o)) {}

  Type type() const { return static_cast<Type>(v_.index()); }
  bool is_null() const { return type() == Type::null; }
  bool is_bool() const { return type() == Type::boolean; }
  bool is_number() const { return type() == Type::number; }
  bool is_string() const { return type() == Type::string; }
  bool is_array() const { return type() == Type::array; }
  bool is_object() const { return type() == Type::object; }

  // Typed access: throws Error when the value is another type.
  bool as_bool() const;
  double as_number() const;
  const std::string& as_string() const;
  const Array& as_array() const;
  Array& as_array();
  const Object& as_object() const;
  Object& as_object();

  /** An object's member, or nullptr when absent (or when this is not an object). */
  const Value* find(std::string_view key) const;
  /** An object's member; throws Error when absent. */
  const Value& operator[](std::string_view key) const;
  /** An array's item; throws Error when out of range. */
  const Value& operator[](std::size_t index) const;
  /** Set an object member (replacing one with the same key, as a JavaScript assignment does). This must be an object. */
  Value& set(std::string key, Value value);

  /** Deep equality (numbers by ==, objects by member order too). */
  friend bool operator==(const Value& a, const Value& b);

 private:
  std::variant<std::nullptr_t, bool, double, std::string, Array, Object> v_;
};

/** Parse JSON text (one value, surrounding whitespace allowed). */
Value parse(std::string_view text);

/** canonicalJson(value): sorted keys, no whitespace, JavaScript's number text. Throws Error on a non-finite number. */
std::string canonical(const Value& value);
/** Append canonical text to `out`. */
void write_canonical(std::string& out, const Value& value);

/** A finite double as JavaScript's String(x) prints it ("0" for -0, "1e+21", "5e-324", "0.000001", "1e-7"). Throws on NaN/inf. */
std::string number_text(double x);
/** JSON.stringify(s): the quoted, escaped string. */
std::string quote(std::string_view s);
/** Append JSON.stringify(s) to `out`. */
void write_quoted(std::string& out, std::string_view s);

/** True when `a` sorts before `b` as JavaScript strings compare (UTF-16 code units). */
bool js_less(std::string_view a, std::string_view b);

}  // namespace keel::json
