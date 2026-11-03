// molten lint: names, layout and a few code rules, as MOL07xx warnings, with the changes that fix them.
// The language server reads the same results, so an editor's quick fix and `lint --fix` are one change.
#pragma once
#include <map>
#include <set>
#include <string>
#include <vector>

#include "diag.hpp"
#include "project.hpp"
#include "project_file.hpp"

namespace molten {

struct Args;

// One change to a file. Lines and columns start at 1, and the end is just past the last character.
struct Edit {
  std::string file;
  Span span;
  std::string text;
};

struct Move {
  std::string from, to;
};

struct LintItem {
  Diagnostic d;
  std::string file;
  bool error = false;
  std::vector<Edit> edits;  // The whole change, across the project, when it's mechanical.
  std::vector<Move> moves;
  std::string blocked;      // Why the fix isn't applied here, when it isn't.
};

struct LintLevels {
  std::set<std::string> deny, allow;  // From the command line. They beat the project file.
};

// What one lint run loaded and found. `text` overrides what's on disk, for the language server.
struct LintRun {
  Project project;
  ProjectFile layout;
  std::vector<LintItem> items;
  bool loaded = false;    // Every file parsed.
  bool checked = false;   // The checker found no errors, so the code rules ran.
  std::string unchecked;  // When it found some only in files lint doesn't report (a module from a path): the first.
};

void lint_paths(const std::vector<std::string>& paths, const LintLevels& levels, LintRun& run);

// A rename of every use of `from` to `to`, or why it can't be done mechanically.
struct RenamePlan {
  std::vector<Edit> edits;
  std::string blocked;
};
// Every identifier in each project file, with where it is, including those inside a string's {...}.
struct NameWord {
  std::string text;
  Span span;
};
std::vector<std::vector<NameWord>> project_words(const Project& project);

// Where each name is declared: declarations, parameters, enum members, part paths and locals.
struct NameSite {
  std::string name;
  int file = 0;
  Span at;
  const Decl* decl = nullptr;
  const char* what = "";
};
std::vector<NameSite> project_sites(const Project& project);

RenamePlan plan_rename(const Project& project, const std::string& from, const std::string& to);

// Applies edits to files on disk, last first within each file. Returns false if a file couldn't be written.
bool apply_edits(const std::vector<Edit>& edits);
// Applies edits to one text.
std::string apply_edits_to(const std::string& text, const std::vector<Edit>& edits);

// Every .mol a path means: a file is itself, a folder is every .mol under it.
std::vector<std::string> expand_paths(const std::vector<std::string>& paths);

std::string lint_item_json(const LintItem& item);

bool code_is_lint(Code code);
int run_lint(const Args& a);

}  // namespace molten
