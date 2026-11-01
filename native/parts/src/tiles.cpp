// keel/tiles: a painted atlas, a creator sheet imported, and blobIndex, the small call a grid makes per cell.
#include <string>
#include <vector>

#include "keel/tiles.hpp"
#include "kp.hpp"

namespace {
using namespace keel::tiles;

TileAtlas atlas;
std::string held_system;
PaintOptions held_paint;
AtlasImage held_image;
SheetSpec held_sheet;

PaintOptions paint_of(int tile, double seed, double rough, double grow, double round, int rim, double shadow) {
  PaintOptions o;
  o.tile = tile; o.seed = seed; o.rough = rough; o.grow = grow; o.round = round; o.rim = rim != 0; o.shadow = shadow;
  return o;
}
SheetSpec sheet_of(const char* layout, std::size_t bytes, double tile, double ax, double ay, double variants, const int* order, int count) {
  SheetSpec s;
  s.layout = kp::text(layout, bytes);
  s.tile = tile; s.at = {ax, ay}; s.variants = variants;
  s.order.assign(order, order + count);
  return s;
}
}  // namespace

KP_EXPORT int kp_paint_tiles(const char* system, std::size_t bytes, int tile, double seed, double rough, double grow, double round, int rim, double shadow) {
  KP_GUARD(atlas = paint_tile_atlas(kp::text(system, bytes), paint_of(tile, seed, rough, grow, round, rim, shadow));)
}
KP_EXPORT const std::uint8_t* kp_atlas_rgba() { return atlas.rgba.data(); }
KP_EXPORT int kp_atlas_tile() { return atlas.tile; }
KP_EXPORT int kp_atlas_cols() { return atlas.cols; }
KP_EXPORT int kp_atlas_rows() { return atlas.rows; }
KP_EXPORT int kp_atlas_variants() { return atlas.variants; }
KP_EXPORT int kp_atlas_width() { return atlas.width; }
KP_EXPORT int kp_atlas_height() { return atlas.height; }
KP_EXPORT void kp_paint_prepare(const char* system, std::size_t bytes, int tile, double seed, double rough, double grow, double round, int rim, double shadow) {
  held_system = kp::text(system, bytes);
  held_paint = paint_of(tile, seed, rough, grow, round, rim, shadow);
}
KP_EXPORT int kp_paint_repeat(int n) {
  int sum = 0;
  for (int i = 0; i < n; i += 1) sum += paint_tile_atlas(held_system, held_paint).rgba[static_cast<std::size_t>(i % 256) * 4];
  return sum;
}

KP_EXPORT int kp_import(const std::uint8_t* rgba, int width, int height, const char* layout, std::size_t bytes, double tile, double ax, double ay, double variants, const int* order, int count) {
  KP_GUARD(
      AtlasImage image;
      image.width = width; image.height = height;
      image.rgba.assign(rgba, rgba + static_cast<std::size_t>(width) * height * 4);
      atlas = import_tile_atlas(image, sheet_of(layout, bytes, tile, ax, ay, variants, order, count));)
}
KP_EXPORT void kp_import_prepare(const std::uint8_t* rgba, int width, int height, const char* layout, std::size_t bytes, double tile, double ax, double ay, double variants, const int* order, int count) {
  held_image.width = width; held_image.height = height;
  held_image.rgba.assign(rgba, rgba + static_cast<std::size_t>(width) * height * 4);
  held_sheet = sheet_of(layout, bytes, tile, ax, ay, variants, order, count);
}
KP_EXPORT int kp_import_repeat(int n) {
  int sum = 0;
  for (int i = 0; i < n; i += 1) {
    // A changed texel each turn, or the copy is one value.
    held_image.rgba[0] = static_cast<std::uint8_t>(i);
    sum += import_tile_atlas(held_image, held_sheet).rgba[0];
  }
  return sum;
}

KP_EXPORT int kp_blob_index(int mask) { return blob_index(mask); }
KP_EXPORT int kp_blob_repeat(int n) {
  int sum = 0;
  for (int i = 0; i < n; i += 1) sum += blob_index(i);
  return sum;
}
