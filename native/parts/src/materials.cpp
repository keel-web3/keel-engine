// keel/materials: a painted atlas, median cut and an area resample. All generator calls: this module has no per-frame call.
#include <string>
#include <vector>

#include "keel/materials.hpp"
#include "kp.hpp"

namespace {
using namespace keel::materials;

MaterialAtlas atlas;
MaterialAtlasOptions held_options;
Quantized cut;
std::vector<std::uint8_t> held_rgba;
int held_colours = 0, held_w = 0, held_h = 0, held_to_w = 0, held_to_h = 0;
Raster held_image, resized;

MaterialAtlasOptions options_of(const char* families, std::size_t bytes, int columns, int pixels, int size, double seed, double variance) {
  MaterialAtlasOptions o;
  o.families.clear();
  std::string name;
  for (const char c : kp::text(families, bytes)) {
    if (c == ',') { o.families.push_back(name); name.clear(); } else name += c;
  }
  o.families.push_back(name);
  o.columns = columns; o.pixels = pixels; o.size = size; o.seed = seed; o.variance = variance;
  return o;
}
}  // namespace

/** families: names joined by commas. */
KP_EXPORT int kp_paint(const char* families, std::size_t bytes, int columns, int pixels, int size, double seed, double variance) {
  KP_GUARD(atlas = paint_procedural_atlas(options_of(families, bytes, columns, pixels, size, seed, variance));)
}
KP_EXPORT const std::uint8_t* kp_atlas_rgba() { return atlas.rgba.data(); }
KP_EXPORT const std::uint8_t* kp_atlas_art() { return atlas.art.rgba.data(); }
KP_EXPORT int kp_atlas_width() { return atlas.width; }
KP_EXPORT int kp_atlas_height() { return atlas.height; }
KP_EXPORT int kp_atlas_blocks() { return atlas.blocks; }
KP_EXPORT int kp_atlas_art_width() { return atlas.art.width; }
KP_EXPORT int kp_atlas_art_height() { return atlas.art.height; }
KP_EXPORT void kp_paint_prepare(const char* families, std::size_t bytes, int columns, int pixels, int size, double seed, double variance) {
  held_options = options_of(families, bytes, columns, pixels, size, seed, variance);
}
KP_EXPORT int kp_paint_repeat(int n) {
  int sum = 0;
  for (int i = 0; i < n; i += 1) sum += paint_procedural_atlas(held_options).rgba[static_cast<std::size_t>(i % 1024)];
  return sum;
}

KP_EXPORT int kp_quantize(const std::uint8_t* rgba, std::size_t bytes, int colours) {
  KP_GUARD(cut = quantize({rgba, bytes}, colours);)
}
KP_EXPORT const std::uint8_t* kp_cut_palette() { return cut.palette.data(); }
KP_EXPORT std::size_t kp_cut_palette_len() { return cut.palette.size(); }
KP_EXPORT const std::uint8_t* kp_cut_indices() { return cut.indices.data(); }
KP_EXPORT std::size_t kp_cut_indices_len() { return cut.indices.size(); }
KP_EXPORT void kp_quantize_prepare(const std::uint8_t* rgba, std::size_t bytes, int colours) { held_rgba.assign(rgba, rgba + bytes); held_colours = colours; }
KP_EXPORT int kp_quantize_repeat(int n) {
  int sum = 0;
  for (int i = 0; i < n; i += 1) sum += quantize(held_rgba, held_colours).indices[static_cast<std::size_t>(i) % (held_rgba.size() / 4)];
  return sum;
}

KP_EXPORT int kp_resample(const std::uint8_t* rgba, int width, int height, int to_width, int to_height) {
  KP_GUARD(
      Raster image;
      image.width = width; image.height = height;
      image.rgba.assign(rgba, rgba + static_cast<std::size_t>(width) * height * 4);
      resized = resample_area(image, to_width, to_height);)
}
KP_EXPORT const std::uint8_t* kp_resized() { return resized.rgba.data(); }
KP_EXPORT void kp_resample_prepare(const std::uint8_t* rgba, int width, int height, int to_width, int to_height) {
  held_image.width = width; held_image.height = height;
  held_image.rgba.assign(rgba, rgba + static_cast<std::size_t>(width) * height * 4);
  held_to_w = to_width; held_to_h = to_height;
}
KP_EXPORT int kp_resample_repeat(int n) {
  int sum = 0;
  for (int i = 0; i < n; i += 1) sum += resample_area(held_image, held_to_w, held_to_h).rgba[static_cast<std::size_t>(i % 1024)];
  return sum;
}
