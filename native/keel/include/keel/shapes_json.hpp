// A shape node from the JSON an editor or an agent writes: packages/shapes' ShapeNode and OpNode, read as the TypeScript
// reads a parsed object. A member that isn't a number counts as left out; a node that isn't a node throws keel::json::Error.
// Header only, so keel_shapes itself needs no JSON: whoever reads JSON links keel_codec already.
#pragma once

#include <array>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

#include "keel/json.hpp"
#include "keel/shapes.hpp"

namespace keel::shapes {

namespace json_detail {

inline std::optional<double> number(const json::Value& v, std::string_view key) {
  const json::Value* m = v.find(key);
  if (!m || !m->is_number()) return std::nullopt;
  return m->as_number();
}
template <std::size_t N>
std::optional<std::array<double, N>> numbers(const json::Value& v, std::string_view key) {
  const json::Value* m = v.find(key);
  if (!m || !m->is_array()) return std::nullopt;
  std::array<double, N> out{};
  for (std::size_t i = 0; i < N; i += 1) out[i] = (*m)[i].as_number();
  return out;
}

}  // namespace json_detail

/** A shape's untrusted parameters: the members that are numbers. */
inline Input input_of(const json::Value& v) {
  Input out;
  if (!v.is_object()) return out;
  for (const auto& [key, value] : v.as_object()) if (value.is_number()) out.emplace_back(key, value.as_number());
  return out;
}

inline Op op_of(const std::string& name) {
  if (name == "union") return Op::union_;
  if (name == "smooth") return Op::smooth;
  if (name == "cut") return Op::cut;
  if (name == "intersect") return Op::intersect;
  throw json::Error("no op \"" + name + "\"; the ops are union, smooth, cut, intersect");
}

inline Node node_of(const json::Value& v) {
  using json_detail::number;
  using json_detail::numbers;
  Node n;
  if (const json::Value* sh = v.find("shape")) {
    n.shape = sh->as_string();
    if (const json::Value* p = v.find("params")) n.params = input_of(*p);
    if (const json::Value* f = v.find("facets"); f && f->is_object()) {
      Facets facets;
      facets.sides = (*f)["sides"].as_number();
      if (const json::Value* flat = f->find("flat"); flat && flat->is_bool()) facets.flat = flat->as_bool();
      if (const json::Value* moves = f->find("moves")) {
        for (const json::Value& m : moves->as_array()) {
          const auto by = numbers<3>(m, "by");
          if (!by) throw json::Error("a move needs by: [x, y, z]");
          facets.moves.push_back({m["point"].as_number(), *by});
        }
      }
      n.facets = facets;
    }
  } else {
    n.op = op_of(v["op"].as_string());
    n.k = number(v, "k");
    for (const json::Value& part : v["parts"].as_array()) n.parts.push_back(node_of(part));
  }
  n.at = numbers<3>(v, "at");
  n.yaw = number(v, "yaw");
  n.turn = numbers<4>(v, "turn");
  n.scale = number(v, "scale");
  return n;
}

}  // namespace keel::shapes
