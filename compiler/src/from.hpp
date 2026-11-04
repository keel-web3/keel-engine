// `from` (M21): `kind Marine from Unit { hp = 45 }`, and a state or recipe. A derived block is its base's members with its
// own changes made, written out before anything is checked, so every lowering sees an ordinary block and a derived kind
// builds to the same bytes as the kind written out by hand. Overrides follow packages/alchemy's sheet: set, then add,
// then multiply, then clamp, each made into the expression a person would write (`hp += 5` on `UNIT_HP` is
// `UNIT_HP + 5`), never folded, so a const it reads stays a const. MOLTEN.md, "Tweaking and the marketplace".
#pragma once
#include <string>
#include <vector>

#include "ast.hpp"
#include "diag.hpp"
#include "project.hpp"

namespace molten {

// Before the checker reads the project: once per project. MOL1001 to MOL1006.
void lower_from(Project& project, Diagnostics& diags);

// A copy of a piece of syntax, spans and all. Nothing the checker fills is copied.
ExprP clone_expr(const Expr& e);
DeclP clone_decl(const Decl& d);

// What names a member within its block, so a derived block's member of that name replaces its base's: `field:hp`,
// `rule:walk`, `on:hit`. Empty for a member with no name of its own (always, draw, show, spawn each), which is added.
std::string member_key(const Decl& d);

// The bases of a derived block, nearest first. Empty for one with no `from`, or whose base wasn't found.
std::vector<const Decl*> from_chain(const Decl& d);

}  // namespace molten
