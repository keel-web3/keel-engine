// molten.json: where a project's modules live, and which lint rules it raises or turns off. Optional: a folder
// without one works as before. Found by walking up from a path, stopping at the repository's top.
#pragma once
#include <set>
#include <string>
#include <vector>

namespace molten {

struct ProjectFile {
  bool found = false;
  std::string path;    // The molten.json itself.
  std::string root;    // The module root, as a path: the file's folder joined with "root".
  std::string prefix;  // The module prefix the root stands for, or empty.
  std::set<std::string> deny, allow;  // Codes, or "all".
  std::string error;   // Set when the file is there but wrong.
};

// The project file above `path` (a file or a folder), or one with found == false.
ProjectFile find_project_file(const std::string& path);

// Where module `name` lives under a project's root, or empty when the prefix doesn't cover it.
std::string module_path(const ProjectFile& project, const std::string& name);

// Every .mol under `dir`, sorted, skipping hidden folders, build/ and node_modules/.
std::vector<std::string> mol_files_under(const std::string& dir);

}  // namespace molten
