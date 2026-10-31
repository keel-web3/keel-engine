#include "project.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

#include "parser.hpp"

namespace molten {

namespace fs = std::filesystem;

std::string base_name(const std::string& path) { return fs::path(path).filename().string(); }

namespace {

std::vector<std::string> mol_files(const fs::path& dir) {
  std::vector<std::string> out;
  std::error_code ec;
  for (const auto& entry : fs::directory_iterator(dir, ec)) {
    if (entry.path().extension() == ".mol") out.push_back(entry.path().string());
  }
  std::sort(out.begin(), out.end());
  return out;
}

}  // namespace

bool load_project(const std::vector<std::string>& paths, Project& project, Diagnostics& diags) {
  std::map<std::string, bool> wanted;
  for (const std::string& path : paths) {
    std::error_code ec;
    if (fs::is_directory(path, ec)) {
      for (const std::string& file : mol_files(path)) wanted[file] = true;
      continue;
    }
    wanted[path] = true;
    fs::path dir = fs::path(path).parent_path();
    if (dir.empty()) dir = ".";
    if (fs::exists(dir / "stubs.mol", ec)) {
      for (const std::string& file : mol_files(dir)) {
        std::string same = dir == "." && fs::path(path).parent_path().empty() ? base_name(file) : file;
        if (wanted.count(same) == 0) wanted[same] = false;
      }
    }
  }
  bool ok = true;
  for (const auto& [path, requested] : wanted) {
    SourceFile source;
    source.path = path;
    source.requested = requested;
    std::ifstream in(path, std::ios::binary);
    int index = static_cast<int>(project.files.size());
    if (!in) {
      project.files.push_back(source);
      Span span;
      span.file = index;
      diags.add(Code::MOL0603, span, "can't open " + path);
      ok = false;
      continue;
    }
    std::stringstream buffer;
    buffer << in.rdbuf();
    source.text = buffer.str();
    project.files.push_back(std::move(source));
    auto module = parse_module(project.files.back().text, index, diags);
    if (module) {
      project.modules.push_back(std::move(module));
    } else {
      ok = false;
    }
  }
  project.types = std::make_unique<Types>();
  return ok;
}

}  // namespace molten
