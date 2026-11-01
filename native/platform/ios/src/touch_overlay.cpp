// The touch buttons: boxes and short labels painted to a small texture, and blended over the picture.
#include <array>
#include <cstring>

#include "keel/platform/overlay.hpp"

namespace keel::platform {
namespace {

constexpr int kScale = 4;  // Screen pixels to one art pixel.

const char* const kVertex = R"GLSL(#version 300 es
precision highp float;
out vec2 vUv;
void main() {
  vec2 p = vec2(gl_VertexID == 1 ? 3.0 : -1.0, gl_VertexID == 2 ? 3.0 : -1.0);
  vUv = p * 0.5 + 0.5;
  gl_Position = vec4(p, 0.0, 1.0);
}
)GLSL";
const char* const kFragment = R"GLSL(#version 300 es
precision highp float;
precision highp int;
uniform sampler2D uArt;
in vec2 vUv;
layout(location = 0) out vec4 oColour;
void main() {
  ivec2 size = textureSize(uArt, 0);
  oColour = texelFetch(uArt, ivec2(vUv * vec2(size)), 0);
}
)GLSL";

// 3 by 5 letters, a row to three bits, in the five rows of one number.
constexpr std::uint16_t letter(char c) {
  switch (c) {
    case 'A': return 0b010101111101101; case 'B': return 0b110101110101110; case 'C': return 0b011100100100011;
    case 'D': return 0b110101101101110; case 'E': return 0b111100110100111; case 'F': return 0b111100110100100;
    case 'G': return 0b011100101101011; case 'H': return 0b101101111101101; case 'I': return 0b111010010010111;
    case 'K': return 0b101101110101101; case 'L': return 0b100100100100111; case 'M': return 0b101111111101101;
    case 'N': return 0b110101101101101; case 'O': return 0b010101101101010; case 'P': return 0b110101110100100;
    case 'R': return 0b110101110101101; case 'S': return 0b011100010001110; case 'T': return 0b111010010010010;
    case 'U': return 0b101101101101111; case 'V': return 0b101101101101010; case 'W': return 0b101101111111101;
    case 'Y': return 0b101101010010010; case '+': return 0b000010111010000; case '-': return 0b000000111000000;
    default: return 0;
  }
}

}  // namespace

TouchOverlay::TouchOverlay(gpu::Gfx& gfx) : gfx_(gfx) {
  program_ = gfx.create_program(kVertex, kFragment, &error);
  if (program_ == nullptr) return;
  gpu::PipelineDesc p;
  p.program = program_;
  p.blend = gpu::Blend::alpha;
  p.colours = {gpu::Format::rgba8};
  pipeline_ = gfx.create_pipeline(p, &error);
  nearest_ = gfx.create_sampler({}, &error);
}

TouchOverlay::~TouchOverlay() {
  gfx_.destroy(pipeline_), gfx_.destroy(program_), gfx_.destroy(nearest_), gfx_.destroy(art_);
}

void TouchOverlay::draw(gpu::Texture picture, int width, int height, const std::vector<TouchButton>& buttons, std::uint32_t held) {
  if (pipeline_ == nullptr) return;
  const int w = width / kScale, h = height / kScale;
  if (art_ == nullptr || w != art_width_ || h != art_height_) {
    gfx_.destroy(art_);
    gpu::TextureDesc d;
    d.width = w, d.height = h;
    art_ = gfx_.create_texture(d, &error);
    art_width_ = w, art_height_ = h, art_held_ = ~held;
  }
  if (held != art_held_) {
    art_held_ = held;
    std::vector<std::uint8_t> rgba(std::size_t(w) * std::size_t(h) * 4, 0);
    const auto put = [&](int x, int y, std::array<std::uint8_t, 4> c) {
      if (x < 0 || y < 0 || x >= w || y >= h) return;
      std::memcpy(&rgba[std::size_t(h - 1 - y) * std::size_t(w) * 4 + std::size_t(x) * 4], c.data(), 4);  // Row 0 at the bottom.
    };
    for (const TouchButton& b : buttons) {
      const int x0 = int(b.x * w), y0 = int(b.y * h), x1 = int((b.x + b.width) * w), y1 = int((b.y + b.height) * h);
      const std::uint8_t fill = (held & b.bit) != 0 ? 150 : 60;
      for (int y = y0; y < y1; y += 1) {
        for (int x = x0; x < x1; x += 1) {
          const bool edge = x == x0 || y == y0 || x == x1 - 1 || y == y1 - 1;
          put(x, y, edge ? std::array<std::uint8_t, 4>{210, 225, 240, 200} : std::array<std::uint8_t, 4>{30, 50, 70, fill});
        }
      }
      const int length = int(b.label.size()) * 4 - 1;
      const int left = (x0 + x1 - length) / 2, top = (y0 + y1 - 5) / 2;
      for (std::size_t i = 0; i < b.label.size(); i += 1) {
        const std::uint16_t bits = letter(b.label[i]);
        for (int r = 0; r < 5; r += 1) {
          for (int k = 0; k < 3; k += 1) {
            if ((bits >> (14 - (r * 3 + k))) & 1) put(left + int(i) * 4 + k, top + r, {235, 245, 255, 255});
          }
        }
      }
    }
    gfx_.update_texture(art_, {}, rgba.data());
  }
  gfx_.begin_frame();
  gfx_.begin_pass({.colours = {{.texture = picture}}});
  gfx_.bind_pipeline(pipeline_);
  gfx_.bind_texture("uArt", art_, nearest_);
  gfx_.draw(3);
  gfx_.end_pass();
  gfx_.end_frame();
}

}  // namespace keel::platform
