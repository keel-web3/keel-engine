// The live GLSL ES 3.00 mesh pass shaders' text (generated/gles_text.inc), by name.
#pragma once

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace keel::gpu::detail {

/** Empty for an unknown name. */
std::string gles_shader_text(std::string_view name);
std::vector<std::string_view> gles_shader_names();

}  // namespace keel::gpu::detail
