// A material's onCompile as plain data: keel/lit_patch.hpp.
#include "keel/lit_patch.hpp"

#include <stdexcept>

namespace keel::lit {

std::string replace_first(std::string text, std::string_view find, std::string_view with) {
  const std::size_t at = text.find(find);
  if (at != std::string::npos) text.replace(at, find.size(), with);
  return text;
}

std::string patched_vertex(const ShaderPatch& patch, std::string_view text) {
  std::string out(text);
  for (const auto& [find, with] : patch.vertex) out = replace_first(std::move(out), find, with);
  return patch.vertexHead + out;
}

std::string patched_fragment(const ShaderPatch& patch, std::string_view text) {
  std::string out(text);
  for (const auto& [find, with] : patch.fragment) out = replace_first(std::move(out), find, with);
  return patch.fragmentHead + out;
}

Uniform& patch_uniform(ShaderPatch& patch, std::string_view name) {
  for (auto& [key, value] : patch.uniforms)
    if (key == name) return value;
  for (const auto& group : patch.shared)
    for (auto& [key, value] : *group)
      if (key == name) return value;
  throw std::runtime_error("No uniform " + std::string(name) + " in this patch.");
}

}  // namespace keel::lit
