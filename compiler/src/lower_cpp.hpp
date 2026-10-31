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

struct LoweredCpp {
  std::string header;
  std::vector<NotLowered> skipped;
};

LoweredCpp lower_cpp(const Project& project, Module& module);

}  // namespace molten
