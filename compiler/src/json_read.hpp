// JSON in, for the tools that read replay files and what a run prints. Output is written with json.hpp.
#pragma once
#include <string>
#include <utility>
#include <vector>

namespace molten {

struct JsonValue {
  // Define these after JsonValue is complete, for the recursive object fields.
  JsonValue() noexcept;
  JsonValue(const JsonValue&);
  JsonValue(JsonValue&&) noexcept;
  JsonValue& operator=(const JsonValue&);
  JsonValue& operator=(JsonValue&&) noexcept;
  ~JsonValue();

  enum Kind { Null, Bool, Num, Str, Arr, Obj } kind = Null;
  bool yes = false;
  std::string text;  // A string, or a number as spelled.
  std::vector<JsonValue> items;
  std::vector<std::pair<std::string, JsonValue>> fields;

  const JsonValue* find(const std::string& name) const;
  JsonValue& set(const std::string& name);  // Finds or adds.
  double number() const;
  long long whole() const;
  std::string str(const std::string& name) const;  // A field's text, or nothing.
  long long num(const std::string& name, long long otherwise = 0) const;
};

bool parse_json(const std::string& text, JsonValue& out);
std::string write_json(const JsonValue& v, bool pretty = false, int depth = 0);
JsonValue json_text(const std::string& s);
JsonValue json_number(long long n);

}  // namespace molten
