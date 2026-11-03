#include "project_file.hpp"

#include <algorithm>
#include <cstdlib>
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
    if (name != "schema" && name != "root" && name != "prefix" && name != "paths" && name != "lint") {
      p.error = "it has a field `" + name + "`, and the fields are schema, root, prefix, paths and lint";
      return p;
    }
    if (name != "lint" && name != "paths" && value.kind != JsonValue::Str) {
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
  if (const JsonValue* paths = j.find("paths"); paths != nullptr) {
    p.has_paths = true;
    if (paths->kind != JsonValue::Arr) {
      p.error = "paths is a list of folders";
      return p;
    }
    for (size_t i = 0; i < paths->items.size(); i += 1) {
      const JsonValue& item = paths->items[i];
      std::string at = "paths[" + std::to_string(i) + "]";
      if (item.kind != JsonValue::Str || item.text.empty()) {
        p.error = at + " is a folder, as a string";
        return p;
      }
      std::string why;
      std::string folder = expand_vars(item.text, why);
      if (!why.empty()) {
        p.error = at + " (`" + item.text + "`) " + why;
        return p;
      }
      fs::path full = fs::path(folder).is_absolute() ? fs::path(folder) : file.parent_path() / folder;
      full = full.lexically_normal();
      std::error_code ec;
      if (!fs::is_directory(full, ec)) {
        p.error = at + " is " + full.string() + ", which isn't a folder";
        return p;
      }
      std::string s = full.string();
      if (s.size() > 1 && s.back() == '/') s.pop_back();
      p.paths.push_back(s);
    }
  }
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
      for (std::string& folder : p.paths) relative(folder);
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

std::string expand_vars(const std::string& text, std::string& error) {
  std::string out;
  for (size_t i = 0; i < text.size(); i += 1) {
    if (text[i] != '$' || i + 1 >= text.size() || text[i + 1] != '{') {
      out += text[i];
      continue;
    }
    size_t end = text.find('}', i + 2);
    if (end == std::string::npos) {
      error = "has a `${` with no `}`";
      return "";
    }
    std::string name = text.substr(i + 2, end - i - 2);
    // ${NAME:-fallback}: the fallback, as written, when NAME isn't set.
    std::string fallback;
    bool has_fallback = false;
    if (size_t dash = name.find(":-"); dash != std::string::npos) {
      fallback = name.substr(dash + 2);
      name = name.substr(0, dash);
      has_fallback = true;
    }
    const char* value = name.empty() ? nullptr : std::getenv(name.c_str());
    if (value == nullptr || *value == 0) {
      if (has_fallback) {
        out += fallback;
        i = end;
        continue;
      }
      error = "uses ${" + name + "}, which isn't set: set it to the folder it stands for, give a fallback as ${" + name + ":-folder}, or write the path out";
      return "";
    }
    out += value;
    i = end;
  }
  return out;
}

bool from_module_path(const ProjectFile& project, const std::string& file) {
  if (project.paths.empty()) return false;
  std::error_code ec;
  fs::path f = fs::absolute(file, ec).lexically_normal();
  auto under = [&](const std::string& dir) {
    fs::path d = fs::absolute(dir, ec).lexically_normal();
    fs::path r = f.lexically_relative(d);
    return !r.empty() && *r.begin() != "..";
  };
  // The deepest folder that holds it decides: a path inside the root is a module path, a root inside a path is the project.
  size_t best = 0;
  bool external = false;
  auto weigh = [&](const std::string& dir, bool is_path) {
    if (!under(dir)) return;
    size_t depth = fs::absolute(dir, ec).lexically_normal().string().size();
    if (depth >= best) {
      best = depth;
      external = is_path;
    }
  };
  weigh(project.root.empty() ? "." : project.root, false);
  for (const std::string& dir : project.paths) weigh(dir, true);
  return external;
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
