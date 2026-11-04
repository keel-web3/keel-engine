// The UI layer (M17) on an app's picture: its own pass, after the game's. Needs molten_ui.hpp (mol_ui), which molten writes
// for a game on the layer. Screen screens are one premultiplied texture over the whole picture; each world screen is a panel
// painted at the size it's seen, standing in the world facing the camera, and depth-tested against the game's own depth when
// the app has one. The layer's pixels are mol_ui's, the same bytes the browser's page paints.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <string>
#include <vector>

#include "keel/gpu/gfx.hpp"

namespace keel::platform {

/** How the app sees the world, for world screens: a point in the game's units to picture pixels (x right, y down) and its
    depth 0..1 as the game's own pass writes it; the camera's right and up in the game's units; the game's depth, or null. */
struct UiView {
  std::function<std::array<double, 3>(double, double, double)> project;
  double right[3] = {1, 0, 0}, up[3] = {0, 1, 0};
  gpu::Texture depth = nullptr;
};

/** A plain camera for an app with none of its own: a 60 degree view from `eye` toward `at`, depth from 0.05 to 200. */
inline UiView ui_look(const double eye[3], const double at[3], int width, int height) {
  UiView v;
  double f[3] = {at[0] - eye[0], at[1] - eye[1], at[2] - eye[2]};
  const double fl = std::max(1e-9, std::sqrt(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]));
  for (double& c : f) c /= fl;
  double r[3] = {f[1] * 0 - f[2] * 1, f[2] * 0 - f[0] * 0, f[0] * 1 - f[1] * 0};  // f x (0,1,0)
  const double rl = std::max(1e-9, std::sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]));
  for (double& c : r) c /= rl;
  const double u[3] = {r[1] * f[2] - r[2] * f[1], r[2] * f[0] - r[0] * f[2], r[0] * f[1] - r[1] * f[0]};
  for (int k = 0; k < 3; k += 1) v.right[k] = r[k], v.up[k] = u[k];
  const double e[3] = {eye[0], eye[1], eye[2]};
  const double k = 1 / std::tan(30 * M_PI / 180), aspect = double(width) / std::max(1, height);
  v.project = [=](double x, double y, double z) {
    const double d[3] = {x - e[0], y - e[1], z - e[2]};
    const double cx = d[0] * r[0] + d[1] * r[1] + d[2] * r[2], cy = d[0] * u[0] + d[1] * u[1] + d[2] * u[2], cz = d[0] * f[0] + d[1] * f[1] + d[2] * f[2];
    const double w = std::max(1e-6, cz);
    return std::array<double, 3>{(cx * k / aspect / w * 0.5 + 0.5) * width, (0.5 - cy * k / w * 0.5) * height, std::clamp((cz - 0.05) / 200, 0.0, 1.0)};
  };
  return v;
}

class UiOverlay {
 public:
  explicit UiOverlay(gpu::Gfx& gfx) : gfx_(gfx) {
    program_ = gfx.create_program(kVertex, kFragment, &error);
    if (program_ == nullptr) return;
    gpu::PipelineDesc p;
    p.program = program_;
    p.blend = gpu::Blend::premultiplied;
    p.colours = {gpu::Format::rgba8};
    screen_pipeline_ = gfx.create_pipeline(p, &error);
    world_flat_ = gfx.create_pipeline(p, &error);
    p.depth_test = true, p.depth_write = false, p.depth_compare = gpu::Compare::less_equal, p.depth = gpu::Format::depth32f;
    world_deep_ = gfx.create_pipeline(p, &error);
    sampler_ = gfx.create_sampler({gpu::Filter::linear, gpu::Wrap::clamp}, &error);
  }
  ~UiOverlay() {
    for (Panel& p : panels_) gfx_.destroy(p.texture);
    gfx_.destroy(screen_), gfx_.destroy(screen_pipeline_), gfx_.destroy(world_flat_), gfx_.destroy(world_deep_);
    gfx_.destroy(program_), gfx_.destroy(sampler_);
  }
  UiOverlay(const UiOverlay&) = delete;
  UiOverlay& operator=(const UiOverlay&) = delete;

  std::string error;

  /** Draws the layer over `picture` (rgba8, row 0 at the bottom): world screens first, from `view`, then the screen layer. */
  void draw(gpu::Texture picture, int width, int height, mol_ui::Layer& layer, const UiView& view) {
    if (screen_pipeline_ == nullptr || layer.hidden) return;
    // World screens: each a panel as tall as it's seen, so its text is crisp at any distance.
    std::size_t used = 0;
    for (const mol_ui::Screen& s : layer.screens) {
      if (s.target != mol_ui::ON_WORLD || s.width <= 0) continue;
      const double sw = s.size_w > 0 ? s.size_w : 400, sh = s.size_h > 0 ? s.size_h : 240;
      const double hw = s.width / 2, hh = s.width * sh / sw / 2;
      std::array<std::array<double, 3>, 4> at;  // top left, top right, bottom left, bottom right, in picture pixels
      const int sx[4] = {-1, 1, -1, 1}, sy[4] = {1, 1, -1, -1};
      bool behind = false;
      for (int c = 0; c < 4; c += 1) {
        double p[3];
        for (int k = 0; k < 3; k += 1) p[k] = s.at[k] + view.right[k] * hw * sx[c] + view.up[k] * hh * sy[c];
        at[c] = view.project(p[0], p[1], p[2]);
        behind = behind || at[c][2] <= 0 || at[c][2] >= 1;
      }
      if (behind) continue;
      const int tall = std::clamp(int(std::lround(std::hypot(at[2][0] - at[0][0], at[2][1] - at[0][1]))), 16, 2048);
      if (used == panels_.size()) panels_.push_back({});
      Panel& panel = panels_[used++];
      mol_ui::Image img;
      if (!layer.draw_panel(s.name, img, tall)) continue;
      upload(panel.texture, panel.w, panel.h, img);
      Block block{};
      for (int c = 0; c < 4; c += 1) {
        block.corner[c][0] = float(at[c][0] / width * 2 - 1), block.corner[c][1] = float(1 - at[c][1] / height * 2);
        block.corner[c][2] = float(at[c][2] * 2 - 1), block.corner[c][3] = 1;
      }
      gfx_.begin_frame();
      gpu::PassDesc pass;
      pass.colours = {{.texture = picture}};
      if (view.depth != nullptr) pass.depth = gpu::DepthAttachment{view.depth, false, 1, true};
      gfx_.begin_pass(pass);
      gfx_.bind_pipeline(view.depth != nullptr ? world_deep_ : world_flat_);
      gfx_.set_uniforms(gpu::Stage::vertex, &block, sizeof block);
      gfx_.bind_texture("uArt", panel.texture, sampler_);
      gfx_.draw(6);
      gfx_.end_pass();
      gfx_.end_frame();
    }
    // The screen layer, over everything.
    mol_ui::Image img;
    img.size(width, height);
    layer.draw(img);
    upload(screen_, screen_w_, screen_h_, img);
    Block block{};
    const float full[4][2] = {{-1, 1}, {1, 1}, {-1, -1}, {1, -1}};
    for (int c = 0; c < 4; c += 1) block.corner[c][0] = full[c][0], block.corner[c][1] = full[c][1], block.corner[c][3] = 1;
    gfx_.begin_frame();
    gfx_.begin_pass({.colours = {{.texture = picture}}});
    gfx_.bind_pipeline(screen_pipeline_);
    gfx_.set_uniforms(gpu::Stage::vertex, &block, sizeof block);
    gfx_.bind_texture("uArt", screen_, sampler_);
    gfx_.draw(6);
    gfx_.end_pass();
    gfx_.end_frame();
  }

 private:
  struct Block {
    float corner[4][4];
  };
  struct Panel {
    gpu::Texture texture = nullptr;
    int w = 0, h = 0;
  };
  // A layer image, row 0 at the top, into a texture whose row 0 is the picture's bottom.
  void upload(gpu::Texture& texture, int& w, int& h, const mol_ui::Image& img) {
    if (texture == nullptr || w != img.w || h != img.h) {
      gfx_.destroy(texture);
      gpu::TextureDesc d;
      d.width = img.w, d.height = img.h;
      texture = gfx_.create_texture(d, &error);
      w = img.w, h = img.h;
    }
    rows_.resize(img.px.size());
    const std::size_t row = std::size_t(img.w) * 4;
    for (int y = 0; y < img.h; y += 1) std::copy_n(&img.px[std::size_t(y) * row], row, &rows_[std::size_t(img.h - 1 - y) * row]);
    gfx_.update_texture(texture, {}, rows_.data());
  }

  // Four corners in clip space, two triangles: a whole picture, or a world panel where it's seen.
  static constexpr const char* kVertex = R"GLSL(#version 300 es
precision highp float;
layout(std140) uniform KeelVertex { vec4 uCorner[4]; } v;
out vec2 vUv;
void main() {
  int i = gl_VertexID == 0 ? 0 : gl_VertexID == 1 || gl_VertexID == 4 ? 1 : gl_VertexID == 2 || gl_VertexID == 3 ? 2 : 3;
  vUv = vec2(i == 1 || i == 3 ? 1.0 : 0.0, i < 2 ? 1.0 : 0.0);
  gl_Position = v.uCorner[i];
}
)GLSL";
  static constexpr const char* kFragment = R"GLSL(#version 300 es
precision highp float;
uniform sampler2D uArt;
in vec2 vUv;
layout(location = 0) out vec4 oColour;
void main() {
  oColour = texture(uArt, vUv);
}
)GLSL";

  gpu::Gfx& gfx_;
  gpu::Program program_ = nullptr;
  gpu::Pipeline screen_pipeline_ = nullptr, world_flat_ = nullptr, world_deep_ = nullptr;
  gpu::Sampler sampler_ = nullptr;
  gpu::Texture screen_ = nullptr;
  int screen_w_ = 0, screen_h_ = 0;
  std::vector<Panel> panels_;
  std::vector<std::uint8_t> rows_;
};

}  // namespace keel::platform
