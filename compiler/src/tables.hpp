// Data tables (M21): `molten table ENTRY [KIND]` (molten-table@1), the object editor's view of a game's kinds: each one's
// fields with their types, ranges and values, where each value comes from (its base, an override, or the level), its
// placed rows and the `from` tree. And the object editor's `molten edit` ops: copy-as-custom, set-field, reset-field,
// rename, each with the op that undoes it.
#pragma once
#include <string>

#include "ast.hpp"
#include "diag.hpp"
#include "level.hpp"
#include "project.hpp"

namespace molten {

struct Args;

int run_table(const Args& a);
// Known constant metadata, using the table evaluator; false for values that need the generated runtime.
bool table_default(const Expr& value, LJ& out, int depth = 0);

// The object editor's source ops: copy-as-custom, remove-kind, add-kind, set-field (with no "key" or "id": a level
// thing's is the level's), reset-field, restore-field and rename.
bool is_table_op(const LJ& op);
// Which module's file the op changes, by the kind it names (or "module" for add-kind). Null with why.
Module* table_op_module(Project& project, const LJ& op, std::string& why);
// Applies the op to `m`, freshly parsed from that file. Empty, with `inverse` the op that gives back the bytes; or why not.
// A rename of a kind the game's level places renames those things too: `level_text` is then the level's new text.
std::string apply_table_op(Module& m, const LJ& op, LJ& inverse, const std::string& level_path, std::string& level_text);

}  // namespace molten
