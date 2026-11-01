// Specimen sprites: KEEL's packages/bake/src/specimen-sprite.ts (materialLight, SPRITE_LOOK, SPRITE_CAMERA, spriteFraming,
// specimenSprite) and specimen-volumes.ts (paintVolumes) -- the art compiler behind the CRUCIBLE cartridge's specimens, which
// draws them at size 32. Natively the same renderer runs live, at any square cell, every frame.
//
// WHAT IT DRAWS. A four-tone raster of one compiled specimen, in one turntable camera per clip: the lowest body pixel rests on
// a shared shelf line and the zoom is solved from the pixels the clip actually draws (meshes, flame and vapour volumes), so
// effects never shrink the body by more than a set share. The light is real: smooth normals under one key light, a shadow map
// for self-shadowing and a cast shadow on the ground plane that changes with every view and pose -- then lowered to four tones
// through screens (dither.hpp): bodies a blue-noise stipple (or the screen their finish asks for), particles a Bayer fade,
// cast shadows a diagonal hatch. Ink outlines every silhouette; internal contours ink where one part passes in front of
// another and drop a band at a crease. Particles and matter volumes are depth-tested in the same camera.
//
// PIXELS. 0 empty, 1 ink, 2 mid, 3 light; `shades` marks quiet gray matter (smoke 1..3 by density, cast shadow 1) over those.
//
// EXACT. Every function here gives the TypeScript's bytes: specimen_sprite(program, seed, phase, view, views, size) is
// specimenSprite's pixels and shades to the bit (test/specimen/test_sprite.cpp, against native/vectors/sprites.json: every
// catalogue object, sizes 32 and 64, several views and phases, every material screen, the look's switches). Same operations in
// the same order on doubles (float32 where the TypeScript stores in a Float32Array), V8's own Math.* (keel/jsmath.hpp); the
// optimisations (sprite.cpp lists them) only skip work whose result is overwritten or never read.
//
// LIVE USE. Compile once (compile_object). Measure once (measure_sprite renders every view and phase of the clip on a large
// canvas: a tenth of a second or so, the expensive call -- keep it; it does not depend on the cell size), fit it to each cell
// size you draw at (sprite_framing from the measure: microseconds), then draw with a SpriteScratch: once it has drawn the clip's
// largest frame at the largest size, nothing is allocated. Two KEEL native extensions, both off by default, for big devices:
//
//   SpriteLook::levels    more tones: L non-ink tones instead of 2 (2 is the cartridge, bit for bit)
//   specimen_sprite_at    continuous animation: any time in the loop and any yaw, not one of the 16 baked frames and N views
//
// Neither exists in the TypeScript; with levels = 2 and the baked frames, every output is the TypeScript's.
#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "keel/dither.hpp"
#include "keel/program.hpp"
#include "keel/specimen.hpp"

namespace keel {

/** The turntable camera of a clip (SpriteCamera). */
struct SpriteCamera {
  double pitch = .34;   // radians, looking down
  double margin = 1;    // empty pixels kept at the cell's edge
  double effects = .2;  // how much effects (flames, vapour, particles) may shrink the body to fit
};
/** SPRITE_CAMERA: the shared shelf camera -- 0.34 rad pitch, one empty edge pixel, effects may shrink the body by 20%. */
inline constexpr SpriteCamera kSpriteCamera{};

/**
 * How a sprite is lit and screened (SpriteLook). One key light in camera space (toward the light: upper left, in front), a soft
 * wrap and an ambient floor; the shadow map gives real self-shadowing and a cast shadow on the ground plane. Each layer wears
 * its own screen, so matter, sparks and shade read as different things even in four colours.
 */
struct SpriteLook {
  std::array<double, 3> light{-.5, .7, .5};
  double ambient = .3, wrap = .22;
  bool shadows = true;  // the shadow map: self-shadowing, and the cast shadow below (false: the old fixed contact ellipse)
  bool cast = true;     // the cast shadow on the ground plane (with shadows)
  struct Screens {
    ScreenId body = ScreenId::stipple, particles = ScreenId::bayer4, shadow = ScreenId::diagonal;
  } screens;
  /** The screen per finish (indexed by Finish) for a material whose screen is 'auto'; none: screens.body. Stipple leads,
   * ordered and line screens where the material wants them. */
  std::array<std::optional<ScreenId>, 8> finishes{ScreenId::stipple, ScreenId::stipple, ScreenId::stipple, ScreenId::lines,
                                                  ScreenId::diagonal, ScreenId::bayer4, ScreenId::bayer4, ScreenId::stipple};
  /** Stipple grain added to the light of grainy finishes before banding (0: none): the stippled-illustration texture. */
  double grain = .34;
  /** Which finishes (indexed by Finish) take the grain: matte, wood, leaf. */
  std::array<bool, 8> grain_finishes{true, true, true, false, false, false, false, false};
  /** Internal contours: ink where one surface passes in front of another (depth, in pixels), a darker band where faces meet
   * at a crease (the cosine below which neighbouring normals count as one). */
  struct Edges {
    double depth = 2.4, crease = .5;
  } edges;
  /**
   * KEEL NATIVE EXTENSION (not in the TypeScript): the number of non-ink tones. 2 is the cartridge exactly (2 mid, 3 light).
   * With L > 2 a surface's light (1..3.2) maps onto bands 1..L+1 by x = 1 + (light - 1) * L / 2 and each band keeps the
   * cartridge's threshold rule (fraction < .18 down, > .84 up, between them the screen decides), so the screens dither between
   * neighbouring tones; the result is clamped to L+1. 1 stays ink, a crease still drops one band, and the two levels of
   * particles and of flame volumes become the top two tones (L, L+1). Smoke, cast shadows and outlines are unchanged.
   * Values 2..254.
   */
  int levels = 2;
};
/** SPRITE_LOOK. */
inline constexpr SpriteLook kSpriteLook{};

/** Where a clip sits in the cell (SpriteFraming), plus the cell and camera it was solved for. */
struct SpriteFraming {
  double zoom = 0;  // pixels a world unit
  double row = 0;   // the shelf row the body's lowest pixel rests on
  double lift = 0;  // body placement above the shelf; the shadow remains on the ground
  V3 center{};      // the world point at the cell's centre
  struct Shadow {
    double cx = 0, cy = 0, rx = 0, ry = 0;
  } shadow;  // the contact ellipse (drawn only without the shadow map)
  struct Body {
    double side = 1, up = 1, down = 1;
  } body;  // the body's measured extents on the framing canvas
  int size = 32;
  SpriteCamera camera = kSpriteCamera;
};

/**
 * What sprite_framing measures before it fits a cell: the clip's drawn extents over every phase and view, on a 192-pixel canvas
 * around the ground pivot at zoom 40 / radius. It depends on the camera's pitch and the view count, never on the cell, so one
 * measure frames every size.
 */
struct SpriteMeasure {
  SpriteFraming::Body body, all;  // the body (meshes, flames, vapour of a vapor dynamic) and everything drawn
  double ground = 0;              // the lowest mesh point
  std::array<double, 2> pivot{};  // the footprint's centre, x and z
  double zoom = 0;                // the canvas zoom
  double pitch = kSpriteCamera.pitch;
};

/** One view (SpriteView): size * size pixels and shades, row-major. */
struct SpriteView {
  int size = 0;
  std::vector<std::uint8_t> pixels;  // 0 empty, 1 ink, 2..levels+1 tones (2 mid, 3 light)
  std::vector<std::uint8_t> shades;  // quiet gray matter: smoke 1..3, cast shadow 1; 0 elsewhere
};

/** Working memory for drawing: reuse one per thread, and once it has drawn the clip's largest frame at the largest cell, drawing
 * allocates nothing. */
class SpriteScratch {
 public:
  SpriteScratch();
  ~SpriteScratch();
  SpriteScratch(SpriteScratch&&) noexcept;
  SpriteScratch& operator=(SpriteScratch&&) noexcept;
  struct Buffers;
  Buffers& buffers() { return *b_; }

 private:
  std::unique_ptr<Buffers> b_;
};

/** A material's finish response (materialLight): the ramp position 1.25..3 (1 ink, 2 mid, 3 light) for light `normal_light`
 * at surface coordinate (u, v) and motion phase `phase` (frames: 0..16 is one loop). */
double material_light(const Material& m, double u, double v, double normal_light, double phase);

/** Measure a clip for framing (the costly half of spriteFraming: 16 phases x `views` rasters at 192 x 192). */
SpriteMeasure measure_sprite(const Program& program, const CompiledObject& compiled, const SpriteCamera& camera = kSpriteCamera, int views = 16);
/** Fit a measured clip to a `size` cell (spriteFraming's fit): cheap. `camera` is the one the clip was measured with (its pitch;
 * its margin and effects are free to differ per cell). */
SpriteFraming sprite_framing(const Program& program, const CompiledObject& compiled, const SpriteMeasure& measure, int size,
                             const SpriteCamera& camera = kSpriteCamera);
/** spriteFraming(program, compiled, size, camera, views): measure_sprite, then the fit. */
SpriteFraming sprite_framing(const Program& program, const CompiledObject& compiled, int size = 32, const SpriteCamera& camera = kSpriteCamera,
                             int views = 16);

/** Measured facts about a specimen's sprites, for validators (auditSpecimen). */
struct SpecimenAudit {
  double turn_ratio = 0, thinnest_view = 0, fill_width = 0, fill_height = 0, unique_phases = 0, moving_pixels = 0, outline_share = 0, body_pixels = 0;
  bool loop_closes = false;
};
SpecimenAudit audit_specimen(const Program& program, std::string_view seed, int size = 32, const SpriteCamera& camera = kSpriteCamera, int views = 16);

/**
 * specimenSprite(program, seed, phase, view, views, size, camera, look): one view of one motion phase in the clip's shared
 * camera. Compiles and frames on every call, as the TypeScript does without its caches; a live caller uses the overloads below.
 * (The framing is solved over 16 views whatever `views` is, as specimenSprite's is.)
 */
SpriteView specimen_sprite(const Program& program, std::string_view seed, int phase, int view, int views, int size = 32,
                           const SpriteCamera& camera = kSpriteCamera, const SpriteLook& look = kSpriteLook);
/** The same from an already compiled object and its framing (the framing's size and camera are the cell's). */
SpriteView specimen_sprite(const Program& program, const CompiledObject& compiled, const SpriteFraming& framing, int phase, int view, int views,
                           const SpriteLook& look = kSpriteLook);
/** The same into `out` (resized to the framing's cell), with reusable scratch: no allocation once warm. */
void specimen_sprite(const Program& program, const CompiledObject& compiled, const SpriteFraming& framing, int phase, int view, int views,
                     const SpriteLook& look, SpriteScratch& scratch, SpriteView& out);

/** One posed frame to draw: the mesh, its particles and volumes (world space), and its motion phase in frames (0..16). */
struct SpritePose {
  const PartMesh* mesh = nullptr;
  std::span<const ParticleView> particles;
  const VolumeInstances* volumes = nullptr;
  double phase = 0;
};
/** Draw any posed frame at any yaw (radians) in a framing's camera: what both specimen_sprite and specimen_sprite_at call. */
void raster_sprite(const Program& program, const SpritePose& pose, const SpriteFraming& framing, double yaw, const SpriteLook& look,
                   SpriteScratch& scratch, SpriteView& out);

/** What specimen_sprite_at poses from: the seed's scale and compileObject's rest parts ({around: 10, rings: 3}). Build once. */
struct SpriteRig {
  V3 scale{};
  std::vector<RestPart> rest;
};
SpriteRig sprite_rig(const Program& program, std::string_view seed);

/**
 * KEEL NATIVE EXTENSION (not in the TypeScript): continuous animation. Poses the specimen at any `at` in the motion loop
 * (time / period; wrapped into [0, 1)) -- frame_at's mesh and volumes and particles_at's particles, exactly as compile_object
 * builds its 16 frames -- and draws it at any `yaw` (radians), in a framing solved once from the compiled clip. At
 * at = k / 16 and yaw = view * 2 pi / views it is specimen_sprite's frame k to the bit (test_sprite holds that); between them
 * the pose, the matter, the particles and the finishes' shimmer (water, glass, glow) move smoothly. Posing allocates (frame_at
 * and particles_at build their own arrays); drawing does not.
 */
void specimen_sprite_at(const Program& program, std::string_view seed, const SpriteRig& rig, const SpriteFraming& framing, double at, double yaw,
                        const SpriteLook& look, SpriteScratch& scratch, SpriteView& out);

}  // namespace keel
