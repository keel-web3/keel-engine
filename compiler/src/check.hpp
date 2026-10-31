// The name and type checker. It also fills in each expression's type for the lowering.
#pragma once
#include "diag.hpp"
#include "project.hpp"

namespace molten {

void check_project(Project& project, Diagnostics& diags);

}  // namespace molten
