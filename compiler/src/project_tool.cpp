// molten project: a game as an editor opens it, read from molten.json. molten new: a project to start from, empty or
// copied from an example. molten examples: the examples there are to copy.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

#include "check.hpp"
#include "json.hpp"
#include "json_read.hpp"
#include "project.hpp"
#include "project_file.hpp"
#include "target.hpp"
#include "targets.hpp"
#include "tools.hpp"
#include "weights.hpp"

namespace fs = std::filesystem;

namespace molten {

std::string diagnostic_json(const Diagnostic& d, const std::string& file, const char* severity);
void print_diagnostic(const Diagnostic& d, const std::string& file);

namespace {

std::string text_of(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  std::stringstream s;
  s << in.rdbuf();
  return s.str();
}

std::string q(const std::string& s) { return json_string(s); }

std::string list_json(const std::vector<std::string>& items) {
  std::string out = "[";
  for (size_t i = 0; i < items.size(); i += 1) out += (i > 0 ? "," : "") + q(items[i]);
  return out + "]";
}

bool exists(const std::string& path) {
  std::error_code ec;
  return !path.empty() && fs::exists(path, ec);
}

struct Problems {
  Items items;
  void add(const std::string& where, const std::string& message, Code code = Code::MOL0731) {
    Diagnostics d;
    d.add(code, Span{}, message);
    items.emplace_back(d.all()[0], where);
  }
};

}  // namespace

// --- molten project ---

namespace {

// The project at `at`, printed as `molten project` prints it, or with `only`, just its problems, into it.
int view_project(const std::string& at, bool json, Items* only) {
  ProjectFile p = find_project_file(at);
  Problems problems;
  if (!p.found) {
    const char* message = "there's no molten.json here or above it: `molten new NAME` makes a project";
    if (only == nullptr) return tool_error(Code::MOL0731, at, message, json);
    problems.add(at, message);
    *only = problems.items;
    return 1;
  }
  if (!p.error.empty()) {
    if (only == nullptr) return tool_error(Code::MOL0730, p.path, p.error, json);
    problems.add(p.path, p.error, Code::MOL0730);
    *only = problems.items;
    return 1;
  }

  if (p.version < 2) problems.add(p.path, "this is molten-project@1, which names no entry: an editor opens molten-project@2");
  auto need = [&](const std::string& field, const std::string& path, bool folder) {
    std::error_code ec;
    if (path.empty()) return;
    bool ok = folder ? fs::is_directory(path, ec) : fs::is_regular_file(path, ec);
    if (!ok) problems.add(p.path, field + " is " + path + ", and there's no " + (folder ? "folder" : "file") + " there");
  };
  need("entry", p.entry, false);
  need("host", p.host, true);
  need("replays", p.replays, true);
  need("replay", p.replay, false);
  need("assets", p.assets, true);

  // The modules, as a build loads them from the entry, and every source file the project owns.
  Project project;
  Diagnostics diags;
  // Problems alone don't need the modules: `molten check` reads those.
  bool loaded = only == nullptr && exists(p.entry) && load_project({p.entry}, project, diags);
  if (loaded) check_project(project, diags);
  size_t errors = 0;
  for (const Diagnostic& d : diags.all()) errors += static_cast<size_t>(d.span.file) < project.files.size() ? 1 : 0;
  std::string modules = "[";
  bool first = true;
  for (const auto& m : project.modules) {
    const SourceFile& f = project.files[static_cast<size_t>(m->file)];
    modules += std::string(first ? "" : ",") + "{\"name\":" + q(m->name) + ",\"file\":" + q(f.path) + ",\"own\":" + (f.external ? "false" : "true") + "}";
    first = false;
  }
  modules += "]";
  std::vector<std::string> files;
  if (!p.root.empty()) {
    for (const std::string& f : mol_files_under(p.root)) {
      if (!from_module_path(p, f)) files.push_back(f);
    }
  }

  // Each section a source writes, by name, with where.
  struct Section {
    std::string name, file;
    int line = 0;
  };
  std::vector<Section> sections;
  for (const auto& m : project.modules) {
    const SourceFile& f = project.files[static_cast<size_t>(m->file)];
    if (f.external) continue;
    for (const DeclP& d : m->decls) {
      if (d->kind == DK::Target) sections.push_back({d->name, f.path, d->span.line});
    }
  }

  // The targets: each name as the machines it stands for, with the sections a build for each plays.
  std::string targets = "[";
  std::set<std::string> seen;
  first = true;
  for (const ProjectTarget& want : p.targets) {
    // No profiles at all says nothing about the names: say what's missing, once.
    if (target_list().folder.empty()) {
      problems.add(p.path, "molten found no target profiles, so it can't read targets: " + std::string(kEngineHelp));
      break;
    }
    std::vector<const TargetProfile*> found = machines_named(want.name);
    if (found.empty()) {
      problems.add(p.path, "targets names `" + want.name + "`, which is no target, class or lane: run `molten targets`");
      continue;
    }
    need("targets `" + want.name + "` entry", want.entry, false);
    need("targets `" + want.name + "` replay", want.replay, false);
    for (const TargetProfile* t : found) {
      if (!seen.insert(t->id).second) continue;
      const TargetList& list = target_list();
      bool locked = !t->pack.empty() && list.pack_of(*t) == nullptr;
      std::string cls_section = class_section(t->cls);
      std::string plays = "[";
      bool any = false;
      for (const Section& s : sections) {
        if (s.name != t->id && (cls_section.empty() || s.name != cls_section)) continue;
        plays += std::string(any ? "," : "") + "{\"name\":" + q(s.name) + ",\"file\":" + q(s.file) + ",\"line\":" + std::to_string(s.line) + "}";
        any = true;
      }
      plays += "]";
      // "deterministic" as this machine's build takes it, and what said so: the project, a targets entry, or the machine.
      Determinism det = determinism_for(p, t);
      // The level a piece with no word takes there, resolved the same way.
      WeightDefault wd = weight_default_for(p, t);
      targets += std::string(first ? "" : ",") + "{\"id\":" + q(t->id) + ",\"label\":" + q(t->label) + ",\"class\":" + q(t->cls) +
                 ",\"lane\":" + q(t->lane) + ",\"builder\":" + q(t->builder) + ",\"locked\":" + (locked ? "true" : "false") +
                 ",\"from\":" + q(want.name) + ",\"entry\":" + q(want.entry.empty() ? p.entry : want.entry) +
                 ",\"replay\":" + q(want.replay) + ",\"sections\":" + plays + ",\"deterministic\":" + truth(det.value) +
                 ",\"deterministicFrom\":" + q(det.from) + ",\"deterministicWhy\":" + q(det.why) + ",\"clock\":" + truth(det.clock) +
                 ",\"entropy\":" + truth(det.entropy) + ",\"weight\":{\"word\":" + q(weight_word(wd.value)) + ",\"weight\":" + std::to_string(wd.value) +
                 "},\"weightFrom\":" + q(wd.from) + ",\"weightWhy\":" + q(wd.why) + "}";
      first = false;
    }
  }
  targets += "]";
  for (const std::string& refused : determinism_refusals(p)) problems.add(p.path, refused, Code::MOL0522);

  // The replays, with what each plays.
  std::string replays = "[";
  first = true;
  std::vector<std::string> replay_files;
  std::error_code ec;
  if (!p.replays.empty() && fs::is_directory(p.replays, ec)) {
    for (const auto& e : fs::directory_iterator(p.replays, ec)) {
      std::string name = e.path().filename().string();
      if (name.size() > 12 && name.compare(name.size() - 12, 12, ".replay.json") == 0) replay_files.push_back(e.path().string());
    }
  }
  std::sort(replay_files.begin(), replay_files.end());
  for (const std::string& file : replay_files) {
    JsonValue r;
    if (!parse_json(text_of(file), r) || r.kind != JsonValue::Obj) {
      problems.add(file, "this replay isn't JSON");
      continue;
    }
    fs::path entry = fs::path(file).parent_path() / r.str("entry");
    std::string entry_path = entry.lexically_normal().string();
    if (!exists(entry_path)) problems.add(file, "this replay plays " + r.str("entry") + ", and there's no " + entry_path);
    replays += std::string(first ? "" : ",") + "{\"file\":" + q(file) + ",\"entry\":" + q(entry_path) + ",\"target\":" + q(r.str("target")) +
               ",\"seed\":" + std::to_string(r.num("seed")) + ",\"frames\":" + std::to_string(r.num("frames")) + ",\"digest\":" + q(r.str("digest")) +
               ",\"proof\":" + truth(determinism_for(p, target_list().find(r.str("target"))).value) + "}";
    first = false;
  }
  replays += "]";

  std::vector<std::string> assets;
  if (!p.assets.empty() && fs::is_directory(p.assets, ec)) {
    fs::recursive_directory_iterator it(p.assets, fs::directory_options::skip_permission_denied, ec), end;
    for (; !ec && it != end; it.increment(ec)) {
      if (it->is_regular_file(ec) && it->path().filename().string()[0] != '.') assets.push_back(it->path().string());
    }
    std::sort(assets.begin(), assets.end());
  }

  bool ok = problems.items.empty();
  if (only != nullptr) {
    *only = problems.items;
    return ok ? 0 : 1;
  }
  if (json) {
    std::string out = std::string("{\"ok\":") + (ok ? "true" : "false") + ",\"diagnostics\":[";
    for (size_t i = 0; i < problems.items.size(); i += 1) out += (i > 0 ? ",\n" : "\n") + diagnostic_json(problems.items[i].first, problems.items[i].second, "error");
    out += "],\n\"project\":{\"schema\":\"molten-project-view@1\",\"file\":" + q(p.path) + ",\"version\":" + std::to_string(p.version) +
           ",\"folder\":" + q(p.dir.empty() ? "." : p.dir) + ",\"name\":" + q(p.name) + ",\"title\":" + q(p.title) + ",\"entry\":" + q(p.entry) +
           ",\"root\":" + q(p.root) + ",\"prefix\":" + q(p.prefix) + ",\"paths\":" + list_json(p.paths) + ",\"host\":" + q(p.host) +
           ",\"saves\":" + q(p.saves) + ",\"deterministic\":" + truth(p.deterministic) + ",\"deterministicWhy\":" + q(determinism_for(p, nullptr).why) +
           ",\"weight\":{\"word\":" + q(weight_word(weight_default_for(p, nullptr).value)) + ",\"weight\":" + std::to_string(weight_default_for(p, nullptr).value) +
           "},\"weightWhy\":" + q(weight_default_for(p, nullptr).why) +
           ",\n\"checks\":" + (loaded && errors == 0 ? "true" : "false") + ",\"errors\":" + std::to_string(errors) +
           ",\n\"modules\":" + modules + ",\n\"files\":" + list_json(files) + ",\n\"targets\":" + targets +
           ",\n\"replays\":{\"folder\":" + q(p.replays) + ",\"default\":" + q(p.replay) + ",\"files\":" + replays + "}" +
           ",\n\"assets\":{\"folder\":" + q(p.assets) + ",\"files\":" + list_json(assets) + "}" +
           ",\n\"lint\":{\"deny\":" + list_json({p.deny.begin(), p.deny.end()}) + ",\"allow\":" + list_json({p.allow.begin(), p.allow.end()}) + "}}}\n";
    std::fputs(out.c_str(), stdout);
  } else {
    std::printf("%s (%s): %s\n", p.title.empty() ? p.name.c_str() : p.title.c_str(), p.path.c_str(), p.entry.c_str());
    std::printf("  modules %zu, own files %zu, targets %zu, replays %zu, assets %zu, %s\n", project.modules.size(), files.size(), seen.size(),
                replay_files.size(), assets.size(), loaded && errors == 0 ? "checks clean" : "doesn't check: run `molten check`");
    // Said only when something isn't deterministic, so a deterministic project reads as it always has.
    for (const ProjectTarget& want : p.targets) {
      for (const TargetProfile* t : machines_named(want.name)) {
        Determinism det = determinism_for(p, t);
        if (!det.value) std::printf("  %s: deterministic false (%s: %s): its replays are %s\n", t->id.c_str(), det.from.c_str(), det.why.c_str(), kNotAProof);
      }
    }
    if (!p.deterministic) std::printf("  deterministic false (%s): replays with no target are %s\n", determinism_for(p, nullptr).why.c_str(), kNotAProof);
    for (const auto& item : problems.items) print_diagnostic(item.first, item.second);
  }
  return ok ? 0 : 1;
}

}  // namespace

Items project_problems(const std::string& at) {
  Items items;
  view_project(at, false, &items);
  return items;
}

int run_project(const Args& a) {
  if (!a.plain.empty() && (a.plain[0] == "set" || a.plain[0] == "unset")) return run_project_set(a);
  if (!a.bad.empty()) return usage("unknown option " + a.bad, a.json);
  if (a.plain.size() > 1) return usage("project takes one folder", a.json);
  return view_project(a.plain.empty() ? "." : a.plain[0], a.json, nullptr);
}

// --- molten examples ---

namespace {

struct Example {
  std::string id, title, text, folder, thumbnail, manifest;
};

// examples.json files: KEEL_EXAMPLES (a colon list of files or folders), then the companion's games/examples.json (KEEL_PRIVATE_DIR or
// ~/.keel/private),
// then the engine's.
std::vector<Example> examples() {
  std::vector<std::string> manifests;
  auto add = [&](const std::string& path) {
    std::error_code ec;
    fs::path f = fs::is_directory(path, ec) ? fs::path(path) / "examples.json" : fs::path(path);
    if (fs::is_regular_file(f, ec)) manifests.push_back(f.string());
  };
  if (const char* env = std::getenv("KEEL_EXAMPLES"); env != nullptr) {
    std::stringstream list(env);
    for (std::string item; std::getline(list, item, ':');) {
      if (!item.empty()) add(item);
    }
  }
  if (std::string priv = private_folder(); !priv.empty()) add(priv + "/games");
  if (std::string engine = engine_folder(); !engine.empty()) add(engine + "/games");
  std::vector<Example> out;
  std::set<std::string> ids;
  for (const std::string& m : manifests) {
    JsonValue j;
    if (!parse_json(text_of(m), j) || j.str("schema") != "molten-examples@1") continue;
    const JsonValue* list = j.find("examples");
    if (list == nullptr || list->kind != JsonValue::Arr) continue;
    for (const JsonValue& e : list->items) {
      Example x;
      x.id = e.str("id");
      if (x.id.empty() || !ids.insert(x.id).second) continue;
      fs::path dir = fs::path(m).parent_path();
      x.title = e.str("title");
      x.text = e.str("text");
      x.folder = (dir / e.str("folder")).lexically_normal().string();
      x.thumbnail = e.str("thumbnail").empty() ? "" : (dir / e.str("thumbnail")).lexically_normal().string();
      x.manifest = m;
      out.push_back(x);
    }
  }
  return out;
}

}  // namespace

int run_examples(const Args& a) {
  if (!a.bad.empty()) return usage("unknown option " + a.bad, a.json);
  std::vector<Example> list = examples();
  if (a.json) {
    std::string out = "{\"ok\":true,\"examples\":[";
    for (size_t i = 0; i < list.size(); i += 1) {
      const Example& x = list[i];
      out += std::string(i > 0 ? ",\n" : "\n") + "{\"id\":" + q(x.id) + ",\"title\":" + q(x.title) + ",\"text\":" + q(x.text) + ",\"folder\":" + q(x.folder) +
             ",\"thumbnail\":" + q(x.thumbnail) + ",\"present\":" + (exists(x.folder + "/molten.json") ? "true" : "false") + ",\"manifest\":" + q(x.manifest) + "}";
    }
    std::fputs((out + "]}\n").c_str(), stdout);
  } else {
    for (const Example& x : list) std::printf("%-12s %s: %s\n", x.id.c_str(), x.title.c_str(), x.text.c_str());
    if (list.empty()) std::puts("no examples: set KEEL_EXAMPLES or KEEL_PRIVATE_DIR (or link ~/.keel/private) to a folder with an examples.json");
  }
  return 0;
}

// --- molten new ---

namespace {

// A project's id from its folder's name: lower case, with `_` for anything else.
std::string id_of(const std::string& folder) {
  std::string out;
  for (char c : fs::path(folder).filename().string()) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    out += ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) ? c : '_';
  }
  while (!out.empty() && (out[0] < 'a' || out[0] > 'z')) out.erase(0, 1);
  return out;
}

std::string title_of(const std::string& id) {
  std::string out = id;
  for (char& c : out) {
    if (c == '_') c = ' ';
  }
  if (!out.empty() && out[0] >= 'a' && out[0] <= 'z') out[0] = static_cast<char>(out[0] - 'a' + 'A');
  return out;
}

bool write(const fs::path& path, const std::string& text) {
  std::error_code ec;
  fs::create_directories(path.parent_path(), ec);
  std::ofstream out(path, std::ios::binary);
  out << text;
  return static_cast<bool>(out);
}

// A path from a copied molten.json, made to hold from anywhere: one into the engine becomes ${KEEL_ENGINE}/..., any
// other relative one absolute. One that already starts with a variable stays, without a relative fallback.
std::string portable(const std::string& path, const fs::path& from) {
  if (path.rfind("${", 0) == 0) {
    size_t end = path.find('}');
    size_t dash = path.find(":-");
    if (end == std::string::npos || dash == std::string::npos || dash > end) return path;
    std::string name = path.substr(2, dash - 2), fallback = path.substr(dash + 2, end - dash - 2), rest = path.substr(end + 1);
    if (name == "KEEL_ENGINE") return "${KEEL_ENGINE}" + rest;
    if (fs::path(fallback).is_absolute()) return path;
    return "${" + name + ":-" + (from / fallback).lexically_normal().string() + "}" + rest;
  }
  if (fs::path(path).is_absolute()) return path;
  std::error_code ec;
  fs::path full = fs::weakly_canonical(from / path, ec);
  std::string engine = engine_folder();
  if (!engine.empty()) {
    fs::path r = full.lexically_relative(fs::weakly_canonical(engine, ec));
    if (!r.empty() && *r.begin() != "..") return "${KEEL_ENGINE}/" + r.string();
  }
  return full.string();
}

const char* const kEmptyGame = R"MOL(module NAME.game

// The smallest game: one counter that climbs a step each tick, to 1000.
kind Counter {
  key id: u32
  tier core
  var steps: i32 = 0

  rule climb {
    steps = min(steps + 1, 1000)
  }
}
)MOL";

}  // namespace

int run_new(const Args& a) {
  if (!a.bad.empty()) return usage("unknown option " + a.bad, a.json);
  if (a.plain.size() != 1) return usage("new takes the project's folder: molten new NAME [--example ID | --from FOLDER]", a.json);
  fs::path dest = a.plain[0];
  std::error_code ec;
  if (fs::exists(dest, ec) && !fs::is_empty(dest, ec)) return tool_error(Code::MOL0731, dest.string(), "there's something here already: `molten new` makes a new folder", a.json);
  std::string id = a.opt("name", id_of(fs::absolute(dest, ec).lexically_normal().string()));
  if (id.empty()) return usage("give the project a name: --name NAME, lower case", a.json);
  std::string title = a.opt("title", title_of(id));
  std::string from = a.opt("from");
  if (!a.opt("example").empty()) {
    for (const Example& x : examples()) {
      if (x.id == a.opt("example")) from = x.folder;
    }
    if (from.empty()) return tool_error(Code::MOL0731, a.opt("example"), "there's no example `" + a.opt("example") + "`: run `molten examples`", a.json);
  }

  if (from.empty()) {
    std::string module = id;
    for (char& c : module) {
      if (c == '-') c = '_';
    }
    std::string game = kEmptyGame;
    game.replace(game.find("NAME"), 4, module);
    JsonValue j;
    j.set("schema") = json_text("molten-project@2");
    j.set("name") = json_text(id);
    j.set("title") = json_text(title);
    j.set("entry") = json_text("src/game.mol");
    j.set("prefix") = json_text(module);
    JsonValue& targets = j.set("targets");
    targets.kind = JsonValue::Arr;
    targets.items.push_back(json_text("browser"));
    j.set("replays") = json_text("replays");
    j.set("replay") = json_text("replays/game.replay.json");
    j.set("assets") = json_text("assets");
    j.set("saves") = json_text(id);
    std::string replay = "{\n  \"schema\": \"molten-replay@1\",\n  \"entry\": \"../src/game.mol\",\n  \"seed\": 1,\n  \"frames\": 60,\n"
                         "  \"inputs\": [\n    {\"frame\": 0, \"spawn\": \"Counter\", \"value\": {\"id\": 1}}\n  ],\n"
                         "  \"expect\": [\n    {\"frame\": 60, \"path\": \"Counter[0].steps\", \"equals\": 60}\n  ]\n}\n";
    bool ok = write(dest / "molten.json", write_json(j, true) + "\n") && write(dest / "src/game.mol", game) &&
              write(dest / "replays/game.replay.json", replay) && write(dest / "assets/.keep", "");
    if (!ok) return tool_error(Code::MOL0603, dest.string(), "couldn't write the project", a.json);
  } else {
    ProjectFile source = find_project_file(from);
    if (!source.found || source.version < 2 || !source.error.empty() || fs::weakly_canonical(source.dir.empty() ? "." : source.dir, ec) != fs::weakly_canonical(from, ec)) {
      return tool_error(Code::MOL0731, from, "that isn't a molten-project@2 folder to copy" + (source.error.empty() ? std::string() : ": " + source.error), a.json);
    }
    fs::create_directories(dest, ec);
    fs::recursive_directory_iterator it(from, fs::directory_options::skip_permission_denied, ec), end;
    for (; !ec && it != end; it.increment(ec)) {
      std::string name = it->path().filename().string();
      if (it->is_directory(ec)) {
        if (name.empty() || name[0] == '.' || name == "build" || name == "node_modules") it.disable_recursion_pending();
        continue;
      }
      if (name == ".DS_Store") continue;
      fs::path to = dest / it->path().lexically_relative(from);
      fs::create_directories(to.parent_path(), ec);
      fs::copy_file(it->path(), to, fs::copy_options::overwrite_existing, ec);
    }
    // Its own now: a name, a title and a saves id of its own, and paths that hold from here.
    JsonValue j;
    parse_json(text_of(fs::path(from) / "molten.json"), j);
    j.set("name") = json_text(id);
    j.set("title") = json_text(title);
    j.set("saves") = json_text(id);
    if (JsonValue* paths = &j.set("paths"); paths->kind == JsonValue::Arr) {
      for (JsonValue& item : paths->items) item = json_text(portable(item.text, fs::absolute(from, ec)));
    } else {
      j.fields.erase(std::remove_if(j.fields.begin(), j.fields.end(), [](const auto& f) { return f.first == "paths"; }), j.fields.end());
    }
    if (!write(dest / "molten.json", write_json(j, true) + "\n")) return tool_error(Code::MOL0603, dest.string(), "couldn't write molten.json", a.json);
  }
  if (a.json) {
    std::printf("{\"ok\":true,\"project\":%s,\"name\":%s,\"from\":%s}\n", q((dest / "molten.json").string()).c_str(), q(id).c_str(), q(from).c_str());
  } else {
    std::printf("made %s: %s\n", dest.string().c_str(), from.empty() ? "an empty game" : ("a copy of " + from).c_str());
  }
  return 0;
}

}  // namespace molten
