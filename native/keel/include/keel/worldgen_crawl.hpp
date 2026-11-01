// packages/worldgen: crawl-themes.ts, dungeon-dress.ts, dungeon-scene.ts, dungeon-light.ts and runner.ts. The acts of a dungeon as data, a
// fair plan dressed into a place, the place as quads for the renderer, light and sight on the CPU, and a dungeon laid out as a run.
#pragma once

#include <memory>

#include "keel/colour.hpp"
#include "keel/worldgen_dungeon.hpp"

namespace keel::worldgen {

// ---------------------------------------------------------------- crawl-themes.ts

struct RampSpec {
  double h = 0, c = 0;
  std::array<double, 2> L{0, 0};
  std::optional<double> shift;
};
inline constexpr std::array<std::string_view, 24> CRAWL_RAMPS{"floor", "floorAlt", "corridor", "wall", "wallAlt", "cap", "trim", "moss", "water", "lava", "wood", "iron", "gold", "rug", "rugAlt", "bone", "abyss", "glow", "flame", "ivy", "dirt", "magic", "mist", "shaft"};
inline constexpr int RAMP_LENGTH = 10;
inline constexpr std::array<std::string_view, 16> CRAWL_ROOM_KINDS{"entry", "stairwell", "throne", "shrine", "vault", "crypt", "library", "armoury", "storage", "prison", "sewer", "hall", "cavern", "forge", "garden", "well"};
inline constexpr std::array<std::string_view, 4> CRAWL_ACTS{"crypt", "cave", "forge", "ruin"};
using Rgb3 = std::array<double, 3>;
struct CrawlLight {
  Rgb3 colour{0, 0, 0};
  double radius = 0, strength = 0, flicker = 0, speed = 0;
};
struct CrawlDecor {
  double moss = 0, cracks = 0, puddles = 0, stains = 0, grates = 0, niches = 0, ivy = 0, lava_cracks = 0, broken = 0, shafts = 0;
};
struct CrawlTheme {
  std::string id, title, profile, liquid, air_ambient;
  int wall_style = 0, floor_style = 0, floor_corridor = 0;
  std::array<double, 2> wall_height{0, 0};
  double wall_thickness = 0, wall_rough = 0;
  std::map<std::string, RampSpec, std::less<>> ramps;
  Rgb3 ambient{0, 0, 0};
  double remembered = 0;
  std::map<std::string, CrawlLight, std::less<>> lights;
  double abyss_depth = 0, abyss_mist = 0;
  Rgb3 abyss_fog{0, 0, 0};
  std::optional<Rgb3> abyss_glow;
  /** Room kinds by weight, in the theme's order: the order draws. */
  std::vector<std::pair<std::string, double>> rooms;
  CrawlDecor decor;
  bool air_fire = false;
  double torch_every = 0;
  /** The theme as it was given: what it saves as. */
  Value json;
};
CrawlTheme crawl_theme_of(const Value& v);
const Value& to_json(const CrawlTheme& t);
/** The four acts. Throws nothing; crawl_theme falls back on crypt as dressDungeon does. */
const std::map<std::string, CrawlTheme, std::less<>>& crawl_themes();
const CrawlTheme& crawl_theme(std::string_view id);
std::vector<RGB> crawl_ramp(const RampSpec& r, int n = RAMP_LENGTH);
struct CrawlPalette {
  int width = 0, height = 0;
  std::vector<std::uint8_t> rgba;
};
CrawlPalette crawl_palette(const CrawlTheme& theme);

// ---------------------------------------------------------------- dungeon-dress.ts

enum FloorCode : std::uint8_t { kFloorRoom = 0, kFloorCorridor = 1, kFloorCave = 2, kFloorWater = 3, kFloorLava = 4, kFloorPit = 5, kFloorBridge = 6, kStairsUp = 7, kStairsDown = 8, kFloorDoor = 9, kFloorWall = 10 };
enum DecorBit : std::uint8_t { kCracked = 1, kMoss = 2, kPuddle = 4, kGrate = 8, kStain = 16, kLavaCrack = 32, kSigil = 64, kBroken = 128 };
inline constexpr std::array<int, 4> DIR_X{1, 0, -1, 0}, DIR_Z{0, 1, 0, -1};

struct PropRule {
  double radius = 0.4;
  std::string place = "floor";
  bool block = false, destructible = false, openable = false;
  std::optional<std::string> light;
  bool back = false;
};
using PropRules = std::map<std::string, PropRule, std::less<>>;
const PropRules& dungeon_prop_rules();
PropRule prop_rule_of(const Value& v);

struct DressedRoom {
  int id = 0, i0 = 0, j0 = 0, i1 = 0, j1 = 0;
  std::string kind;
  std::vector<int> cells, entries;
};
struct DressedProp {
  std::string id;
  double x = 0, z = 0, yaw = 0, seed = 0;
  Value pins = Value(json::Object{});
  bool block = false, destructible = false, openable = false;
  int room = -1, wall = -1, light = -1;
};
struct DressedLight {
  double x = 0, y = 0, z = 0;
  std::string kind;
  double radius = 0;
  Rgb3 colour{0, 0, 0};
  double strength = 0, flicker = 0, speed = 0, seed = 0;
  int prop = -1;
  bool flame = false;
};
struct DressedDoor {
  int cell = 0, i = 0, j = 0, axis = 0;
  bool locked = false, jambs = false;
};
struct Stairs {
  int i = 0, j = 0, dir = 0;
};
struct Rug {
  int i0 = 0, j0 = 0, i1 = 0, j1 = 0, style = 0;
};
struct DungeonDressing {
  CrawlTheme theme;
  int w = 0, d = 0;
  double tile = 2;
  std::vector<std::uint8_t> cells, floor, decor, variant;
  std::vector<std::int16_t> room_of;
  std::vector<DressedRoom> rooms;
  std::vector<DressedProp> props;
  std::vector<DressedLight> lights;
  std::vector<DressedDoor> doors;
  std::vector<Rug> rugs;
  std::optional<Stairs> stairs_up, stairs_down;
  std::vector<int> pillars;
  std::vector<std::uint8_t> blocked;
  Cellat start{0, 0}, exit{0, 0};
  std::optional<Cellat> key, boss;
  Value stats = Value(json::Object{});
};
struct DressOptions {
  std::optional<std::string> seed;
  std::optional<double> tile, density;
  std::optional<PropRules> rules;
};
DressOptions dress_options_of(const Value& v);
/** dressDungeon a stage at a time: the rooms, the lanes, chasms, floors, doors, stairs, the template's props, then each room, corridors, lava, the last check. */
class DressSteps {
 public:
  DressSteps(const Dungeon& dungeon, const CrawlTheme& theme, const DressOptions& options = {});
  DressSteps(DressSteps&&) noexcept;
  ~DressSteps();
  bool done() const;
  void next();
  /** How many steps have run. */
  int ran() const;
  DungeonDressing take();

 private:
  struct State;
  std::unique_ptr<State> state_;
};
DungeonDressing dress_dungeon(const Dungeon& dungeon, const CrawlTheme& theme, const DressOptions& options = {});
/** By theme id; an unknown one wears crypt. */
DungeonDressing dress_dungeon(const Dungeon& dungeon, std::string_view theme = "crypt", const DressOptions& options = {});
Value to_json(const DungeonDressing& S);
/** One dressing for one set of arguments, however many ask, while someone holds it. */
std::shared_ptr<const DungeonDressing> shared_dressing(const Dungeon& dungeon, std::string_view theme, const Value& options);
DungeonDressing dressing_of(const Value& v);
/** One room alone out of its dressing: the room, the props standing in it and their lights, with the same bits as in the whole. Throws on an unknown id. */
Value dressed_room_alone(const DungeonDressing& S, int room);
/** The room's name in the part table: `room:<id>:<kind>`. */
std::string room_part_name(const DressedRoom& r);

// ---------------------------------------------------------------- dungeon-scene.ts

inline constexpr int QUAD_FLOATS = 16;
enum QuadKind : int { kQuadFlat = 0, kQuadCap = 1, kQuadFace = 2, kQuadInner = 3, kQuadFree = 4 };
enum Material : int { kMatFloor = 0, kMatCorridor = 1, kMatCave = 2, kMatBridge = 3, kMatWater = 4, kMatLava = 5, kMatWall = 6, kMatCap = 7, kMatPillar = 8, kMatDoor = 9, kMatLocked = 10, kMatStair = 11, kMatLintel = 12, kMatDrop = 13, kMatTrim = 14, kMatOpening = 15, kMatBeam = 16, kMatBedrock = 17 };
inline constexpr int SUB = 4;
inline constexpr double NO_COLUMN = 1e9;
enum FineKind : std::uint8_t { kFineVoid = 0, kFineFloor = 1, kFineWall = 2, kFinePit = 3, kFineLiquid = 4, kFinePillar = 5 };
struct SceneFlame {
  double x = 0, y = 0, z = 0;
  int kind = 0;
  double size = 0, seed = 0;
  int light = 0;
};
struct SceneDoor {
  int index = 0;
  double x0 = 0, z0 = 0;
  int axis = 0;
  bool locked = false;
  double at = 0;
  bool front = false;
};
struct DungeonScene {
  int w = 0, d = 0;
  double tile = 2;
  int fw = 0, fd = 0;
  std::vector<std::uint8_t> fine;
  std::vector<float> height;
  std::vector<std::uint8_t> walk;
  std::vector<float> quads;
  int count = 0;
  /** A part id per quad, apart from its floats: the dressed room whose cell it stands on, or -1 for what stands between rooms. */
  std::vector<std::int32_t> part;
  std::vector<SceneFlame> flames;
  std::vector<SceneDoor> doors;
  double abyss = 0;
  Value stats = Value(json::Object{});
};
DungeonScene build_dungeon_scene(const DungeonDressing& S, bool all_faces = false);
/** One scene for one dressing and camera, however many ask, while someone holds it. */
std::shared_ptr<const DungeonScene> shared_scene(const DungeonDressing& S, bool all_faces = false);
bool walkable_at(const DungeonScene& s, double x, double z);
/** One part's quads, QUAD_FLOATS each, in the order the whole has them. */
std::vector<float> scene_part(const DungeonScene& s, int part);
Value to_json(const DungeonScene& s);
DungeonScene scene_of(const Value& v);

// ---------------------------------------------------------------- dungeon-light.ts

inline constexpr int MASK_PER_METRE = 2;
struct LightMask {
  int size = 0;
  double x0 = 0, z0 = 0;
  std::vector<std::uint8_t> data;
};
LightMask light_mask(const DungeonScene& s, double x, double z, double radius);
/** Fog of war. Plain members: what it knows is what it saves. */
class Fog {
 public:
  explicit Fog(const DungeonDressing& dressing, double radius = 12, double remembered = 0.42);
  using Closed = std::function<bool(int)>;
  void look(double x, double z, const Closed& closed = nullptr);
  bool ease(double dt);
  void reveal_all();
  std::vector<std::uint8_t> seen, visible, shown;
  std::vector<float> level;
  int seen_count = 0, visible_count = 0;

 private:
  void set_visible(int k);
  const DungeonDressing& S_;
  double radius_;
  int rem_;
};

// ---------------------------------------------------------------- runner.ts

struct RunnerLeg {
  Cellat from{0, 0}, to{0, 0};
  int heading = 0, length = 0;
  std::string turn;
  std::optional<std::array<std::vector<RunnerLeg>, 2>> split;  // left, right
  bool fork = false;
  int hall = -1;
  std::array<int, 2> hall_span{0, 0};
  int hall_reach = 0;
};
struct RunnerParams {
  std::optional<int> legs, width, hall_reach, loop_out;
  std::optional<std::array<int, 2>> length, size, loop_length;
  std::optional<double> halls, forks, loops;
};
RunnerParams runner_params_of(const Value& v);
struct Runner {
  Dungeon dungeon;
  std::vector<RunnerLeg> legs;
  int width = 0;
};
Runner generate_runner(const std::string& seed, const RunnerParams& params = {});
Value to_json(const RunnerLeg& leg);
Value to_json(const Runner& r);
RunnerLeg runner_leg_of(const Value& v);
Runner runner_of(const Value& v);

}  // namespace keel::worldgen
