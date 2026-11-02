// melt checks itself: each converted function runs against its source on the edge values.
#pragma once
#include <string>
#include <vector>

namespace molten {

struct CheckField {
  std::string name, type;
};

struct CheckType {
  std::string name;
  std::vector<std::string> values;  // An enum's names.
  std::vector<CheckField> fields;
};

struct CheckFn {
  std::string name;
  std::string scope;   // C++: the namespace it's in, a::b.
  size_t file = 0;     // Which of the inputs.
  bool ts = false;
  bool loops = false;  // It counts, or calls what does.
  std::vector<CheckField> params;
  std::vector<std::string> sources;  // Each param as the original spells it.
  std::string returns;
  // What came of it.
  int inputs = 0;
  std::string not_run;
  std::string differs;
};

struct CheckJob {
  std::vector<std::string> inputs;
  std::vector<std::string> include_dirs;
  std::string module;
  std::string mol;   // The melted file.
  std::string work;  // A folder of its own; it's gone when this returns.
  std::vector<CheckType> types;
  std::vector<CheckFn> fns;
};

// Why this machine can't run the check for that language, or empty.
std::string check_needs(bool ts);
void check_functions(CheckJob& job);

}  // namespace molten
