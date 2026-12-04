// Views and what a frame may skip: packages/bake/src/view.ts, project.ts, cull.ts, draw-bounds.ts, screen-bounds.ts, mesh-lod.ts,
// shader-lod.ts, shadow-mesh-lod.ts, shadow-view.ts, grid.ts, fx.ts and filters.ts. Pure maths, shared by every pass.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "keel/mesh.hpp"
#include "keel/sprite_store.hpp"

namespace keel {

using Span = std::span<const double>;

// ---------------------------------------------------------------- view.ts

struct PixelViewSpec {
  V3d center{};
  double yaw = 0, pitch = 0, pixels_per_metre = 1, width = 0, height = 0;
};

struct PixelView : PixelViewSpec {
  V3d right{}, up{}, forward{};
  V3d project(const V3d& p) const;
  V3d ground(double px, double py) const;
  std::array<double, 4> ground_rect(double pad = 0) const;
};

PixelView pixel_view(const PixelViewSpec& spec);

// ---------------------------------------------------------------- project.ts

inline constexpr double kDepthRange = 140, kNear = 0.05;

struct Shot {
  bool persp = false;
  V3d center{};  // ortho
  double yaw = 0, pitch = 0, k = 1;
  V3d eye{}, target{};  // persp
  double fov = 1;
};

struct ClipPlanes {
  std::optional<double> near_plane, far_plane;
};

struct Axes {
  V3d right{}, up{}, forward{};
};

struct Projection {
  bool persp = false;
  V3d origin{}, right{}, up{}, forward{};
  std::array<float, 16> clip{};
  double depth_range = kDepthRange;
  std::optional<double> clip_near, clip_far;
  double k = 1, tan_half_fov = 0, width = 0, height = 0;
  V3d project(const V3d& p) const;
  std::array<double, 2> anchor_pixel(const V3d& p) const;
};

Axes axes_of(const Shot& shot);
Projection projection_of(const Shot& shot, double width, double height, double far_plane = kDepthRange, std::optional<double> focal = std::nullopt, const ClipPlanes* clip = nullptr);
/** yaw: default atan2(forward x, forward z). Host maths: this is what the TS draws with. */
V3d default_mesh_sun(const Projection& view);
V3d default_mesh_sun(const Projection& view, double yaw);
Shot shot_of_view(const PixelView& view);
double ortho_depth_range(const PixelView& view, double scene_top, double margin = 20);

// ---------------------------------------------------------------- cull.ts

using Planes = std::array<float, 24>;
struct PlacedBox {
  Span lo, hi, m;
};

Planes frustum_of(const Projection& p);
std::array<float, 24> box_corners(Span lo, Span hi, Span m);
bool visible(const Planes& planes, Span lo, Span hi, Span m, double pad = 0);
std::array<float, 6> bounds_of(std::span<const PlacedBox> items);

// ---------------------------------------------------------------- draw-bounds.ts, screen-bounds.ts

using PartBounds = std::vector<std::pair<int, Bounds>>;  // first seen first
PartBounds part_bounds(const LookMesh& mesh);
Bounds transformed_bounds(const Bounds& b, Span m, std::size_t offset = 0);
Bounds posed_bounds(const PartBounds& parts, std::span<const float> matrices);
std::array<double, 4> screen_bounds(const Projection& view, Span lo, Span hi, Span model, double pad = 0);

// ---------------------------------------------------------------- mesh-lod.ts, shader-lod.ts, shadow-mesh-lod.ts, shadow-view.ts

struct ShadowError {
  double pixels = 0, depth = 0;
};
struct ShadowBox {
  Bounds bounds{};
  std::array<double, 16> matrix{};
};
struct ShadowView {
  std::array<float, 16> matrix{};
  std::vector<std::size_t> casters;  // indices into the candidates
};

double projected_mesh_error(const Projection& view, Span lo, Span hi, Span model, double error);
bool shader_lod_footprint_eligible(const Projection& view, Span lo, Span hi, Span model, double max_pixels = 24);
bool shader_lod_eligible(const Projection& view, Span lo, Span hi, Span model, double error, double max_pixels = 24);
ShadowError shadow_mesh_error(Span light, Span model, Span lo, Span hi, double error, double size);
std::optional<ShadowView> shadow_view(std::span<const ShadowBox> receivers, std::span<const ShadowBox> candidates, const V3d& sun, double size, bool cull = true);

// ---------------------------------------------------------------- grid.ts

struct GridOptions {
  double cell = 1;
  int capacity = 0;
};

/** A spatial hash on the ground: ids in cells, chained through flat arrays, moved without allocating. */
class Grid {
 public:
  explicit Grid(const GridOptions& options);
  void set(int id, double x, double z, double r = 0);
  void remove(int id);
  bool has(int id) const;
  void near(double x, double z, double radius, std::vector<int>& out) const;
  void rect(double x0, double z0, double x1, double z1, std::vector<int>& out) const;
  int nearest(double x, double z, double max_radius, const std::function<bool(int)>& accept = {}) const;
  int size() const { return count_; }
  void clear();

 private:
  template <class Visit>
  void scan(double x0, double z0, double x1, double z1, Visit visit) const;
  std::int32_t hash(double x, double z) const;
  void unlink(int id);
  void link(int id, std::int32_t b);
  double cell_, inv_;
  int capacity_;
  std::int32_t mask_;
  std::vector<std::int32_t> head_, next_, prev_, bucket_of_, cx_, cz_;
  std::vector<double> px_, pz_, pr_;
  int count_ = 0;
  double max_r_ = 0;
};

// ---------------------------------------------------------------- fx.ts

inline constexpr double kFlashWhite = 0.7;
struct Fx {
  double flash = 0, dissolve = 0;
};
double pack_fx(double flash, double dissolve);
Fx unpack_fx(double v);
double fx_index(double idx, double len, double flash, bool edge = false);
bool fx_dropped(int x, int y, double dissolve);

// ---------------------------------------------------------------- filters.ts

struct CelParams {
  std::optional<double> bands, terminator, hardness, specular, rim, rim_width, floor, fill, ink, ink_entry;
};
struct GhostParams {
  std::optional<double> body, edge, drain, entry, glitch, rate, ink, ink_entry;
};
enum class FilterKind : std::uint8_t { cel = 1, ghost = 2 };
struct MeshFilter {
  FilterKind kind = FilterKind::cel;
  std::optional<CelParams> cel;
  std::optional<GhostParams> ghost;
};
struct FilterUniforms {
  int kind = 0;
  std::array<double, 4> a{0, 0.5, 1, 0}, b{0, 1, -1, 0}, c{0, 0, 0, 0};
};

/** FILTERS by name: soft, toon, comic, ghost, wraith. Throws on any other. */
const MeshFilter& filter_named(std::string_view name);
/** The names in table order. */
std::span<const std::string_view> filter_names();
FilterUniforms filter_uniforms(const MeshFilter& filter);
/** filter_uniforms(nothing): the painted look. */
inline FilterUniforms filter_off() { return {}; }

}  // namespace keel
