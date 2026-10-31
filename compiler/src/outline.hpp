// `molten outline`: a declaration's shape without its bodies.
#pragma once
#include <string>

#include "project.hpp"

namespace molten {

// Returns the top-level declaration with this name, or null.
const Decl* find_declaration(const Project& project, const std::string& name, std::string& file);
std::string outline_text(const Decl& d);
std::string outline_json(const Decl& d, const std::string& file);

}  // namespace molten
