// packages/worldgen, its base: noise.ts, biomes.ts, map.ts, swap.ts and scatter.ts. Seeded noise for worlds, climate biomes as data, tile
// layers in plain arrays, re-skinning and live biome painting, and chunk-independent foliage scatter.
//
// Seeds are int32 as the TypeScript's are after `| 0`; a sum like `s + 7` wraps, which is what hash2's `s | 0` does to the JavaScript sum.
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

#include "keel/json.hpp"
#include "keel/noise.hpp"
#include "keel/terrain.hpp"
#include "keel/terrain_palette.hpp"

namespace keel::worldgen {

using json::Value;
using terrain::TerrainTable;
using Types = std::shared_ptr<const TerrainTable>;
using Rect = std::array<int, 4>;

// ---------------------------------------------------------------- noise.ts

/** seed + n as hash2 reads it: wrapped to 32 bits. */
constexpr int wrap(int seed, int n) { return static_cast<int>(static_cast<std::uint32_t>(seed) + static_cast<std::uint32_t>(n)); }

/** A 32-bit seed from text and a label. */
int seed_of(std::string_view seed, std::string_view label = "");
/** The same from a number seed, printed as JavaScript prints it. */
int seed_of(double seed, std::string_view label = "");
std::uint32_t hash_u32(double x, double y, int s);
double simplex2(double x, double y, int s);

struct NoiseWarp {
  double freq = 0, amp = 0;
  std::optional<int> octaves;
};
struct NoiseSpec {
  double freq = 0;
  int octaves = 3;
  double lacunarity = 2.03, gain = 0.5;
  bool value = false;   // kind: "value"
  bool ridged = false;
  std::optional<NoiseWarp> warp;
};
double fbm(const NoiseSpec& spec, double x, double z, int s);
/** A field: fbm with its domain warp, bound to a seed. */
class NoiseField {
 public:
  NoiseField(int s, NoiseSpec spec);
  double operator()(double x, double z) const;

 private:
  int s_;
  NoiseSpec spec_, ws_;
  int sx_, sz_;
};

/** rngOf and the helpers on it. */
class Rng {
 public:
  explicit Rng(int seed);
  double f();
  double int_(double a, double b);
  double between(double a, double b);
  bool chance(double p);
  std::size_t pick_index(std::size_t n);
  template <class List>
  const auto& pick(const List& list) { return list[pick_index(list.size())]; }
  template <class List, class Weight>
  const auto& weighted(const List& list, Weight weight);
  template <class T>
  std::vector<T>& shuffle(std::vector<T>& list) {
    for (std::size_t i = list.size(); i-- > 1;) {
      const auto j = static_cast<std::size_t>(int_(0, static_cast<double>(i)));
      std::swap(list[i], list[j]);
    }
    return list;
  }

 private:
  std::uint32_t a_;
};

// ---------------------------------------------------------------- biomes.ts

enum class FoliageLayer : std::uint8_t { canopy, understory, shrub, grass, flower, rock };
inline constexpr std::array<FoliageLayer, 6> FOLIAGE_LAYERS{FoliageLayer::canopy, FoliageLayer::understory, FoliageLayer::shrub, FoliageLayer::grass, FoliageLayer::flower, FoliageLayer::rock};
std::string_view name_of(FoliageLayer layer);
std::optional<FoliageLayer> foliage_layer_named(std::string_view name);
double layer_spacing(FoliageLayer layer);

struct FoliageRule {
  FoliageLayer layer = FoliageLayer::canopy;
  std::string object;
  std::optional<std::string> pack;
  double weight = 0, density = 0;
  std::optional<std::vector<std::string>> on;
  std::optional<std::array<double, 2>> scale;
  std::optional<double> grove;
  std::optional<std::string> where;
  std::optional<double> water;
  std::optional<Value> pins;
};
struct BiomeGround {
  std::string type;
  double weight = 0;
};
struct BiomeDef {
  std::string id;
  std::optional<std::string> kind;
  double temperature = 0, humidity = 0;
  std::optional<double> erosion, weirdness, height_min, height_max, relief_base, relief_amp, relief_mountains;
  std::vector<BiomeGround> ground;
  std::optional<std::string> bed, shore, steep;
  std::optional<double> snowline, forest;
  std::vector<FoliageRule> foliage;
  std::optional<double> rivers, lakes;
  /** The whole definition as JSON: what the read fields came from, and what saves. */
  Value json;
  std::string_view kind_or_land() const { return kind ? std::string_view(*kind) : std::string_view("land"); }
};
/** A biome from its JSON, a pack's form. */
BiomeDef biome_of(const Value& json);
terrain::SurfaceBiome surface_biome_of(const BiomeDef& def);
const std::vector<BiomeDef>& default_biomes();

struct ActDef {
  std::string id, name;
  std::vector<std::string> biomes;
  std::string theme;
};
ActDef act_of(const Value& json);
Value to_json(const ActDef& act);
const std::vector<ActDef>& default_acts();

struct Climate {
  double temperature = 0, humidity = 0, continentalness = 0, erosion = 0, weirdness = 0;
};
struct Nearest {
  int first = -1, second = -1;
  double edge = 0;
};
/** A set of biome indices in the order they were added: a key reads that order. */
class BiomeSet {
 public:
  void add(int i);
  bool has(int i) const;
  const std::vector<int>& list() const { return list_; }

 private:
  std::vector<int> list_;
};

class BiomeTable {
 public:
  explicit BiomeTable(std::vector<BiomeDef> defs);
  const std::vector<BiomeDef>& list() const { return defs_; }
  /** Throws on an unknown id. */
  int index(std::string_view id) const;
  const BiomeDef& get(std::string_view id) const { return defs_[static_cast<std::size_t>(index(id))]; }
  bool has(std::string_view id) const;
  Nearest nearest(const Climate& c, std::optional<double> height, const BiomeSet* allowed = nullptr) const;
  std::vector<terrain::SurfaceBiome> surface_biomes() const;
  std::optional<BiomeSet> allowed_for(const std::optional<std::vector<std::string>>& ids) const;
  int of_kind(std::string_view kind, double temperature, const BiomeSet* allowed = nullptr) const;

 private:
  std::vector<BiomeDef> defs_;
  std::map<std::string, int, std::less<>> by_id_;
  std::vector<int> land_;
};
using Biomes = std::shared_ptr<const BiomeTable>;
/** The table over the defaults: one pointer, whoever asks. */
Biomes default_biome_table();

// ---------------------------------------------------------------- map.ts

inline constexpr std::array<std::string_view, 4> ORES{"", "mass", "crystal", "flux"};

struct TileLayers {
  int i0 = 0, j0 = 0, w = 0, d = 0;
  std::vector<std::int16_t> height;
  std::vector<std::uint8_t> type;
  std::vector<std::int16_t> water;
  std::vector<std::uint8_t> flags, dir, biome, light, under, ore, zone;
  friend bool operator==(const TileLayers&, const TileLayers&) = default;
};

/** Something generation placed. */
struct WorldThing {
  std::string id, kind;
  std::optional<std::string> pack, object;
  std::array<double, 3> pos{0, 0, 0};
  double yaw = 0, scale = 1;
  std::optional<Rect> footprint;
  std::vector<std::string> tags;
  std::optional<Value> data;
};
Value to_json(const WorldThing& t);
WorldThing world_thing_of(const Value& v);

struct MapRegion {
  std::string id, kind;
  Rect rect{};
  std::vector<std::string> tags;
};
Value to_json(const MapRegion& r);

struct WorldMap : TileLayers {
  std::string seed;
  Types types;
  double tile_size = 2, step_height = 1;
  std::vector<WorldThing> things;
  std::vector<MapRegion> regions;
  Value meta = Value(json::Object{});
};

TileLayers create_layers(int i0, int j0, int w, int d, const TerrainTable& types, std::string_view fill = "grass", int level = 0);
struct MapSpec {
  std::string seed;
  int width = 0, depth = 0, i0 = 0, j0 = 0;
  Types types;  // null: the defaults
  double tile_size = 2, step_height = 1;
  std::string fill = "grass";
  int level = 0;
};
WorldMap create_map(const MapSpec& spec);
using TileFilter = std::function<bool(int)>;
int blit(const TileLayers& src, TileLayers& dst, const TileFilter& where = nullptr);
TileLayers crop_layers(const TileLayers& src, int i0, int j0, int w, int d, const TerrainTable& types);
std::uint32_t hash_layers(const TileLayers& L, int i0, int j0, int i1, int j1);
struct ToTerrainOptions {
  Types types;
  double tile_size = 2, step_height = 1;
  int chunk = 32;
  std::string id = "world";
};
terrain::Terrain to_terrain(const TileLayers& L, const ToTerrainOptions& options = {});
int write_terrain(const TileLayers& L, terrain::Terrain& t, const TileFilter& where = nullptr);
/** Plain bytes: the same tiles back. */
std::vector<std::uint8_t> save_layers(const TileLayers& L);
TileLayers load_layers(std::span<const std::uint8_t> bytes);

// ---------------------------------------------------------------- swap.ts

using TileTest = std::function<bool(int, int)>;
int ground_type_at(const BiomeTable& table, const TerrainTable& types, int biome, int i, int j, int seed);
struct ReskinOptions {
  std::string seed = "reskin";
  bool keep_paved = true;
};
int reskin(TileLayers& L, const BiomeTable& table, const TerrainTable& types, std::string_view to, const TileTest& where, const ReskinOptions& options = {});
terrain::GroundPalette season_palette_for(const TerrainTable& types, const BiomeTable& table, std::string_view season, const terrain::GroundPaletteOptions& options = {});
std::string foliage_profile(std::string_view biome, std::string_view season);

struct SpreadOptions {
  int steps = 1;
  double rate = 0.35;
  std::vector<int> seeds;
  std::optional<double> limit;
};
class BiomePainter {
 public:
  /** `biome` is the surface's own array, mutated in place; both outlive the painter. */
  BiomePainter(terrain::Terrain& terrain, std::vector<std::uint8_t>& biome, Biomes table, std::string_view seed = "paint");
  std::vector<int> paint(std::span<const int> tiles, std::string_view biome);
  std::vector<int> spread(std::string_view biome, const SpreadOptions& options = {});
  int count(std::string_view biome) const;

 private:
  bool paintable(int k) const;
  terrain::Terrain& t_;
  std::vector<std::uint8_t>& biome_;
  Biomes table_;
  int s_;
  Rng f_;
  std::vector<int> paved_;
};

// ---------------------------------------------------------------- scatter.ts

struct PlantInstance {
  FoliageLayer layer = FoliageLayer::canopy;
  std::string pack, object;
  double x = 0, y = 0, z = 0, scale = 1, yaw = 0, age = 0;
  std::uint32_t seed = 0;
  int biome = 0;
  std::optional<Value> pins;
};
Value to_json(const PlantInstance& p);
struct ScatterOptions {
  std::string seed;
  Biomes table;
  Types types;
  double tile_size = 2, step_height = 1;
  std::optional<std::vector<FoliageLayer>> layers;
  double density = 1;
  TileTest exclude;
  std::function<int(int, int, int)> biome_of;
};
std::vector<PlantInstance> scatter_in(const TileLayers& L, const std::array<double, 4>& rect, const ScatterOptions& options);
std::vector<FoliageLayer> draw_layers_for(double pixels_per_metre);

// ---------------------------------------------------------------- templates

template <class List, class Weight>
const auto& Rng::weighted(const List& list, Weight weight) {
  double total = 0;
  for (const auto& x : list) {
    const double w = weight(x);
    total += w > 0 ? w : 0;
  }
  double t = f() * total;
  for (const auto& x : list) {
    const double w = weight(x);
    t -= w > 0 ? w : 0;
    if (t < 0) return x;
  }
  return list[list.size() - 1];
}

}  // namespace keel::worldgen
