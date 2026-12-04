// A shade buffer to palette indices: packages/core/src/quantize.ts and depth-dither.ts. Every map is a pure function of the
// pixel, so a pixel whose light doesn't change never changes index. `**` and the colour cycle's sine are keel::jsmath's.
// A plan is made of plain values and holds nothing live: save its spec and it comes back the same.
#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "keel/dither.hpp"

namespace keel {

/** A ramp's place in the palette. */
struct RampSlot {
  int base = 0, len = 0;
};
/** The four ramps quantize reads, every one present. */
struct QuantizeRamps {
  RampSlot key, accent, outside, accent2;
};
/** The fields the quantizer reads, per pixel. Sizes are width * height. */
struct QuantizeInput {
  std::span<const float> light;
  std::span<const std::uint8_t> accent, layer, halo, cyc;
};
/** [x0, y0, x1, y1], inclusive. */
using Region = std::array<int, 4>;

inline constexpr LayerScreen kHaloScreen{ScreenId::bayer4, 3, 0};
/** The ordered table a partial ink fades in over. */
double bayer4q(int index);

/** A pixel's ink: `accent` 0, 1 or 2 and the share of it, negative for none given. */
int accent_code(int accent, double share = -1);
/** Each palette entry's lightness (OKLab L); a missing entry is 0. */
std::vector<float> lums_of(std::span<const std::optional<std::array<double, 3>>> colours);

struct QuantizerSpec {
  int width = 0, height = 0;
  std::vector<LayerScreen> screens;
  QuantizeRamps ramps;
  std::vector<float> lums;
  LayerScreen halo = kHaloScreen;
};
/** createQuantizer's quantize: writes `out` (width * height) for the pixels in `region`, default the whole frame. */
void quantize(const QuantizerSpec& spec, const QuantizeInput& buf, std::optional<Region> region, std::span<std::uint8_t> out, double t = 0);

enum class DepthBand : std::uint8_t { near_band, mid, far_band };
enum class MaterialFamily : std::uint8_t { glass, metal, wood, stone, cloth, organic, smooth, glow, sky, fog };
enum class LightSide : std::uint8_t { lit, shade, edge };
std::string_view name_of(DepthBand band);
std::string_view name_of(MaterialFamily family);
std::string_view name_of(LightSide side);

/** A material's family by its name. Unknown: organic. */
MaterialFamily family_of_material(std::string_view material, bool glass = false, bool liquid = false, bool glow = false);

/** A role's screen: a layer screen plus how it's read. */
struct RoleScreen : LayerScreen {
  double scale = 1, contrast = 1, pivot = 0.45, gamma = 1;
  std::array<double, 2> phase{0, 0};
  bool solid = false;
  double flat = 0;
  std::string why;
};

/** What an override can set on a role. */
struct RoleOverride {
  std::optional<ScreenId> id;
  std::optional<double> steps, bias, scale, contrast, pivot, gamma, flat;
  std::optional<std::array<double, 2>> phase;
  std::optional<bool> solid;
};
struct DepthOverrides {
  std::optional<RoleOverride> all;
  std::array<std::optional<RoleOverride>, 3> bands;
  std::array<std::optional<RoleOverride>, 10> families;
  std::array<std::optional<RoleOverride>, 3> sides;
  std::map<std::string, RoleOverride> objects;
  /** Keyed "object/part". */
  std::map<std::string, RoleOverride> parts;
};
enum class ShadeRule : std::uint8_t { denser, hatch, off };
struct DepthSpec {
  std::string seed;
  std::optional<int> near_steps, mid_steps, far_steps;
  std::array<int, 3> bias{0, 0, 0};
  double variety = 1;
  ShadeRule shade = ShadeRule::denser;
  bool edge = true, aerial = true;
  DepthOverrides overrides;
};
struct RoleKey {
  DepthBand band = DepthBand::mid;
  MaterialFamily family = MaterialFamily::organic;
  LightSide side = LightSide::lit;
  std::optional<std::string> object, part;
};

/** A scene's dither plan. A role's pick hangs off its own hash of seed and role, never on the order roles were asked for. */
class DepthPlan {
 public:
  explicit DepthPlan(DepthSpec spec);
  /** The role's index in table(), made on first ask; at most 255 roles, past which 0. */
  int index(const RoleKey& key);
  const std::vector<RoleScreen>& table() const { return table_; }
  const RoleKey* key_of(int index) const;

 private:
  RoleScreen make(const RoleKey& key) const;
  DepthSpec spec_;
  std::array<int, 3> steps_{};
  ScreenId sky_ = ScreenId::bayer8;
  std::vector<RoleScreen> table_;
  std::vector<RoleKey> made_;
  std::map<std::string, int> keys_;
};

struct DepthQuantizerSpec {
  int width = 0, height = 0;
  QuantizeRamps ramps;
  std::vector<float> lums;
  const DepthPlan* plan = nullptr;
  LayerScreen halo = kHaloScreen;
};
/** createDepthQuantizer's quantize. `role[k]` is a plan index; `phx`, `phy` (or empty) where that point stood at rest. */
void depth_quantize(const DepthQuantizerSpec& spec, const QuantizeInput& buf, std::optional<Region> region, std::span<std::uint8_t> out, double t,
                    std::span<const std::uint8_t> role, std::span<const std::int8_t> phx = {}, std::span<const std::int8_t> phy = {});
/** A solid run: the step nearest the light, no pattern. */
int solid_index(double light, const LayerScreen& screen, int ramp_len);

}  // namespace keel
