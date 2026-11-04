// The commands agents ask: run a slice, read it and change it. Each answers with JSON under --json.
#pragma once
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "ast.hpp"
#include "diag.hpp"
#include "json_read.hpp"
#include "lower_cpp.hpp"
#include "project.hpp"

namespace molten {

struct Args {
  std::vector<std::string> plain;
  std::string target;
  std::string out;
  std::string emcc = "emcc";
  bool json = false;
  bool write = false;
  bool numbers = false;
  bool sections = false;  // fmt: old cut names become class sections.
  bool weights = false;   // fmt: old `tier` lines become leading level words.
  bool check = false;
  bool partial = false;
  bool keep_all = false;
  bool c_only = false;  // A cut stops at its C, for a test that compiles it on the host.
  bool strict = false;
  bool no_verify = false;
  bool mark_fail = false;
  bool update = false;
  bool fix = false;  // lint --fix
  bool play = false;  // build --play: the build the editor plays, with its numbers open to `v` on the editor link
  std::string module, lang, proved;
  std::vector<std::string> include_dirs;
  std::string bad;
  std::vector<std::pair<std::string, std::string>> named;  // --seed 7, for a recipe's arguments.
  std::map<std::string, std::string> opts;                 // --replay FILE and the like.
  std::vector<std::string> sets, inputs;                   // --set input.fire=true, --input '{...}'.
  std::vector<std::string> exts;                           // --ext DIR: a play build's editor extensions (M19), and ext inspect's.
  std::string opt(const std::string& name, const std::string& otherwise = "") const {
    auto it = opts.find(name);
    return it == opts.end() ? otherwise : it->second;
  }
};

using Items = std::vector<std::pair<Diagnostic, std::string>>;

int report(const Items& items, bool json, const char* severity, bool ok);
// This run's notices (diag.hpp), as diagnostics JSON objects: each after a comma when `after`. And as text.
std::string notices_json(bool after);
void print_notices();
// A build's answer, with this run's notices as its "diagnostics" when there are any, and none added when there aren't.
std::string with_notices(const std::string& answer);
int tool_error(Code code, const std::string& where, const std::string& message, bool json);
int usage(const std::string& message, bool json);
int run_fmt_paths(const Args& a);  // fmt_tool.cpp: stdin, folders and projects
int run_lint(const Args& a);       // lint.cpp
int run_lsp(const Args& a);        // lsp.cpp: the language server, over stdio
int run_project(const Args& a);    // project_tool.cpp: a project as an editor opens it
int run_new(const Args& a);        // project_tool.cpp: a new project, empty or from an example
int run_examples(const Args& a);   // project_tool.cpp: the examples to start from
int run_project_set(const Args& a);  // project_set.cpp: molten project set and unset, one field of molten.json
// project_tool.cpp: what `molten project` would say is wrong with the project at `at`, without printing it.
Items project_problems(const std::string& at);
// main.cpp: what `molten check` would report on a.plain (the current folder when empty), without printing it.
Items check_items(const Args& a);
Items visible(const Project& project, Diagnostics& diags);
Items all_errors(const Project& project, Diagnostics& diags);
std::string shell_quote(const std::string& s);
std::string sha256(const std::string& text);
void lower_all(Project& project, const Reached& reached, std::vector<Module*>& order, std::map<Module*, LoweredCpp>& lowered);
std::string read_file(const std::string& path, bool* ok = nullptr);
// sha256 of every source a build came from and its host, as a replay stamps it.
std::string source_digest(const Project& project, const std::string& host);

// molten.cpp text for a run: game_snapshot, game_step and main.
extern const char* const kRunMain;

// A recipe at one key: its triangles, and its hull, trim and glow colours if it has them.
int recipe_mesh(const std::string& where, const std::string& name, const std::vector<std::pair<std::string, std::string>>& args, const Args& a, std::vector<float>& art, std::vector<double>& colours);
int run_build_target(const Args& a);
int run_fit_target(const Args& a);

// A compiled slice, ready to play replay files.
struct Slice {
  std::string entry;   // The .mol file.
  std::string exe;
  std::string source;  // sha256 of every source it was built from.
  std::vector<ProbeNumber> numbers;  // A probe build: every number it can change.
  std::string tunables;              // A play build: tunables.json.
  std::string views;                 // A play build: views.json, its class views.
  std::string cameras;               // A play build of a game with cameras: cameras.json (M16). Empty for none.
  std::vector<std::string> exts;     // In: a play build's editor extensions (--ext). Out: extensions.json, empty for none (M19).
  std::string extensions;
  bool deterministic = true;  // molten.json's "deterministic" for this build. False: a replay plays, and proves nothing.
};

// What a replay of a game that isn't deterministic is, in `replay`, `test` and their --json.
inline const char* const kNotAProof = "not a proof (deterministic: false)";

// Reports its own errors, and returns -1 when it could carry on, or the exit code when it couldn't.
int build_slice(const std::string& entry, bool json, Slice& out, bool probe = false, bool play = false);
// The files a slice is compiled from, by name, without compiling them. A play slice adds molten_tune.hpp and
// molten_tune_link.hpp, and fills `out.tunables`.
int slice_files(const std::string& entry, bool json, Slice& out, bool probe, bool play, std::map<std::string, std::string>& files);

struct Ran {
  std::vector<JsonValue> snapshots;
  std::vector<JsonValue> always;
  JsonValue done;
  JsonValue trace;
  std::string raw;
};
// `env` goes before the command, as MOLTEN_TRY='a=1'.
bool play(const Slice& slice, const std::string& replay_file, const std::vector<long long>& at, Ran& out, const std::string& env = "");

int recipe_program(Project& project, Module& home, Decl& recipe, const std::vector<std::pair<std::string, std::string>>& named, const std::string& name, const std::string& path, bool json, const std::string& art_file, std::string& output);
Decl* find_recipe(Project& project, const std::string& name, Module*& home);
bool lookup(const JsonValue& snap, const std::string& path, JsonValue& out, std::string& error);

// A recipe build with its numbers open to change, for `try`.
struct RecipeProbe {
  bool on = false;
  std::string exe;
  std::vector<ProbeNumber> numbers;
};
extern RecipeProbe recipe_probe;
std::string resolve_set(const std::string& set, const std::vector<ProbeNumber>& numbers);

bool see_pixels(const std::string& entry, const std::string& path, const std::string& view, std::string& pixels, std::string& error);
bool see_thumbnail(const std::string& entry, const std::string& path, const std::string& png, std::string& pixels, std::string& error);
int run_assets(const Args& a);
int run_ui(const Args& a);  // ui_kit_tool.cpp: `molten ui kit`, a game's UI kit (M18) with each piece's preview

// Finding a thing by its path.
struct Found {
  Module* module = nullptr;
  Decl* decl = nullptr;   // What the path names.
  Decl* owner = nullptr;  // The kind, state or type it's a member of.
  long long row = -1;     // Ship[3]
  std::vector<std::string> rest;  // Field names past the declaration, as flight.at.
};
bool find_path(Project& project, const std::string& path, Found& out);
std::string where_of(const Project& project, const Decl& d);
// The folder or file a command reads when none is named: a .mol path, or the current folder.
std::string project_path(const std::vector<std::string>& plain, size_t index);
std::string replay_entry(const std::string& replay_file, const JsonValue& replay);

int run_snapshot(const Args& a);
int run_step(const Args& a);
int run_replay(const Args& a);
int run_test(const Args& a);
int run_try(const Args& a);
int run_see(const Args& a);
int run_diff(const Args& a);
int run_impact(const Args& a);
int run_explain(const Args& a);
int run_fit(const Args& a);
int run_agents(const Args& a);
int run_why(const Args& a);

}  // namespace molten
