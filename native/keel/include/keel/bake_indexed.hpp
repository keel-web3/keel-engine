// Indexed sprites and depth sprites as data: packages/bake/src/indexed.ts (texels, heights, trimming), depth.ts (the one occlusion
// model), stages.ts (fall and construction clips), raycast.ts (rays against solids), soft.ts (the software baker) and sway.ts.
// renderIndexedSprites' GL half stays with the host: soft_bake is the headless baker.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "keel/bake_view.hpp"
#include "keel/sprite_store.hpp"

namespace keel {

// ---------------------------------------------------------------- indexed.ts

inline constexpr int kSlots = 32, kSlotMat = 0, kEmptyTexel = 0, kHeightSteps = 16;

struct Texel {
  int slot = 0;
  bool edge = false, behind = false;
  double shade = 0, u = 0, v = 0;
};

int encode_height(double texels);
double decode_height(int value);
int height_at(std::span<const std::uint8_t> plane, std::size_t i);
std::array<std::uint8_t, 4> encode_texel(const Texel& t);
std::optional<Texel> decode_texel(int r, int g, int b, int a);
BakeWorld slot_world(const BakeWorld& world);
BakedSprite trim_indexed(std::string key, std::span<const std::uint8_t> src, int src_width, int sx, int sy, int w, int h, double ox, double oy, bool top_down = false, std::span<const std::uint8_t> heights = {});

/** A design as the indexed bake sees it (IndexedSource & DesignSpec). A wrapped design shares the source it wraps. */
struct IndexedDesign {
  DesignSpec spec;
  std::function<std::shared_ptr<const BakeWorld>(std::string_view clip, int frame)> pose;
  std::optional<V3d> split;
};

// ---------------------------------------------------------------- depth.ts

enum class DepthAxis : std::uint8_t { view, ground };

/** The sprite shaders' share of depth.ts. */
std::string_view sprite_depth_glsl();
double depth_kappa(DepthAxis axis, double cp);
double point_depth(const PixelView& view, const V3d& p, DepthAxis axis = DepthAxis::view);
double anchor_b(const PixelView& view, const V3d& p);
double row_b(const PixelView& view, double row);
double texel_depth(const PixelView& view, const V3d& p, double row, double y, DepthAxis axis = DepthAxis::view, std::optional<double> anchor_depth = std::nullopt);
V3d pixel_point(const PixelView& view, double px, double py, double y);
std::array<double, 2> anchor_pixel(const PixelView& view, const V3d& p);

struct PickSprite {
  V3d at{};
  double w = 0, h = 0, ax = 0, ay = 0;
  std::span<const std::uint8_t> rgba, heights;  // heights empty: none
  bool indexed = true;
  double scale = 1;
};
struct SpriteTexel {
  double tx = 0, ty = 0, y = 0, depth = 0;
};

std::array<double, 4> sprite_rect(const PixelView& view, const PickSprite& s);
std::optional<SpriteTexel> sprite_texel_at(const PixelView& view, const PickSprite& s, double px, double py, DepthAxis axis = DepthAxis::view);
int pick_sprite(const PixelView& view, std::span<const PickSprite> sprites, double px, double py, DepthAxis axis = DepthAxis::view, const std::function<bool(double)>& hidden_by = {});
Bounds design_bounds(const BakeWorld& world);
Bounds placed_bounds(const Bounds& b, const V3d& at, double yaw = 0);
std::array<double, 4> bounds_rect(const PixelView& view, const Bounds& b);

enum class DepthTest : std::uint8_t { less_equal, greater, none };
enum class LayerSort : std::uint8_t { none, back_to_front };
struct OcclusionLayer {
  std::string_view name;
  DepthTest test = DepthTest::none;
  bool write = false;
  LayerSort sort = LayerSort::none;
};
std::span<const OcclusionLayer> occlusion_layers();
/** Throws on a name that isn't a layer. */
const OcclusionLayer& layer_of(std::string_view name);
inline bool overlay_shows(double visible_pixels, bool selected = false, bool own = false) { return visible_pixels > 0 || selected || own; }

// ---------------------------------------------------------------- stages.ts

double world_floor(const BakeWorld& w);
Bounds world_bounds(const BakeWorld& w);
BakeWorld cut_world(const BakeWorld& w, double cut);

struct FallOptions {
  std::string clip = "fall";
  double frames = 4;
  std::optional<std::string> from;
  bool side = false;
  double lie = 1.4;
};
enum class BuildMechanic : std::uint8_t { scaffold, grow, warp };
struct StageOptions {
  std::string clip = "stage";
  BuildMechanic mechanic = BuildMechanic::scaffold;
  int scaffold = 0;
  std::optional<int> accent;
  std::optional<std::string> from;
  std::vector<double> fractions{0, 0.3, 0.58, 0.84};
};
IndexedDesign with_fall(const IndexedDesign& source, const FallOptions& options = {});
IndexedDesign with_stages(const IndexedDesign& source, const StageOptions& options);

// ---------------------------------------------------------------- raycast.ts

double ray_box(const BakeBox& b, const V3d& o, const V3d& d);
double ray_wedge(const BakeBox& b, const V3d& o, const V3d& d);
double ray_capsule(const V3d& a, const V3d& b, double rad, const V3d& o, const V3d& d);
double raycast_world(const BakeWorld& world, const V3d& o, const V3d& d);
BakeWorld place_world(const BakeWorld& world, const V3d& at, double yaw = 0, double scale = 1);

// ---------------------------------------------------------------- soft.ts

struct SoftJob {
  std::string key, clip;
  int frame = 0;
  double angle = 0, pixels_per_metre = 1, pitch = 0;
};
struct SoftMaskOptions {
  double pixels_per_metre = 1, pitch = 0;
  int direction = 0, directions = 8;
  std::string style = "indexed";
};
struct SoftMask {
  int w = 0, h = 0;
  double ax = 0, ay = 0;
  std::vector<std::uint8_t> solid, slots;
};

BakedSprite soft_bake(const IndexedDesign& src, const SoftJob& job);
SoftMask soft_mask(const IndexedDesign& src, std::string_view clip, int frame, const SoftMaskOptions& options);

// ---------------------------------------------------------------- sway.ts

inline constexpr int kSwayInstanceFloats = 16;
struct SwayLike {
  double amp = 0, hz = 0, bend = 0, from = 0;
};
struct UnpackedSway {
  double amp_px = 0, from = 0, bend = 0, hz = 0;
};
struct SwayInstances {
  explicit SwayInstances(int capacity) : capacity(capacity), data(static_cast<std::size_t>(capacity) * kSwayInstanceFloats, 0.0f) {}
  int capacity = 0, count = 0;
  std::vector<float> data;
  bool push(double x, double y, double z, double u0, double v0, double w, double h, double ax, double ay, double layer, double look, double bias = 0, double scale = 1, double sway = 0, double lean = 0);
  void clear() { count = 0; }
};
double pack_sway(const SwayLike& sway, double height_px, double px_per_metre);
UnpackedSway unpack_sway(double p);
double sway_signal_of(double t, double hz, double phase);
double sway_shift_packed(double row_up, double height_px, double packed, double t, double phase, double gust = 1, double lean = 0);

}  // namespace keel
