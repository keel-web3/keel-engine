// Finds a shader compiled ahead of time by its text, and its reflection for Gfx.
#include <cstdint>
#include <deque>
#include <map>
#include <string>

#include "gles_text.hpp"
#include "keel/gpu/gfx_sdl.hpp"
#include "keel/gpu/mesh_pass.hpp"
#include "keel/platform/ios.hpp"

namespace keel::platform {
namespace {

struct AheadEntry {
  std::uint64_t key;
  const char* msl;
  const unsigned char* spv;
  unsigned spv_size;
  const char* const* samplers;
  int sampler_count, uniforms;
};
#include "ahead.inc"

std::uint64_t key_of(std::string_view text) {
  std::uint64_t h = 0xcbf29ce484222325ull;
  for (unsigned char c : text) h = (h ^ c) * 0x100000001b3ull;
  return h;
}

bool find(std::string_view text_or_name, gpu::AheadShader& out) {
  static std::map<std::uint64_t, gpu::detail::ShaderReflection> reflections;
  const std::string named = gpu::detail::gles_shader_text(text_or_name);
  const std::uint64_t key = key_of(named.empty() ? text_or_name : std::string_view(named));
  for (const AheadEntry& e : kAhead) {
    if (e.key != key) continue;
    gpu::detail::ShaderReflection& r = reflections[key];
    r.name = "ahead", r.block_size = 0, r.fields = nullptr, r.field_count = e.uniforms, r.samplers = e.samplers, r.sampler_count = e.sampler_count;
    out.msl = e.msl, out.spv = e.spv, out.spv_size = e.spv_size, out.reflection = &r;
    return true;
  }
  return false;
}

}  // namespace

gpu::AheadFinder ahead_finder() { return find; }

}  // namespace keel::platform
