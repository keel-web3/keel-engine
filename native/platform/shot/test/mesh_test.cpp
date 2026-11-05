#include "keel/exact/mesh_scene.hpp"
#include "keel/sha256.hpp"
#include <iostream>
#include <stdexcept>

using namespace keel;
void require(bool ok, const char* why) {
  if (!ok) throw std::runtime_error(why);
}

int main() {
  gpu::LookMesh mesh;
  mesh.positions = {-1, -1, 3, 1, -1, 3, 0, 1, 3};
  mesh.normals = {0, 0, -1, 0, 0, -1, 0, 0, -1};
  mesh.attrs = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
  mesh.indices = {0, 1, 2};
  std::map<int, gpu::LookMesh> meshes{{0, mesh}};
  LookTable looks(8);
  LayerPaint paint(1);
  RoleLook role;
  role.hue = 200;
  role.chroma = .1;
  role.light = .6;
  paint[0] = SlotPaint{role};
  gpu::MeshDraw draw;
  draw.mesh = 0;
  draw.look = looks.add(paint);
  gpu::MeshStyle style;
  style.sun = gpu::Vec3d{0, 0, -1};
  style.ambient = .3;
  style.shadows.reset();
  style.bloom = 0;
  exact::Camera camera{32, 24, 18, .5};
  const std::array<double, 3> right{1, 0, 0}, up{0, 1, 0}, forward{0, 0, 1};
  auto make = [&](const gpu::MeshDraw& d, const gpu::MeshStyle& s, std::string& why) {
    exact::Image image(32, 24);
    bool ok = exact::mesh_scene(image, camera, right, up, forward, s, {d}, meshes, looks, why);
    return std::make_pair(ok, std::move(image));
  };
  std::string why;
  auto [ok, first] = make(draw, style, why);
  require(ok, why.c_str());
  const auto centre = (std::size_t(12) * 32 + 16) * 4;
  require(first.rgba[centre] || first.rgba[centre + 1] || first.rgba[centre + 2], "real triangle is blank");
  auto [again, second] = make(draw, style, why);
  require(again && first.rgba == second.rgba && first.depth == second.depth, "mesh rendering does not repeat");
  auto unoutlined = style;
  unoutlined.outline = 0;
  auto [without_ink, plain] = make(draw, unoutlined, why);
  require(without_ink && first.depth == plain.depth && first.rgba != plain.rgba, "mesh outline is missing");
  for (std::size_t c = 0; c < 4; ++c) require(first.rgba[centre + c] == plain.rgba[centre + c], "outline changed the interior");
  meshes[0].indices = {0, 2, 1};
  auto [back, reversed] = make(draw, style, why);
  require(back && first.rgba == reversed.rgba && first.depth == reversed.depth, "back-facing triangles do not draw");
  meshes[0].indices = {0, 1, 2};
  auto shadowed = style;
  shadowed.shadows = gpu::ShadowStyle{.75, 64.0, true, 50.0};
  shadowed.bloom = 2;
  auto [with_effects, effect_image] = make(draw, shadowed, why);
  require(with_effects, "shadow and bloom pass fails");

  RoleLook front_role = role;
  front_role.hue = 20;
  LayerPaint front_paint(1);
  front_paint[0] = SlotPaint{front_role};
  auto front = draw;
  front.look = looks.add(front_paint);
  front.matrix[14] = -1;
  const auto layered = [&](double fade, bool invert) {
    front.fade = fade;
    front.fade_invert = invert;
    exact::Image image(32, 24);
    const bool drawn = exact::mesh_scene(image, camera, right, up, forward, unoutlined, {draw, front}, meshes, looks, why);
    require(drawn, why.c_str());
    return image;
  };
  const auto background = layered(0, false), opaque = layered(1, false);
  const auto faded = layered(.5, false), inverted = layered(.5, true), repeated_fade = layered(.5, false);
  require(faded.rgba == repeated_fade.rgba && faded.depth == repeated_fade.depth, "fade does not repeat");
  int foreground = 0, behind = 0;
  for (std::size_t i = 0; i < faded.depth.size(); ++i) {
    if (background.depth[i] == opaque.depth[i]) continue;
    const bool shows_front = faded.depth[i] == opaque.depth[i];
    require(shows_front || faded.depth[i] == background.depth[i], "fade has the wrong depth");
    require(inverted.depth[i] == (shows_front ? background.depth[i] : opaque.depth[i]), "inverted fade does not complement fade");
    const auto& expected = shows_front ? opaque.rgba : background.rgba;
    for (std::size_t c = 0; c < 4; ++c)
      require(faded.rgba[i * 4 + c] == expected[i * 4 + c], "fade has the wrong colour");
    shows_front ? ++foreground : ++behind;
  }
  require(foreground > 0 && behind > 0, "fade does not show both layers");
  auto unsupported = draw;
  unsupported.wipe = std::array<double, 2>{.5, 0};
  why.clear();
  require(!make(unsupported, style, why).first && why.find("wipe") != std::string::npos, "wipe is silently accepted");
  auto unknown_shadow = style;
  unknown_shadow.shadows = gpu::ShadowStyle{};
  why.clear();
  require(!make(draw, unknown_shadow, why).first && why.find("unbounded") != std::string::npos, "unbounded shadow is silently accepted");
  meshes[0].attrs[1] = .5f;
  why.clear();
  require(!make(draw, style, why).first && why.find("surface-coordinate") != std::string::npos, "surface material is silently accepted");
  std::cout << "exact real mesh, repeat, outline, shadow/bloom, fade and unsupported features pass: " << sha256_hex(first.rgba)
            << " fade " << sha256_hex(faded.rgba) << '\n';
}
