// Triggers (M15): an `on` with its words, as `on enter(region "gate") trigger "Open gate" folder "Doors" off when C { ... }`.
// The checker lowers them before it reads anything: a `when` becomes an `if` around the body, an `off` one is set aside, and
// region events become a hidden rule and a hidden flag per region, testing the region as the level was built. Also
// `molten triggers` (the palette, from the game's declarations), `molten edit` (one undoable op on the source) and
// `molten graph`.
#pragma once
#include <string>
#include <vector>

#include "diag.hpp"
#include "project.hpp"

namespace molten {

struct Args;

// Before the checker reads the project: once per project.
void lower_triggers(Project& project, Diagnostics& diags);

int run_triggers(const Args& a);
int run_edit(const Args& a);
int run_graph(const Args& a);

}  // namespace molten
