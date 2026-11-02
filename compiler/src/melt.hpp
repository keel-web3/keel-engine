// melt: C++ or TypeScript into Molten. Each function comes out matched, wrapped or refused, and nothing is approximated.
#pragma once
#include <string>
#include <vector>

#include "diag.hpp"

namespace molten {

struct MeltArgs {
  std::vector<std::string> inputs;
  std::string module;   // melted.sdf
  std::string lang;     // cpp or ts; empty reads it off each file's extension
  std::string out;
  std::string proved;   // A file of names shared vectors hold. Without it, what converts is only `converted`.
  bool verify = true;   // Run each converted function against its source on edge values.
  std::vector<std::string> include_dirs;  // Where a C++ source finds its headers, for that run.
};

struct MeltResult {
  std::string mol;      // The Molten file.
  std::string json;     // The report.
  std::string summary;  // One line of counts.
  std::string path;     // Where the Molten file went.
  std::vector<Diagnostic> refused;  // One MOL0609 for each refused function.
  std::vector<std::string> refused_files;
  std::string error;    // Set with `error_code` when the run itself failed.
  Code error_code = Code::MOL0608;
};

MeltResult melt(const MeltArgs& args);

}  // namespace molten
