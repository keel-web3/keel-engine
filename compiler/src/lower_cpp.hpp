// Lowers one checked module to a readable C++ header. Pieces with no lowering are listed, never dropped silently.
#pragma once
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
};

LoweredCpp lower_cpp(const Project& project, Module& module);

// The exports and the thin JS loader for --target wasm.
struct LoweredWasm {
  std::string exports_cpp;
  std::string loader;
};

LoweredWasm lower_wasm(const Project& project, Module& module, bool has_check);

}  // namespace molten
