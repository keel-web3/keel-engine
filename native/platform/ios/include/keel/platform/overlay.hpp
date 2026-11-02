// Touch buttons drawn over the picture. No SDL here: the build machine's shader capture runs this too.
#pragma once

#include <string>
#include <vector>

#include "keel/gpu/gfx.hpp"
#include "keel/platform/app.hpp"

namespace keel::platform {

/** The buttons over the picture, drawn by Gfx into the picture's own target. */
class TouchOverlay {
 public:
  explicit TouchOverlay(gpu::Gfx& gfx);
  ~TouchOverlay();
  std::string error;
  void draw(gpu::Texture picture, int width, int height, const std::vector<TouchButton>& buttons, std::uint32_t held);

 private:
  gpu::Gfx& gfx_;
  gpu::Program program_ = nullptr;
  gpu::Pipeline pipeline_ = nullptr;
  gpu::Sampler nearest_ = nullptr;
  gpu::Texture art_ = nullptr;
  int art_width_ = 0, art_height_ = 0;
  std::uint32_t art_held_ = ~std::uint32_t{0};
};

}  // namespace keel::platform
