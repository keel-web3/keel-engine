// What's being compiled: the files named, then every module they reach through `use`. A file's
// folder is only where a used module is looked for. Nothing is shared by sitting in the same folder.
#pragma once
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "ast.hpp"
#include "determinism.hpp"
#include "diag.hpp"
#include "types.hpp"

namespace molten {

struct SourceFile {
  std::string path;
  std::string text;
  bool requested = false;  // Named on the command line, so its diagnostics are reported.
  bool external = false;   // Found through a module path (molten.json paths, the editor's, MOLTEN_PATH): used, not owned.
};

// `fix PATH.art view: eight`: a recipe at one key, as a sheet of sprites made at build time.
struct SpriteFix {
  Span span;
  std::string recipe, view, style, name;
  int size = 16, colours = 3;
  int mesh = 0, far = 0;     // Triangles of its near and far mesh levels. 0 leaves only the sheet.
  std::vector<std::pair<std::string, std::string>> args;  // Named argument, as written.
};

// A change `fmt --numbers` can make: this span becomes this text. A span with no width is an insertion.
struct NumberFix {
  Span span;
  std::string text;
};

// What the checker worked out for a fn's return, for the range proof table.
struct ReturnRange {
  std::string fn;
  Exact lo, hi;
};

// One section a build took, for the editor: which layer, and for a group or filter, what it matched on.
struct SectionUse {
  std::string layer;    // all, group, class or machine
  std::string section;  // as written: "3d", "where bits <= 8", "early3d", "ps1"
  std::string filter;   // the filter it matched with, for a group or `where`
  std::vector<std::pair<std::string, std::string>> facts;  // the facts that filter read, with this target's values
};

// `fix PATH generate: MODE`, after every layer: when this path generates on this target, and which section said so.
struct GenerateLine {
  std::string path, mode, section;
};

// A piece a target section supplies for this build, by the path of what it stands in for: what the support grid reads to
// say a piece is a section's version (hybrid) or a `need` part (custom), and where.
struct SectionPart {
  std::string path;     // "Ship", "Ship.fly", "steer": a top-level piece, or a kind's, state's or screen's member.
  std::string section;  // As written: "gbc", "where not entropy".
  std::string layer;    // all, group, class or machine
  Span span;            // The part in the section.
  bool whole = false;   // A whole cut, standing in for every member of the piece.
};

// A use the checker found of a less essential piece (MOL0526), so `check` can name the pipelines that swap or drop it.
struct WeightUse {
  Span at;
  std::string used;  // The used piece's path.
};

// What a range check said when a const was read as a range rather than its value. tunables.cpp asks.
struct RangeBreak {
  Span at;
  std::string why;       // What it checks, as `v`'s refusal says it.
  bool narrows = false;  // `fits` is how far the const under search goes with this check holding.
  Bounds fits;
};

// A play build's search for how far a folded const can move: the checker reads each const in `ranges` as every value
// in its range, and notes each check that doesn't hold for all of them.
struct RangeProbe {
  std::map<const Decl*, Bounds> ranges;
  const Decl* searching = nullptr;  // The const whose range is being found. Each break says how far it could go.
  Exact value = 0;                  // Its own value, which every range it gets holds.
  std::vector<RangeBreak> breaks;
};

// A region a trigger tests, as the level was built: keel_level and level_set refuse a level whose regions differ from these.
struct BuiltRegion {
  std::string name;
  bool polygon = false;
  std::vector<std::string> numbers;  // As spelled in the level: x0 y0 x1 y1, or each point's x and y.
};

struct Project {
  std::string target;        // The target applied, or empty.
  Determinism determinism;   // molten.json's "deterministic", for the machine this build is for. load_project sets it.
  WeightDefault weight_default;  // molten.json's "weight", for the machine this build is for. load_project sets it.
  std::vector<SectionPart> parts;  // Filled by apply_target: what each section supplied, by path.
  std::vector<WeightUse> weight_uses;  // Filled by the checker.
  std::vector<Span> live_reads;  // Filled by the checker: each `now` and `entropy()` it let a rule or an on read.
  bool not_as_compare = false;  // Lower `!x` to `(x == 0)`. 816-tcc miscompiles `a || !b`: a true takes the false branch.
  bool cut = false;          // Some module has a block for it.
  bool lowers_cut = false;   // A build of a class that lowers a cut (lower_c): only its whole kinds and states are in it.
  std::vector<std::string> sections;  // The `target` sections applied, class first, as written: ["early3d", "ps1"].
  std::string section_note;           // Set when an old name such as `target n64` stood for a whole class.
  std::vector<SectionUse> layers;     // The same sections with their layer, all first, the machine's last.
  std::vector<GenerateLine> generate;
  std::vector<SpriteFix> sprites;
  std::vector<ReturnRange> return_ranges;
  std::vector<NumberFix> number_fixes;  // Filled by the checker: what keeps today's result, where a number rule refuses it.
  // Filled by the checker: each whole-number const whose value a fold read, for a range, a proof or a check. A play build
  // keeps these folded, since what was proved holds for that value only.
  std::set<const Decl*> folded_consts;
  std::map<const Decl*, Exact> folded_values;  // Each const's value, as a fold worked it out.
  RangeProbe* probe = nullptr;                 // Set before checking, for a play build's range search. Null otherwise.
  // The game's `level "FILE"` line, filled by the checker: the file, its text as read, and the line. A build embeds the
  // text and spawns its placed things at tick 0, and a replay's source digest covers it.
  std::string level_path, level_text;
  const Decl* level_decl = nullptr;
  // The level a cut plays, for a build that lowers_cut, filled by the checker: the level's things solved at build time at
  // the level's own seed, those of the kinds the cut holds whole, and its size and regions. The cut's C++, its TS and its
  // ROM all play this one, so a cut's stand-in starts on the rows its ROM does. level.cpp's check_cut_level says how.
  std::string cut_level_text;
  bool triggers_lowered = false;          // triggers.cpp has run.
  bool from_lowered = false;              // from.cpp has run.
  std::vector<BuiltRegion> built_regions; // Every region of the level, when a trigger tests one; else empty.
  std::vector<SourceFile> files;
  std::vector<std::unique_ptr<Module>> modules;
  std::unique_ptr<Types> types;
};

// Reads and parses. Returns false if a file couldn't be read or parsed, with that in `diags`.
bool load_project(const std::vector<std::string>& paths, Project& project, Diagnostics& diags);

// Texts that stand in for files on disk, by absolute path: an editor's unsaved buffers. Null for none.
void set_source_overlay(const std::map<std::string, std::string>* texts);
// A file's text as a check reads it: the overlay's, when it has the file, else the disk's. False when neither has it.
bool read_source(const std::string& path, std::string& text);

// Folders a `use` looks in when molten.json doesn't name its paths: an editor's setting. Empty for none.
void set_fallback_module_paths(const std::vector<std::string>& folders);

// The file name without its folders. Output must not depend on where the project sits.
std::string base_name(const std::string& path);

}  // namespace molten
