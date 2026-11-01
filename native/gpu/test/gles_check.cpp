// Fails if a mesh pass shader calls a banned built-in: Pixels Level 1 at the door (docs MOLTEN.md, "How it's held").
//
//   keel_gles_check                  every live GLSL ES shader, and SDL's embedded MSL and SPIR-V
//   keel_gles_check a.glsl b.frag    those files as well
//
// The lists are the engine's own: keel::banned_built_ins and inexact_built_ins (bake), keel::lit::banned_builtins (lit). One name is
// let through, texelFetch, and it's counted out loud: lit bans every read of a texture, and a shader must read its texels. A
// texelFetch has no filter and no anisotropy in it, which is what Pixels asks of a direct read.
//
// SDL's set is read as what the GPU gets. MSL by name, with Metal's own spellings added. SPIR-V by instruction, which covers every
// Vulkan backend and needs no spelling: a banned GLSL.std.450 call, a filtered image read, a derivative.
//
// Each run also plants a call in a copy of a real shader and fails if the planted one isn't caught, so the check can't pass by
// reading nothing.
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "gles_text.hpp"
#include "keel/bake_shaders.hpp"
#include "keel/lit_shader.hpp"
#include "shaders.hpp"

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

/** A call by Metal's own name: its filtered reads and the spellings GLSL's lists don't have. */
std::map<std::string, int> banned_msl(const std::string& source) {
  // ([[texture(0)]] and the like are bindings, not calls.)
  std::string text;
  for (std::size_t at = 0; at < source.size();) {
    const std::size_t open = source.find("[[", at);
    if (open == std::string::npos) {
      text += source.substr(at);
      break;
    }
    text += source.substr(at, open - at);
    const std::size_t close = source.find("]]", open);
    at = close == std::string::npos ? source.size() : close + 2;
  }
  std::map<std::string, int> out = banned(text, nullptr);
  for (const char* name : {"sample", "sample_compare", "gather", "gather_compare", "dfdx", "dfdy", "powr", "rsqrt", "fma", "mad", "atan2", "exp10", "log10", "sincos"}) {
    const std::string word(name);
    for (std::size_t at = text.find(word); at != std::string::npos; at = text.find(word, at + 1)) {
      const auto is_word = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; };
      std::size_t after = at + word.size();
      while (after < text.size() && text[after] == ' ') after++;
      if ((at == 0 || !is_word(text[at - 1])) && after < text.size() && text[after] == '(') out[word]++;
    }
  }
  return out;
}

/** Every banned instruction in a SPIR-V module. */
std::map<std::string, int> banned_spirv(const std::vector<std::uint32_t>& words) {
  static const std::map<std::uint32_t, const char*> ext{{13, "Sin"}, {14, "Cos"}, {15, "Tan"}, {16, "Asin"}, {17, "Acos"}, {18, "Atan"}, {19, "Sinh"}, {20, "Cosh"}, {21, "Tanh"}, {22, "Asinh"}, {23, "Acosh"}, {24, "Atanh"}, {25, "Atan2"}, {26, "Pow"}, {27, "Exp"}, {28, "Log"}, {29, "Exp2"}, {30, "Log2"}, {31, "Sqrt"}, {32, "InverseSqrt"}, {50, "Fma"}, {66, "Length"}, {67, "Distance"}, {69, "Normalize"}};
  static const std::map<std::uint32_t, const char*> ops{{87, "OpImageSampleImplicitLod"}, {88, "OpImageSampleExplicitLod"}, {89, "OpImageSampleDrefImplicitLod"}, {90, "OpImageSampleDrefExplicitLod"}, {91, "OpImageSampleProjImplicitLod"}, {92, "OpImageSampleProjExplicitLod"}, {93, "OpImageSampleProjDrefImplicitLod"}, {94, "OpImageSampleProjDrefExplicitLod"}, {96, "OpImageGather"}, {97, "OpImageDrefGather"}, {105, "OpImageQueryLod"}, {207, "OpDPdx"}, {208, "OpDPdy"}, {209, "OpFwidth"}, {210, "OpDPdxFine"}, {211, "OpDPdyFine"}, {212, "OpFwidthFine"}, {213, "OpDPdxCoarse"}, {214, "OpDPdyCoarse"}, {215, "OpFwidthCoarse"}};
  std::map<std::string, int> out;
  if (words.size() < 5 || words[0] != 0x07230203u) return {{"not SPIR-V", 1}};
  for (std::size_t at = 5; at < words.size();) {
    const std::uint32_t op = words[at] & 0xffffu, count = words[at] >> 16u;
    if (count == 0 || at + count > words.size()) return {{"a broken SPIR-V stream", 1}};
    if (op == 12 && count >= 5) {  // OpExtInst. Only GLSL.std.450 is ever imported here.
      if (const auto f = ext.find(words[at + 4]); f != ext.end()) out[f->second]++;
    } else if (const auto f = ops.find(op); f != ops.end()) {
      out[f->second]++;
    }
    at += count;
  }
  return out;
}

std::vector<std::uint32_t> spirv_words(const keel::gpu::EmbeddedShaderView& s) {
  std::vector<std::uint32_t> words(s.spv_size / 4);
  if (!words.empty()) std::memcpy(words.data(), s.spv, words.size() * 4);
  return words;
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
  std::printf("%s: %d GLSL ES shaders, no banned built-ins%s; %d texelFetch calls let through by name\n", ok ? "ok" : "FAILED", checked, ok ? "" : " NOT held", fetches);

  // SDL's set, as the GPU gets it.
  int embedded = 0;
  for (std::string_view name : keel::gpu::embedded_shader_names()) {
    const keel::gpu::EmbeddedShaderView* s = keel::gpu::find_shader(name);
    ok = report(std::string(name) + " (MSL)", banned_msl(s->msl)) && ok;
    ok = report(std::string(name) + " (SPIR-V)", banned_spirv(spirv_words(*s))) && ok;
    embedded++;
  }
  const keel::gpu::EmbeddedShaderView* probe = keel::gpu::find_shader("keelmesh_paint_frag");
  if (!probe) {
    std::printf("FAIL no embedded paint shader to plant in\n");
    ok = false;
  } else {
    for (const char* plant : {"float planted = sin(1.0);", "float planted = powr(2.0, 2.0);", "float planted = dfdx(1.0);", "float4 planted = tex.sample(smp, uv);", "float planted = fast::sqrt(2.0);"}) {
      if (banned_msl(std::string(probe->msl) + plant).empty()) {
        std::printf("FAIL the check missed a planted call: %s\n", plant);
        ok = false;
      }
    }
    const std::vector<std::uint32_t> real = spirv_words(*probe);
    const std::vector<std::vector<std::uint32_t>> planted = {{(6u << 16u) | 12u, 1, 2, 1, 13, 3}, {(6u << 16u) | 12u, 1, 2, 1, 69, 3}, {(5u << 16u) | 87u, 1, 2, 3, 4}, {(4u << 16u) | 207u, 1, 2, 3}};
    for (const auto& plant : planted) {
      std::vector<std::uint32_t> words = real;
      words.insert(words.end(), plant.begin(), plant.end());
      if (banned_spirv(words).empty()) {
        std::printf("FAIL the check missed a planted SPIR-V instruction: %u\n", plant[0] & 0xffffu);
        ok = false;
      }
    }
  }
  std::printf("%s: %d embedded shaders, MSL and SPIR-V, no banned built-ins%s\n", ok ? "ok" : "FAILED", embedded, ok ? "" : " NOT held");
  return ok ? 0 : 1;
}
