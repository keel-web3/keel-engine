// What the lexer hands to the parser.
#pragma once
#include <string>
#include <vector>

#include "span.hpp"

namespace molten {

// The keyword that opens a file. It may be renamed, so this is the only place it's spelled.
inline constexpr const char* kModuleWord = "module";

enum class Tok { Ident, Int, Float, Str, Punct, Newline, End };

struct Token {
  Tok kind = Tok::End;
  std::string text;  // Identifier, number spelling, punctuation, or a string with its quotes.
  Span span;
  bool blank_before = false;  // A blank line sits above this token.
};

// A // comment. Comments aren't tokens. The parser attaches them to the line items around them.
struct Comment {
  std::string text;
  int line = 0;
  bool own_line = true;
  bool blank_before = false;
};

struct Lexed {
  std::vector<Token> tokens;
  std::vector<Comment> comments;
  bool failed = false;
};

}  // namespace molten
