// GLSL ES text compiled ahead of time, for a device with no compiler on it and a rule against one. native/platform/android/tools/text_shaders.mjs
// makes the table from the very texts a game's passes hand create_program, so one source runs on GL and here.
//
// The compile keeps WebGL's layout: row 0 is the picture's bottom row and gl_FragCoord counts from there, because the vertex stage
// flips clip y and maps clip z to 0..w as its last step. Such a target pairs with MeshPass::picture, which is bottom_up.
#pragma once

#include <cstdint>
#include <span>
#include <string_view>

namespace keel::gpu {

struct TextShader {
  std::uint64_t digest;  // text_digest of the GLSL ES text
  const unsigned char* spv;
  unsigned spv_size;
  const char* const* samplers;  // In binding order: bind_texture by name finds them here.
  int sampler_count;
  bool uniforms;  // It has its stage's std140 block.
};

/** FNV-1a, 64 bits. It picks a table entry, nothing more. */
constexpr std::uint64_t text_digest(std::string_view text) {
  std::uint64_t h = 0xcbf29ce484222325ull;
  for (const char c : text) h = (h ^ static_cast<unsigned char>(c)) * 0x100000001b3ull;
  return h;
}

}  // namespace keel::gpu
