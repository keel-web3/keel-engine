// Fails if a live GLSL ES shader calls a banned built-in: Pixels Level 1 at the door (docs MOLTEN.md, "How it's held").
//
//   keel_gles_check                  every live mesh pass shader
//   keel_gles_check a.glsl b.frag    those files as well
//
// The lists are the engine's own: keel::banned_built_ins and inexact_built_ins (bake), keel::lit::banned_builtins (lit). One name is
// let through, texelFetch, and it's counted out loud: lit bans every read of a texture, and a shader must read its texels. A
// texelFetch has no filter and no anisotropy in it, which is what Pixels asks of a direct read.
//
// Each run also plants a call in a copy of a real shader and fails if the planted one isn't caught, so the check can't pass by
// reading nothing.
#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "gles_text.hpp"
#include "keel/bake_shaders.hpp"
#include "keel/lit_shader.hpp"

namespace {

/** Every banned call in a text: name to count. texelFetch comes back in `allowed`. */
std::map<std::string, int> banned(const std::string& text, int* allowed) {
  std::map<std::string, int> out;
  for (const auto& [name, count] : keel::shader_built_ins(text, keel::banned_built_ins())) out[std::string(name)] = count;
  for (const auto& [name, count] : keel::shader_built_ins(text, keel::inexact_built_ins())) out[std::string(name)] = count;
  for (const auto& [name, count] : keel::lit::banned_builtins(text)) {
    if (name == "texelFetch") {
      if (allowed) *allowed += count;
    } else {
      out[name] = count;
    }
  }
  return out;
}

bool report(const std::string& name, const std::map<std::string, int>& found) {
  if (found.empty()) return true;
  std::printf("FAIL %s:", name.c_str());
  for (const auto& [built_in, count] : found) std::printf(" %s x%d", built_in.c_str(), count);
  std::printf("\n");
  return false;
}

}  // namespace

int main(int argc, char** argv) {
  bool ok = true;
  int checked = 0, fetches = 0;
  for (std::string_view name : keel::gpu::detail::gles_shader_names()) {
    const std::string text = keel::gpu::detail::gles_shader_text(name);
    if (text.empty()) ok = false;
    ok = report(std::string(name), banned(text, &fetches)) && ok;
    checked++;
  }
  for (int i = 1; i < argc; i++) {
    std::ifstream in(argv[i]);
    if (!in) {
      std::printf("FAIL %s: can't read it\n", argv[i]);
      ok = false;
      continue;
    }
    std::stringstream text;
    text << in.rdbuf();
    ok = report(argv[i], banned(text.str(), &fetches)) && ok;
    checked++;
  }
  // The check itself: one planted call of each kind has to be found.
  const std::string paint = keel::gpu::detail::gles_shader_text("keelmesh_paint_frag");
  for (const char* plant : {"float planted = sin(1.0);", "float planted = pow(2.0, 2.0);", "float planted = dFdx(1.0);", "float planted = sqrt(2.0);", "vec4 planted = texture(uGA, vec2(0));"}) {
    if (banned(paint + plant, nullptr).empty()) {
      std::printf("FAIL the check missed a planted call: %s\n", plant);
      ok = false;
    }
  }
  std::printf("%s: %d shaders, no banned built-ins%s; %d texelFetch calls let through by name\n", ok ? "ok" : "FAILED", checked, ok ? "" : " NOT held", fetches);
  return ok ? 0 : 1;
}
