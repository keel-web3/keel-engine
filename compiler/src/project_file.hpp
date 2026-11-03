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
  std::vector<std::string> paths;  // More folders a `use` looks in, after the project's own: "paths", resolved.
  bool has_paths = false;          // The file names "paths", even an empty list.
  std::set<std::string> deny, allow;  // Codes, or "all".
  std::string error;   // Set when the file is there but wrong.
};

// The project file above `path` (a file or a folder), or one with found == false.
ProjectFile find_project_file(const std::string& path);

// Where module `name` lives under a project's root, or empty when the prefix doesn't cover it.
std::string module_path(const ProjectFile& project, const std::string& name);

// `${NAME}` replaced by the environment's NAME, and `${NAME:-text}` by text when NAME isn't set. Sets `error` and
// returns empty when a NAME with no fallback isn't set.
std::string expand_vars(const std::string& text, std::string& error);

// Whether `file` sits under one of the project's module paths and not under its own root: a module the project
// uses but doesn't own, so lint and fmt leave it alone.
bool from_module_path(const ProjectFile& project, const std::string& file);

// Every .mol under `dir`, sorted, skipping hidden folders, build/ and node_modules/.
std::vector<std::string> mol_files_under(const std::string& dir);

}  // namespace molten
