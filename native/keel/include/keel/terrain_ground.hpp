// The ground baker, its plan, tilesets and the data a GPU ground needs: packages/terrain ground.ts, ground-bake.ts, tileset.ts and
// ground-gpu-data.ts. A chunk's faces are rasterised once from the game's pixel view into a layer of palette indices and depths.
//
// Parts. What the TypeScript targets by name is a face or a decal, so those are the ground's parts, each a 32-bit id local to its
// chunk (so it survives instancing and an origin): [kind:4][sub:4][lj:12][li:12], with li, lj counted from the chunk's corner less
// the apron as GPU texels are. An extra is kind 5 and its place in the list; a decal is kind 7, its DecalKind and its cell counted
// from the layer's first. A mesh carries an id a vertex, a layer an id a texel; GroundParts turns one into its full path.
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
#include <utility>
#include <vector>

#include "keel/bake_stream.hpp"
#include "keel/sprite_store.hpp"
#include "keel/terrain.hpp"
#include "keel/terrain_autotile.hpp"
#include "keel/terrain_palette.hpp"

namespace keel::terrain {

// ---------------------------------------------------------------- the view

struct GroundView {
  double yaw = 0, pitch = 0, pixels_per_metre = 0;
};
using V3 = std::array<double, 3>;
struct ViewAxes {
  V3 right{}, up{}, forward{};
  double k = 0, sy = 0, cy = 0, sp = 0, cp = 0;
};
ViewAxes view_axes(const GroundView& view);
std::array<double, 2> global_pixel(const ViewAxes& a, const V3& p);
double ground_depth(const ViewAxes& a, double x, double z);
V3 sprite_position(const ViewAxes& a, const V3& p, double footprint = 0);
double footprint_toward(const ViewAxes& a, double hx, double hz, double yaw = 0);

// ---------------------------------------------------------------- style

enum class GroundStyleName : std::uint8_t { pixel, voxel, custom };
enum class TexelKind : std::uint8_t { top = 1, side, water, fall, extra };

struct TexelInfo {
  TexelKind kind = TexelKind::top;
  std::string_view material;
  double x = 0, y = 0, z = 0, light = 0;
  int tile = 0;
  std::string_view ramp;
  double t = 0;
};
struct PaintAnswer {
  std::string ramp;
  double t = 0;
};
using GroundPainter = std::function<std::optional<PaintAnswer>(const TexelInfo&)>;

struct GroundStyle {
  GroundStyleName name = GroundStyleName::pixel;
  std::optional<int> screen;  // 0, 2, 4, 8
  std::optional<double> dither, outline, gap;
  std::optional<int> voxels;
  GroundPainter paint;
  std::optional<bool> decks;
  std::optional<std::string> id;
};
std::string ground_style_key(const GroundStyle& s);

// ---------------------------------------------------------------- what's drawn

struct GroundExtra {
  V3 c{}, h{};
  std::optional<double> yaw;
  bool wedge = false;
  std::optional<double> lo;
  std::string mat;
};

enum class PartKind : std::uint8_t { top = 1, side, water, fall, extra, deck, decal };
inline constexpr std::uint32_t kNoPart = 0;
inline constexpr int kGpuApron = 2;
constexpr std::uint32_t part_id(PartKind kind, int sub, int li, int lj) {
  return (static_cast<std::uint32_t>(kind) << 28) | (static_cast<std::uint32_t>(sub & 15) << 24) | (static_cast<std::uint32_t>(lj & 0xfff) << 12) | static_cast<std::uint32_t>(li & 0xfff);
}
constexpr std::uint32_t extra_part(int n) { return (static_cast<std::uint32_t>(PartKind::extra) << 28) | static_cast<std::uint32_t>(n); }
constexpr PartKind kind_of_part(std::uint32_t id) { return static_cast<PartKind>(id >> 28); }

/** The names of a chunk's parts, apart from its geometry. */
struct GroundParts {
  int chunk = 0, i0 = 0, j0 = 0, oi = 0, oj = 0, cx0 = 0, cy0 = 0;
  /** The ids present, ascending. */
  std::vector<std::uint32_t> ids;
  /** chunk[c].tile[i,j].top, .side.n, .water, .fall.e, .deck, .rail[n], .post[n]; chunk[c].extra[n]; chunk[c].tufts[cx,cy]. Tiles are world tiles. */
  std::string path(std::uint32_t id) const;
};

struct LayerStats {
  int faces = 0, texels = 0, covered = 0;
};
struct GroundLayer {
  int chunk = 0, w = 0, h = 0;
  double gx0 = 0, gy0 = 0;
  /** What the sprite cache holds: per texel palette index + 1 (u16 LE; 0 empty), depth code (u16). The layer's bytes are the sprite's. */
  std::shared_ptr<const BakedSprite> sprite;
  double depth_ref = 0, depth_step = 0;
  LayerStats stats;
  /** Per texel: the part it shows. Empty on a layer that came back from a sprite. */
  std::vector<std::uint32_t> part;
  GroundParts parts;
  const std::vector<std::uint8_t>& data() const { return sprite->rgba; }
  /** The part at a texel, whatever scale the layer was baked at. */
  std::uint32_t part_at(int x, int y) const;
};

struct ChunkBakeInput {
  const Terrain* terrain = nullptr;
  const AutoTiles* auto_tiles = nullptr;
  int chunk = 0;
  GroundView view;
  const GroundPalette* palette = nullptr;
  const GroundStyle* style = nullptr;
  std::vector<GroundExtra> extras;
  int seed = 0;
  const GroundSurface* surface = nullptr;
  std::array<int, 2> origin{0, 0};
  std::optional<std::array<int, 4>> rect;
  /** Only this part's texels: the same bytes there as the whole layer has, zero elsewhere. */
  std::optional<std::uint32_t> only;
  /** The key the layer's sprite goes by. */
  std::string key;
};

/** A chunk bake, a slice at a time. */
class ChunkBakeJob {
 public:
  explicit ChunkBakeJob(ChunkBakeInput input);
  ~ChunkBakeJob();
  ChunkBakeJob(const ChunkBakeJob&) = delete;
  ChunkBakeJob& operator=(const ChunkBakeJob&) = delete;
  /** Work through up to `units` faces or rows; true when done. */
  bool step(int units = 64);
  bool done() const;
  double progress() const;
  /** After done; throws before. */
  GroundLayer result() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};
GroundLayer bake_chunk(ChunkBakeInput input);

double depth_step_of(const Terrain& t);
double depth_ref_of(const Terrain& t, int chunk, const ViewAxes& a);

std::vector<std::uint8_t> save_layer(const GroundLayer& layer);
GroundLayer load_layer(std::span<const std::uint8_t> bytes);

struct ComposeOptions {
  int width = 0, height = 0;
  double gx = 0, gy = 0, time = 0;
  std::array<int, 3> clear{0, 0, 0};
};
struct Composed {
  std::vector<std::uint8_t> rgba;
  std::vector<float> depth;
  std::vector<std::int32_t> index;
};
/** Layers into an RGBA picture on the CPU, depth-tested per texel as the ground shader does. */
Composed compose_ground(std::span<const GroundLayer* const> layers, const GroundPalette& palette, const ComposeOptions& options);

// ---------------------------------------------------------------- ground-bake.ts

double tier_priority(BakeTier tier, double p);

struct GroundJob : SpriteJob {
  int chunk = 0;
  std::uint32_t hash = 0;
  double yaw = 0;
};
std::string ground_key(const Terrain& t, int chunk, const GroundView& view, const GroundStyle& style, std::string_view palette_key, std::string_view extras_key = "", std::string_view surface_key = "");
std::string surface_chunk_key(const Terrain& t, int chunk, const GroundSurface* surface);
GroundJob ground_job(const Terrain& t, int chunk, const GroundView& view, const GroundStyle& style, std::string_view palette_key, std::string_view extras_key = "", std::string_view surface_key = "");

struct ChunkNear {
  int chunk = 0;
  double dist = 0;
  int ring = 0;
};
std::vector<ChunkNear> chunks_in(const Terrain& t, const std::array<double, 4>& rect, int pad = 0, std::optional<std::array<double, 2>> from = std::nullopt);
double ground_priority(double dist, int ring);

struct PlanView : GroundView {
  V3 center{};
  double width = 0, height = 0;
};
std::array<double, 4> ground_rect_for(const PlanView& view, double lo, double hi);

/** The layer's own bytes when the key is the one it was baked under. */
std::shared_ptr<const BakedSprite> sprite_of_layer(const std::string& key, const GroundLayer& layer);
GroundLayer layer_of_sprite(const Terrain& t, std::shared_ptr<const BakedSprite> sprite, int chunk, const GroundView& view);

struct LayerToDraw {
  std::string key;
  std::shared_ptr<const GroundLayer> layer;
  int chunk = 0;
  double k = 0;
};
struct GroundBakerOptions {
  Terrain* terrain = nullptr;
  std::shared_ptr<const GroundPalette> palette;
  GroundStyle style;
  std::function<std::vector<GroundExtra>(int chunk)> extras;
  std::function<std::string(int chunk)> extras_key;
  std::shared_ptr<SpriteCache> cache;  // null: a new one
  int prefetch = 1, keep_scales = 2, seed = 0;
  std::shared_ptr<const GroundSurface> surface;
  std::optional<double> floor;
};
struct BakerStats {
  int baked = 0, queued = 0, layers = 0;
  double bytes = 0;
};

class GroundBaker {
 public:
  explicit GroundBaker(GroundBakerOptions options);
  ~GroundBaker();
  GroundBaker(const GroundBaker&) = delete;
  GroundBaker& operator=(const GroundBaker&) = delete;
  SpriteCache& cache();
  BakeQueue<GroundJob>& queue();
  const AutoTiles& auto_tiles() const;
  void set_style(GroundStyle style);
  void set_surface(std::shared_ptr<const GroundSurface> surface);
  void set_palette(std::shared_ptr<const GroundPalette> palette);
  /** Enqueue what's missing, prioritise what's visible: the visible chunks. */
  std::vector<int> plan(const PlanView& view);
  /** Work for up to `ms` milliseconds, at least a slice: layers finished. */
  int bake(double ms);
  /** Work through `units` faces or rows and stop: layers finished. */
  int bake_units(int units);
  std::vector<LayerToDraw> layers() const;
  bool ready() const;
  bool covered() const;
  BakerStats stats() const;
  void refresh();
  void refresh(const std::array<int, 4>& rect);
  int bake_floor(const GroundView& view);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

/** One layer for one key, seed and part, whoever asks, while someone holds it. */
std::shared_ptr<const GroundLayer> shared_ground_layer(const ChunkBakeInput& input);

std::string extras_hash(std::span<const GroundExtra> list);

// ---------------------------------------------------------------- tileset.ts

enum class TilesetLayout : std::uint8_t { blob47, wang16, rpgmaker_a2 };
struct TilesetMaterial {
  std::string type;
  std::array<int, 2> at{};
  std::optional<std::string> over;
  std::optional<int> variants;
};
struct TilesetRules {
  std::string id;
  TilesetLayout layout = TilesetLayout::blob47;
  int tile = 0;
  std::vector<TilesetMaterial> materials;
};
struct TilesetImage {
  int width = 0, height = 0;
  std::span<const std::uint8_t> rgba;
};
class Tileset {
 public:
  TilesetRules rules;
  int tile = 0;
  std::vector<RGB> colours;
  std::string ramp;
  std::vector<std::string> materials;
  /** A material's composed tile for a raw neighbour mask: empty when there is none. 255 (65535 with more than 255 colours) is see-through. */
  std::span<const std::uint16_t> tile_for(std::string_view type, int mask, int variant = 0) const;
  /** Every tile of a material, for a variant, in BLOB47 order. */
  const std::vector<std::vector<std::uint16_t>>* tiles_of(std::string_view type) const;

 private:
  friend Tileset import_tileset(const TilesetImage& image, const TilesetRules& rules);
  std::map<std::string, std::vector<std::vector<std::uint16_t>>, std::less<>> tiles_;
};
std::array<int, 2> a2_quarter(int q, bool edge_v, bool edge_h, bool diag);
Tileset import_tileset(const TilesetImage& image, const TilesetRules& rules);
int wang_index(int mask);
GroundPalette tileset_palette(const GroundPalette& base, const Tileset& ts);
GroundPainter tileset_painter(std::shared_ptr<const Tileset> ts, const Terrain& t, std::array<int, 2> origin = {0, 0});
GroundStyle tileset_style(std::shared_ptr<const Tileset> ts, const Terrain& t, std::array<int, 2> origin = {0, 0});

// ---------------------------------------------------------------- ground-gpu-data.ts

struct GpuChunkInput {
  const Terrain* terrain = nullptr;
  const AutoTiles* auto_tiles = nullptr;  // null: computed for the terrain
  int chunk = 0;
  std::optional<std::array<int, 4>> rect;
  std::array<int, 2> origin{0, 0};
  const GroundSurface* surface = nullptr;
  std::vector<GroundExtra> extras;
  bool decks = true;
  int seed = 0;
};
struct GpuTileData {
  std::vector<std::uint32_t> texels;
  int tw = 0, th = 0, dw = 0, dd = 0, i0 = 0, j0 = 0;
  std::uint32_t hash = 0;
};
struct GpuChunkData {
  GpuTileData tiles;
  /** Per vertex: x y z from `anchor`, nx ny nz. */
  std::vector<float> vertices;
  /** Per vertex: kind | dir << 4 | material << 8, and the tile as i | j << 16. */
  std::vector<std::uint32_t> info;
  /** Per vertex: the part it belongs to. */
  std::vector<std::uint32_t> part;
  GroundParts parts;
  int count = 0;
  V3 anchor{};
  std::vector<std::string> materials;
  std::array<int, 2> size{}, origin{};
  std::array<int, 4> rect{};
  std::array<double, 6> bounds{};
};
GpuTileData gpu_tile_data(const GpuChunkInput& input, const AutoTiles* auto_tiles = nullptr);
GpuChunkData gpu_chunk_data(const GpuChunkInput& input);
/** One part's triangles alone: the bits the whole mesh has for it, and no tiles. */
GpuChunkData gpu_part_mesh(const GpuChunkInput& input, std::uint32_t id);
std::vector<std::uint8_t> save_gpu_chunk(const GpuChunkData& data);
GpuChunkData load_gpu_chunk(std::span<const std::uint8_t> bytes);

}  // namespace keel::terrain
