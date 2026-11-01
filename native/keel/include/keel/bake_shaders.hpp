// Bake's shaders as data: GLSL ES 3.00 text, byte for byte what packages/bake links, by the names the TS gives them. One asked for
// touches only its own text; nothing here compiles anything (native/gpu holds the compiled forms a native renderer draws with).
//
// shader_built_ins lists what a source calls from the built-ins MOLTEN's Pixels forbids at Level 1. These sources predate that rule:
// the list is what must go before they pass `molten check`. They are carried unchanged so that vectors can hold them.
#pragma once

#include <stdexcept>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace keel {

std::vector<std::string_view> bake_shader_names();
/** One shader's whole source. Throws std::out_of_range for a name that isn't here. */
std::string bake_shader(std::string_view name);
/** A mesh shader as the instanced path links it: the same source reading its per-draw values from the instance table. */
std::string instanced_mesh_vertex(std::string_view source);
std::string instanced_mesh_fragment(std::string_view source);

/** Trig, powers, logs, derivatives and noise: Level 1 forbids them. */
std::span<const std::string_view> banned_built_ins();
/** Square roots and what's built on them: not in Level 1's named list, but no GPU promises them exact. */
std::span<const std::string_view> inexact_built_ins();
/** How often `source` calls each of `names`, comments left out; names it never calls aren't listed. */
std::vector<std::pair<std::string_view, int>> shader_built_ins(std::string_view source, std::span<const std::string_view> names);

}  // namespace keel
