// KEEL's live mesh renderer -- @keel-engine/bake drawMeshes (draw-mesh.ts), the renderer REDLINE races on -- on keel::gpu::Gfx,
// so on SDL3's GPU layer and on GL. The same passes, the same uniforms and the same shader math (its GLSL is generated from the engine's own strings:
// native/tools/meshpass/gen-shaders.mjs):
//
//   cull      the frustum keeps what the shot can see (cull.ts); a draw's LOD mesh stands in below a quarter pixel
//   shadow    the sun's depth map over the visible receivers and the casters upstream of them (shadow-view.ts)
//   pass 1    every mesh into a small G-buffer: slot, shade, surface uv / look, draw|part, contract depth, view depth /
//             anchor, tint, chunk, flags / octahedral normal, body space -- lit by the sun, its shadow and 16 lights
//   pass 2    one fullscreen draw paints the G-buffer through the looks into the caller's target: the palette ramps and
//             finishes, marks, decals, sheens, the dither screens (anchored), chunky pixels, the outline between parts,
//             mirrors, tints, fog, filters, weather -- and the contract depth, for whatever composites after
//   pass 3    bloom: light off the parts that burn, in their own shape (bloom.ts)
//
//   keel::gpu::MeshPass pass(gfx);
//   int car = pass.set_mesh("car", mesh);                 // a LookMesh, kept on the GPU
//   pass.set_looks(looks);                                // a LookTable's textures (looks.ts)
//   gfx.begin_frame();
//   pass.draw(target, keel::gpu::projection_of(shot, w, h), draws, style);       // outside any render pass
//   gfx.end_frame();
//
// Orientation: on SDL a target comes out top row first, as SDL shows it, unless it's bottom_up. On GL every target is bottom-up,
// as WebGL's own. Internally every intermediate target is laid out row for row as WebGL lays it out, so the G-buffer arithmetic is
// the browser's to the texel.
#pragma once

#include "keel/gpu/gfx.hpp"

#include <array>
#include <functional>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <variant>
#include <vector>

namespace keel::gpu {

using Vec3d = std::array<double, 3>;

// ---------------------------------------------------------------- data (mesh.ts, looks.ts)

/**
 * A look mesh (mesh.ts LookMesh): positions and normals (3 floats a vertex), [slot, u, v, part] a vertex, `bodies` the point's
 * place in the whole thing (0..1 each way), the triangles, and optionally per vertex metres above its facade face's foot.
 */
struct LookMesh {
  std::vector<float> positions, normals, attrs, bodies;
  std::vector<std::uint32_t> indices;
  std::vector<float> facade;  // empty: none (-1 everywhere)
};

/** A look table's textures (sprite-shaders.ts LookTextures: LookTable.palette(), paintTexture(), texture(), placeTexture(), decalTexture()). */
struct LookSet {
  struct Rgba8 {
    int width = 0, height = 0;
    std::vector<std::uint8_t> rgba;
  };
  struct Words {
    int width = 0, height = 0;
    std::vector<std::uint32_t> data;  // RGBA32UI, 4 a texel
  };
  Rgba8 palette;
  Words paints, looks;
  std::optional<Words> places;
  std::optional<Rgba8> decals;
};

// ---------------------------------------------------------------- shots (view.ts, project.ts)

/** keel/bake's pixel view: an orthographic camera at a pitch over the ground, a real pixel scale. */
struct PixelView {
  Vec3d center{0, 0, 0};
  double yaw = 0, pitch = 0.6, pixels_per_metre = 24;
  int width = 0, height = 0;
};
struct OrthoShot {
  Vec3d center{0, 0, 0};
  double yaw = 0, pitch = 0, k = 1;
};
struct PerspShot {
  Vec3d eye{0, 0, 0}, target{0, 0, 1};
  double fov = 1;
};
using Shot = std::variant<OrthoShot, PerspShot>;
struct ClipPlanes {
  std::optional<double> near, far;
};

/** project.ts Projection: a shot resolved for a W x H picture. */
struct Projection {
  bool persp = false;
  Vec3d origin{}, right{}, up{}, forward{};
  std::array<float, 16> clip{};  // world -> clip, column-major (GL's -w..w depth: the shaders remap it)
  double depth_range = 140;
  std::optional<double> clip_near, clip_far;
  double k = 1, tan_half_fov = 0;
  int width = 0, height = 0;
  /** Picture pixels (x right, y down from the top-left) and the contract depth 0..1. */
  std::array<double, 3> project(const Vec3d& p) const;
};

inline constexpr double kDepthRange = 140;  // project.ts DEPTH_RANGE
inline constexpr double kNear = 0.05;       // project.ts NEAR

OrthoShot shot_of_view(const PixelView& view);
Projection projection_of(const Shot& shot, int width, int height, double far = kDepthRange, std::optional<double> focal = {}, ClipPlanes clip = {});
/** The engine's default sun over the viewer's left shoulder (project.ts defaultMeshSun). */
Vec3d default_mesh_sun(const Projection& view, std::optional<double> yaw = {});
/** drawMeshes' first argument: a pixel view (resolved as the orthographic shot with range max(W, H) / k * 4) or a projection. */
using MeshView = std::variant<PixelView, Projection>;

// ---------------------------------------------------------------- draws and style (sprite-shaders.ts)

/** One draw (MeshDraw). Spans point at the caller's memory and must live until draw() returns. */
struct MeshDraw {
  int mesh = -1;  // set_mesh's id
  struct Lod {
    int mesh = -1;
    double error = 0;
  };
  std::optional<Lod> lod;
  std::array<float, 16> matrix{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};  // column-major (meshMatrix)
  int look = 0;
  std::optional<Vec3d> anchor;
  std::span<const float> parts;  // a pose: 16 floats a part (poseMatrices); empty: as made
  std::span<const float> glow;   // per slot, emission 0..1
  std::span<const float> bloom;  // per slot r, g, b, strength
  double owner = 0;
  int seam = 0;
  double chunk = 1;
  double light = 1, flash = 0, fade = 1;
  std::optional<std::array<double, 2>> wipe;
  std::optional<std::array<int, 2>> range;  // [offset, count] of the indices
  double snow = 1;
  bool fade_invert = false;
  bool marked = false;
};

struct MeshLight {
  Vec3d pos{};
  double radius = 1, intensity = 1;
  std::optional<Vec3d> dir;
  std::optional<double> cone;
  double tint = 0;   // 1-based tint ramp (0: none)
  double owner = 0;
};

struct MeshFog {
  std::array<double, 3> colour{};
  double near = 0, far = 1;
  std::optional<double> max, steps;
};

/** filters.ts: the cel and the ghost, and the ready looks by name. */
struct CelParams {
  std::optional<double> bands, terminator, hardness, specular, rim, rim_width, floor, fill, ink, ink_entry;
};
struct GhostParams {
  std::optional<double> body, edge, drain, entry, glitch, rate, ink, ink_entry;
};
struct MeshFilter {
  enum class Kind { cel, ghost } kind = Kind::cel;
  CelParams cel;
  GhostParams ghost;
};
/** "soft", "toon", "comic", "ghost" or "wraith" (filters.ts FILTERS); nullopt for an unknown name. */
std::optional<MeshFilter> filter_named(std::string_view name);

struct MeshWeather {
  std::optional<std::array<int, 2>> snow_ramp;
  std::optional<double> snow, wet, rain, time;
  struct Map {
    std::span<const std::uint8_t> data;  // RGBA8
    int width = 0, height = 0;
    std::array<double, 4> box{};
    std::array<double, 3> altitudes{};
    std::uint64_t version = 0;
  };
  std::optional<Map> map;
};

struct ShadowStyle {
  std::optional<double> strength, size;
  bool cull = true;
  /** Fit the map to what lies within this many metres of the view's origin, not to all that's shown: at planet scale one map over the whole cut has texels a kilometre wide. Beyond it nothing is shadowed. */
  std::optional<double> reach;
};

/** MeshStyle (with LayerStyle's screen, dither, outline, ditherAnchor, clear, depth, tie, ids, idBase). */
struct MeshStyle {
  std::optional<double> screen, dither, outline;
  bool dither_anchor_sprite = false;  // ditherAnchor "sprite"
  std::optional<std::array<double, 3>> clear;
  double clear_alpha = 1;  // the clear's alpha (0: a transparent picture, for a pass composited over another)
  bool depth_view = false;  // depth "view" (default "ground")
  /**
   * Run inside the G-buffer's pass before any mesh, for what's in front of the meshes but not drawn by this pass: draw it into the
   * pass's depth (clip depth, as the projection gives it) with zeros in the four colours. Those pixels then have no mesh to paint or bloom.
   */
  std::function<void(Gfx&)> before_meshes;
  std::optional<double> tie;
  bool ids = false;
  double id_base = 0;
  bool lod = true;
  std::optional<Vec3d> sun;
  std::optional<double> ambient;
  std::vector<MeshLight> lights;
  std::optional<double> gap;
  bool cull = true;
  std::optional<ShadowStyle> shadows = ShadowStyle{};  // nullopt: shadows false
  std::optional<double> mirror;
  std::optional<double> bloom;
  bool bloom_scissor = true, bloom_cache = true, bloom_separable = false;
  std::vector<std::array<int, 2>> tints;
  std::optional<MeshFog> fog;
  std::optional<MeshFilter> filter, mark_filter;
  std::optional<double> time;
  std::optional<MeshWeather> weather;
};

struct MeshStats {
  int meshes = 0, drawn = 0, culled = 0;
  double triangles = 0;
  int bloom_pixels = 0, reduced = 0, shadow_drawn = 0;
  double shadow_triangles = 0;
};

/**
 * What request_pick found at a pixel, as the G-buffer stored it. `hit` false: no mesh of that frame there, whatever the picture shows.
 * The G-buffer holds meshes alone, so a pick goes through volumes, particles and sprites, and what a before_meshes callback drew reads as empty.
 */
struct MeshPick {
  std::uint64_t ticket = 0;  // request_pick's
  int x = 0, y = 0;          // as asked
  bool hit = false;
  bool failed = false;  // the GPU read failed: nothing else here means anything
  int look = -1;
  /**
   * The index in the `draws` list passed to that draw(), or -1 when it can't be known: the G-buffer has 16 bits of it, so past 65536
   * visible draws ids repeat. Draws sharing a `seam` all store one id, so for those this is the first of the seam that survived
   * culling, not necessarily the one under the pixel: see `seam`.
   */
  int draw = -1;
  /** The vertex's part number (LookMesh attrs), low 16 bits: of the mesh actually drawn, which may be the draw's lod. */
  int part = -1;
  float view_depth = 0;  // metres along the view's forward axis
  /** The draw's seam, 0 for none. Non-zero: `draw` names the seam, `look` and `part` the draw really under the pixel. */
  int seam = 0;
};

/**
 * Where pass 2 paints: the caller's colour texture (any colour-target format) and optionally its depth, which pass 2 tests
 * and writes with the contract depth (LEQUAL) so later passes composite against the meshes -- the canvas's own depth buffer
 * in the browser. Without one the pass keeps its own (cleared with `clear`, kept between calls otherwise, as a canvas's is).
 */
struct MeshTarget {
  Texture colour = nullptr;
  Format format = Format::rgba8;
  Texture depth = nullptr;
  Format depth_format = Format::depth32f;
  int width = 0, height = 0;
  /**
   * Its rows are WebGL's (bottom row first) rather than SDL's. Every pass then rasterizes exactly as the browser's canvas
   * does, down to which pixel a primitive's edge through a pixel centre lands on (a particle streak's head row): drawn in
   * the other orientation, a top edge becomes a bottom one and the rasterizer's top-left rule keeps the other pixel.
   * MeshPass::picture() makes one and present() shows it in a target. On GL every target is one, whatever this says.
   */
  bool bottom_up = false;
};

// ---------------------------------------------------------------- volumes (bake volumes.ts), particles (@keel-engine/particles gpu.ts)

/** Floats per volume (VolumeInstances): x, y, z, radius, kind, seed, age (0..1), ramp base, ramp length, light. */
inline constexpr int kVolumeFloats = 10;
/** VOLUME_KIND. */
enum class VolumeKind { smoke = 0, fire = 1, dust = 2, energy = 3, glow = 4 };
/** VolumeStyle: how drawVolumes draws. */
struct VolumeStyle {
  std::optional<double> time, screen, density, steps, tie;
  std::optional<Vec3d> sun;
  bool depth_view = false;  // depth "view" (default "ground")
};

/** The particle renderer's view (gpu.ts draw's): a pixel view's axes, or with `eye` a perspective camera. */
struct ParticleCamera {
  Vec3d center{}, right{1, 0, 0}, up{0, 1, 0}, forward{0, 0, 1};
  double pixels_per_metre = 1;
  int width = 0, height = 0;
  std::optional<Vec3d> eye;
  std::optional<double> fov, near, far;
  bool contract = false;  // perspective depth by the mesh pass's contract (project.ts)
};
/**
 * A particle pool as the renderer reads it: its style table (pool.styles: kMaxStyles x kStyleWidth texels, RGBA32F, ramp base
 * and length filled from the palette by `ramps`, each style's ramp name) and its slots' four state texels (16 floats a slot:
 * p0, segment start; v0, life; drift, freeze; style, random byte, size scale x16, birth -- times relative to `now`'s base).
 */
struct ParticleFrame {
  std::span<const float> styles;
  std::span<const std::string> ramps;
  std::span<const float> slots;
  int count = 0;      // slots drawn (the pool's high water)
  double now = 0;     // pool.time + ahead - base
  double flow = 0;    // (pool.time + ahead) % kFlowPeriod
};

namespace detail {
enum class UniformType : std::uint8_t { f1, f2, f3, f4, i1, i2, i3, i4, u1, u2, u3, u4, m3, m4 };
struct UniformField {
  const char* name;
  UniformType type;
  int count, offset, stride;
};
struct ShaderReflection {
  const char* name;
  int block_size;
  const UniformField* fields;
  int field_count;
  const char* const* samplers;
  int sampler_count;
};
/** The generated layout of one embedded keelmesh_* shader (src/mesh_pass_shaders.cpp), or nullptr. */
const ShaderReflection* mesh_shader(std::string_view name);
/** The same for the live GLSL ES 3.00 set (src/mesh_pass_gles.cpp): its own layouts, with no kFlip. */
const ShaderReflection* gles_mesh_shader(std::string_view name);
inline constexpr int kMeshSlots = 32, kMeshLights = 16, kBloomReach = 6, kBloomTile = 16, kBloomReduce = 4;
inline constexpr int kCurveSamples = 32, kMaxStyles = 256, kStyleWidth = kCurveSamples + 4, kSpriteCell = 8, kStateWidth = 1024, kPaletteRow = 4096;
inline constexpr double kFlowPeriod = 4096;
struct Uniforms;
}  // namespace detail

class MeshPass {
 public:
  /** Builds the pipelines lazily per target format. `gfx` must outlive the pass. */
  explicit MeshPass(Gfx& gfx);
  MeshPass(const MeshPass&) = delete;
  MeshPass& operator=(const MeshPass&) = delete;
  ~MeshPass();

  /** setMesh: keep a mesh on the GPU under a key (an empty mesh removes it). Returns its id for MeshDraw.mesh (-1 removed). */
  int set_mesh(std::string_view key, const LookMesh& mesh);
  void remove_mesh(std::string_view key);
  /** The id a key was given, or -1. */
  int mesh_id(std::string_view key) const;
  /** setLooks: the look table's textures. */
  void set_looks(const LookSet& looks);

  /**
   * drawMeshes. Records its uploads and render passes into the open frame, so it must be called outside any render pass.
   * Returns false (and logs) when it cannot draw (no looks yet, a pipeline failed).
   */
  bool draw(const MeshTarget& target, const MeshView& view, std::span<const MeshDraw> draws, const MeshStyle& style = {});

  /**
   * drawVolumes: puffs of smoke, fire and dust ray-marched through curl-warped noise, cut to the look palette's ramps through
   * the dither screen, depth-tested against (and writing) the target's depth -- after draw(), as KEEL draws them.
   */
  bool draw_volumes(const MeshTarget& target, const MeshView& view, std::span<const float> volumes, const VolumeStyle& style = {});

  /** The particle renderer's palette (setPalette): colours (r, g, b bytes) and ramps by name (base, length). */
  void set_particle_palette(std::span<const std::array<std::uint8_t, 3>> colours, std::span<const std::pair<std::string, std::array<int, 2>>> ramps);
  /** createParticleRenderer's draw: every slot as a pixel-art speck, disc, sprite or streak, depth-tested -- after draw(). */
  bool draw_particles(const MeshTarget& target, const ParticleCamera& camera, const ParticleFrame& frame);

  /** A picture owned by the pass, laid out as WebGL's (bottom_up): draw a frame's passes into it, then present() it. */
  MeshTarget picture(int width, int height);
  /** Shows a bottom-up picture in a target of the same size (on SDL a vertical-flip blit), outside any render pass. */
  void present(const MeshTarget& picture, Texture into);
  /** A target's colour in memory: R, G, B, A bytes, the picture's top row first. Waits for the GPU. */
  bool read(const MeshTarget& target, std::vector<std::uint8_t>& out);

  /**
   * Asks what the last draw() put at a picture pixel (top-left origin, as the picture is shown, on any target), without waiting.
   * Outside any render pass, before or after end_frame. Returns a ticket, or 0 when it can't: no draw() succeeded, the pixel is
   * outside that picture, 16 are in flight, or on SDL the frame is the caller's command buffer (sdl_use_command_buffer). A draw()
   * that showed nothing drew no G-buffer, so its picks come back empty.
   */
  std::uint64_t request_pick(int x, int y);
  /**
   * Never waits. True fills `result` with the oldest pick that's finished, in the order they were asked; false means nothing yet.
   * A request keeps its own copy of that draw()'s table, and the read is already queued, so later frames, a resize, the G-buffer
   * being recycled and the caller's `draws` going away don't change the answer. On SDL a pick asked inside a frame waits for
   * end_frame; under WebGL for the page to return to the event loop. Destroying the pass drops those left.
   */
  bool poll_pick(MeshPick& result);

  /**
   * Pixel sprites (a specimen drawn by keel/sprite.hpp, the cartridge's art compiler) placed after draw() as KEEL places its
   * particles: each a whole-pixel rectangle of the target (top row first, x y w h in target pixels; w and h its texture's
   * size, so one texel is one pixel), at `depth` (its anchor's forward distance from the eye, over `range` as the meshes'
   * depth), tested against and writing the target's depth. Transparent texels are skipped. Outside any render pass.
   */
  struct SpriteDraw {
    Texture texture = nullptr;
    float x = 0, y = 0, w = 0, h = 0;
    double depth = 0;
  };
  bool draw_sprites(const MeshTarget& target, std::span<const SpriteDraw> sprites, double range = 1000);

  const MeshStats& stats() const { return stats_; }

 private:
  struct Gpu;
  Gpu* g_;
  MeshStats stats_{};
};

}  // namespace keel::gpu
