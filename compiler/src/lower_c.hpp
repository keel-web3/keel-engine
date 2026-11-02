// Lowers a target's cut to one C file for a small machine: fixed tables, fixed queues and no heap.
// The tick order is lower_cpp's, line for line, so a replay of the cut matches its C++ run.
#pragma once
#include <map>
#include <string>
#include <vector>

#include "ast.hpp"
#include "project.hpp"

namespace molten {

// What a target's fitter decided for one draw or show line.
enum class Fitted { Kept, Lowered, Dropped };

struct CPiece {
  std::string path, tier, lowers_to, symbol;
  int rank = 0;
  int sprites = 0;       // Hardware sprites one row of it uses.
  int else_sprites = 0;  // The same of its `else`.
  const Decl* line = nullptr;
};

struct CColumn {
  std::string name, type;
  int size = 0;
};

struct CTable {
  std::string name;
  int keep = 1;
  bool state = false;
  std::vector<CColumn> columns;
};

struct CProblem {
  Code code;
  Span span;
  std::string message;
};

struct LoweredC {
  std::string text;
  std::vector<CPiece> pieces;   // Every draw and show, whatever the plan said.
  std::vector<CTable> tables;   // In the order a checkpoint writes them.
  std::vector<CProblem> problems;
};

LoweredC lower_c(Project& project, const std::map<const Decl*, Fitted>& plan);

// The machine side of a GBC cartridge: boot, pad, sprites, window text and the replay's checkpoints.
extern const char* const kTilesHeader;
extern const char* const kTilesRuntime;

}  // namespace molten
