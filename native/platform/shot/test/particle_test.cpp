#include "keel/exact/particles.hpp"
#include "keel/sha256.hpp"
#include <iostream>
#include <stdexcept>

using namespace keel;
void require(bool ok, const char* why) { if (!ok) throw std::runtime_error(why); }

int main() {
  std::vector<float> styles(gpu::detail::kStyleWidth * 4, 0);
  for (int i = 0; i < gpu::detail::kCurveSamples; ++i) styles[i * 4] = styles[i * 4 + 1] = styles[i * 4 + 2] = 1;
  float* k0 = styles.data() + gpu::detail::kCurveSamples * 4;
  k0[0] = k0[1] = 2; k0[2] = k0[3] = 1; k0[8] = 1;
  std::vector<float> slots(16, 0);
  slots[2] = 8; slots[3] = 1; slots[7] = 1; slots[11] = 1000; slots[13] = 128; slots[14] = 16; slots[15] = .5f;
  std::vector<std::string> names{"fire"};
  std::vector<std::array<std::uint8_t, 3>> palette{{20, 40, 80}, {80, 120, 160}, {220, 180, 40}};
  std::vector<std::pair<std::string, std::array<int, 2>>> ramps{{"fire", {0, 3}}};
  gpu::ParticleFrame frame{styles, names, slots, 1, 1, 0};
  gpu::ParticleCamera camera;
  camera.width = 32; camera.height = 24; camera.eye = gpu::Vec3d{0, 0, 0};
  camera.fov = 2 * std::atan(12.0 / 18.0); camera.near = .5; camera.far = 100; camera.contract = true;
  auto render = [&](std::string& why) {
    exact::Image image(32, 24);
    const bool ok = exact::particle_scene(image, camera, frame, palette, ramps, why);
    return std::make_pair(ok, std::move(image));
  };
  std::string why;
  auto [ok, first] = render(why);
  require(ok, why.c_str());
  require(std::any_of(first.rgba.begin(), first.rgba.end(), [](std::uint8_t x) { return x != 0; }), "particle is blank");
  auto [again, repeated] = render(why);
  require(again && first.rgba == repeated.rgba && first.depth == repeated.depth, "particle does not repeat");
  palette[2] = {5, 200, 90};
  auto [recoloured, colour] = render(why);
  require(recoloured && first.rgba != colour.rgba && first.depth == colour.depth, "ramp colour did not change the particle");
  k0[0] = k0[1] = 4;
  auto [resized, large] = render(why);
  require(resized && large.depth != colour.depth, "style size did not change the particle");
  k0[12] = 1;
  require(!render(why).first && why.find("gravity") != std::string::npos, "unsupported particle motion was accepted");
  std::cout << "exact particle frame, palette, style and refusal pass: " << sha256_hex(first.rgba) << '\n';
}
