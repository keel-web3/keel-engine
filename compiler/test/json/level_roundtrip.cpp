#include "../../src/level.hpp"

#include <cassert>
#include <string>
#include <type_traits>
#include <utility>

using namespace molten;

static_assert(std::is_nothrow_default_constructible_v<LJ>);
static_assert(std::is_nothrow_move_constructible_v<LJ>);
static_assert(std::is_nothrow_move_assignable_v<LJ>);

int main() {
  const std::string input = "{\n  \"z\": [1, {\"x\": true}, null],\n  \"a\": {\"s\": \"hi\"}\n}";
  const std::string output = R"({"z": [1, {"x": true}, null], "a": {"s": "hi"}})";
  std::string why;
  LJ value;
  assert(parse_lj(input, value, why));
  assert(write_lj(value) == output);
  assert(value.fields.size() == 2 && value.fields[0].first == "z" && value.fields[1].first == "a");
  assert(value.find("z") == &value.fields[0].second);
  assert(value.find("z")->line == 2 && value.find("z")->items[1].find("x")->yes);
  assert(value.find("a")->line == 3);
  LJ copy(value);
  copy.fields[0].second.items[0].text = "9";
  assert(write_lj(value) == output);
  assert(write_lj(copy) == R"({"z": [9, {"x": true}, null], "a": {"s": "hi"}})");
  LJ assigned;
  assigned = value;
  LJ moved(std::move(assigned));
  LJ move_assigned;
  move_assigned = std::move(moved);
  assert(write_lj(move_assigned) == output && move_assigned.find("a")->line == 3);
  LJ reparsed;
  assert(parse_lj(output, reparsed, why) && write_lj(reparsed) == output);
  LJ duplicate;
  assert(!parse_lj(R"({"x": 1, "x": 2})", duplicate, why));
  assert(why == "\"x\" is given twice (line 1)");
}
