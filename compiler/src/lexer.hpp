// Turns source text into tokens. Newlines end statements, except inside ( ) and [ ].
#pragma once
#include <string>

#include "diag.hpp"
#include "token.hpp"

namespace molten {

// `file`, `line` and `col` place the text, so string interpolations report real positions.
Lexed lex(const std::string& text, int file, Diagnostics& diags, int line = 1, int col = 1);

}  // namespace molten
