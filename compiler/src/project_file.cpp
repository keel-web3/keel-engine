#include "project_file.hpp"
#include "weights.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <cstring>
#include <set>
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

// set_project_text's file, as weakly_canonical gives it, and its text.
std::string overlay_path, overlay_text;

ProjectFile read_project_file(const fs::path& file) {
  ProjectFile p;
  p.found = true;
  p.path = file.string();
  std::stringstream text;
  std::error_code ec;
  if (!overlay_path.empty() && fs::weakly_canonical(file, ec).string() == overlay_path) {
    text << overlay_text;
  } else {
    std::ifstream in(file, std::ios::binary);
    text << in.rdbuf();
  }
  JsonValue j;
  if (!parse_json(text.str(), j) || j.kind != JsonValue::Obj) {
    p.error = "it isn't a JSON object";
    return p;
  }
  std::string schema = j.str("schema");
  if (schema == "molten-project@2") p.version = 2;
  else if (schema != "molten-project@1") {
    p.error = "schema is \"molten-project@2\" (or @1)";
    return p;
  }
  static const std::set<std::string> v1 = {"schema", "root", "prefix", "paths", "lint"};
  static const std::set<std::string> v2 = {"schema", "name", "title", "entry", "root", "prefix", "paths", "host", "targets",
                                           "replays", "replay", "assets", "saves", "lint", "deterministic", "weight", "record", "cameras"};
  const std::set<std::string>& fields = p.version == 2 ? v2 : v1;
  for (const auto& [name, value] : j.fields) {
    if (fields.count(name) == 0) {
      std::string list;
      for (const std::string& f : fields) list += (list.empty() ? "" : ", ") + f;
      p.error = "it has a field `" + name + "`, and the fields of " + schema + " are " + list;
      return p;
    }
    if (name == "deterministic") {
      if (value.kind != JsonValue::Bool) {
        p.error = "deterministic is true or false: false lets a rule read `now` and `entropy()`";
        return p;
      }
      p.deterministic = value.yes;
      p.says_deterministic = true;
      continue;
    }
    if (name == "weight") {
      p.weight = value.kind == JsonValue::Str ? weight_level(value.text) : -1;
      if (p.weight < 0) {
        p.error = "weight is the level of a piece that says none: \"core\", \"faithful\", \"close\", \"loose\" or \"extra\"";
        return p;
      }
      p.says_weight = true;
      continue;
    }
    if (name == "record") {
      if (value.kind != JsonValue::Bool) {
        p.error = "record is true or false: true keeps a tape of every Play in the editor, so it can go back to any tick";
        return p;
      }
      p.record = value.yes;
      continue;
    }
    if (name == "cameras") {
      // The camera kinds this game can use (M16). cameras.cpp checks each name.
      bool ok = value.kind == JsonValue::Arr;
      for (size_t i = 0; ok && i < value.items.size(); i += 1) ok = value.items[i].kind == JsonValue::Str;
      if (!ok) {
        p.error = "cameras is a list of camera kinds: [\"follow\", \"orbit\"]";
        return p;
      }
      for (const JsonValue& k : value.items) p.cameras.push_back(k.text);
      p.has_cameras = true;
      continue;
    }
    if (name != "lint" && name != "paths" && name != "targets" && value.kind != JsonValue::Str) {
      p.error = "`" + name + "` is a string";
      return p;
    }
  }
  p.dir = file.parent_path().string();
  // A path in the file, from its folder.
  auto inside = [&](const std::string& field, const std::string& value, std::string& into) {
    if (value.empty() || fs::path(value).is_absolute()) {
      p.error = field + " is a path relative to molten.json";
      return false;
    }
    into = (file.parent_path() / value).lexically_normal().string();
    if (into.size() > 1 && into.back() == '/') into.pop_back();
    return true;
  };
  if (p.version == 2) {
    p.name = j.str("name");
    p.title = j.str("title");
    auto word = [](const std::string& s, const char* also) {
      if (s.empty() || !(s[0] >= 'a' && s[0] <= 'z')) return false;
      for (char c : s) {
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || std::strchr(also, c) != nullptr)) return false;
      }
      return true;
    };
    if (!word(p.name, "_-")) {
      p.error = "name is the project's id: lower case, digits, `_` and `-`, such as \"space\"";
      return p;
    }
    if (j.find("entry") == nullptr) {
      p.error = "entry names the file a build starts at, such as \"src/game.mol\"";
      return p;
    }
    if (!inside("entry", j.str("entry"), p.entry)) return p;
    for (const char* field : {"host", "replays", "replay", "assets"}) {
      std::string& into = std::string(field) == "host" ? p.host : std::string(field) == "replays" ? p.replays : std::string(field) == "replay" ? p.replay : p.assets;
      if (j.find(field) != nullptr && !inside(field, j.str(field), into)) return p;
    }
    std::string entry_dir = fs::path(p.entry).parent_path().string();
    if (p.host.empty()) p.host = entry_dir;
    if (p.replays.empty()) p.replays = entry_dir;
    p.saves = j.str("saves");
    if (j.find("saves") != nullptr && !word(p.saves, ".-_")) {
      p.error = "saves is the id saved games keep under: lower case, digits, `.`, `-` and `_`, such as \"keel.space\"";
      return p;
    }
    if (const JsonValue* targets = j.find("targets"); targets != nullptr) {
      if (targets->kind != JsonValue::Arr) {
        p.error = "targets is a list: a machine, class or lane by name, or {\"target\", \"entry\", \"replay\", \"deterministic\", \"weight\"}";
        return p;
      }
      for (size_t i = 0; i < targets->items.size(); i += 1) {
        const JsonValue& t = targets->items[i];
        std::string at = "targets[" + std::to_string(i) + "]";
        ProjectTarget want;
        if (t.kind == JsonValue::Str) {
          want.name = t.text;
        } else if (t.kind == JsonValue::Obj) {
          for (const auto& [name, value] : t.fields) {
            if (name != "target" && name != "entry" && name != "replay" && name != "deterministic" && name != "weight") {
              p.error = at + " has a field `" + name + "`, and a target's fields are target, entry, replay, deterministic and weight";
              return p;
            }
            if (name == "weight") {
              want.weight = value.kind == JsonValue::Str ? weight_level(value.text) : -1;
              if (want.weight < 0) {
                p.error = at + ".weight is \"core\", \"faithful\", \"close\", \"loose\" or \"extra\"";
                return p;
              }
              continue;
            }
            if (name == "deterministic") {
              if (value.kind != JsonValue::Bool) {
                p.error = at + ".deterministic is true or false";
                return p;
              }
              want.deterministic = value.yes ? 1 : 0;
              continue;
            }
            if (value.kind != JsonValue::Str) {
              p.error = at + "." + name + " is a string";
              return p;
            }
          }
          want.name = t.str("target");
          if (t.find("entry") != nullptr && !inside(at + ".entry", t.str("entry"), want.entry)) return p;
          if (t.find("replay") != nullptr && !inside(at + ".replay", t.str("replay"), want.replay)) return p;
        }
        if (want.name.empty()) {
          p.error = at + " names a target, such as \"gbc\", a class such as \"tiles-8\", or a lane such as \"store\"";
          return p;
        }
        p.targets.push_back(want);
      }
    }
  }
  std::string root = j.find("root") != nullptr ? j.str("root") : "";
  if (j.find("root") != nullptr && (root.empty() || fs::path(root).is_absolute())) {
    p.error = "root is a folder relative to molten.json";
    return p;
  }
  // @2 roots modules at the entry's folder unless it says otherwise.
  if (root.empty()) {
    p.root = p.version == 2 ? fs::path(p.entry).parent_path().string() : file.parent_path().lexically_normal().string();
  } else {
    p.root = (file.parent_path() / root).lexically_normal().string();
  }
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

void set_project_text(const std::string& path, const std::string* text) {
  std::error_code ec;
  overlay_path = text == nullptr ? "" : fs::weakly_canonical(fs::absolute(path, ec), ec).string();
  overlay_text = text == nullptr ? "" : *text;
}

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
      for (std::string* s : {&p.dir, &p.entry, &p.host, &p.replays, &p.replay, &p.assets}) {
        if (!s->empty()) relative(*s);
      }
      for (ProjectTarget& t : p.targets) {
        if (!t.entry.empty()) relative(t.entry);
        if (!t.replay.empty()) relative(t.replay);
      }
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

std::string exe_path();

namespace {
bool is_engine(const fs::path& at) {
  std::error_code ec;
  return fs::is_directory(at / "compiler" / "examples", ec) && fs::is_directory(at / "recipes" / "targets", ec);
}
}  // namespace

std::string engine_folder() {
  std::error_code ec;
  if (const char* env = std::getenv("KEEL_ENGINE"); env != nullptr && *env != 0 && is_engine(env)) return fs::path(env).lexically_normal().string();
  fs::path at = fs::weakly_canonical(exe_path(), ec);
  while (!at.empty() && at != at.parent_path()) {
    at = at.parent_path();
    if (is_engine(at)) return at.string();
  }
  if (const char* home = std::getenv("HOME"); home != nullptr && *home != 0) {
    fs::path installed = fs::path(home) / ".keel" / "engine";
    if (is_engine(installed)) return fs::weakly_canonical(installed, ec).string();
  }
  return "";
}

std::string private_folder() {
  std::error_code ec;
  if (const char* env = std::getenv("KEEL_PRIVATE_DIR"); env != nullptr && *env != 0) return env;
  if (const char* home = std::getenv("HOME"); home != nullptr && *home != 0) {
    fs::path linked = fs::path(home) / ".keel" / "private";
    if (fs::is_directory(linked, ec)) return fs::weakly_canonical(linked, ec).string();
  }
  return "";
}

const char* const kEngineHelp =
    "molten looks for the engine (its recipes/targets and compiler/examples) in KEEL_ENGINE, then the checkout it was "
    "built in, then ~/.keel/engine: set KEEL_ENGINE, or link ~/.keel/engine to a keel-engine checkout";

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
    const char* env = name.empty() ? nullptr : std::getenv(name.c_str());
    std::string value = env != nullptr ? env : "";
    // KEEL_ENGINE unset: the engine this molten came from, else the one installed at ~/.keel/engine.
    if (value.empty() && name == "KEEL_ENGINE") value = engine_folder();
    if (value.empty() && name == "KEEL_ENGINE" && !has_fallback) {
      error = std::string("uses ${KEEL_ENGINE}, and there's no engine: ") + kEngineHelp;
      return "";
    }
    if (value.empty()) {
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

std::string sidecar_path(const std::string& entry, const std::string& suffix) {
  fs::path e(entry);
  std::string name = e.stem().string() + suffix;
  ProjectFile p = find_project_file(entry);
  std::error_code ec;
  if (p.found && p.error.empty() && !p.host.empty()) {
    fs::path there = fs::path(p.host) / name;
    if (fs::exists(there, ec)) return there.string();
  }
  return e.parent_path().empty() ? name : (e.parent_path() / name).string();
}

std::string replays_folder(const std::string& entry) {
  ProjectFile p = find_project_file(entry);
  std::error_code ec;
  if (p.found && p.error.empty() && !p.replays.empty() && fs::is_directory(p.replays, ec)) return p.replays;
  std::string dir = fs::path(entry).parent_path().string();
  return dir.empty() ? "." : dir;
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
