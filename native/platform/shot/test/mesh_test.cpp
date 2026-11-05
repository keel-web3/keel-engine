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
  meshes[0].indices = {0, 2, 1};
  auto [back, reversed] = make(draw, style, why);
  require(back && first.rgba == reversed.rgba && first.depth == reversed.depth, "back-facing triangles do not draw");
  meshes[0].indices = {0, 1, 2};
  auto shadowed = style;
  shadowed.shadows = gpu::ShadowStyle{.75, 64.0, true, 50.0};
  shadowed.bloom = 2;
  auto [with_effects, effect_image] = make(draw, shadowed, why);
  require(with_effects, "shadow and bloom pass fails");
  auto unsupported = draw;
  unsupported.fade = .5;
  why.clear();
  require(!make(unsupported, style, why).first && why.find("fade") != std::string::npos, "fade is silently accepted");
  auto unknown_shadow = style;
  unknown_shadow.shadows = gpu::ShadowStyle{};
  why.clear();
  require(!make(draw, unknown_shadow, why).first && why.find("unbounded") != std::string::npos, "unbounded shadow is silently accepted");
  meshes[0].attrs[1] = .5f;
  why.clear();
  require(!make(draw, style, why).first && why.find("surface-coordinate") != std::string::npos, "surface material is silently accepted");
  std::cout << "exact real mesh, repeat, shadow/bloom and unsupported features pass: " << sha256_hex(first.rgba) << '\n';
}
