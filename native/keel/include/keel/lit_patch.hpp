// A material's onCompile as plain data. The TS hooks a function on the material; here the same edit is a value any renderer can
// apply to a program's text: a head before each stage, then first-match replacements in order, the uniforms it adds and the key its
// programs cache under. Written for the modules that draw through a LitMaterial.
#pragma once

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "keel/lit_scene.hpp"

namespace keel::lit {

struct ShaderPatch {
  std::string vertexHead, fragmentHead;
  /** `shader.vertexShader.replace(a, b)`, in order. */
  std::vector<std::pair<std::string, std::string>> vertex, fragment;
  Uniforms uniforms;
  /** Uniforms several patches hold in common, the same object in each, as the TS's Object.assign does with `{ value }`. */
  std::vector<std::shared_ptr<Uniforms>> shared;
  std::string cacheKey;
};

/** `text` with the first `find` replaced, as String.replace does with a plain string and no `$` in the replacement. */
std::string replace_first(std::string text, std::string_view find, std::string_view with);
std::string patched_vertex(const ShaderPatch& patch, std::string_view text);
std::string patched_fragment(const ShaderPatch& patch, std::string_view text);
/** The uniform named `name`, its own or a shared one; throws if the patch hasn't one. */
Uniform& patch_uniform(ShaderPatch& patch, std::string_view name);

}  // namespace keel::lit
