#include "keel/exact/raster.hpp"
#include "../../media/src/rgba_png.hpp"

namespace keel::exact {

std::vector<std::uint8_t> png_of(std::span<const std::uint8_t> rgba, int width, int height) {
  return media::detail::rgba_png(rgba, width, height);
}

}  // namespace keel::exact
