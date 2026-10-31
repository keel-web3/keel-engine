// Lowers one checked module to a readable C++ header. Pieces with no lowering are listed, never dropped silently.
#pragma once
#include <map>
#include <set>
#include <utility>
#include <string>
#include <vector>

#include "ast.hpp"
#include "diag.hpp"
#include "project.hpp"

namespace molten {

extern const char* const kRuntimeHeader;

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

struct LoweredCpp {
  std::string header;
  std::string check;  // The vectors and always lines, as a program. Empty when the module has neither.
  std::vector<NotLowered> skipped;
  std::vector<LowerProblem> problems;
  std::vector<Module*> uses;  // Real modules this one includes.
  std::vector<std::pair<std::string, std::string>> manifests;  // One file name and its JSON per recipe with parts.
};

// What a build holds: every piece its entry reaches. Everything else is left out of the output.
struct Reached {
  std::set<const Decl*> partial;  // Kinds asked for by one rule or one var: only those members exist.
  std::set<const Decl*> keep;
  std::map<const Decl*, std::set<const Decl*>> parts;  // Per recipe that was asked for only in part.
  bool entries = false;  // The entry has `show` lines, so nothing else in it is a root.
  Module* entry = nullptr;
};

// `all` keeps everything loaded, for a host or a test that calls in by name.
Reached reach_from(Project& project, Module& entry, bool all = false);
LoweredCpp lower_cpp(const Project& project, Module& module, const Reached& reached);
std::string recipe_manifest(const Project& project, const Module& module, Decl& recipe, std::vector<LowerProblem>& problems);

// The exports and the thin JS loader for --target wasm.
struct LoweredWasm {
  std::string exports_cpp;
  std::string loader;
};

LoweredWasm lower_wasm(const Project& project, Module& module, bool has_check);

}  // namespace molten
