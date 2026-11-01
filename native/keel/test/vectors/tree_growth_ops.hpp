// What tree_growth_ops.cpp and tree_render_ops.cpp share.
#pragma once

#include <memory>
#include <span>
#include <string>
#include <vector>

#include "keel/json.hpp"
#include "keel/sha256.hpp"
#include "keel/tree_growth.hpp"
#include "vectors/vectors.hpp"

namespace keel::vectors {

template <class T>
std::string vec_sha(const std::vector<T>& a) {
  return s(sha256_hex(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(a.data()), a.size() * sizeof(T))));
}
GrowInput grow_input(const json::Value& v);
std::shared_ptr<const TreeModel> grown(const std::string& text);
Tokens slot_tokens(const LeafSlots& x);
Tokens frame_tokens(const TreeFrame& f);
int limb_base(const TreeModel& m, int k);

}  // namespace keel::vectors
