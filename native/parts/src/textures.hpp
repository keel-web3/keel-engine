// keel/materials' painted atlas as a texture generator: the C++ the module already has, with nothing else exported.
// textures-exact.cpp links keel::jsmath, so its maths follows V8 on arm64 by software fused multiply-adds. textures-fdlibm.cpp swaps that maths at link time.
#include <string>

#include "keel/materials.hpp"
#include "kp.hpp"

namespace {
keel::materials::MaterialAtlas atlas;
}

/** families: names joined by commas. */
KP_EXPORT int kp_paint(const char* families, std::size_t bytes, int columns, int pixels, int size, double seed, double variance) {
  KP_GUARD(
      keel::materials::MaterialAtlasOptions o;
      o.families.clear();
      std::string name;
      for (const char c : kp::text(families, bytes)) {
        if (c == ',') { o.families.push_back(name); name.clear(); } else name += c;
      }
      o.families.push_back(name);
      o.columns = columns; o.pixels = pixels; o.size = size; o.seed = seed; o.variance = variance;
      atlas = keel::materials::paint_procedural_atlas(o);)
}
KP_EXPORT const std::uint8_t* kp_atlas_rgba() { return atlas.rgba.data(); }
KP_EXPORT int kp_atlas_width() { return atlas.width; }
KP_EXPORT int kp_atlas_height() { return atlas.height; }
