// The table of packages/bake's shaders (shaders.inc), and mesh-instances.ts's string edits.
#include <algorithm>
#include <array>
#include <cctype>
#include <span>
#include <stdexcept>

#include "keel/bake_shaders.hpp"

namespace keel {
namespace {

struct ShaderEntry {
  std::string_view name;
  std::span<const std::string_view> chunks;
};
#include "shaders.inc"

constexpr std::string_view kTable = R"(
uniform highp sampler2D uBatch;
mat4 instanceModel(int row) { return mat4(texelFetch(uBatch, ivec2(0,row),0),texelFetch(uBatch,ivec2(1,row),0),texelFetch(uBatch,ivec2(2,row),0),texelFetch(uBatch,ivec2(3,row),0)); }
)";
constexpr std::string_view kVertex = R"(
flat out int vInstanceRow;
#define uModel instanceModel(gl_InstanceID)
#define uSnap texelFetch(uBatch,ivec2(4,gl_InstanceID),0).zw
void main() { vInstanceRow = gl_InstanceID;)";
constexpr std::string_view kFragment = R"(
flat in int vInstanceRow;
#define uModel instanceModel(vInstanceRow)
#define uLook int(texelFetch(uBatch,ivec2(4,vInstanceRow),0).x)
#define uDraw int(texelFetch(uBatch,ivec2(4,vInstanceRow),0).y)
#define uAnchor ivec2(texelFetch(uBatch,ivec2(5,vInstanceRow),0).xy)
void main() {)";

std::string replace_main(std::string_view source, std::string_view after) {
  constexpr std::string_view main = "void main() {";
  const std::size_t at = source.find(main);
  if (at == std::string_view::npos) return std::string(source);
  std::string out(source.substr(0, at));
  out += kTable;
  out += after;
  out += source.substr(at + main.size());
  return out;
}
constexpr std::array<std::string_view, 24> kBanned{"sin", "cos", "tan", "asin", "acos", "atan", "sinh", "cosh", "tanh", "asinh", "acosh", "atanh", "pow", "exp", "exp2", "log", "log2", "dFdx", "dFdy", "fwidth", "noise1", "noise2", "noise3", "noise4"};
constexpr std::array<std::string_view, 5> kInexact{"sqrt", "inversesqrt", "length", "distance", "normalize"};
bool identifier(char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_'; }
bool space(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v'; }

}  // namespace

std::vector<std::string_view> bake_shader_names() {
  std::vector<std::string_view> out;
  for (const ShaderEntry& e : k_shaders) out.push_back(e.name);
  return out;
}
std::string bake_shader(std::string_view name) {
  for (const ShaderEntry& e : k_shaders) if (e.name == name) {
    std::string out;
    for (const std::string_view c : e.chunks) out += c;
    return out;
  }
  throw std::out_of_range("no shader " + std::string(name));
}
std::string instanced_mesh_vertex(std::string_view source) { return replace_main(source, kVertex); }
std::string instanced_mesh_fragment(std::string_view source) { return replace_main(source, kFragment); }
std::span<const std::string_view> banned_built_ins() { return kBanned; }
std::span<const std::string_view> inexact_built_ins() { return kInexact; }

std::vector<std::pair<std::string_view, int>> shader_built_ins(std::string_view source, std::span<const std::string_view> names) {
  std::string code;
  for (std::size_t i = 0; i < source.size();) {
    if (source.compare(i, 2, "/*") == 0) {
      const std::size_t end = source.find("*/", i + 2);
      if (end != std::string_view::npos) {
        code += ' ';
        i = end + 2;
        continue;
      }
    }
    if (source.compare(i, 2, "//") == 0) {
      const std::size_t end = source.find('\n', i);
      code += ' ';
      i = end == std::string_view::npos ? source.size() : end;
      continue;
    }
    code += source[i++];
  }
  std::vector<std::pair<std::string_view, int>> out;
  for (const std::string_view name : names) {
    int n = 0;
    for (std::size_t at = code.find(name); at != std::string::npos; at = code.find(name, at + 1)) {
      if (at > 0 && (identifier(code[at - 1]) || code[at - 1] == '.')) continue;
      std::size_t next = at + name.size();
      while (next < code.size() && space(code[next])) next += 1;
      if (next < code.size() && code[next] == '(') n += 1;
    }
    if (n != 0) out.emplace_back(name, n);
  }
  return out;
}

}  // namespace keel
