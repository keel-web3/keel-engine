// Lowers one checked module to a readable C++ header. Pieces with no lowering are listed, never dropped silently.
#pragma once
#include <cmath>
#include <map>
#include <set>
#include <utility>
#include <string>
#include <vector>

#include "ast.hpp"
#include "diag.hpp"
#include "project.hpp"

namespace molten {

struct TunePlan;
struct FlowGraph;

extern const char* const kRuntimeHeader;
extern const char* const kProbeHeader;
// A play build's Flow trace (E5): the recorder its rules report to, and its graph's ids with the host's C calls
// (trace_header.cpp, compiler/docs/flow-trace.md).
extern const char* const kTraceHeader;
std::string trace_link_cpp(const FlowGraph& graph, const std::string& source, const std::set<int>& traced_nodes, const std::set<int>& traced_edges);

// A fixed-point literal as its raw value: nearest, with halves away from zero. Every backend bakes this one number.
// True if a write of `e` to this range could land outside it. A literal took the type as it was checked.
inline bool written_past(const Expr& e, const Type* want) {
  const Expr* x = &e;
  while (x->kind == EK::Paren || (x->kind == EK::Unary && x->text == "-")) x = x->kids[0].get();
  if (x->kind == EK::Int || x->kind == EK::Float) return true;
  if (e.type == want || e.type == nullptr || e.type->kind != TK::Int) return false;
  Bounds have = bounds_of(e.type);
  return have.lo < want->lo || have.hi > want->hi;
}

inline long fixed_raw(double value, int frac) {
  double scaled = value * double(1L << frac);
  double whole = std::trunc(scaled);
  if (std::fabs(scaled - whole) >= 0.5) whole += scaled < 0 ? -1 : 1;
  return long(whole);
}

struct NotLowered {
  Span span;
  std::string piece;
  std::string reason;
};

// A real problem with what a piece names, such as a bad vector file. Unlike NotLowered, --partial doesn't pass it.
struct LowerProblem {
  Code code;
  Span span;
  std::string message;
};

// What the tick needs from one module, for world.hpp. Each text is a line of C++ reading `w`.
struct WorldOn {
  Decl* event = nullptr;
  std::string keys;  // The key column to find the row by, or empty for a state.
  std::string call;  // Reads r_ and e_.
};

struct WorldQueue {
  Decl* event = nullptr;
  std::string name;  // The Outbox field.
};

// A table as the tools see it: its real name, and each stored field. `lets` is a call taking `v`, or empty.
struct WorldTable {
  std::string name, module, member;
  std::vector<std::string> columns;
  std::string lets;
};

// A `var ... save "name"`: which store it lives in, and the C++ that reads it.
struct WorldSave {
  std::string store, name, column;
};

struct WorldInput {
  std::string name, space, field, type;  // input.fire, its C++ namespace, name and type.
};

// What a run can do from outside. Each `body` is C++ reading `w` and `j`, the JSON of the input.
struct WorldEntry {
  std::string name, body;
};

struct WorldParts {
  std::vector<WorldTable> tables;
  std::vector<WorldInput> inputs;
  std::vector<WorldSave> saves;
  std::vector<std::string> stubs;   // Names the engine must provide for this build.
  std::vector<std::string> always;  // Calls reading `w` and `report_`.
  std::vector<WorldEntry> sends, spawns, actions, attachments;
  std::string begin;                // The handler of `event begin`, reading `w` and `e_`.
  std::vector<std::pair<std::string, size_t>> costs;  // tool builds: a piece's path and the C++ it became, in bytes.
  std::vector<std::string> members;
  // Each member of World and the fields of its struct, in order: what a play build's state file writes out (states.cpp).
  std::vector<std::pair<std::string, std::vector<std::string>>> walk;
  std::vector<std::string> start;
  std::vector<std::string> pauses;
  std::vector<WorldOn> ons;
  std::vector<WorldQueue> queues;
  std::vector<std::string> rules;
  std::vector<std::string> paused;  // Rules that run while the game is paused, and only then.
  std::vector<std::string> apply;
  std::vector<std::string> faces;
  std::vector<std::string> draws;
  // The UI layer (M17), for a game on it: each screen's call into mol_ui::Layer `ui`, and the theme's lines, if this
  // module has the theme. `ui` is the same in every module of a build.
  bool ui = false;
  std::vector<std::string> ui_draws;
  std::string ui_theme;
  std::string ui_kit;  // Its UI kit's line (M18), if the theme names one.
  std::string box;  // This module's Outbox type, or empty.
  std::string box_name;
  bool level = false;                    // The game's `level` line is in this module, and project.level_text is its text.
  std::string level_text;
  std::string behaviour_schema;  // Empty for a game without behaviour declarations.
  std::string level_path;
  std::vector<std::string> level_kinds;  // level_kind_cpp of each kind this module can spawn.
  std::vector<BuiltRegion> level_regions;  // The regions its triggers test, from project.built_regions.
  bool level_shapes = false;  // Its level hands the app the editor's shapes: the level has some, or it's a play build.
  int shape_line = -1;        // A play build's: the views line every shape is drawn by, so a pick, sel and frame find it.
  bool level_gens = false;    // Its level hands the app the catalog's generators: the level places some, or it's a play build.
  int gen_line = -1;          // A play build's: the views line each generator's pieces are drawn by, its row the generator's.
  bool level_xform = false;   // Its level gives things a rot, scale or parent (EU1): the level has some, or it's a play build.
  std::vector<std::string> level_takes;  // level_kind_takes_cpp of each kind this module can spawn that takes any.
};

// One number in the source, as a probe build knows it.
struct ProbeNumber {
  std::string key;   // file:line:col, what `try` calls it.
  std::string text;  // As written.
  std::string in;    // The piece it stands in.
  std::string kind;  // f64, i32 and the like.
  std::string line;  // Its line of source.
  double value = 0;
};

struct LoweredCpp {
  std::vector<ProbeNumber> numbers;
  WorldParts world;
  std::string header;
  std::string check;  // The vectors and always lines, as a program. Empty when the module has neither.
  std::vector<NotLowered> skipped;
  std::vector<LowerProblem> problems;
  std::vector<Module*> uses;  // Real modules this one includes.
  std::vector<std::pair<std::string, std::string>> manifests;  // One file name and its JSON per recipe with parts.
  std::set<const Decl*> consts;  // The consts it lowered.
  bool tunes = false;            // A play build, and it has a tune_apply_(): something here reads a tunable.
  std::set<int> traced_nodes, traced_edges;  // A play build's Flow trace: the graph's nodes and edges a hook here reports.
};

// A play build's drawn lines and places, for the editor's class views, its pick and its `P` (views.hpp). Each draw, show
// and screen asks `mol_view::on(ID, r)` before it draws, ID its place in `lines`. A place is a screen (a menu), or one value
// of a state's enum var (a scene): `test` is C++ reading `w`, true while the game is there.
struct ViewLine {
  const Decl* decl = nullptr;
  const Module* module = nullptr;
  std::string what, table, path;  // draw, show or screen; the kind or state it's drawn from; Weights::path's spelling
};
struct ViewPlace {
  const Decl* decl = nullptr;
  const Module* module = nullptr;
  std::string name, kind, when, test;  // Dock, menu, its `when` as written, and the C++; or play.mode == rest, scene
};
// A kind or state the editor's Scene lists (`objects`), one object a row. `pose` is C++ reading `w` and `r` that fills `pos`,
// `rot` and `scale` with JSON from what its first draw is drawn at, or empty when no draw says.
struct ViewKind {
  const Decl* decl = nullptr;
  const Module* module = nullptr;
  std::string name, what, pose;  // Ship, kind or state, the call
};
struct ViewLines {
  std::vector<ViewLine> lines;
  std::vector<ViewPlace> places;
  std::vector<ViewKind> kinds;
  std::map<const Decl*, std::string> tunable;  // Each tunable const, by its `v` key: a value it starts is `tunable`.
};

// What a build holds: every piece its entry reaches. Everything else is left out of the output.
struct Reached {
  std::set<const Decl*> partial;  // Kinds asked for by one rule or one var: only those members exist.
  std::set<const Decl*> keep;
  std::map<const Decl*, std::set<const Decl*>> parts;  // Per recipe that was asked for only in part.
  bool entries = false;  // The entry has `show` lines, so nothing else in it is a root.
  bool tools = false;    // A build for snapshot, step and replay: every stored field is a column, and every struct can be walked.
  bool probe = false;    // A build for `why` and `try`: each number can be changed by name at run time, and each fn says what it saw.
  const TunePlan* tune = nullptr;  // A play build: these consts are read at run time, and worked out again at a fresh start.
  ViewLines* views = nullptr;      // A play build: every drawn line is gated and named.
  const FlowGraph* flow = nullptr; // A play build: rules, ons and actions report to its Flow trace (molten_trace.hpp), by graph id.
  Module* entry = nullptr;
};

// `all` keeps everything loaded, for a host or a test that calls in by name.
Reached reach_from(Project& project, Module& entry, bool all = false);
// An entry that holds only its `use`s and targets (and the game's `level` line, which names a map, not a piece) is a whole
// game: rules in other modules run it, so the tools and the TS build keep everything.
bool whole_game_entry(const Module& entry);
// What a target's cut holds: its whole pieces, what they reach, and what its baked sheets reach.
std::set<const Decl*> reach_cut(Project& project);
LoweredCpp lower_cpp(const Project& project, Module& module, const Reached& reached);
std::string recipe_manifest(const Project& project, const Module& module, Decl& recipe, std::vector<LowerProblem>& problems);

// The exports and the thin JS loader for --target wasm.
struct LoweredWasm {
  std::string exports_cpp;
  std::string loader;
};

LoweredWasm lower_wasm(const Project& project, Module& module, bool has_check);

// world.hpp: every table, face and queue of a build, and one tick over them. Empty when nothing has a rule.
// With `trace`, a play build's: each tick is one sample of its Flow trace (molten_trace.hpp).
std::string world_header(const std::vector<Module*>& order, std::map<Module*, LoweredCpp>& lowered, bool trace = false);

// molten_game.hpp: game_snapshot, game_step and how a run reaches into the world. Needs a build with `tools`.
// A play build's also keeps, for a game with a level, the level text the world last started from (level_started).
std::string game_header(const std::vector<Module*>& order, std::map<Module*, LoweredCpp>& lowered, bool play = false);

// The parts of molten_run.hpp that don't change from build to build.
extern const char* const kRunHeader;

}  // namespace molten
