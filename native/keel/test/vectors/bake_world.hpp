// A BakeWorld from the JSON a vector carries, and its numbers: what bake's vector ops share.
#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "keel/json.hpp"
#include "keel/mesh.hpp"
#include "keel/sha256.hpp"

namespace keel::vectors {

inline std::array<double, 3> world_vec(const json::Value& a) { return {a[0].as_number(), a[1].as_number(), a[2].as_number()}; }
inline double world_num(const json::Value& v, std::string_view k, double fallback = 0) {
  const json::Value* x = v.find(k);
  return x ? x->as_number() : fallback;
}
inline BakeBox box_of_json(const json::Value& b) {
  BakeBox x;
  x.c = world_vec(b["c"]);
  x.h = world_vec(b["h"]);
  x.yaw = world_num(b, "yaw");
  x.mat = static_cast<int>(world_num(b, "mat"));
  x.lo = world_num(b, "lo");
  x.skin = world_num(b, "skin");
  if (const json::Value* t = b.find("top")) x.top = std::array<double, 2>{(*t)[0].as_number(), (*t)[1].as_number()};
  if (const json::Value* k = b.find("kind")) x.wedge = k->as_string() == "wedge";
  if (const json::Value* g = b.find("grid")) x.grid = std::array<double, 4>{(*g)[0].as_number(), (*g)[1].as_number(), g->as_array().size() > 2 ? (*g)[2].as_number() : 0, g->as_array().size() > 3 ? (*g)[3].as_number() : 0};
  return x;
}
inline BakeWorld world_of_value(const json::Value& w) {
  BakeWorld out;
  if (const json::Value* a = w.find("boxes")) for (const json::Value& b : a->as_array()) out.boxes.push_back(box_of_json(b));
  if (const json::Value* a = w.find("wedges")) for (const json::Value& b : a->as_array()) out.wedges.push_back(box_of_json(b));
  if (const json::Value* a = w.find("capsules")) for (const json::Value& c : a->as_array()) {
    BakeCapsule x;
    x.a = world_vec(c["a"]);
    x.b = world_vec(c["b"]);
    x.r = c["r"].as_number();
    x.mat = static_cast<int>(world_num(c, "mat"));
    out.capsules.push_back(x);
  }
  return out;
}
inline BakeWorld world_of_text(const std::string& text) {
  const json::Value v = json::parse(text);
  return world_of_value(v);
}

}  // namespace keel::vectors
