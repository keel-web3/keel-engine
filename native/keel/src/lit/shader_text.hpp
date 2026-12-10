// The generated shader tables: shader_text.cpp's shape. lit_shader.hpp is the public face.
#pragma once

#include <string_view>
#include <vector>

namespace keel::lit::shader_text {

struct Chunk {
  std::string_view name, text;
};
enum class RowKind { number, none, color, vec2, vec3, mat3, mat4, list };
struct UniformRow {
  std::string_view name;
  RowKind kind;
  double a, b, c;
  std::string_view properties;
};
struct ProgramText {
  std::string_view name, vertexShader, fragmentShader;
  std::vector<UniformRow> uniforms;
};

const std::vector<Chunk>& chunks();
const std::vector<Chunk>& prefix_chunks();
const std::vector<ProgramText>& programs();

}  // namespace keel::lit::shader_text
