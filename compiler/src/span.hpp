// Where something is in a source file. Lines and columns start at 1.
#pragma once

namespace molten {

struct Span {
  int file = 0;
  int line = 1;
  int col = 1;
  int end_line = 1;
  int end_col = 1;
};

inline Span join(const Span& a, const Span& b) {
  Span s = a;
  s.end_line = b.end_line;
  s.end_col = b.end_col;
  return s;
}

}  // namespace molten
