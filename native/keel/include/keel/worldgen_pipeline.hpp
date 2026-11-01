// packages/worldgen: pipeline.ts, schema.ts, packs.ts, level.ts and world-baker.ts. A world or a level as a list of stages stored as a recipe,
// run whole or stage by stage, or streamed a chunk at a time; a recipe as a level's ground; a streamed world's ground baked on demand.
#pragma once

#include <map>
#include <memory>
#include <set>

#include "keel/level.hpp"
#include "keel/schema.hpp"
#include "keel/terrain_ground.hpp"
#include "keel/world_settings.hpp"
#include "keel/worldgen_dungeon.hpp"
#include "keel/worldgen_overworld.hpp"

namespace keel::worldgen {

inline constexpr std::string_view RECIPE_FORMAT = "keel-worldgen";
inline constexpr int RECIPE_VERSION = 1;

// ---------------------------------------------------------------- pipeline.ts

struct StageSpec {
  std::string id, use;
  std::optional<std::string> seed;
  /** Null: none. */
  Value params, mask;
};
struct PinSpec {
  Rect rect{};
  std::optional<double> height;
  std::optional<std::string> type, biome;
  /** A water key given: a level, or nothing for dry. */
  bool has_water = false;
  std::optional<double> water;
};
struct WorldRecipe {
  std::string seed;
  int width = 0, depth = 0;
  std::optional<int> chunk;
  std::optional<double> tile_size, step_height;
  std::optional<std::string> act;
  std::vector<StageSpec> stages;
  std::vector<PinSpec> pins;
  std::string locks;
  /** The document it came from: what it encodes as. */
  Value json;
};
/** A recipe from its document, as it stands. */
WorldRecipe recipe_of(const Value& v);
/** defineRecipe: checked, its defaults filled in. */
WorldRecipe define_recipe(const Value& v);
WorldRecipe recipe_sized(const WorldRecipe& r, int width, int depth);

using MaskFn = std::function<bool(int, int)>;
/** A mask as a function of the world tile. It reads L's tiles as they are when asked. */
MaskFn mask_fn(const Value& mask, const std::string& seed, const TileLayers& L, const BiomeTable& table);
Rect mask_bounds(const Value& mask, const Rect& within);

struct StageContext {
  const WorldRecipe& recipe;
  const StageSpec& stage;
  int index;
  std::string seed;
  WorldMap& map;
  const BiomeTable& table;
  const Biomes& biomes;
  const TerrainTable& types;
  const Types& types_ref;
  const ActDef* act;
  MaskFn mask;
  Rect bounds;
  std::function<Value(std::string_view, const Value&)> param;
  std::function<std::shared_ptr<const Overworld>()> overworld;
  std::vector<const RoomTemplate*> templates;
};
struct StageDef {
  std::string id, version;
  bool local = false;
  std::string describe;
  std::function<void(StageContext&)> run;
};
/** Add a stage kind. The engine's seven are there from the start. Throws when `<id>@<major>` is taken. */
const StageDef& define_stage(StageDef def);
const StageDef* stage_of(std::string_view use);
std::vector<std::string> stage_kinds();

/** The templates a recipe's `templates` param picks out of the pool. */
std::vector<const RoomTemplate*> choose_templates(const std::vector<const RoomTemplate*>& pool, const Value& pick);
std::vector<const RoomTemplate*> template_pool(const std::optional<std::vector<RoomTemplate>>& given);

struct PipelineOptions {
  std::optional<std::vector<BiomeDef>> biomes;
  std::optional<std::vector<ActDef>> acts;
  Types types;
  std::shared_ptr<level::Settings> settings;
  std::optional<std::vector<RoomTemplate>> templates;
};
/** runPipeline a stage at a time: each next() runs one stage and its pins. */
class PipelineSteps {
 public:
  PipelineSteps(WorldRecipe recipe, const PipelineOptions& options = {});
  PipelineSteps(PipelineSteps&&) noexcept;
  ~PipelineSteps();
  bool done() const;
  /** The stage's id it ran. */
  std::string next();
  WorldMap take();

 private:
  struct State;
  std::unique_ptr<State> state_;
};
WorldMap run_pipeline(const WorldRecipe& recipe, const PipelineOptions& options = {});
/** One world for one recipe, however many ask, while someone holds it. */
std::shared_ptr<const WorldMap> shared_world(const WorldRecipe& recipe);
/** One region of a map alone, by its id: its own tiles, the same bits as in the whole. Throws on an unknown id. */
TileLayers region_alone(const WorldMap& map, std::string_view id);
Value to_json(const WorldMap& map);
WorldMap world_map_of(const Value& v, Types types = nullptr);

struct WorldChunk {
  int cx = 0, cz = 0;
  WorldMap layers;
  std::vector<WorldThing> things;
};
class WorldStream {
 public:
  explicit WorldStream(WorldRecipe recipe, const PipelineOptions& options = {});
  WorldStream(WorldStream&&) noexcept;
  ~WorldStream();
  const WorldRecipe& recipe() const;
  const Biomes& table() const;
  const Types& types() const;
  int chunk_size() const;
  const Overworld* overworld() const;
  /** A chunk with an apron: the same tiles whatever order chunks are asked in. */
  WorldChunk chunk(int cx, int cz, int apron = 2);
  WorldMap block(int i0, int j0, int w, int d);

 private:
  struct State;
  std::unique_ptr<State> state_;
};

// ---------------------------------------------------------------- schema.ts

const schema::Type& biome_table_schema();
const schema::Type& world_recipe_schema();
const schema::Type& tileset_rules_schema();
const schema::Type& room_templates_schema();
std::vector<std::uint8_t> encode_biomes(const Value& biomes);
Value decode_biomes(std::span<const std::uint8_t> bytes);
std::vector<std::uint8_t> encode_recipe(const Value& recipe);
Value decode_recipe(std::span<const std::uint8_t> bytes);
std::vector<std::uint8_t> encode_tileset(const Value& rules);
Value decode_tileset(std::span<const std::uint8_t> bytes);
std::vector<std::uint8_t> encode_rooms(const Value& rooms);
Value decode_rooms(std::span<const std::uint8_t> bytes);

// ---------------------------------------------------------------- packs.ts

struct WorldPack {
  std::string id, version;
  std::vector<BiomeDef> biomes;
  /** Each as its document: only its id matters here. */
  std::vector<Value> tilesets;
  std::vector<RoomTemplate> rooms;
  std::vector<ActDef> acts;
  std::vector<std::string> contracts() const;
};
/** Checked as defineWorldPack checks: throws on a bad id, a repeated biome, uneven room rows or a room with no door anchor. */
WorldPack define_world_pack(WorldPack pack);
/** keel/runtime has no C++ library yet: the manifest's fields as a document, unchecked by defineManifest. */
Value world_pack_manifest(const WorldPack& pack, const std::optional<std::string>& title = std::nullopt, const std::optional<std::string>& description = std::nullopt);
struct WorldContent {
  PipelineOptions options;
  std::vector<Value> tilesets;
};
WorldContent world_options(std::span<const WorldPack> packs = {});

// ---------------------------------------------------------------- level.ts

class RecipeWorld : public level::LevelWorld {
 public:
  explicit RecipeWorld(WorldRecipe recipe, PipelineOptions options = {});
  std::string key() const override;
  void fill(terrain::Terrain& terrain, const std::string& seed, double sea) override;
  std::optional<std::string> type_at(int i, int j, int h) override;
  void finish(level::Level& level) override;
  /** The map it made. */
  const std::optional<WorldMap>& last() const { return last_; }

 private:
  WorldRecipe recipe_;
  PipelineOptions options_;
  std::optional<WorldMap> last_;
};
struct WorldLevelOptions {
  PipelineOptions pipeline;
  int players = 0;
  std::optional<std::string> locks;
  std::shared_ptr<level::Settings> settings;
  std::optional<level::ContentResolver> content;
};
struct WorldLevel {
  std::unique_ptr<level::Level> level;
  WorldMap map;
};
WorldLevel generate_world_level(const WorldRecipe& recipe, const WorldLevelOptions& options = {});
struct WorldSurface {
  terrain::GroundSurface surface;
  terrain::GroundPalette palette;
};
/** A biome table's surface key: surface_key over its biomes' own text, whose order the table's authors chose and SurfaceBiome doesn't keep. */
std::string biome_surface_key(const BiomeTable& table);
WorldSurface world_surface(const TileLayers& L, const BiomeTable& table, bool light = true, const terrain::SurfacePaletteOptions& palette = {});
/** The recipe of what a dungeon entrance leads to, as a document. `data` may be null. */
Value interior_recipe(const std::string& id, const Value& data, const std::optional<std::string>& act = std::nullopt, double size = 72);
int join_bases(level::Level& level);

// ---------------------------------------------------------------- world-baker.ts

struct WorldChunkState {
  int cx = 0, cz = 0;
  WorldMap layers;
  std::unique_ptr<terrain::Terrain> terrain;
  std::vector<WorldThing> things;
  int version = 0;
  std::uint32_t hash = 0;
  double gen_ms = 0;
};
struct WorldBakerOptions {
  std::shared_ptr<WorldStream> stream;
  std::optional<terrain::GroundPalette> palette;
  terrain::GroundStyle style;
  int prefetch = 1, keep = 96, seed = 1;
  std::optional<double> floor;
};
struct WorldLayerToDraw {
  std::string key;
  const terrain::GroundLayer* layer = nullptr;
  double chunk = 0, k = 0;
};
struct WorldBakerStats {
  int generated = 0, baked = 0, queued = 0, layers = 0, painted = 0;
  double gen_ms = 0, bake_ms = 0, last_bake_ms = 0;
};
class WorldBaker {
 public:
  explicit WorldBaker(WorldBakerOptions options);
  ~WorldBaker();
  void set_palette(terrain::GroundPalette palette);
  void set_style(terrain::GroundStyle style);
  void set_floor(std::optional<double> floor);
  /** The chunks the view shows: nearest first. */
  std::vector<std::array<int, 2>> plan(const terrain::PlanView& view);
  /** Generate and bake for up to `ms`; a chunk's bake is sliced. Returns the layers finished. */
  int bake(double ms);
  std::vector<WorldLayerToDraw> layers() const;
  WorldChunkState& chunk(int cx, int cz);
  std::vector<std::array<int, 2>> paint(std::span<const std::array<int, 2>> tiles, std::string_view biome);
  int biome_at(int i, int j) const;
  bool ready() const;
  WorldBakerStats stats() const;

 private:
  struct State;
  std::unique_ptr<State> state_;
};

}  // namespace keel::worldgen
