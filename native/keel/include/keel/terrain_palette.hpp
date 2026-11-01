// The ground's palette and surface: packages/terrain palette.ts and surface.ts. A ramp per terrain type, ramps for what's baked into
// the ground, cycling ramps for water and lava, and how materials meet: the baker writes palette indices, never colours.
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

#include "keel/colour.hpp"
#include "keel/terrain.hpp"

namespace keel::terrain {

// ---------------------------------------------------------------- palette.ts

using Ramp = std::array<int, 2>;  // [base, length]

struct CycleRange {
  std::string name;
  int base = 0, length = 0;
  double speed = 0;  // entries a second
};

struct GroundPalette {
  std::vector<RGB> colours;
  std::map<std::string, Ramp, std::less<>> ramps;
  std::vector<CycleRange> cycles;
  /** Part of every bake key: the same palette, the same key. */
  std::string key;
  /** Throws on a name it doesn't have. */
  Ramp ramp(std::string_view name) const;
  const Ramp* find(std::string_view name) const;
};

struct Tint {
  std::optional<double> hue, chroma, light;
};
using Materials = std::vector<std::pair<std::string, RampColour>>;  // in order: a key hashes the names as listed

struct GroundPaletteOptions {
  int ramp_length = 8;
  Tint biome;
  std::optional<double> water_hue, water_chroma;
  /** Empty: ground_materials(). */
  std::optional<Materials> materials;
};

const Materials& ground_materials();
struct RampTint {
  double hue = 0, chroma = 1, light = 1;
};
std::vector<RGB> ground_ramp(int n, const RampColour& c, const RampTint& tint);
GroundPalette ground_palette(const TerrainTable& types, const GroundPaletteOptions& options = {});
/** FNV-1a, base 36. */
std::string hash_text(std::string_view s);

// ---------------------------------------------------------------- surface.ts: the data

enum class DecalKind : std::uint8_t { tufts, flowers, pebbles, cracks, leaves, bones };
inline constexpr int kDecalKinds = 6;
std::string_view name_of(DecalKind kind);

struct PartColour {
  std::optional<std::array<double, 2>> L;
  std::optional<double> C, h;
};

/** The JSON a key hashes lists fields in the order declared here. */
struct SurfaceBiome {
  std::string name;
  std::optional<Tint> tint;
  /** A type's colour in this biome, replacing the type's own before the tint. */
  std::optional<std::vector<std::pair<std::string, PartColour>>> colours;
  /** A scale on each type's own density. */
  std::optional<std::vector<std::pair<DecalKind, double>>> decals;
  std::optional<std::vector<double>> petals;
};

struct SurfaceSeason {
  std::string name;
  std::optional<double> hue, chroma, light, frost, bloom;
};
/** spring, summer, autumn, winter; throws on anything else. */
const SurfaceSeason& season(std::string_view name);

struct SurfaceBlend {
  std::optional<double> jitter, precedence, dither, warp, rim, biome_jitter, biome_dither;
};
struct SurfaceMacro {
  std::optional<double> size, amount, lush;
};

struct GroundSurface {
  std::string key;  // surface_key
  std::vector<SurfaceBiome> biomes;
  /** Per terrain tile, its biome's index; empty: all biome 0. */
  std::vector<std::uint8_t> biome;
  /** Per terrain tile, how lit it is; empty: no light layer. */
  std::vector<std::uint8_t> light;
  SurfaceBlend blend;
  SurfaceMacro macro;
  std::optional<double> ao, ao_reach, height_shade;
  std::optional<bool> decals;
  std::optional<int> variants;
};
std::string surface_key(const GroundSurface& s);
/** The key filled in. */
GroundSurface ground_surface(GroundSurface spec);
std::uint32_t hash_biome(const Terrain& t, std::span<const std::uint8_t> biome, int i0, int j0, int i1, int j1, std::span<const std::uint8_t> light = {});

struct SurfacePaletteOptions : GroundPaletteOptions {
  std::optional<SurfaceSeason> season;  // default summer
};
GroundPalette surface_palette(const TerrainTable& types, std::span<const SurfaceBiome> biomes, const SurfacePaletteOptions& options = {});
/** What a bake depends on: the same for every season of one surface palette. */
std::string surface_layout_key(const TerrainTable& types, std::span<const SurfaceBiome> biomes, const GroundPaletteOptions& options = {});
GroundPalette season_palette(const TerrainTable& types, std::span<const SurfaceBiome> biomes, const SurfaceSeason& season, const GroundPaletteOptions& options = {});
/** One palette for one set of arguments, however many ask, while someone holds it. */
std::shared_ptr<const GroundPalette> shared_surface_palette(const std::shared_ptr<const TerrainTable>& types, std::span<const SurfaceBiome> biomes, const SurfacePaletteOptions& options = {});

/** A tile's variant, never the variant the tile to its west or south would draw: a pure function of the place. */
int tile_variant(int i, int j, int seed, int n = 4, const std::vector<double>* weights = nullptr);

// ---------------------------------------------------------------- surface.ts: the shader

struct TextureTrait {
  double freq = 1;
  int octaves = 1;
  double blocky = 0, amp = 0;
  std::array<double, kDecalKinds> decals{};  // by DecalKind
  bool crisp = false;
  std::optional<std::string_view> wear;
};
const TextureTrait& texture_trait(TextureKind kind);

inline constexpr int kDecalCell = 6;  // global pixels

struct SurfaceShaderInput {
  const Terrain* terrain = nullptr;
  const GroundSurface* surface = nullptr;
  const GroundPalette* palette = nullptr;
  std::array<int, 2> origin{0, 0};
  int seed = 0;
  double k = 0;
  /** The ground baker's micro texture, and a tile's highest corner in local tile coordinates. */
  std::function<double(TextureKind, double x, double z, double y)> texture;
  std::function<int(int i, int j)> top_of;
};

/** What the shader answers for a texel. `decal` and the cell say which decal painted it, if one did. */
struct SurfaceTexel {
  int base = 0, len = 1;
  double tv = 0;
  bool exact = false;
  int material = 0, biome = 0;
  int decal = -1, decal_cx = 0, decal_cy = 0;
};
struct MaterialAt {
  int type = 0, biome = 0;
};

class SurfaceShader {
 public:
  explicit SurfaceShader(SurfaceShaderInput input);
  ~SurfaceShader();
  SurfaceShader(const SurfaceShader&) = delete;
  SurfaceShader& operator=(const SurfaceShader&) = delete;
  /** A top texel at world (x, y, z) on local tile kk, global pixel (gx, gy), lit `light`. */
  SurfaceTexel& top(int kk, double x, double y, double z, double gx, double gy, double light, SurfaceTexel& out);
  Ramp side(int kk, int face_type, double x, double z, double gx, double gy);
  double light_at(double x, double z) const;
  MaterialAt material_at(double x, double z, double gx, double gy);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace keel::terrain
