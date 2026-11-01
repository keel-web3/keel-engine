// Tile surfaces: packages/tiles. A grid holds one material per cell, base first; each material finds its edge with its own system
// (an organic blend, or a blob47, wang16, cardinal16 or dual-grid atlas), and one surface mesh draws them all. A material and a tile
// are parts: tile_parts names them, numeric ids stay underneath, and a tile paints alone with the texels it has in its atlas.
// The fragment shader that reads these tables runs on the GPU, so what it draws is live; everything it reads is exact.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "keel/lit_patch.hpp"

namespace keel::tiles {

using Bytes = std::vector<std::uint8_t>;

/** blend, blob47, wang16, cardinal16, dual16. */
const std::vector<std::string>& tile_systems();
int system_code(std::string_view system);
struct SystemTiles {
  int count = 0, cols = 0;
};
SystemTiles system_tiles(std::string_view system);
extern const std::array<int, 8> kDX8, kDZ8;
int reduce_blob(int mask);
const std::vector<int>& blob47();
std::span<const std::uint8_t> blob_lut();
int blob_index(int mask);
int wang_index(int mask);
int cardinal_index(int mask);
int dual_index(bool ne, bool se, bool sw, bool nw);
int tile_for(std::string_view system, int mask);
std::array<bool, 9> tile_neighbourhood(std::string_view system, int index);

// ---- the grid

/** A material by name or by index. */
using MaterialRef = std::variant<std::string, int>;

class TileGrid {
 public:
  TileGrid(int width, int depth, std::vector<std::string> materials, MaterialRef fill = 0);
  int width() const { return width_; }
  int depth() const { return depth_; }
  const std::vector<std::string>& materials() const { return materials_; }
  const Bytes& cells() const { return cells_; }
  std::uint64_t version() const { return version_; }
  int index(const MaterialRef& material) const;
  int at(int x, int z) const;
  void set(int x, int z, const MaterialRef& material);
  void fill(const MaterialRef& material);
  void paint(const MaterialRef& material, const std::function<bool(double, double)>& inside);
  bool has(int x, int z, int layer) const;
  int mask(int x, int z, int layer) const;
  int tile(std::string_view system, int x, int z, int layer) const;
  Bytes save() const;
  static TileGrid load(std::span<const std::uint8_t> bytes);

 private:
  int width_, depth_;
  std::vector<std::string> materials_;
  Bytes cells_;
  std::uint64_t version_ = 0;
};

// ---- atlases

struct TileAtlas {
  std::string system;
  int tile = 0, cols = 0, rows = 0, variants = 0, width = 0, height = 0;
  Bytes rgba;
  /** shade or color. */
  std::string mode;
};
struct PaintOptions {
  int tile = 16;
  double seed = 1, rough = 0.12, grow = 0, round = 0.7;
  bool rim = true;
  double shadow = 1;
};
/** One tile with nothing else painted: tile x tile RGBA, the texels it has in the atlas. */
Bytes paint_tile(std::string_view system, int index, const PaintOptions& options = {});
TileAtlas paint_tile_atlas(std::string_view system, const PaintOptions& options = {});
/** One tile a step. Drained, it's paint_tile_atlas. */
class TileAtlasSteps {
 public:
  TileAtlasSteps(std::string_view system, PaintOptions options);
  bool step();
  double progress() const;
  TileAtlas finish();

 private:
  PaintOptions options_;
  TileAtlas out_;
  int at_ = 0, count_ = 0;
};
/** Same system and options, same pointer, while anyone holds it. */
std::shared_ptr<const TileAtlas> shared_tile_atlas(std::string_view system, const PaintOptions& options = {});
Bytes save_tile_atlas(const TileAtlas& atlas);
TileAtlas load_tile_atlas(std::span<const std::uint8_t> bytes);

struct AtlasImage {
  int width = 0, height = 0;
  Bytes rgba;
};
struct SheetSpec {
  /** A system, or rpgmaker-a2. */
  std::string layout;
  double tile = 0;
  std::array<double, 2> at{0, 0};
  double variants = 1;
  std::vector<int> order;
};
std::array<int, 2> a2_quarter(int q, bool edge_v, bool edge_h, bool diag);
TileAtlas import_tile_atlas(const AtlasImage& image, const SheetSpec& spec);

// ---- the surface

constexpr int kMaxTileMaterials = 8;
/** flat, noise, speckle, cobble, ripple, tufts, stripes. */
int pattern_code(std::string_view pattern);

struct TileMaterialSpec {
  std::array<lit::Color, 4> ramp;
  std::string system = "blend";
  std::shared_ptr<const TileAtlas> atlas;
  std::string pattern = "noise";
  double scale = 1, rough = 0.22;
  bool rim = true;
  double shadow = 1;
};
struct TileSurfaceSpec {
  std::map<std::string, TileMaterialSpec> materials;
  double cell = 1;
  std::array<double, 2> origin{0, 0};
  double texels = 16;
  /** One height, or one per grid vertex. */
  std::variant<double, std::vector<float>> height = 0.0;
  std::function<bool(double, double)> clip;
  double roughness = 0.95;
};
/** One row of the surface's material table. */
struct TileLook {
  std::array<double, 4> a{0, 0, 0, 0}, b{0, 0, 0, 0}, c{1, 1, 1, 1};
};

/** What a surface draws, all plain: its mesh, material and shader patch are built from this. */
struct TileSurfaceData {
  double cell = 1, roughness = 0.95, time = 0;
  std::array<double, 2> origin{0, 0};
  int texels = 16, count = 0;
  std::array<TileLook, kMaxTileMaterials> looks;
  /** RGB, material * 4 + step. */
  std::array<std::array<double, 3>, kMaxTileMaterials * 4> ramp;
  std::vector<TileAtlas> atlases;
  /** One byte a texel, row by row; empty without a clip. */
  Bytes mask;
  std::shared_ptr<lit::Geometry> geometry;
};

class TileSurface {
 public:
  TileSurface(std::shared_ptr<TileGrid> grid, const TileSurfaceSpec& spec);
  TileGrid& grid() { return *grid_; }
  const TileSurfaceData& data() const { return data_; }
  const std::shared_ptr<lit::Mesh>& mesh() const { return mesh_; }
  const std::shared_ptr<lit::LitMaterial>& material() const { return material_; }
  const lit::ShaderPatch& patch() const { return patch_; }
  /** The cell texture's bytes as last uploaded. */
  const Bytes& uploaded() const { return cells_; }
  void update();
  void setRamp(const MaterialRef& material, const std::array<lit::Color, 4>& ramp);
  void setTime(double seconds);
  std::optional<std::string> materialAt(double x, double z) const;
  std::optional<std::array<int, 2>> cellAt(double x, double z) const;
  bool covers(double x, double z) const;
  /** Everything but the clip function, as plain bytes. */
  Bytes save() const;
  /** A saved surface, its clip passed again. */
  static TileSurface load(std::span<const std::uint8_t> bytes, std::function<bool(double, double)> clip = {});

 private:
  TileSurface(std::shared_ptr<TileGrid> grid, TileSurfaceData data, std::function<bool(double, double)> clip);
  void build();
  std::shared_ptr<TileGrid> grid_;
  TileSurfaceData data_;
  std::function<bool(double, double)> clip_;
  std::shared_ptr<lit::Mesh> mesh_;
  std::shared_ptr<lit::LitMaterial> material_;
  std::shared_ptr<lit::DataTexture> cell_texture_;
  lit::ShaderPatch patch_;
  Bytes cells_;
  std::optional<std::uint64_t> uploaded_;
};

// ---- parts

/** One named piece; id: the material's index, or the tile's index in its atlas. */
struct TilePart {
  std::string path, kind;
  int id = 0;
};
/** `<material>` per grid material, base first. */
std::vector<TilePart> grid_parts(const TileGrid& grid);
/** `<system>.tile[n]`, in atlas order. */
std::vector<TilePart> atlas_parts(const TileAtlas& atlas);

}  // namespace keel::tiles
