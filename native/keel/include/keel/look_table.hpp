// The look table: every look a scene draws, as KEEL's paint shader reads them -- @keel-engine/bake looks.ts (createLookTable,
// paintSlots, paintRoles, wallDetailBits), entry for entry and texel for texel. A look says what each of a mesh's 32 slots
// wears (a PAINT: a role's ramp, its finish, its pattern, the ramp its marks wear, its screen, sheen, mirror, decal and wall
// detail); paints and ramps are shared by value, looks by their paints. AI-made objects arrive at runtime, so the table is
// built at runtime too, and its textures go straight to keel::gpu::MeshPass::set_looks:
//
//   palette  RGBA8, kPaletteRow colours a row: every ramp once (rampColours, keyed as core's rampKey)
//   paints   RGBA32UI, kPaintsPerRow paints a row, 2 texels each (the packing is looks.ts's, see paint_row in the .cpp)
//   looks    RGBA32UI, kLooksPerRow looks a row, kLookTexels each: per slot the paint's index + 1
//   places   RGBA32UI, kPlacesPerRow decal placements a row, 4 texels each
//   decals   RGBA8, kDecalAtlas wide: every decal's texels, shelf-packed
//
// Order matters exactly as it does in the TypeScript: a ramp or paint is numbered when it is first met, decal inks before the
// paint they belong to -- so the same sequence of add() calls gives the same textures to the byte (tools/vectors/looks.ts).
#pragma once

#include <stdexcept>
#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

#include "keel/colour.hpp"

namespace keel {

inline constexpr int kLookSlots = 32;      // bake indexed.ts SLOTS
inline constexpr int kPaletteRow = 4096;   // looks.ts PALETTE_ROW
inline constexpr int kLookTexels = kLookSlots / 4;
inline constexpr int kLooksPerRow = 512;
inline constexpr int kPaintsPerRow = 2048;
inline constexpr int kPlacesPerRow = 1024;
inline constexpr int kDecalAtlas = 1024;

/** core look.ts PATTERNS, in order. "windows" reads a facade grid: freq the lit share, angle the window type, width the fill. */
enum class PatternKind : std::uint8_t { none, stripes, bands, spots, checks, camo, gradient, trim, windows };
/** looks.ts PAINT_SCREENS, in order ("style": the draw call's screen). */
enum class PaintScreen : std::uint8_t { style, none, bayer2, bayer4, bayer8, chunky, lines, diagonal, hatch, ign, checker, weave, halftone, coarse_dot };
/** looks.ts PAINT_SHEENS. */
enum class PaintSheen : std::uint8_t { none, side, top, glass };
/** looks.ts WALL_DETAILS. */
enum class WallMaterial : std::uint8_t { none, brick, panel, corrugated, siding, stucco, glass, stone, barrier };
/** core look.ts LOOK_ROLES, in order (roleIndex). */
enum class LookRole : std::uint8_t { skin, fur, fur_alt, hair, cloth, cloth_alt, accent, dark, blush, eye, primary, secondary, trim, detail, glow, metal };

/** A role's pattern (core PatternLook; its `ink` role is resolved into SlotPaint::ink before the table sees it). */
struct PatternLook {
  PatternKind kind = PatternKind::none;
  double freq = 1, angle = 0, width = 4, shift = 0;
};
/** One role's look (core RoleLook): its ramp's hue (degrees), chroma, mid lightness, lightness span and finish, and pattern. */
struct RoleLook {
  double hue = 0, chroma = 0, light = 0.6, span = 0.4;
  LookFinish finish = LookFinish::matte;
  PatternLook pattern;
};
/** A wall's surface material between its windows (facade-grid faces only). */
struct WallDetail {
  WallMaterial material = WallMaterial::none;
  std::optional<double> grime, foot;  // 0..1 (defaults 0.4, 0.6)
  bool edge = true;
  double scale = 1;  // 0.5, 1, 2 or 4
};
/** A decal's texels: width x height x 4 -- ink (0 clear, 1..4), tone (128 the part's own), lit (0..255), 255. */
struct Decal {
  int width = 0, height = 0;
  std::vector<std::uint8_t> texels;
};
/** A decal on a slot: where on the part's surface (u0, v0, u1, v1), mirrored or not, and its inks' ramps (up to four). */
struct SlotDecal {
  Decal decal;
  std::array<double, 4> rect{0, 0, 1, 1};
  bool flip_u = false, flip_v = false;
  std::vector<RoleLook> inks;
};
/** What one slot wears (looks.ts SlotPaint). */
struct SlotPaint {
  RoleLook look;
  std::optional<RoleLook> ink;   // the ramp its pattern's marks wear (none: its own, shifted)
  PaintScreen screen = PaintScreen::style;
  std::optional<double> dither;  // its screen's reach, 0..2 (none: the draw call's)
  PaintSheen sheen = PaintSheen::none;
  std::optional<SlotDecal> decal;
  bool body_space = false;       // space "body": its pattern runs over the whole thing
  std::optional<double> mirror;  // 0..1
  std::optional<WallDetail> detail;
};
/** A layer's paint: what each slot wears (nullopt: nothing's painted there). At most kLookSlots entries. */
using LayerPaint = std::vector<std::optional<SlotPaint>>;

/** A core Look, as far as paintRoles / paintSlots read it: the roles it fills and their order (most covered first). */
struct Look {
  std::map<LookRole, RoleLook> roles;
  std::map<LookRole, LookRole> pattern_ink;  // a role whose pattern's marks wear another role's ramp (PatternLook.ink)
  std::vector<LookRole> order;
};
/** paintSlots: each slot wears its role from the look (slots from `worn_from` on from `worn`'s, when given). */
LayerPaint paint_slots(const Look& look, const std::vector<std::optional<LookRole>>& slot_roles, const Look* worn = nullptr, int worn_from = kLookSlots);
/** paintRoles: an attribute layer's paint, slot = the role's index. */
LayerPaint paint_roles(const Look& look);
/** wallDetailBits: a wall detail's sixteen bits (material | grime << 4 | foot << 8 | edge << 12 | scale << 13). */
std::uint32_t wall_detail_bits(const std::optional<WallDetail>& d);

/** The table's five textures, ready for keel::gpu::LookSet. */
struct LookTextures {
  struct Rgba8 {
    int width = 0, height = 0;
    std::vector<std::uint8_t> rgba;
  };
  struct Words {
    int width = 0, height = 0;
    std::vector<std::uint32_t> data;  // 4 a texel
  };
  Rgba8 palette, decals;
  Words paints, looks, places;
};

class LookTable {
 public:
  explicit LookTable(int ramp_length = 5);

  /** A layer's look: its index (the same paint is the same look). Throws std::invalid_argument past kLookSlots slots. */
  int add(const LayerPaint& paint);
  /** The palette index a role's ramp starts at (added if new): a light's tint ramp, a weather's snow ramp. */
  int ramp(const RoleLook& role);

  int count() const { return static_cast<int>(rows_.size()); }
  int colours() const { return static_cast<int>(colours_.size() / 3); }
  int ramps() const { return static_cast<int>(ramps_.size()); }
  int paints() const { return static_cast<int>(paint_rows_.size() / 8); }
  int decals() const { return static_cast<int>(decal_at_.size()); }
  int placements() const { return static_cast<int>(place_rows_.size() / 16); }
  int ramp_length() const { return ramp_length_; }
  /** Bumped by every add that made a new look. */
  int version() const { return version_; }

  LookTextures::Rgba8 palette() const;
  LookTextures::Words texture() const;
  LookTextures::Words paint_texture() const;
  LookTextures::Words place_texture() const;
  LookTextures::Rgba8 decal_texture() const;
  LookTextures textures() const { return {palette(), decal_texture(), paint_texture(), texture(), place_texture()}; }

 private:
  // rampKey: hue exactly, chroma / light / span in hundredths, finish, length.
  using RampKey = std::tuple<double, double, double, double, int, int>;
  using PaintKey = std::tuple<RampKey, int, double, double, double, double, std::optional<RampKey>, int, int, int, int, int, int, std::uint32_t>;
  RampKey ramp_key(const RoleLook& r) const;
  int ramp_of(const RoleLook& r);
  std::array<int, 2> decal_of(const Decal& d);
  int place_of(const SlotDecal& sd);
  int paint_of_slot(const SlotPaint& p);

  int ramp_length_;
  std::vector<std::uint8_t> colours_;  // r, g, b
  std::map<RampKey, int> ramps_;
  std::map<PaintKey, int> paints_;
  std::vector<std::uint32_t> paint_rows_;  // 8 a paint
  std::map<std::vector<std::uint32_t>, int> looks_;
  std::vector<std::vector<std::uint32_t>> rows_;
  int version_ = 0;
  std::map<std::tuple<int, int, std::uint32_t>, std::array<int, 2>> decal_at_;
  std::vector<std::uint8_t> atlas_;
  int atlas_rows_ = 16, shelf_x_ = 0, shelf_y_ = 0, shelf_h_ = 0;
  std::vector<std::uint32_t> place_rows_;  // 16 a placement
  std::map<std::vector<std::uint32_t>, int> places_;
};

// Names as the TypeScript spells them (for data files and tools): unknown names give nullopt.
std::optional<PatternKind> pattern_named(std::string_view);
std::optional<PaintScreen> paint_screen_named(std::string_view);
std::optional<PaintSheen> paint_sheen_named(std::string_view);
std::optional<WallMaterial> wall_material_named(std::string_view);
std::optional<LookFinish> look_finish_named(std::string_view);
std::optional<LookRole> look_role_named(std::string_view);

}  // namespace keel
