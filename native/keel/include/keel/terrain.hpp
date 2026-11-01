// Tile terrain: packages/terrain types.ts and grid.ts. A chunked grid of integer heights, types and flags in plain arrays, and the
// table of terrain types every other part of the module reads. Directions follow the core frame: +z is north, +x east.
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

namespace keel::terrain {

// ---------------------------------------------------------------- types.ts

/** In the order GPU_TEXTURES lists them: the shader's switch knows them by place. */
enum class TextureKind : std::uint8_t { grass, dirt, sand, rock, snow, crystal, lava, ash, mud, cobble, path, ice, plain, flagstone, gravel, moss, clay, litter, brick, creep };
std::string_view name_of(TextureKind kind);

struct RampColour {
  std::array<double, 2> L{0, 0};
  double C = 0, h = 0;
};

struct TerrainTypeSpec {
  std::string name;
  double priority = 0, cost = 0;
  bool buildable = false;
  RampColour colour;
  std::string face = "rock";
  TextureKind texture = TextureKind::plain;
  double glow = 0;
  bool cycle = false;
};
/** With its id, which is its place in the list. */
struct TerrainType : TerrainTypeSpec {
  int id = 0;
};

class TerrainTable {
 public:
  explicit TerrainTable(std::span<const TerrainTypeSpec> specs);
  const std::vector<TerrainType>& list() const { return list_; }
  /** By name; throws on an unknown one. */
  int id(std::string_view name) const;
  int id(int number) const;
  const TerrainType& get(int id) const;
  bool has(std::string_view name) const;

 private:
  std::vector<TerrainType> list_;
  std::map<std::string, int, std::less<>> by_name_;
};
/** The engine's default types, append only: a type's id is its place. */
std::span<const TerrainTypeSpec> default_terrain_types();
/** The table over the defaults: one pointer, whoever asks. */
std::shared_ptr<const TerrainTable> default_terrain_table();

inline constexpr std::array<int, 4> kDx4{0, 1, 0, -1}, kDz4{1, 0, -1, 0};
inline constexpr std::array<int, 8> kDx8{0, 1, 1, 1, 0, -1, -1, -1}, kDz8{1, 1, 0, -1, -1, -1, 0, 1};
inline constexpr std::array<std::string_view, 4> kDir4Names{"n", "e", "s", "w"};
constexpr int opposite4(int d) { return (d + 2) & 3; }

enum Flag : std::uint8_t { kRamp = 1, kBridge = 2, kBlocked = 4, kNoBuild = 8, kRiver = 16 };
/** A tile's water level when it has none. */
inline constexpr int kWaterNone = -32768;

// ---------------------------------------------------------------- grid.ts

struct TerrainSpec {
  int width = 0, depth = 0;
  double tile_size = 2, step_height = 1;
  int chunk = 32;
  std::shared_ptr<const TerrainTable> types;  // null: the defaults
  std::string fill = "grass";
  int level = 0;
  std::string id = "terrain";
};

/** The chunks a change touched, and the tile rectangle [i0, j0, i1, j1], inclusive. */
struct TerrainChange {
  std::vector<int> chunks;
  std::array<int, 4> rect{};
};

/** A rectangle of tiles as plain arrays: undo, the editor's clipboard. */
struct TilePatch {
  int i0 = 0, j0 = 0, w = 0, d = 0;
  std::vector<std::int16_t> height;
  std::vector<std::uint8_t> type, flags, dir;
  std::vector<std::int16_t> water, deck;
};

struct SurfaceAt {
  int i = 0, j = 0;
  double ground = 0;
  std::optional<double> water, deck;
  int type = 0;
};

class Terrain {
 public:
  using Listener = std::function<void(const TerrainChange&)>;
  explicit Terrain(const TerrainSpec& spec);

  std::string id;
  int width = 0, depth = 0;
  double tile_size = 2, step_height = 1;
  int chunk = 32, chunks_x = 0, chunks_z = 0;
  std::shared_ptr<const TerrainTable> types;
  std::vector<std::int16_t> height;
  std::vector<std::uint8_t> type, flags, dir;
  std::vector<std::int16_t> water, deck;
  /** Per chunk: bumped on every change that can alter it. */
  std::vector<std::uint32_t> chunk_version;

  /** Bumped on every change. */
  std::uint32_t version() const { return version_; }
  int index(int i, int j) const { return j * width + i; }
  bool inside(int i, int j) const { return i >= 0 && j >= 0 && i < width && j < depth; }
  int chunk_of(int i, int j) const;
  /** A chunk's tile rectangle [i0, j0, i1, j1), end exclusive. */
  std::array<int, 4> chunk_rect(int c) const;

  void set_height(int i, int j, int h);
  void set_type(int i, int j, int type_id);
  void set_type(int i, int j, std::string_view name);
  void set_flag(int i, int j, int flag, bool on = true);
  /** A ramp rising toward dir4 `d`; nothing: not a ramp. */
  void set_ramp(int i, int j, std::optional<int> d);
  void set_water(int i, int j, std::optional<int> level);
  /** A bridge deck at `level` along `axis` (0: z, 1: x); nothing: none. */
  void set_deck(int i, int j, std::optional<int> level, int axis = 0);

  /** Writes grouped into one change event. */
  template <class F>
  decltype(auto) batch(F&& fn) {
    const Batch guard(*this);
    return fn();
  }
  /** A listener's id, for off_change. */
  int on_change(Listener fn);
  void off_change(int id);
  /** Chunks changed since the last call, and forget them. */
  std::vector<int> take_dirty();

  bool is_ramp(int i, int j) const;
  bool is_bridge(int i, int j) const;
  /** Water depth in steps, 0 dry. */
  int water_depth(int i, int j) const;
  /** The ground's top at a world point: ramps sloped, off the map the nearest tile. */
  double height_at(double x, double z) const;
  SurfaceAt surface_at(double x, double z) const;
  /** Tile of a world point, clamped to the map. */
  std::array<int, 2> tile_at(double x, double z) const;
  /** The world point at a tile's centre, at its ground height. */
  std::array<double, 3> centre(int i, int j) const;

  TilePatch read(int i0, int j0, int w, int d) const;
  void write(const TilePatch& patch);
  /** The same tiles and chunk versions; version, dirty set and listeners start again. */
  Terrain clone() const;

 private:
  friend Terrain load_terrain(std::span<const std::uint8_t> bytes);
  struct Batch {
    explicit Batch(Terrain& t);
    ~Batch() noexcept(false);  // (a listener may throw, as the TypeScript's finally lets it)
    Terrain& t;
  };
  Terrain() = default;
  void touch(int i, int j);
  int check(int i, int j) const;
  void emit(const std::vector<int>& chunks, const std::array<int, 4>& rect);

  std::uint32_t version_ = 0;
  std::vector<std::uint8_t> dirty_, pending_;  // a byte a chunk
  std::vector<std::pair<int, Listener>> listeners_;
  int next_listener_ = 0, batching_ = 0;
  std::optional<std::array<int, 4>> rect_;
};

std::optional<std::array<int, 2>> neighbour(const Terrain& t, int i, int j, int d);
/** FNV-1a of every tile in a rectangle, clamped to the map: what a chunk's bake key carries. */
std::uint32_t hash_tiles(const Terrain& t, int i0, int j0, int i1, int j1);

/** A saved terrain holds tiles, sizes and chunk versions. Its table is saved as the specs, so a reload gets the same ids. */
std::vector<std::uint8_t> save_terrain(const Terrain& t);
Terrain load_terrain(std::span<const std::uint8_t> bytes);

}  // namespace keel::terrain
