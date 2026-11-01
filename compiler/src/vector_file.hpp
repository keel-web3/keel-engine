// Reads a vector file: golden cases that a `vector` line holds a piece to.
#pragma once
#include <string>
#include <vector>

namespace molten {

struct VectorValue {
  enum Kind { Text, Number, Bool, List } kind = Number;
  std::string text;
  std::vector<VectorValue> items;
};

struct VectorCase {
  std::vector<VectorValue> in;
  VectorValue out;
};

struct VectorFile {
  std::vector<VectorCase> cases;
  bool missing = false;
};

// False with `error` set. Sets `missing` when the file can't be opened at all.
bool read_vector_file(const std::string& path, VectorFile& out, std::string& error);

// "0x" and 16 hex digits.
bool hex_bits(const std::string& text);

}  // namespace molten
