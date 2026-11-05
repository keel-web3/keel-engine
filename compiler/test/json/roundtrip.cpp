#include "../../src/json_read.hpp"

#include <cassert>
#include <string>
#include <type_traits>
#include <utility>

using namespace molten;

static_assert(std::is_nothrow_default_constructible_v<JsonValue>);
static_assert(std::is_nothrow_move_constructible_v<JsonValue>);
static_assert(std::is_nothrow_move_assignable_v<JsonValue>);

int main() {
  const std::string input = R"({"z":[1,{"x":true},null],"a":{"s":"hi"},"z":2})";
  JsonValue value;
  assert(parse_json(input, value));
  assert(write_json(value) == input);
  assert(value.fields.size() == 3 && value.fields[0].first == "z" && value.fields[2].first == "z");
  assert(value.find("z") == &value.fields[0].second);
  assert(value.find("z")->items[1].find("x")->yes);
  JsonValue copy(value);
  copy.set("z").items[0] = json_number(9);
  assert(write_json(value) == input);
  assert(write_json(copy) == R"({"z":[9,{"x":true},null],"a":{"s":"hi"},"z":2})");
  JsonValue assigned;
  assigned = value;
  JsonValue moved(std::move(assigned));
  JsonValue move_assigned;
  move_assigned = std::move(moved);
  assert(write_json(move_assigned) == input);
  const std::string pretty = "{\n  \"z\": [\n    1,\n    {\n      \"x\": true\n    },\n    null\n  ],\n  \"a\": {\n    \"s\": \"hi\"\n  },\n  \"z\": 2\n}";
  assert(write_json(value, true) == pretty);
  JsonValue reparsed;
  assert(parse_json(pretty, reparsed) && write_json(reparsed) == input);
}
