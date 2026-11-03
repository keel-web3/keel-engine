#include "project_file.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "diag.hpp"
#include "json_read.hpp"

namespace molten {

namespace fs = std::filesystem;

namespace {

bool known_code(const std::string& code) {
  if (code == "all") return true;
  for (const CatalogEntry& c : catalog()) {
    if (code == c.name) return true;
  }
  return false;
}

void read_codes(const JsonValue* list, std::set<std::string>& into, const std::string& field, std::string& error) {
  if (list == nullptr) return;
  if (list->kind != JsonValue::Arr) {
    error = "lint." + field + " is a list of codes";
    return;
  }
  for (const JsonValue& item : list->items) {
    if (item.kind != JsonValue::Str || !known_code(item.text)) {
      error = "lint." + field + " names `" + item.text + "`, which isn't a code: run `molten codes`";
      return;
    }
    into.insert(item.text);
  }
}

ProjectFile read_project_file(const fs::path& file) {
  ProjectFile p;
  p.found = true;
  p.path = file.string();
  std::ifstream in(file, std::ios::binary);
  std::stringstream text;
  text << in.rdbuf();
  JsonValue j;
  if (!parse_json(text.str(), j) || j.kind != JsonValue::Obj) {
    p.error = "it isn't a JSON object";
    return p;
  }
  for (const auto& [name, value] : j.fields) {
    if (name != "schema" && name != "root" && name != "prefix" && name != "lint") {
      p.error = "it has a field `" + name + "`, and the fields are schema, root, prefix and lint";
      return p;
    }
    if (name != "lint" && value.kind != JsonValue::Str) {
      p.error = "`" + name + "` is a string";
      return p;
    }
  }
  if (j.str("schema") != "molten-project@1") {
    p.error = "schema is \"molten-project@1\"";
    return p;
  }
  std::string root = j.find("root") != nullptr ? j.str("root") : ".";
  if (root.empty() || fs::path(root).is_absolute()) {
    p.error = "root is a folder relative to molten.json";
    return p;
  }
  p.root = (file.parent_path() / root).lexically_normal().string();
  if (!p.root.empty() && p.root.back() == '/') p.root.pop_back();
  p.prefix = j.str("prefix");
  if (const JsonValue* lint = j.find("lint"); lint != nullptr) {
    if (lint->kind != JsonValue::Obj) {
      p.error = "lint is an object with deny and allow";
      return p;
    }
    for (const auto& [name, value] : lint->fields) {
      (void)value;
      if (name != "deny" && name != "allow") {
        p.error = "lint has a field `" + name + "`, and the fields are deny and allow";
        return p;
      }
    }
    read_codes(lint->find("deny"), p.deny, "deny", p.error);
    if (p.error.empty()) read_codes(lint->find("allow"), p.allow, "allow", p.error);
    for (const std::string& code : p.deny) {
      if (p.error.empty() && code != "all" && p.allow.count(code) != 0) p.error = code + " is in both deny and allow";
    }
  }
  return p;
}

}  // namespace

ProjectFile find_project_file(const std::string& path) {
  std::error_code ec;
  fs::path at = fs::absolute(path, ec).lexically_normal();
  if (!fs::is_directory(at, ec)) at = at.parent_path();
  while (!at.empty()) {
    fs::path file = at / "molten.json";
    if (fs::is_regular_file(file, ec)) {
      ProjectFile p = read_project_file(file);
      // Report paths the way they were given: relative to where the tool runs, when it's below it.
      fs::path here = fs::current_path(ec);
      auto relative = [&](std::string& s) {
        fs::path r = fs::path(s).lexically_relative(here);
        if (!r.empty() && *r.begin() != "..") s = r.string();
      };
      relative(p.path);
      if (!p.root.empty()) relative(p.root);
      return p;
    }
    // The top of a repository ends the walk, so a project never picks up a file from a folder it sits in.
    if (fs::exists(at / ".git", ec)) break;
    if (at == at.root_path()) break;
    at = at.parent_path();
  }
  return {};
}

std::string module_path(const ProjectFile& project, const std::string& name) {
  std::string rest = name;
  if (!project.prefix.empty()) {
    if (name == "stubs") return (fs::path(project.root) / "stubs.mol").string();
    if (name.rfind(project.prefix + ".", 0) != 0) return "";
    rest = name.substr(project.prefix.size() + 1);
  }
  std::replace(rest.begin(), rest.end(), '.', '/');
  return (fs::path(project.root) / (rest + ".mol")).lexically_normal().string();
}

std::vector<std::string> mol_files_under(const std::string& dir) {
  std::vector<std::string> out;
  std::error_code ec;
  fs::recursive_directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end;
  for (; !ec && it != end; it.increment(ec)) {
    std::string name = it->path().filename().string();
    if (it->is_directory(ec)) {
      if (name.empty() || name[0] == '.' || name == "build" || name == "node_modules") it.disable_recursion_pending();
      continue;
    }
    if (it->path().extension() == ".mol") out.push_back(it->path().string());
  }
  std::sort(out.begin(), out.end());
  return out;
}

}  // namespace molten
