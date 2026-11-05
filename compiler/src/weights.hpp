// Weights and `need`: how true each piece must stay on each pipeline a project enables, checked like types.
//
// A level is a leading word on a declaration, like `pub`: `core fn steer(...)`, `close var score: i64 = 0`,
// `core need fn shadow(m: Mesh)`, or a group, `extra { ... }`. Underneath it's a number, and the number is what the
// grid, the JSON and the messages carry (as "close (2)"):
//
//   core 0      the game: it happens on every enabled pipeline, or the build stops (MOL0524)
//   faithful 1  as true as each machine allows: a section's version or its `else`
//   close 2     a looser stand-in is fine
//   loose 3     looser still
//   extra 4     not the essence: a pipeline may drop it
//
// A piece with no word takes its group's, then its parent's, and with none it's molten.json's "weight", core unless it
// says. The old `tier core|feature|detail` is core, faithful and extra, and `molten fmt --weights` rewrites it.
//
// `need` says the compiler's own lowering isn't enough: every enabled pipeline that can't run the piece exactly supplies
// a part of the same shape in a section (MOL0525, MOL0527). A piece may use only what is as essential as it is (MOL0526).
#pragma once
#include <map>
#include <string>
#include <vector>

#include "ast.hpp"
#include "diag.hpp"

namespace molten {

struct Project;
struct TargetProfile;
struct Args;

// The words, in one place. weight_level is -1 for any other word, weight_word "" for any other number.
int weight_level(const std::string& word);
const char* weight_word(int weight);
std::string weight_label(int weight);  // "close (2)"
int tier_weight(const std::string& tier);  // core 0, feature 1, detail 4, else -1
// A draw's or show's level as the old tier word, for the ids and comments a build writes: the same whichever way it's
// spelled. core, feature and detail for 0, 1 and 4, and the level's own word for 2 and 3.
std::string tier_text(const Decl& line);
// The level a draw, show or other line of `owner` fits at: its own word, its group's or tier clause, else its owner's,
// else `fallback` (the default). Untagged lines were core before weights, and they still are unless something says.
int line_weight(const Decl& line, const Decl& owner, int fallback);
// The declarations a leading word may go on.
bool weighs(DK kind);

// Where each piece sits and what it weighs, for one project as loaded.
class Weights {
 public:
  explicit Weights(const Project& project);

  struct Of {
    int weight = 0;
    bool need = false;
    std::string from;  // "its own word", "its group", "an old tier line", "inherited from Ship", or the default's why
    const Decl* set_by = nullptr;  // The declaration whose word it is, or null for the default.
  };
  Of of(const Decl& d) const;
  const Decl* parent(const Decl& d) const;
  // "Ship", "Ship.fly", "Ship: draw spot(x, y, 1)", "Hit.damage": the same for one piece in every build of the game.
  std::string path(const Decl& d) const;
  const std::vector<const Decl*>& all() const { return order_; }

 private:
  void walk(const Decl& d, const Decl* parent);
  std::map<const Decl*, const Decl*> parents_;
  std::vector<const Decl*> order_;
  int fallback_ = 0;
  std::string fallback_why_;
};

// The checker's part: MOL0526, a piece that uses a less essential one, and MOL0527 for an `else` of another shape.
void check_weights(Project& project, Diagnostics& diags);

// A piece's shape, as its stand-ins must keep it: a fn's inputs and output, a kind's fields, what a rule writes, a
// field's type. Empty when there's nothing to compare yet (a let's inferred type).
std::string shape_of(const Decl& d);

// `molten fmt --weights`: every `tier` line and clause becomes the leading word. Returns how many it rewrote.
int rewrite_weights(Module& module);

// One cell of the support grid: a piece on one pipeline.
struct SupportCell {
  std::string outcome;  // exact, hybrid, custom, dropped or failed
  std::string why;
  std::string file, section, code;
  int line = 0;
  int weight = 0;            // On this pipeline: a piece that says no word takes the pipeline's default.
  bool shared_runs = false;  // A `need` part where the shared piece already runs exactly: lint MOL0732.
  Span part;                 // The part, for MOL0732.
};

struct SupportRow {
  std::string path, what, file;
  int line = 0;
  int weight = 0;
  bool need = false;
  std::string from;
  Span span;
  std::vector<SupportCell> cells;  // One for each pipeline, in order.
};

struct SupportPipeline {
  std::string id, label, cls;
  bool cut = false;      // Its class lowers a cut: only what sections bring reaches it.
  bool reached = true;   // Some section reaches it, where it needs one.
  bool checked = true;   // Its build checks clean.
  bool lowered = false;  // Its cut was lowered to find what it can't hold.
  int weight_default = 0;
  std::string weight_from, weight_why;
  std::vector<std::string> sections;
  std::vector<Diagnostic> problems;  // What its build reports, with the file each is in.
  std::vector<std::string> problem_files;
  size_t lowered_from = 0;  // Where the problems its lowering found start: each stops its build as check does.
  std::string group, group_label, group_from;  // What decides it, so machines that come out the same share a name.
  std::string cameras;  // M16: what it draws of each camera, as JSON, or empty for a game with none.
};

struct SupportGrid {
  std::string entry;
  std::vector<SupportPipeline> pipelines;
  std::vector<SupportRow> rows;
  bool loaded = false;
  bool ui = false;  // The game is on the UI layer (M17): each pipeline says what form its screens take.
  std::vector<int64_t> kit;  // Its theme's UI kit (M18), as ui_kit_support_json takes it: empty for none.
  std::vector<std::pair<Diagnostic, std::string>> errors;  // What `check` says of the game itself, when it doesn't compile.
};

// The pipelines a project enables: molten.json `targets`, each as the machines it names; with no molten.json, the
// targets its sections name, as `check` plays them; with `only`, that one.
std::vector<const TargetProfile*> enabled_pipelines(const std::vector<std::string>& paths, const std::string& only, bool& from_project);

// The grid, from the source. `lower` lowers each cut class's build too, to find what it can't hold.
SupportGrid support_grid(const std::vector<std::string>& paths, const std::vector<const TargetProfile*>& pipelines, bool lower);

// What the grid says stops a build: MOL0524 and MOL0525, with the file each is in. MOL0526's messages gain the pipelines.
// `lint` gives MOL0732 instead.
std::vector<std::pair<Diagnostic, std::string>> grid_problems(const SupportGrid& grid, bool lint);
// MOL0526 messages that name, for the piece each reads, the pipelines that swap or drop it.
void name_pipelines(const SupportGrid& grid, const Project& project, std::vector<std::pair<Diagnostic, std::string>>& items);

std::string support_json(const SupportGrid& grid);
int run_support(const Args& a);

}  // namespace molten
