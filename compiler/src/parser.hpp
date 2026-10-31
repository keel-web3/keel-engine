// Parses one source file. It stops at the first syntax error in that file.
#pragma once
#include <memory>
#include <string>

#include "ast.hpp"
#include "diag.hpp"

namespace molten {

// Returns null if the file has a syntax error, which is then in `diags`.
std::unique_ptr<Module> parse_module(const std::string& text, int file, Diagnostics& diags);

}  // namespace molten
