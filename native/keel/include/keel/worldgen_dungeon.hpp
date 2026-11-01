// packages/worldgen: wfc.ts and dungeon.ts. Wave function collapse, both flavours, and dungeons: a grid of cells with rooms, a start, an exit,
// a key and a boss, made by one of five generators and made fair by one gate.
#pragma once

#include <memory>

#include "keel/worldgen.hpp"

namespace keel::worldgen {

// ---------------------------------------------------------------- wfc.ts

struct WfcModel {
  int count = 0, words = 0;
  std::vector<double> weights;
  /** allowed[d][t]: the bitset of tiles allowed at the neighbour in direction d (0 N, 1 E, 2 S, 3 W) of tile t. */
  std::array<std::vector<std::vector<std::uint32_t>>, 4> allowed;
  std::vector<std::string> names;
  /** Overlapping only. */
  std::vector<std::vector<std::uint8_t>> patterns;
  int N = 0;
};
struct WfcTile {
  std::string name;
  double weight = 0;
  std::array<std::string, 4> edges;
  std::vector<std::string> rows;
};
struct WfcPattern {
  std::string name;
  std::vector<std::string> rows;
  double weight = 0;
  bool rotate = true;
};
struct WfcOptions {
  int width = 0, height = 0;
  /** The seed, already a number (seed_of for a text one, with the label "wfc"). */
  int seed = 0;
  std::function<std::optional<std::vector<int>>(int, int)> constrain;
  std::optional<int> steps, max_backtracks, depth;
};
struct WfcResult {
  bool ok = false;
  std::vector<std::int32_t> grid;
  int contradictions = 0, backtracks = 0, decisions = 0;
  std::string reason;
};
WfcModel tiled_model(std::span<const WfcTile> tiles);
std::vector<WfcTile> edge_tiles(std::span<const WfcPattern> patterns);
struct OverlapOptions {
  int N = 3, symmetry = 8;
  bool periodic = true;
};
WfcModel overlapping_model(std::span<const std::uint8_t> sample, int sw, int sh, const OverlapOptions& options = {});
WfcResult solve_wfc(const WfcModel& model, const WfcOptions& options);
const std::vector<WfcTile>& dungeon_tiles();
const std::vector<WfcTile>& town_tiles();
std::vector<std::uint8_t> wfc_dungeon_cells(std::string_view seed, int w, int d, std::optional<int> steps = std::nullopt);
struct WfcTown {
  std::vector<std::string> plan;
  WfcResult result;
};
WfcTown wfc_town(std::string_view seed, int w, int d, std::optional<int> steps = std::nullopt);

// ---------------------------------------------------------------- dungeon.ts

enum Cell : std::uint8_t { kWall = 0, kFloor = 1, kCorridor = 2, kDoor = 3, kLocked = 4, kWaterCell = 5, kPit = 6 };
inline constexpr std::array<std::string_view, 5> DUNGEON_ALGORITHMS{"bsp", "rooms", "cave", "drunkard", "wfc"};

struct Room {
  int id = 0, x = 0, y = 0, w = 0, h = 0;
  std::string kind;
  std::optional<std::string> template_id;
};
struct DungeonProp {
  int x = 0, y = 0;
  std::string kind;
};
using Cellat = std::array<int, 2>;
struct Dungeon {
  int w = 0, d = 0;
  std::vector<std::uint8_t> cells;
  std::vector<Room> rooms;
  Cellat start{0, 0}, exit{0, 0};
  std::optional<Cellat> key, boss;
  std::vector<DungeonProp> props;
  std::vector<std::array<int, 3>> lights;
  std::string algorithm, seed;
  Value stats = Value(json::Object{});
};
/** A whole dungeon as plain JSON, and back: save and reload. */
Value to_json(const Dungeon& d);
Dungeon dungeon_of(const Value& v);

struct RoomTemplate {
  std::string id;
  std::vector<std::string> roles, rows;
  std::optional<double> weight;
};
RoomTemplate room_template_of(const Value& v);
Value to_json(const RoomTemplate& t);
const std::vector<RoomTemplate>& room_templates();
/** TEMPLATE_PROPS: the letter's prop, or empty. */
std::string_view template_prop(char letter);
/** Is `name` one of TEMPLATE_PROPS's props? */
bool is_template_prop(std::string_view name);
/** A yaw in [-pi, pi]. */
double wrap_yaw(double yaw);

struct DungeonParams {
  std::optional<std::string> algorithm;
  std::optional<double> rooms, min_leaf, loops, fill, steps, coverage;
  std::optional<bool> boss;
  std::optional<std::vector<RoomTemplate>> templates;
  std::optional<int> wfc_steps, tries;
};
DungeonParams dungeon_params_of(const Value& v);
using CellTest = std::function<bool(int)>;
std::vector<std::int32_t> distances(std::span<const std::uint8_t> cells, int w, int d, Cellat from, const CellTest& pass = nullptr);

struct DungeonCheck {
  bool pass = false;
  std::vector<std::string> problems;
  int start_to_exit = 0, start_to_key = 0, open = 0;
};
Value to_json(const DungeonCheck& c);
DungeonCheck check_dungeon(const Dungeon& D, int min_path = 12);

/** generateDungeon an attempt at a time: each next() is one attempt and its check. */
class DungeonSteps {
 public:
  DungeonSteps(std::string seed, int w, int d, DungeonParams params = {});
  bool done() const { return done_; }
  void next();
  int attempts() const { return attempt_; }
  Dungeon take();

 private:
  std::string seed_;
  int w_, d_, tries_, attempt_ = 0;
  DungeonParams params_;
  std::optional<Dungeon> D_;
  bool done_ = false;
};
Dungeon generate_dungeon(std::string seed, int w, int d, DungeonParams params = {});
/** One dungeon for one set of arguments, however many ask, while someone holds it. */
std::shared_ptr<const Dungeon> shared_dungeon(const std::string& seed, int w, int d, const Value& params);

struct ThemeProp {
  std::string pack, object;
  std::optional<double> scale;
};
struct DungeonTheme {
  std::string id, floor, corridor, wall, cave, liquid;
  double wall_height = 1, ambient = 120;
  std::map<std::string, ThemeProp, std::less<>> props;
  std::string biome;
};
/** THEMES: crypt, tomb, ice, hell. */
const std::map<std::string, DungeonTheme, std::less<>>& themes();
const DungeonTheme& theme_named(std::string_view id);
Value to_json(const DungeonTheme& t);
struct LayerOptions {
  int i0 = 0, j0 = 0, level = 0;
  const DungeonTheme* theme = nullptr;  // null: crypt
  int biome = 0;
  double tile_size = 2;
};
struct DungeonLayers {
  TileLayers layers;
  std::vector<WorldThing> things;
};
DungeonLayers dungeon_layers(const Dungeon& D, const TerrainTable& types, const LayerOptions& options = {});
/** One room alone: identity (the dungeon) runs, then that room's rectangle of dungeon_layers, the same bits as in the whole. Throws on an unknown id. */
TileLayers room_alone(const Dungeon& D, const TerrainTable& types, int room, const LayerOptions& options = {});

}  // namespace keel::worldgen
