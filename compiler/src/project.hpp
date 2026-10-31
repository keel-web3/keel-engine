// What's being compiled: the files named, then every module they reach through `use`. A file's
// folder is only where a used module is looked for. Nothing is shared by sitting in the same folder.
#pragma once
#include <memory>
#include <string>
#include <vector>

#include "ast.hpp"
#include "diag.hpp"
#include "types.hpp"

namespace molten {

struct SourceFile {
  std::string path;
  std::string text;
  bool requested = false;  // Named on the command line, so its diagnostics are reported.
};

struct Project {
  std::vector<SourceFile> files;
  std::vector<std::unique_ptr<Module>> modules;
  std::unique_ptr<Types> types;
};

// Reads and parses. Returns false if a file couldn't be read or parsed, with that in `diags`.
bool load_project(const std::vector<std::string>& paths, Project& project, Diagnostics& diags);

// The file name without its folders. Output must not depend on where the project sits.
std::string base_name(const std::string& path);

}  // namespace molten
