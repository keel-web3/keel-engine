// packages/level: a level document (terrain and layers of placed things), versioned and codec-packed; seeded generation where every choice
// is a lockable setting; fairness for N-player maps; an edit op list that streams change events.
//
// `object` isn't ported, so nothing here turns a thing into a definition: placeholderContent().resolve and its helpers, chainContent's
// resolve, groundSolids, levelInstances and groundExtrasOf are owed on it (the manifest names them). A ContentResolver here is its list.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "keel/codec.hpp"
#include "keel/schema.hpp"
#include "keel/terrain.hpp"
#include "keel/terrain_path.hpp"
#include "keel/world_settings.hpp"

namespace keel::level {

using world::Settings;
using world::MaybeThing;
using world::NamedStream;
using json::Value;

inline constexpr std::string_view LEVEL_FORMAT = "keel-level";
inline constexpr int LEVEL_VERSION = 1;
inline constexpr std::array<std::string_view, 3> STYLES{"pixel", "voxel", "custom"};

using V3 = std::array<double, 3>;
using Tile = std::array<int, 2>;
using Rect = std::array<int, 4>;

/** A placed thing: which content, how it's pinned and dressed, where. */
struct Thing {
  std::string id, layer, pack, object;
  Value pins = Value(json::Object{});
  Value look;
  std::string tier = "foreground";
  V3 pos{0, 0, 0};
  double yaw = 0, scale = 1;
  std::vector<std::string> tags;
  std::optional<Rect> footprint;
};
/** A scatter rule: its JSON as written, and what expansion reads off it. */
struct ScatterRule {
  Value json;
  std::string pack, object;
  std::vector<std::string> on;
  double weight = 0, spacing = 0;
  std::array<double, 2> scale{};
  std::optional<double> clump, water;
};
ScatterRule scatter_rule(const Value& json);
struct ScatterRegion {
  std::string id;
  Rect rect{};
  std::vector<ScatterRule> rules;
  double density = 1, clear = 0;
};
struct Road {
  std::string id, kind;
  std::vector<Tile> path;
};
struct WaterFeature {
  std::string id, kind;
  double level = 0;
  std::optional<Tile> at;
  std::optional<std::vector<Tile>> path;
};
struct Spawn {
  std::string id;
  double player = 0, team = 0;
  Tile at{};
  std::optional<Tile> natural;
};
struct Marker {
  std::string id, kind;
  V3 pos{0, 0, 0};
  std::vector<std::string> tags;
  Value data;
};
struct Region {
  std::string id, kind;
  Rect rect{};
  std::vector<std::string> tags;
  std::optional<std::string> script;
};
struct Resource {
  std::string id, kind;
  Tile at{};
  double amount = 0;
  std::optional<double> owner;
};
struct ContentRef {
  std::string pack, object;
  Value pins, look;
  std::string style, seed;
};
struct LevelChange {
  std::string kind;
  std::vector<int> chunks;
  std::vector<std::string> ids;
  std::string op;
  double index = 0;
};
Value change_json(const LevelChange& c);

struct LevelSpec {
  std::string id = "level";
  std::optional<std::string> name;
  std::string seed = "1";
  int width = 0, depth = 0;
  double tile_size = 2, step_height = 1;
  int chunk = 32;
  std::shared_ptr<Settings> settings;
};

struct History;

class Level {
 public:
  explicit Level(const LevelSpec& spec);
  /** levelOf(doc): types matched by name onto the engine's table. */
  static std::unique_ptr<Level> of(const Value& doc);
  ~Level();

  std::string id, name, seed;
  terrain::Terrain terrain;
  std::shared_ptr<Settings> settings;
  /** In the order they were placed. */
  std::vector<Thing> things;
  std::vector<ScatterRegion> scatter;
  std::vector<Road> roads;
  std::vector<WaterFeature> water;
  std::vector<Spawn> spawns;
  std::vector<Marker> markers;
  std::vector<Region> regions;
  std::vector<Resource> resources;
  Value meta = Value(json::Object{});

  double version() const { return version_; }
  void changed(const LevelChange& change);
  std::uint64_t on_change(std::function<void(const LevelChange&)> fn);
  void off_change(std::uint64_t id);
  Thing* thing(std::string_view id);
  void put(Thing thing);
  bool erase(std::string_view id);

  world::Thing settings_thing(const Thing& thing) const;
  /** The level's style. */
  std::string style_of() const;
  std::string style_of(const Thing& thing) const;
  std::string style_of(const Region& region) const;
  ContentRef ref_of(const Thing& thing) const;
  std::vector<std::uint8_t> blocked() const;
  terrain::PathGrid path_grid(terrain::MoveClass move_class = terrain::MoveClass::ground, terrain::PathOptions options = {}) const;
  Value to_document() const;

 private:
  friend struct History;
  friend History& history_of(Level&);
  Level(std::string id, std::string name, std::string seed, const terrain::TerrainSpec& spec, std::shared_ptr<Settings> settings);
  double version_ = 0;
  std::vector<std::pair<std::uint64_t, std::function<void(const LevelChange&)>>> listeners_;
  std::uint64_t next_listener_ = 0;
  std::unique_ptr<History> history_;
};

/** Value of keel/level (schema.ts). */
schema::Type level_schema();
std::vector<std::uint8_t> encode_level(const Value& doc, codec::HeaderMode header = codec::HeaderMode::id);
Value decode_level(std::span<const std::uint8_t> bytes);

/** BIOMES: data, by name, in order. */
const Value& biomes();
std::vector<std::string> biome_names();

// content.ts: what's left of a resolver with no `object`: which objects a pack has.
struct ContentResolver {
  std::function<std::vector<std::string>(const std::string& pack)> list;
};
ContentResolver placeholder_content();
ContentResolver chain_content(std::vector<ContentResolver> list);
inline constexpr std::string_view FOLIAGE_PACK = "packs/foliage", BUILDINGS_PACK = "packs/buildings", BRIDGE_OBJECT = "bridge";
const std::vector<std::string>& content_houses();

// fairness.ts
inline constexpr std::array<std::string_view, 5> SYMMETRIES{"none", "mirror", "rot2", "rot4", "wedges"};
std::array<double, 2> canonical(double x, double z, double cx, double cz, std::string_view sym, double n);
std::vector<std::array<double, 2>> symmetric_positions(int n, std::string_view sym, int width, int depth, double radius = 0.72, double turn = 0);
struct PlayerMetrics {
  double player = 0, to_natural = 0, to_enemy = 0, to_middle = 0, choke = 0, resources = 0, height = 0;
};
struct FairnessReport {
  std::vector<PlayerMetrics> players;
  std::array<double, 6> spread{};  // to_natural, to_enemy, to_middle, choke, resources, height
  std::string worst_metric = "none";
  double worst_spread = 0, tolerance = 0.05;
  bool pass = false, connected = true;
};
struct FairnessOptions {
  terrain::MoveClass move_class = terrain::MoveClass::ground;
  double tolerance = 0.05;
  const terrain::PathGrid* grid = nullptr;
  std::optional<Tile> middle;
};
FairnessReport fairness(const Level& level, const FairnessOptions& options = {});

// scatter.ts
struct ScatterInstance {
  std::string id, region;
  double rule = 0;
  std::string pack, object;
  V3 pos{0, 0, 0};
  double yaw = 0, scale = 1;
};
/** bulkStream(S): the fast float source. */
std::function<double()> bulk_stream(NamedStream& S);
std::vector<std::array<double, 2>> poisson_disk(const std::array<double, 4>& rect, double radius, NamedStream& S, int k = 10, int max = 400000);
std::vector<std::uint8_t> clear_mask(const Level& level, double clear);
std::vector<ScatterInstance> expand_scatter(const Level& level, const ScatterRegion& region);
std::vector<ScatterInstance> expand_all(const Level& level);

// roads.ts
struct RoadOptions {
  int max_span = 8;
  const std::vector<std::uint8_t>* avoid = nullptr;
  double water = 6;
};
std::optional<std::vector<Tile>> road_path(const terrain::Terrain& t, Tile from, Tile to, const RoadOptions& options = {});
std::vector<std::array<int, 2>> road_network(const std::vector<Tile>& points, int extra = 0);

// generate.ts
inline constexpr std::array<std::string_view, 4> TEMPLATES{"island", "valley", "highlands", "archipelago"};

/** The chooser: lockable choices, each on its own stream. */
class Chooser {
 public:
  Chooser(Seed seed, std::shared_ptr<Settings> settings, double attempt = 0);
  Value choose(std::string_view key, std::span<const Value> options, const MaybeThing& thing = std::nullopt, std::optional<std::span<const double>> weights = std::nullopt) const;
  Value int_(std::string_view key, double a, double b, const MaybeThing& thing = std::nullopt) const;
  Value between(std::string_view key, double a, double b, const MaybeThing& thing = std::nullopt) const;
  Value chance(std::string_view key, double p, const MaybeThing& thing = std::nullopt) const;
  Value propose(std::string_view key, const Value& rolled, const MaybeThing& thing = std::nullopt) const;
  NamedStream stream(std::string_view label) const;

 private:
  NamedStream choice(std::string_view key, const MaybeThing& thing) const;
  Seed seed_;
  std::shared_ptr<Settings> settings_;
  std::string suffix_;
};

/** A world generator a level can run (keel/worldgen implements it; the level knows only this). */
class LevelWorld {
 public:
  virtual ~LevelWorld() = default;
  virtual std::string key() const = 0;
  /** Fill the terrain's heights, types and water (and ramps, flags). */
  virtual void fill(terrain::Terrain& terrain, const std::string& seed, double sea) = 0;
  /** The type a graded apron tile wears at a height (nothing: the level's own rule). */
  virtual std::optional<std::string> type_at(int, int, int) { return std::nullopt; }
  /** After everything: things, markers, meta the world adds. */
  virtual void finish(Level&) {}
};

struct GenerateOptions {
  std::string seed;
  int width = 0, depth = 0, players = 2, team_size = 1;
  double tile_size = 2, step_height = 1;
  int chunk = 32;
  /** A Settings, or lock text ("scene/level.biome=desert;id:lake-0/radius=6"). */
  std::shared_ptr<Settings> settings;
  std::optional<std::string> locks;
  std::optional<ContentResolver> content;
  std::optional<std::string> id, name;
  double attempt = 0;
  std::shared_ptr<LevelWorld> world;
};
struct Generated {
  std::unique_ptr<Level> level;
  std::vector<std::string> warnings;
};
/** generateLevel a step at a time: one call of next() is one of its laps. STAGES in order. */
class LevelSteps {
 public:
  static constexpr std::array<std::string_view, 12> STAGES{"choices", "height", "types", "world", "bases", "lakes", "rivers", "ramps", "resources", "roads", "buildings", "finish"};
  explicit LevelSteps(GenerateOptions options);
  ~LevelSteps();
  bool done() const;
  /** Runs the next stage and says which ("world" only with a world generator). */
  std::string next();
  /** The result, once done. */
  Generated take();

 private:
  struct Run;
  std::unique_ptr<Run> run_;
};
Generated generate_level(GenerateOptions options);
struct FairResult {
  Generated generated;
  double attempt = 0;
  bool pass = false;
  double spread = 0;
};
/** Generate, measure and reroll until it passes or `tries` run out; the fairest comes back. `measure` gives pass and its worst spread. */
FairResult generate_fair(const GenerateOptions& options, const std::function<std::pair<bool, double>(const Level&)>& measure, double tries = 8);

// ops.ts
const Value& level_ops();
struct LevelOpError {
  double index = 0;
  std::string op;
  std::optional<std::string> field;
  std::string message;
};
Value error_json(const LevelOpError& e);
struct Validated {
  bool ok = true;
  std::vector<LevelOpError> errors;
};
Validated validate_level_ops(const Value& ops);
struct LevelOpResult {
  bool ok = false;
  LevelChange event;
  LevelOpError error;
};
LevelOpResult apply_level_op(Level& level, const Value& op, std::optional<double> index = std::nullopt);
struct LevelRunResult {
  bool ok = false;
  std::vector<LevelOpError> errors;
  std::vector<LevelChange> events;
};
LevelRunResult run_level_ops(Level& level, const Value& ops, bool atomic = true);
/** streamLevelOps: one at a time, each handed over before the next runs. */
void stream_level_ops(Level& level, const Value& ops, const std::function<void(const LevelOpResult&)>& each);
std::string level_op_reference();

}  // namespace keel::level
