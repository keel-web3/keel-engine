// `molten targets`, and the files behind it: profiles, classes and packs.
#include "determinism.hpp"
#include "project_file.hpp"
#include "targets.hpp"
#include "weights.hpp"

#include <sys/wait.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

#include <algorithm>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <sstream>

#include "check.hpp"
#include "target.hpp"
#include "target_groups.hpp"
#include "target_tools.hpp"
#include "tiles16.hpp"

namespace fs = std::filesystem;

namespace molten {

namespace {

const Builder* builder_of(const TargetProfile& t, const Pack* pack) {
  const Builder* own = tiles16_builder(t.builder);
  return own != nullptr ? own : builder_for(t, pack);
}

}  // namespace

const std::vector<TargetClass>& target_classes() {
  static const std::vector<TargetClass> classes = {
      {"tiles-8", "8-bit tiles", "gbc", "q8 and q4 fixed point, in 16 bits", "tiles, sprites and palettes, everything built ahead", "build", true},
      {"tiles-16", "16-bit tiles", "gbc", "q8 and q4 fixed point, in 16 bits", "the same, with 15 colours a sprite and more layers", "build", true},
      {"early-3d", "Early 3D", "n64", "q8 and q4 fixed point, in 16 bits", "mesh levels from the recipe, baked light, an 8-view fallback", "build", true},
      {"fixed-gpu", "Fixed GPU", "n64", "q8 and q4 fixed point for the game, the machine's own float or matrix unit for the camera", "denser mesh levels from the recipe, baked light and palettes, no shaders of its own", "build", true},
      {"early-shaders", "Early shaders", "n64", "q8 and q4 fixed point for the game, float on the GPU for the camera", "the fixed GPU art, drawn by a small shader set per console from one shader source", "build", true},
      {"modern-gpu", "Modern GPU", "", "float", "the C++ engine with keel_gpu", "first_run", false},
      {"browser", "Browser", "", "float", "WASM on WebGL2, or Molten lowered to plain JS", "first_run", false},
  };
  return classes;
}

const TargetClass* find_class(const std::string& id) {
  for (const TargetClass& c : target_classes()) {
    if (c.id == id) return &c;
  }
  return nullptr;
}

bool load_target_cut(const std::string& entry, const TargetProfile& t, const std::string& section, Project& project, const Args& a, int& code) {
  if (section.empty()) set_active_build(t.cls, t.id);
  else set_active_target(section);
  Diagnostics diags;
  if (load_project({entry}, project, diags)) check_project(project, diags);
  Items items = all_errors(project, diags);
  if (!items.empty()) {
    code = report(items, a.json, "error", false);
    return false;
  }
  if (!project.cut) {
    code = tool_error(Code::MOL0516, entry, no_section_message(t, section), a.json);
    return false;
  }
  // A machine's own build takes every core piece and a part for every `need` piece (MOL0524, MOL0525), and its cut
  // lowers, as check and support lower it.
  if (section.empty()) {
    Items stop = grid_problems(support_grid({entry}, {&t}, true), false);
    if (!stop.empty()) {
      code = report(stop, a.json, "error", false);
      return false;
    }
    // The grid plays other builds: this one is the machine's again.
    set_active_build(t.cls, t.id);
  }
  return true;
}

bool needs_section(const TargetProfile& t) {
  const TargetClass* c = find_class(t.cls);
  return c != nullptr && !c->cut.empty();
}

int check_build_replay(const TargetProfile& t, const Args& a, const std::string& holder) {
  if (a.opt("replay").empty()) return -1;
  JsonValue replay;
  if (!parse_json(read_file(a.opt("replay")), replay)) return tool_error(Code::MOL0602, a.opt("replay"), "this replay isn't JSON", a.json);
  // The native run a build is held to plays the replay's target, so it plays this build's rules only when it's this
  // machine, its class's section, or another machine of its class.
  const std::string recorded = replay.str("target");
  const TargetProfile* of = target_list().find(recorded);
  const std::string section = class_section(t.cls);
  if (recorded != t.id && recorded != section && (of == nullptr || of->cls != t.cls)) {
    std::string was = of != nullptr ? "`" + recorded + "`, of the " + of->cls + " class" : "`" + recorded + "`";
    return tool_error(Code::MOL0602, a.opt("replay"), "this replay isn't a replay of " + t.label + "'s cut: it's for " + was + ", and " + t.id + " is " + t.cls +
                                                       ". Record one with \"target\": \"" + t.id + "\", or \"" + section + "\" for its class", a.json);
  }
  if (const JsonValue* inputs = replay.find("inputs")) {
    for (const JsonValue& j : inputs->items) {
      if (j.str("set") != "input.pad") return tool_error(Code::MOL0602, a.opt("replay"), "a " + holder + "'s replay holds only input.pad", a.json);
    }
  }
  return -1;
}

std::string no_section_message(const TargetProfile& t, const std::string& section) {
  std::string wanted = section.empty() ? class_section(t.cls) : section;
  std::string alone = section.empty() && wanted != t.id ? " (or `target " + t.id + "` for " + t.label + " alone)" : "";
  return "this game has no `target " + wanted + "` section" + alone + ", so nothing of it reaches " + t.label;
}

void report_sections(const Project& project, JsonValue& out) {
  JsonValue& list = out.set("sections");
  list.kind = JsonValue::Arr;
  for (const std::string& s : project.sections) list.items.push_back(json_text(s));
  if (!project.section_note.empty()) out.set("sectionNote") = json_text(project.section_note);
  JsonValue& layers = out.set("layers");
  layers.kind = JsonValue::Arr;
  for (const SectionUse& use : project.layers) {
    JsonValue v;
    v.set("layer") = json_text(use.layer);
    v.set("section") = json_text(use.section);
    if (!use.filter.empty() || use.layer == "all") {
      v.set("filter") = json_text(use.filter);
      JsonValue& facts = v.set("facts");
      facts.kind = JsonValue::Obj;
      for (const auto& [fact, value] : use.facts) facts.set(fact) = json_text(value);
    }
    layers.items.push_back(v);
  }
  if (!project.generate.empty()) {
    JsonValue& lines = out.set("generate");
    lines.kind = JsonValue::Arr;
    for (const GenerateLine& g : project.generate) {
      JsonValue v;
      v.set("path") = json_text(g.path);
      v.set("mode") = json_text(g.mode);
      v.set("section") = json_text(g.section);
      lines.items.push_back(v);
    }
  }
}

std::string exe_path() {
#ifdef __APPLE__
  char path[PATH_MAX];
  uint32_t size = sizeof(path);
  if (_NSGetExecutablePath(path, &size) == 0) return path;
#else
  char path[PATH_MAX];
  ssize_t n = ::readlink("/proc/self/exe", path, sizeof(path) - 1);
  if (n > 0) return std::string(path, size_t(n));
#endif
  return "";
}

namespace {

std::string targets_folder() {
  if (const char* env = std::getenv("KEEL_TARGETS_DIR")) return env;
  std::string engine = engine_folder();
  return engine.empty() ? "" : (fs::path(engine) / "recipes" / "targets").string();
}

std::string word(const JsonValue& v, const char* name) { return v.str(name); }

ToolPin read_tool(const JsonValue& v) {
  ToolPin p;
  p.id = v.str("id");
  p.role = v.str("role");
  p.name = v.str("name").empty() ? p.id : v.str("name");
  p.version = v.str("version");
  p.host = v.str("host");
  p.check = v.str("check");
  if (const JsonValue* check = v.find("check"); check != nullptr && check->kind == JsonValue::Obj) {
    for (const auto& [platform, path] : check->fields) p.checks[platform] = path.text;
  }
  p.env = v.str("env");
  p.build = v.str("build");
  p.gap = v.str("gap");
  p.from = v.str("from");
  p.live = v.str("live");
  if (const JsonValue* needs = v.find("needs")) {
    for (const JsonValue& n : needs->items) p.needs.push_back(n.text);
  }
  if (const JsonValue* assets = v.find("assets")) {
    for (const auto& [platform, files] : assets->fields) {
      std::vector<ToolFile>& list = p.assets[platform];
      for (const JsonValue& f : files.items) {
        ToolFile file;
        file.url = f.str("url");
        file.sha256 = f.str("sha256");
        file.unpack = f.str("unpack");
        file.into = f.str("into");
        file.as = f.str("as");
        file.bytes = f.find("bytes") != nullptr && f.find("bytes")->kind == JsonValue::Num ? f.find("bytes")->whole() : -1;
        file.strip = int(f.num("strip", 0));
        if (const JsonValue* pick = f.find("pick")) {
          for (const JsonValue& one : pick->items) file.pick.push_back(one.text);
        }
        list.push_back(file);
      }
    }
  }
  return p;
}

bool read_profile(const JsonValue& v, const std::string& file, TargetProfile& t) {
  t.id = word(v, "id");
  t.label = word(v, "label");
  t.cls = word(v, "class");
  t.lane = word(v, "lane");
  t.builder = word(v, "builder");
  t.tester = word(v, "tester");
  if (const JsonValue* files = v.find("testerFiles")) {
    for (const JsonValue& file : files->items) t.tester_files.push_back(file.text);
  }
  t.word_bits = t.cls == "tiles-8" ? 8 : t.cls == "tiles-16" ? 16 : 32;
  if (const JsonValue* bits = v.find("wordBits")) t.word_bits = int(bits->whole());
  if (const JsonValue* bits = v.find("tableBits")) t.table_bits = int(bits->whole());
  t.pack = word(v, "pack");
  t.borrow = word(v, "borrow");
  t.source = file;
  if (const JsonValue* tool = v.find("toolchain")) {
    t.toolchain = {word(*tool, "name"), word(*tool, "host"), word(*tool, "version"), word(*tool, "env"), word(*tool, "probe")};
  }
  if (const JsonValue* budgets = v.find("budgets")) {
    for (const auto& [name, value] : budgets->fields) t.budgets[name] = value.whole();
  }
  if (const JsonValue* machine = v.find("machine")) {
    for (const auto& [name, value] : machine->fields) t.machine[name] = value.text;
  }
  if (const JsonValue* art = v.find("art")) t.art = *art;
  if (const JsonValue* facts = v.find("facts")) t.facts = *facts;
  t.generate = v.str("generate");
  if (const JsonValue* proven = v.find("proven")) {
    for (const JsonValue& p : proven->items) t.proven.push_back(p.text);
  }
  if (const JsonValue* tools = v.find("tools")) {
    for (const JsonValue& tool : tools->items) t.tools.push_back(read_tool(tool));
  }
  return !t.id.empty() && find_class(t.cls) != nullptr;
}

std::vector<std::string> pack_roots() {
  std::vector<std::string> out;
  if (const char* env = std::getenv("KEEL_TARGET_PACKS")) {
    std::stringstream list(env);
    std::string one;
    while (std::getline(list, one, ':')) {
      if (!one.empty()) out.push_back(one);
    }
  }
  if (std::string priv = private_folder(); !priv.empty()) {
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(fs::path(priv) / "packs", ec)) out.push_back(entry.path().string());
  }
  return out;
}

void read_pack(const std::string& dir, TargetList& list) {
  bool ok = false;
  std::string text = read_file((fs::path(dir) / "pack.json").string(), &ok);
  JsonValue v;
  if (!ok) return;
  if (!parse_json(text, v) || v.str("format") != "keel-target-pack@1") {
    list.problem = dir + "/pack.json isn't keel-target-pack@1";
    return;
  }
  Pack pack;
  pack.id = v.str("id");
  pack.dir = dir;
  pack.builder_cmd = v.str("builder");
  pack.tester_cmd = v.str("tester");
  pack.gpu = v.str("gpu");
  pack.platform = v.str("platform");
  if (const JsonValue* targets = v.find("targets")) {
    for (const JsonValue& file : targets->items) {
      JsonValue p;
      TargetProfile t;
      std::string path = (fs::path(dir) / file.text).string();
      if (!parse_json(read_file(path), p) || !read_profile(p, path, t)) {
        list.problem = path + " isn't a profile with a known class";
        continue;
      }
      t.pack = pack.id;
      pack.targets.push_back(t.id);
      // A pack's profile takes the public one's place, so a console's budgets stay in its pack.
      bool replaced = false;
      for (TargetProfile& known : list.targets) {
        if (known.id == t.id) {
          known = t;
          replaced = true;
        }
      }
      if (!replaced) list.targets.push_back(t);
    }
  }
  list.packs.push_back(pack);
}

TargetList load_targets() {
  TargetList list;
  list.folder = targets_folder();
  std::error_code ec;
  std::vector<std::string> files;
  for (const auto& entry : fs::directory_iterator(list.folder, ec)) {
    if (entry.path().extension() == ".json") files.push_back(entry.path().string());
  }
  std::sort(files.begin(), files.end());
  for (const std::string& file : files) {
    JsonValue v;
    TargetProfile t;
    if (!parse_json(read_file(file), v) || !read_profile(v, file, t)) {
      list.problem = file + " isn't a profile with a known class";
      continue;
    }
    list.targets.push_back(t);
  }
  for (const std::string& dir : pack_roots()) read_pack(dir, list);
  return list;
}

// Is this toolchain here? `host: pc` is the PC's WSL distro, and only --probe goes and looks.
std::string tool_state(const TargetProfile& t, const TargetList& list, bool probe) {
  const Pack* pack = list.pack_of(t);
  const Builder* builder = builder_of(t, pack);
  if (t.toolchain.host == "pack") return pack != nullptr ? "in the pack" : "needs the pack";
  if (t.toolchain.host == "pc" && !t.toolchain.probe.empty() && !probe) return "on the PC, unchecked";
  if (builder != nullptr) {
    std::string why;
    return builder->ready(t, pack, why) ? "here" : "missing";
  }
  if (t.toolchain.host == "pc" && !t.toolchain.probe.empty()) {
    int status = 0;
    run_shell("ssh -o ConnectTimeout=5 windows wsl -d libdragon -- test -x " + shell_quote(t.toolchain.probe) + " 2>/dev/null", status);
    return status == 0 ? "on the PC" : "not found on the PC";
  }
  if (t.builder != "none" && !t.builder.empty()) return "keel build";
  if (t.toolchain.host == "here") return "here, no builder";
  return "not set up";
}

}  // namespace

// ~/.keel/testers, or KEEL_TESTERS_DIR. It's the owner's own folder, and all that leaves it is yes or no, or the name a
// profile gives a missing file: nothing here copies, prints or hashes these files.
fs::path testers_folder() {
  if (const char* dir = std::getenv("KEEL_TESTERS_DIR"); dir != nullptr && *dir != 0) return dir;
  const char* home = std::getenv("HOME");
  return home == nullptr ? fs::path() : fs::path(home) / ".keel" / "testers";
}

std::vector<std::string> missing_tester_files(const TargetProfile& t) {
  std::vector<std::string> out;
  fs::path folder = testers_folder();
  for (const std::string& file : t.tester_files) {
    std::error_code ec;
    if (folder.empty() || !fs::is_regular_file(folder / file, ec) || fs::file_size(folder / file, ec) == 0 || ec) out.push_back(file);
  }
  return out;
}

bool tester_ready(const TargetProfile& t) { return missing_tester_files(t).empty(); }

const TargetProfile* TargetList::find(const std::string& id) const {
  for (const TargetProfile& t : targets) {
    if (t.id == id) return &t;
  }
  return nullptr;
}

const Pack* TargetList::pack_of(const TargetProfile& t) const {
  for (const Pack& p : packs) {
    if (p.id == t.pack) return &p;
  }
  return nullptr;
}

const TargetList& target_list() {
  static const TargetList list = load_targets();
  return list;
}

bool target_locked(const TargetProfile& t, const TargetList& list) { return t.lane == "licensed" && list.pack_of(t) == nullptr; }

std::string run_shell(const std::string& command, int& status) {
  std::string out;
  FILE* pipe = popen(command.c_str(), "r");
  char buffer[4096];
  while (pipe != nullptr && std::fgets(buffer, sizeof(buffer), pipe) != nullptr) out += buffer;
  status = pipe != nullptr ? pclose(pipe) : -1;
  return out;
}

int target_gate(const TargetProfile& t, const TargetList& list, const Args& a) {
  if (target_locked(t, list)) return tool_error(Code::TGT306, t.source, t.label + " is locked: it builds only with its private pack", a.json);
  const Pack* pack = list.pack_of(t);
  const Builder* builder = builder_of(t, pack);
  if (builder == nullptr) return tool_error(Code::TGT304, t.source, t.label + " has no builder yet", a.json);
  std::string why;
  if (builder->ready(t, pack, why)) return -1;
  // On first use, the target's pinned toolchain installs, with progress on stderr so --json output stays one object.
  ToolsOut out;
  out.json = a.json;
  out.to = stderr;
  int got = ensure_tools(t, list, "toolchain", out);
  if (got == kToolsOk && builder->ready(t, pack, why)) return -1;
  if (got == kToolsFailed) why += ". Installing its toolchain failed: see above";
  return tool_error(Code::MOL0601, t.source, why, a.json);
}

int run_targets(const Args& a) {
  const TargetList& list = target_list();
  if (list.folder.empty()) return tool_error(Code::MOL0603, "recipes/targets", std::string("no target profiles found: ") + kEngineHelp + ", or set KEEL_TARGETS_DIR", a.json);
  if (!list.problem.empty()) return tool_error(Code::MOL0603, list.problem, "a target file wouldn't read", a.json);
  // `--where F`: the targets a filter reaches, so the editor can show a scope before it's written.
  if (!a.opt("where").empty()) {
    const std::string filter = is_group(a.opt("where")) ? a.opt("where") : "";
    std::string why = filter.empty() ? filter_problem(a.opt("where")) : "";
    if (!why.empty()) return tool_error(Code::MOL0520, "<command line>", "`" + a.opt("where") + "`: " + why, a.json);
    JsonValue found;
    found.set("where") = json_text(a.opt("where"));
    if (!filter.empty()) found.set("filter") = json_text(group_filter(filter));
    JsonValue& ids = found.set("targets");
    ids.kind = JsonValue::Arr;
    for (const TargetProfile& t : list.targets) {
      if (filter.empty() ? filter_matches(a.opt("where"), t) : scope_reaches(filter, "", t)) ids.items.push_back(json_text(t.id));
    }
    if (a.json) {
      std::puts(write_json(found).c_str());
    } else {
      for (const JsonValue& id : ids.items) std::puts(id.text.c_str());
    }
    return 0;
  }
  bool probe = a.opt("probe") == "yes" || a.check;
  // "deterministic" per target, for the project here: an entry's own molten.json, or the one above this folder.
  const ProjectFile layout = find_project_file(a.plain.size() == 1 ? a.plain[0] : ".");
  JsonValue out;
  // What each class holds every machine of it to, in words, and where the machine profiles are.
  out.set("profiles") = json_text(list.folder);
  JsonValue& classes = out.set("classes");
  classes.kind = JsonValue::Arr;
  for (const TargetClass& c : target_classes()) {
    JsonValue v;
    v.set("id") = json_text(c.id);
    v.set("label") = json_text(c.label);
    if (!c.cut.empty()) v.set("section") = json_text(class_section(c.id));
    v.set("numbers") = json_text(c.numbers);
    v.set("art") = json_text(c.art);
    v.set("generate") = json_text(c.generate);
    classes.items.push_back(v);
  }
  // With an entry: each section as written, with its lines, layer, reach and fix fields, for an editor to change.
  if (a.plain.size() == 1) {
    set_active_build("", "");
    Project project;
    Diagnostics diags;
    if (load_project({a.plain[0]}, project, diags)) sections_written(project, a.plain[0], out.set("sectionsWritten"));
  }
  JsonValue& targets = out.set("targets");
  targets.kind = JsonValue::Arr;
  for (const TargetProfile& t : list.targets) {
    const Pack* pack = list.pack_of(t);
    JsonValue v;
    bool locked = target_locked(t, list);
    v.set("id") = json_text(t.id);
    v.set("label") = json_text(t.label);
    v.set("class") = json_text(t.cls);
    // The section a game writes for this class, and with an entry, the sections its build takes, class first.
    const std::string section = class_section(t.cls);
    if (!section.empty()) v.set("section") = json_text(section);
    if (a.opt("facts") == "yes") v.set("facts") = t.facts;
    v.set("generateDefault") = json_text(t.generate);
    const Determinism det = determinism_for(layout.error.empty() ? layout : ProjectFile{}, &t);
    v.set("deterministic").kind = JsonValue::Bool;
    v.set("deterministic").yes = det.value;
    v.set("deterministicFrom") = json_text(det.from);
    v.set("deterministicWhy") = json_text(det.why);
    // The level a piece with no word takes on this machine, and what said so.
    const WeightDefault wd = weight_default_for(layout.error.empty() ? layout : ProjectFile{}, &t);
    JsonValue& level = v.set("weight");
    level.set("word") = json_text(weight_word(wd.value));
    level.set("weight") = json_number(wd.value);
    v.set("weightFrom") = json_text(wd.from);
    v.set("weightWhy") = json_text(wd.why);
    if (a.plain.size() == 1) {
      // Every target, not only a shared cut's: a group reaches a modern target too, in `check` and here.
      set_active_build(t.cls, t.id);
      Project project;
      Diagnostics diags;
      load_project({a.plain[0]}, project, diags);
      report_sections(project, v);
      set_active_build("", "");
    }
    v.set("lane") = json_text(t.lane);
    v.set("builder") = json_text(builder_of(t, pack) != nullptr ? builder_of(t, pack)->name : "none");
    v.set("toolchain") = json_text(t.toolchain.name);
    v.set("present") = json_text(tool_state(t, list, probe));
    v.set("tester") = json_text(t.tester);
    if (!t.tester_files.empty()) {
      v.set("testerReady").kind = JsonValue::Bool;
      v.set("testerReady").yes = tester_ready(t);
      // What the owner supplies, by name and where it goes. Never what's in it.
      std::vector<std::string> missing = missing_tester_files(t);
      JsonValue& files = v.set("testerFiles");
      files.kind = JsonValue::Arr;
      for (const std::string& file : t.tester_files) {
        JsonValue f;
        f.set("file") = json_text(file);
        f.set("have").kind = JsonValue::Bool;
        f.set("have").yes = std::find(missing.begin(), missing.end(), file) == missing.end();
        files.items.push_back(f);
      }
      v.set("testerFolder") = json_text(testers_folder().string());
    }
    if (pack != nullptr) {
      v.set("pack") = json_text(pack->dir);
      v.set("testerCmd") = json_text(pack->tester_cmd.empty() ? "" : (fs::path(pack->dir) / pack->tester_cmd).string());
    }
    v.set("locked").kind = JsonValue::Bool;
    v.set("locked").yes = locked;
    tools_json(t, list, v);
    JsonValue& proven = v.set("proven");
    proven.kind = JsonValue::Arr;
    for (const std::string& p : t.proven) proven.items.push_back(json_text(p));
    targets.items.push_back(v);
  }
  if (a.json) {
    std::puts(write_json(out).c_str());
    return 0;
  }
  std::printf("%-14s %-14s %-9s %-15s %-22s %s\n", "target", "class", "lane", "deterministic", "toolchain", "proven");
  for (const JsonValue& v : targets.items) {
    std::string proven;
    for (const JsonValue& p : v.find("proven")->items) proven += (proven.empty() ? "" : "; ") + p.text;
    if (proven.empty()) proven = "nothing yet";
    if (const JsonValue* ready = v.find("testerReady")) proven += ready->yes ? ", tester ready" : !tester_ready(*list.find(v.str("id"))) ? ", tester needs its file" : ", tester installs on first use";
    if (const JsonValue* got = v.find("installed"); got != nullptr && got->kind == JsonValue::Bool && !got->yes) {
      long long bytes = v.num("downloadBytes");
      proven += ", tools install on first use" + std::string(bytes > 0 ? " (" + std::to_string((bytes + 500000) / 1000000) + " MB)" : "");
    }
    std::string lane = v.find("locked")->yes ? "locked" : v.str("lane");
    const std::string from = v.str("deterministicFrom");
    std::string det = std::string(v.find("deterministic")->yes ? "true" : "false") + (from == "forced by target" ? ", forced" : from == "target override" ? ", override" : "");
    std::printf("%-14s %-14s %-9s %-15s %-22s %s\n", v.str("id").c_str(), v.str("class").c_str(), lane.c_str(), det.c_str(), v.str("present").c_str(), proven.c_str());
  }
  return 0;
}

}  // namespace molten
