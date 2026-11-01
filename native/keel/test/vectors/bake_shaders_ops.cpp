// The ops behind bake's shaders: vectors/tools/bake-shaders-ops.ts, op for op.
#include <string>
#include <string_view>

#include "keel/bake_indexed.hpp"
#include "keel/bake_shaders.hpp"
#include "keel/sha256.hpp"
#include "vectors/vectors.hpp"

namespace keel::vectors {
namespace {

std::string hex(std::string_view t) { return sha256_hex(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(t.data()), t.size())); }
std::string list(std::string_view source, std::span<const std::string_view> names) {
  std::string out;
  for (const auto& [name, n] : shader_built_ins(source, names)) out += (out.empty() ? "" : ",") + std::string(name) + ":" + std::to_string(n);
  return out;
}

}  // namespace

void add_bake_shaders_ops(Table& t) {
  t["shaders.names"] = [](const Tokens&) -> Tokens {
    std::string out;
    for (const std::string_view n : bake_shader_names()) out += (out.empty() ? "" : ",") + std::string(n);
    return {s(out)};
  };
  // One shader alone: the same text whichever else is asked for, and the depth chunk the indexed code already holds.
  t["shaders.one"] = [](const Tokens& in) -> Tokens {
    const std::string name = s_of(in[0]), source = bake_shader(name);
    if (name == "SPRITE_DEPTH_GLSL" && source != sprite_depth_glsl()) return {s("two copies differ"), s(""), s("")};
    return {s(hex(source)), s(list(source, banned_built_ins())), s(list(source, inexact_built_ins()))};
  };
  t["shaders.instanced"] = [](const Tokens&) -> Tokens {
    return {s(hex(instanced_mesh_vertex(bake_shader("MESH_VS")))), s(hex(instanced_mesh_fragment(bake_shader("MESH_GFS")))), s(hex(instanced_mesh_vertex(bake_shader("CAPSULE_VS")))), s(hex(instanced_mesh_fragment(bake_shader("CAPSULE_GFS"))))};
  };
}

}  // namespace keel::vectors
