// molten-level@1: the map a game starts on. Players, teams and start spots; placed things (a kind's row, made at tick 0);
// placed generators (a recipe, its version, seed and params, made from those and never stored baked); regions; the biome
// table; and terrain, a generator plus painted layers in 32x32 chunks, one file per chunk with its digest in the level.
// `molten level check|edit|palette`, and what `molten check` reads of a game's `level "FILE"` line.
#pragma once
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "diag.hpp"
#include "project.hpp"

namespace molten {

struct Args;

inline constexpr int kChunk = 32;  // A painted layer's chunk is kChunk x kChunk cells.

// A JSON value with the line it starts on, so a problem can say where.
struct LJ {
  // Define these after LJ is complete, for the recursive object fields.
  LJ() noexcept;
  LJ(const LJ&);
  LJ(LJ&&) noexcept;
  LJ& operator=(const LJ&);
  LJ& operator=(LJ&&) noexcept;
  ~LJ();

  enum Kind { Null, Bool, Num, Str, Arr, Obj } kind = Null;
  bool yes = false;
  std::string text;  // A string, or a number as spelled.
  std::vector<LJ> items;
  std::vector<std::pair<std::string, LJ>> fields;
  int line = 1;
  const LJ* find(const std::string& name) const;
};

bool parse_lj(const std::string& text, LJ& out, std::string& why);
// One line, `{"a": 1, "b": [2, 3]}`: the spelling a level and an op are written in.
std::string write_lj(const LJ& v);

// A placed row of a game kind, by kind and key.
struct LevelThing {
  std::string kind;
  LJ key;
  LJ owner;  // Null for none.
  LJ at;     // Map [x, y], world [x, y, z], or Null.
  std::vector<std::pair<std::string, LJ>> fields;  // By name.
  // The scene (EU), each Null when it isn't there. locked: true keeps it where it is across seeds. spawn: a rule it's
  // solved by per seed, {"region"}, {"anchor", "radius" | "offset"}, {"point", "radius"} or {"player", "radius"}, with
  // "apart". from: where a bake made it, {"gen", "id", "version", "seed", "key"}.
  LJ locked, spawn, from;
  // Its transform (EU1), each Null when it isn't there: rot, degrees (a yaw, or [yaw, pitch, roll]); scale (one, or
  // [x, up, y]); parent, {"kind", "key"} of another placed thing, which makes `at` its parent's. level_xform.hpp.
  LJ rot, scale, parent;
  int line = 0;
};

// A placed generator: made from gen, version, seed and params, at a point or over a region. Scatter has a density.
struct LevelGen {
  std::string id;  // The level's own name for it, so an op can find it.
  std::string gen;      // module.recipe
  std::string version;  // What it was placed with: the manifest's version, or the module's digest.
  LJ seed;
  std::vector<std::pair<std::string, LJ>> params;
  LJ at;          // Map [x, y], world [x, y, z] for kind generators, or Null
  std::string region;  // Or a region's name.
  LJ density;     // Scatter: how many per 32x32 cells, or Null.
  // A kind generator's (gen is one of the game's kinds, no colon): how many rows, the first key, a radius about "at",
  // how far apart, and its locked rows [{key, at, fields}]. Each Null when it isn't there. scene_solve.hpp says how.
  LJ count, key, radius, apart, locked;
  // A catalog generator's (gen has a colon): locked is {"seed": S|null}, the scene seed it keeps drawing from whatever seed
  // the scene plays; from is {"seed", "genSeed", "version": "molten-gen@2"} once a static bake fixed what it draws from, its
  // "seed" then the very seed it draws (gen_seed in level.cpp). Each Null when it isn't there.
  LJ from;
  int line = 0;
};

struct LevelRegion {
  std::string name;
  bool polygon = false;
  std::vector<LJ> points;  // A rect: x0, y0, x1, y1. A polygon: [x, y] pairs.
  LJ biome;                // Overrides the biome layer inside it, or Null.
  int line = 0;
};

struct LevelChunk {
  int cx = 0, cy = 0;
  std::string digest;
  int line = 0;
};

struct LevelLayer {
  std::string name;
  int fill = 0;
  std::vector<LevelChunk> chunks;  // By cy then cx.
  int line = 0;
};

struct LevelEntry {  // A team, a player or a biome: an id, a name and what else it holds.
  LJ id;
  std::string name;
  LJ team, start;  // A player's.
  int line = 0;
};

struct Level {
  LJ width, height;
  LJ seed;  // The scene seed every generator draws from, or Null: scene_solve.hpp.
  std::vector<LevelEntry> biomes, teams, players;
  std::vector<LevelThing> things;
  bool behaviours_present = false;
  std::vector<LJ> behaviours;  // molten-behaviour@1 attachments in saved presentation order.
  std::vector<LevelGen> gens;
  std::vector<LevelRegion> regions;
  LevelGen terrain;  // gen empty for none. Its id is "terrain".
  bool has_terrain = false;
  std::vector<LevelLayer> layers;
};

struct LevelProblem {
  Code code;
  int line;
  std::string message;
  bool notice = false;  // Not a problem: an upgrade waiting. It never refuses an edit or stops a build.
};

// Reads a level's text. False with problems when it isn't molten-level@1.
bool read_level(const std::string& text, Level& out, std::vector<LevelProblem>& problems);
// The one canonical text: the same level always gives the same bytes, in a stable order.
std::string write_level(Level& level);
// Where a level's chunk files go: arena.level.json keeps them in arena.chunks/LAYER/CX_CY.hex.
std::string chunk_path(const std::string& level_path, const std::string& layer, int cx, int cy);

// A generator a level can place, from the engine's catalog (catalog/catalog.json) and the `keel-generators@1` file beside
// each module's manifest. Its id is MODULE:NAME, as keel/flora:scatter, and its version is the module's in the catalog.
struct GenParam {
  std::string name, type;  // f64, f32, i32, u32, bool, text, biome or enum
  std::string low, high, fallback;  // As written, empty for none. No default means a level gives it.
  std::vector<std::string> values;  // enum
};
// A version a module still makes, besides its catalog version: generators.json's "kept". A level pinned to one builds as it
// was saved; one pinned to a version neither the catalog nor "kept" has can't be made (MOL0807, an error).
struct GenKept {
  std::string version, entry;  // entry empty: the generator's own
  std::vector<GenParam> params;
  bool same_params = true;     // No "params": the generator's own
};
struct GenInfo {
  std::string id, module, name, version, category, entry, manifest;
  std::vector<GenKept> kept;
  bool native = false;   // It has a C++ port, so the native play host makes it. Else it's browser only.
  bool scatter = false;  // Placed over a region with a density.
  std::vector<std::string> biomes;  // Empty: any biome.
  std::vector<GenParam> params;
};
struct Palette {
  std::string catalog;  // The catalog it came from, or empty when none was found.
  std::vector<GenInfo> gens;
  std::vector<GenInfo> ui;  // Category "ui" (M18's UI kit recipes): a game's theme names one, a level never places it.
  std::vector<std::string> biomes;  // keel/biome's ids, in its order.
  std::vector<std::string> problems;  // A generators.json that's wrong: it's left out, and this says why.
};
// The catalog above `from` (a file or folder), else KEEL_CATALOG.
Palette level_palette(const std::string& from);

// What `molten check` says of the game's level, at its `level` line.
// `snapshot --level L`: the game starts on L in place of its `level` line's file, as a build of it with that line
// would. g_level_taken says a `level` line took it.
extern std::string g_level_path;
extern bool g_level_taken;
void check_game_level(Project& project, Diagnostics& diags);

// The level a build plays: a cut's own (Project::cut_level_text) when it lowers a cut, else the level as read.
inline const std::string& played_level(const Project& p) { return p.lowers_cut ? p.cut_level_text : p.level_text; }
// A row of a cut's level, for its ROM: the kind it's held in (a whole one), and each of its key and in fields' values,
// in the kind's order.
struct LevelRow {
  Decl* kind = nullptr;
  std::vector<std::pair<Decl*, LJ>> values;
};
std::vector<LevelRow> cut_level_rows(const Project& project);

// The run layer's level, for a game with a `level` line. A kind's entry says where a placed thing's key, `at` and owner
// go, and which fields are fixed point. `begin` spawns the placed things, in the level's order, before `event begin`.
std::string level_kind_cpp(const Decl& kind);
// With regions (a trigger tests them), a level whose regions differ is refused: region tests are built in.
// A level that uses the scene (a seed, a kind generator or a spawn rule) carries scene_solve.hpp, its walk layer as built
// from the chunks beside `path`, and the seed the editor sets: level_text is what it plays, solved per seed.
// `shapes` gives it the editor's shapes even when the level as built has none, as a play build does: a shape placed later
// then shows after `level FILE`, with no rebuild.
// `gens` gives it the catalog's generators (level_gens, kWorldGensCpp) even when the level as built places none, as a play
// build does; a level that places some always has them. Each draws from the scene seed (its own, `seed N`'s, or a lock's).
// `xform` gives it the transforms (rot, scale and parent, level_xform.hpp) even when the level as built has none, as a play
// build does; `takes` is level_kind_takes_cpp of each kind it can spawn.
std::string level_runtime_cpp(const std::string& text, const std::vector<std::string>& kinds, const std::vector<BuiltRegion>& regions = {}, const std::string& path = "", bool shapes = false, bool gens = false, bool xform = false,
                              const std::vector<std::string>& takes = {}, const std::string& behaviours = "");
// What a kind takes of a placed thing's world transform (EU1), as a level_takes entry, or "" when it takes nothing.
std::string level_kind_takes_cpp(const Decl& kind);
// True when a level's text gives a placed thing a rot, a scale or a parent.
bool xform_level(const std::string& text);
// True when a game has an in at: Vec3 placement input. World helpers are emitted only for these games.
bool world_level(const Project& project);
// molten_world's shapes' turns and the app's hook for them (level_draw_shape_turned), for a build with shapes and transforms.
extern const char* const kWorldTurnsCpp;
std::string level_runtime_ts(const Project& project, const std::vector<std::string>& kinds, bool typed, bool shapes = false, bool xform = false);
// level_xform.hpp's TS twin (level_xform_ts.cpp), typed or not: BigInt, so it makes C++'s bits.
std::string level_xform_ts(bool typed);
// True when a play build of this game takes the editor's shapes: it has a level, and no kind of its own called "shape".
bool play_shapes(const Project& project);
// molten_level_link.hpp: `keel_level`, what the desktop host calls for `level FILE` on the editor link.
extern const char* const kLevelLinkCpp;
// molten_level_link.hpp's tail: the level's file as the build's `level` line names it (`built`, from the entry's folder),
// and keel_level_place, `P NAME` for NAME.level.json in a folder the host gives (the app's level_folder, from the builder).
std::string level_link_places_cpp(const std::string& built);
// True when a level's text uses the scene: a "seed", a gen whose "gen" names a game kind, or a thing with a "spawn".
bool scene_level(const std::string& text);
// molten_level_link.hpp's more for such a level: keel_level_seed and keel_seed, behind MOLTEN_SCENE_SEED.
extern const char* const kSceneLinkCpp;
// True when a level places things of the built-in kind "shape": a packages/shapes node each, which the game hands its app.
bool shapes_level(const std::string& text);
// molten_world's holder of them and the app's hook, for such a level.
extern const char* const kWorldShapesCpp;
// True when a level places a catalog generator (a gen whose "gen" is MODULE:NAME) or has terrain's.
bool gens_level(const std::string& text);
// True when a play build of this game takes the catalog's generators: it has a level, and no kind of its own called "gen".
bool play_gens(const Project& project);
// molten_world's holder of a level's catalog generators and the app's hook (level_draw_gen), for such a level.
extern const char* const kWorldGensCpp;
// molten_level_link.hpp's `seed N` for a level with catalog generators and no scene: keel_seed sets the seed they draw from.
extern const char* const kGenSeedLinkCpp;
// scene_ts.cpp: the solver's TS twin, typed or not.
std::string scene_solve_ts(bool typed);

int run_level(const Args& a);
// One op on the level at `path`, as `molten level edit` applies it: `molten edit` sends its level ops here.
int level_edit(const Args& a, const std::string& path, std::string op_text);

}  // namespace molten
