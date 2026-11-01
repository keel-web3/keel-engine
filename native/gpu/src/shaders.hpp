// Lookup of the embedded shaders by name (shaders.cpp holds the only copy).
#pragma once

#include <string_view>
#include <vector>

namespace keel::gpu {

struct EmbeddedShaderView {
  const char* name;
  const unsigned char* spv;
  unsigned spv_size;
  const char* msl;
};

const EmbeddedShaderView* find_shader(std::string_view name);
std::vector<std::string_view> embedded_shader_names();

}  // namespace keel::gpu
