#include "project.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

#include "parser.hpp"
#include "project_file.hpp"
#include "target.hpp"

namespace molten {

namespace fs = std::filesystem;

std::string base_name(const std::string& path) { return fs::path(path).filename().string(); }

namespace {

const std::map<std::string, std::string>* overlay = nullptr;

// What a file holds: an editor's buffer when one stands in for it, else the disk.
bool source_text(const std::string& path, std::string& text) {
  if (overlay != nullptr) {
    std::error_code ec;
    auto it = overlay->find(fs::absolute(path, ec).lexically_normal().string());
    if (it != overlay->end()) {
      text = it->second;
      return true;
    }
  }
  std::ifstream in(path, std::ios::binary);
  if (!in) return false;
  std::stringstream buffer;
  buffer << in.rdbuf();
  text = buffer.str();
  return true;
}

std::vector<std::string> mol_files(const fs::path& dir) {
  std::vector<std::string> out;
  std::error_code ec;
  for (const auto& entry : fs::directory_iterator(dir, ec)) {
    if (entry.path().extension() == ".mol") out.push_back(entry.path().string());
  }
  std::sort(out.begin(), out.end());
  return out;
}

// The module a file declares, without parsing it: comments and blanks, then the module line.
std::string module_line(const std::string& path) {
  std::string text;
  if (!source_text(path, text)) return "";
  std::stringstream in(text);
  std::string line;
  const std::string word = std::string(kModuleWord) + " ";
  while (std::getline(in, line)) {
    if (line.empty() || line.rfind("//", 0) == 0) continue;
    if (line.rfind(word, 0) != 0) return "";
    return line.substr(word.size());
  }
  return "";
}

bool read_file(const std::string& path, bool requested, Project& project, Diagnostics& diags) {
  SourceFile source;
  source.path = path;
  source.requested = requested;
  int index = static_cast<int>(project.files.size());
  if (!source_text(path, source.text)) {
    project.files.push_back(source);
    Span span;
    span.file = index;
    diags.add(Code::MOL0603, span, "can't open " + path);
    return false;
  }
  project.files.push_back(std::move(source));
  auto module = parse_module(project.files.back().text, index, diags);
  if (!module) return false;
  expand_anims(*module, diags);
  project.modules.push_back(std::move(module));
  return true;
}

}  // namespace

void set_source_overlay(const std::map<std::string, std::string>* texts) { overlay = texts; }

bool load_project(const std::vector<std::string>& paths, Project& project, Diagnostics& diags) {
  std::map<std::string, bool> wanted;
  std::vector<fs::path> folders;
  for (const std::string& path : paths) {
    std::error_code ec;
    if (fs::is_directory(path, ec)) {
      for (const std::string& file : mol_files(path)) wanted[file] = true;
      folders.push_back(path);
      continue;
    }
    wanted[path] = true;
    fs::path dir = fs::path(path).parent_path();
    folders.push_back(dir.empty() ? fs::path(".") : dir);
  }
  // MOLTEN_PATH: more folders to look in, `:` between them, after the entry's own. A module found first stays.
  if (const char* more = std::getenv("MOLTEN_PATH"); more != nullptr) {
    std::stringstream list(more);
    for (std::string dir; std::getline(list, dir, ':');) {
      if (!dir.empty()) folders.push_back(dir);
    }
  }
  bool ok = true;
  std::set<std::string> have;
  for (const auto& [path, requested] : wanted) ok = read_file(path, requested, project, diags) && ok;
  for (const auto& m : project.modules) have.insert(m->name);

  // `use` is what brings a module in. The folder is only where to look for it.
  std::map<std::string, std::string> by_name;
  bool scanned = false;
  // A project file says where a module lives, so that path is tried before any folder is scanned.
  ProjectFile layout = paths.empty() ? ProjectFile{} : find_project_file(paths[0]);
  for (size_t i = 0; i < project.modules.size(); i += 1) {
    std::vector<std::string> names;
    for (const DeclP& d : project.modules[i]->decls) {
      if (d->kind == DK::Use) names.push_back(d->name);
    }
    for (const std::string& name : names) {
      if (have.count(name) != 0) continue;
      if (layout.found && layout.error.empty()) {
        std::string at = module_path(layout, name);
        std::error_code ec;
        if (!at.empty() && fs::is_regular_file(at, ec) && module_line(at) == name) {
          have.insert(name);
          ok = read_file(at, false, project, diags) && ok;
          continue;
        }
      }
      if (!scanned) {
        scanned = true;
        for (const fs::path& dir : folders) {
          for (const std::string& file : mol_files(dir)) {
            std::string found = module_line(file);
            if (!found.empty()) by_name.emplace(found, file);
          }
        }
      }
      auto it = by_name.find(name);
      if (it == by_name.end()) continue;
      have.insert(name);
      ok = read_file(it->second, false, project, diags) && ok;
    }
  }
  project.types = std::make_unique<Types>();
  if (ok && !active_target().empty()) apply_target(project, active_target(), diags);
  return ok;
}

}  // namespace molten
