// The one copy of every embedded shader (SPIR-V and MSL from native/tools/shaders.mjs); the renderer and the mesh pass
// find theirs by name here.
#include "shaders.hpp"

#include <cstring>

namespace keel::gpu {
namespace {
#include "generated/shaders.inc"
}  // namespace

const EmbeddedShaderView* find_shader(std::string_view name) {
  static EmbeddedShaderView views[sizeof(kEmbeddedShaders) / sizeof(kEmbeddedShaders[0])];
  static bool ready = false;
  if (!ready) {
    for (std::size_t i = 0; i < sizeof(kEmbeddedShaders) / sizeof(kEmbeddedShaders[0]); i++)
      views[i] = {kEmbeddedShaders[i].name, kEmbeddedShaders[i].spv, kEmbeddedShaders[i].spv_size, kEmbeddedShaders[i].msl};
    ready = true;
  }
  for (const auto& v : views)
    if (name == v.name) return &v;
  return nullptr;
}

std::vector<std::string_view> embedded_shader_names() {
  std::vector<std::string_view> out;
  for (const auto& s : kEmbeddedShaders) out.push_back(s.name);
  return out;
}

}  // namespace keel::gpu
