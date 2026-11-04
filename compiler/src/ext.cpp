// M19: keel-editor-ext@1, the game side of the editor's extensions. ext.hpp says what's here. The checker itself is
// native/platform/desktop/src/ext_check.hpp, shared with the play app's host, which checks a manifest it loads live with
// the same code: this file reads the game into its Facts, reports what it finds, and writes what a play build carries.
#include "ext.hpp"

#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <set>
#include <sstream>

#include "../../native/platform/desktop/src/ext_check.hpp"
#include "cameras.hpp"
#include "check.hpp"
#include "diag.hpp"
#include "format.hpp"
#include "json.hpp"
#include "json_read.hpp"
#include "level.hpp"
#include "project.hpp"
#include "tools.hpp"

namespace fs = std::filesystem;

namespace molten {

std::string diagnostic_json(const Diagnostic& d, const std::string& file, const char* severity);  // main.cpp

namespace {

using keel_ext::Facts;
using keel_ext::GField;
using keel_ext::GOwner;
using keel_ext::GTunable;
using keel_ext::J;
using keel_ext::Plan;
using keel_ext::Problem;
using keel_ext::number_type;
using keel_ext::type_range_json;

// ------------------------------------------------------------------ the link lines of keel-editor-ext@1
// Every line a desktop play app takes on the editor link, and what it says back. README.md's "keel-editor-ext@1" section
// and test/ext/keel-editor-ext@1.lines hold the same text, and the suite fails when any of the three differs: a line's
// shape changes only with a new version. `from` is the sprint that added it.
struct LinkLine {
  const char* line;
  const char* reply;
  const char* from;
};
const LinkLine kLines[] = {
    {"k DOWN NAME", "-", "play"},
    {"c X Y", "-", "play"},
    {"s WIDTH HEIGHT", "-", "play"},
    {"p 1 | p 0", "-", "play"},
    {"n", "-", "play"},
    {"g TICK", "- | Couldn't go to tick TICK: WHY | Refused g TICK: WHY", "play"},
    {"d", "tick TICK {\"type\", \"frames\", \"tick\", \"digest\", \"failures\", \"checkpoints\"}", "play"},
    {"w FILE", "Saved the tape, N ticks, to FILE | Couldn't save the tape to FILE: WHY", "play"},
    {"l FILE", "Opened the tape FILE, N ticks | Couldn't open the tape FILE: WHY", "play"},
    {"v NAME VALUE | v NAME", "Tuned KEY to VALUE: ... | Refused v NAME VALUE: WHY", "play"},
    {"level FILE", "Took the level: ... | Refused the level: WHY", "M15"},
    {"S FILE", "Saved the state at tick TICK to FILE | Couldn't save the state to FILE: WHY", "play"},
    {"L FILE", "Loaded the state FILE at tick TICK, paused: ... | Refused the state FILE: WHY", "play"},
    {"record on | record off", "Recording on: ... | Recording off: ...", "play"},
    {"seed N | seed random | seed reroll", "Seeded N: the world starts again from tick 0 | Refused seed X: WHY", "EU"},
    {"C NAME | C", "class {\"class\", \"as\", \"machine\", \"label\", \"group\", \"width\", \"height\", \"depth\", \"colours\", \"draws\", \"lines\", \"drawn\", \"dropped\", \"shared\", \"differs\"} | Refused the class NAME: WHY", "EW"},
    {"? X Y", "at X Y {\"frame\", \"tick\", \"width\", \"height\", \"id\", \"what\", \"table\", \"module\", \"file\", \"line\", \"path\", \"row\", \"object\"} | at X Y {\"frame\", \"tick\", \"width\", \"height\", \"table\": null, \"why\"}", "EW"},
    {"P NAME", "Went to the place NAME at tick TICK, paused | Couldn't go to the place NAME: WHY", "EW"},
    {"edit on", "edit {\"on\": true, \"tick\", \"camera\", \"cam\"}", "EU"},
    {"edit off", "edit {\"on\": false, \"tick\"}", "EU"},
    {"cam | cam orbit YAW PITCH | cam pan RIGHT UP | cam fly FORWARD RIGHT UP | cam zoom F | cam look EX EY EZ TX TY TZ", "cam {\"eye\", \"target\", \"forward\", \"up\", \"yaw\", \"pitch\", \"distance\", \"fov\"}", "EU"},
    {"cam frame ID", "cam {\"frame\", \"framed\", \"from\", \"box\", \"eye\", \"target\", \"forward\", \"up\", \"yaw\", \"pitch\", \"distance\", \"fov\"}", "EU"},
    {"objects", "objects {\"frame\", \"tick\", \"count\", \"objects\"}", "EU"},
    {"sel ID", "sel {\"frame\", \"outlined\", \"behind\", \"object\"}", "EU"},
    {"sel", "sel null", "EU"},
    {"cams", "cams {\"frame\", \"using\", \"editing\", \"tick\", \"live\", \"blend\", \"seen\", \"count\", \"cameras\"}", "M16"},
    {"cam use NAME", "cam {\"frame\", \"using\", \"editing\", \"camera\"}", "M16"},
    {"cam set NAME PARAM VALUE | cam set NAME PARAM", "Tuned camera NAME PARAM to VALUE: live, from this frame", "M16"},
    {"cam blend A B FRAMES [EASE]", "cam {\"frame\", \"using\": \"blend\", \"blend\", \"camera\"}", "M16"},
    {"ui | ui on | ui off", "ui {\"on\"} | Refused ui X: WHY", "M17"},
    {"sel ui:ID", "sel {\"frame\", \"outlined\", \"behind\", \"object\"}", "M17"},
    {"kit | kit seed N | kit family F | kit reroll | kit game", "kit {\"family\", \"seed\", \"version\", \"key\", \"digest\", \"said\", \"made\", \"hits\"} | Refused kit X: WHY", "M18"},
    {"feed", "feed {\"frame\", \"feeds\"}", "M19"},
    {"feed on NAME", "feed {\"frame\", \"name\", \"on\": true, \"every\", \"source\"}", "M19"},
    {"feed off NAME", "feed {\"frame\", \"name\", \"on\": false}", "M19"},
    {"(each sample of a feed that's on)", "feed {\"name\", \"frame\", \"tick\", \"value\"} | feed {\"name\", \"frame\", \"tick\", \"rows\"}", "M19"},
    {"view", "view {\"frame\", \"views\"}", "M19"},
    {"view on NAME | view off NAME", "view {\"frame\", \"name\", \"on\", \"through\", \"drawn\"}", "M19"},
    {"engine {\"command\", \"run\", \"args\"}", "engine {\"frame\", \"run\", \"command\", \"ok\": true, \"result\"} | engine {\"frame\", \"run\", \"command\", \"ok\": false, \"error\", \"code\", \"field\"}", "M19"},
    {"ext", "ext {\"frame\", \"extensions\"}", "M19"},
    {"ext load PATH", "ext {\"frame\", \"loaded\": true, \"name\", \"feeds\", \"views\", \"commands\", \"inspectors\"} | Refused ext load PATH: CODE at FIELD, line N: WHY", "M19"},
    {"ext unload NAME", "ext {\"frame\", \"unloaded\": true, \"name\", \"feeds\", \"views\", \"commands\", \"inspectors\"} | Refused ext unload NAME: WHY", "M19"},
    {"(anything else)", "Refused LINE: WHY", "play"},
};


// ------------------------------------------------------------------ the game, as an extension sees it
void facts_from_project(const Project& project, const std::string& entry, Facts& g) {
  g.entry = entry;
  for (const auto& m : project.modules) {
    for (const DeclP& d : m->decls) {
      if (d->hidden || (d->kind != DK::Kind && d->kind != DK::State)) continue;
      GOwner o{d->name, m->name, d->kind == DK::Kind ? "kind" : "state", "", {}, d->base};
      // A derived kind (`from`, M21) is written out by the checker before this reads it: its members are its base's with
      // its own changes made, in the order every lowering lays its columns out, so its fields are ordinary fields.
      for (const DeclP& x : d->members) {
        if (x->hidden) continue;
        const char* what = x->kind == DK::Var ? "var" : x->kind == DK::Let ? "let" : x->kind == DK::In ? "in" : x->kind == DK::Key ? "key" : nullptr;
        if (what == nullptr) continue;
        if (x->kind == DK::Key) o.key = x->name;
        o.fields.push_back({x->name, what, x->type ? format_type(*x->type) : ""});
      }
      g.owners.push_back(std::move(o));
    }
  }
  for (const CamPlan& c : camera_plan(project, nullptr).cams) g.cameras.push_back(c.name), g.camera_json.push_back(camera_json(c));
  if (!project.level_text.empty()) {
    g.level = true;
    Level level;
    std::vector<LevelProblem> lp;
    if (read_level(project.level_text, level, lp)) {
      for (const LevelThing& t : level.things) g.things.push_back(t.kind + "#" + t.key.text);
      const auto gen = [&](const LevelGen& x, const std::string& id) {
        g.gens.push_back("gen:" + id);
        g.gen_json.push_back("{\"id\":" + json_string("gen:" + id) + ",\"gen\":" + json_string(x.gen) + ",\"version\":" + json_string(x.version) + ",\"line\":" + std::to_string(x.line) + "}");
      };
      if (level.has_terrain) gen(level.terrain, "terrain");
      for (const LevelGen& x : level.gens) {
        if (x.gen.find(':') != std::string::npos) gen(x, x.id);
      }
    }
  }
}

// The tunables a play build opens to `v`, with the ranges the checker proved them for: its tunables.json.
void tunables_from_json(Facts& g, const std::string& text) {
  JsonValue j;
  if (!parse_json(text, j)) {
    g.tune_why = "the game's play build doesn't come together, so its tunables aren't known: `molten build --target cpp --play` says why";
    return;
  }
  const JsonValue* list = j.find("tunables");
  for (const JsonValue& t : list != nullptr ? list->items : std::vector<JsonValue>{}) {
    GTunable x;
    x.key = t.str("key"), x.name = t.str("name"), x.type = t.str("type");
    if (const JsonValue* v = t.find("value")) x.value = write_json(*v);
    if (const JsonValue* r = t.find("range"); r != nullptr && r->kind == JsonValue::Obj) {
      x.range = write_json(*r), x.ranged = true;
      if (const JsonValue* lo = r->find("low")) x.low = lo->number();
      if (const JsonValue* hi = r->find("high")) x.high = hi->number();
    }
    if (const JsonValue* w = t.find("why"); w != nullptr && w->kind == JsonValue::Str) x.why = w->text;
    x.line_json = write_json(t);
    g.tunables.push_back(std::move(x));
  }
}

// Runs `fn` with stdout closed: a play build's plan reports its own errors, and a tool's answer is one JSON.
template <class F> auto quietly(F fn) {
  std::fflush(stdout);
  const int kept = dup(1), none = open("/dev/null", O_WRONLY);
  if (none >= 0) dup2(none, 1);
  auto out = fn();
  std::fflush(stdout);
  if (kept >= 0) dup2(kept, 1), close(kept);
  if (none >= 0) close(none);
  return out;
}

// The game at `entry`, for the tools: its tunables come from its play plan, read only when a check asks.
bool load_facts(const std::string& entry, Facts& g, Items& problems) {
  Project project;
  Diagnostics diags;
  if (load_project({entry}, project, diags)) check_project(project, diags);
  problems = all_errors(project, diags);
  if (!problems.empty()) return false;
  facts_from_project(project, entry, g);
  g.tunables_from = [](Facts& f) {
    Slice slice;
    std::map<std::string, std::string> files;
    const int code = quietly([&] { return slice_files(f.entry, true, slice, false, true, files); });
    if (code != -1) {
      f.tune_why = "the game's play build doesn't come together, so its tunables aren't known: `molten build --target cpp --play` says why";
      return;
    }
    tunables_from_json(f, slice.tunables);
  };
  return true;
}

// ------------------------------------------------------------------ reading and reporting manifests
Code code_of(const std::string& c) {
  if (c == "MOL1102") return Code::MOL1102;
  if (c == "MOL1103") return Code::MOL1103;
  if (c == "MOL1104") return Code::MOL1104;
  if (c == "MOL1105") return Code::MOL1105;
  if (c == "MOL1106") return Code::MOL1106;
  return Code::MOL1101;
}

struct Manifest : keel_ext::Manifest {
  std::string path, folder;
};

bool read_manifest(const std::string& at, Manifest& m, std::vector<Problem>& problems) {
  fs::path p(at);
  std::error_code ec;
  if (fs::is_directory(p, ec)) p /= "keel-extension.json";
  m.path = p.lexically_normal().string(), m.folder = p.parent_path().string();
  bool ok = false;
  const std::string text = read_file(m.path, &ok);
  if (!ok) return problems.push_back({"MOL1101", 1, "", "can't read " + m.path + ": an extension is a folder with a keel-extension.json"}), false;
  return keel_ext::read_manifest(text, m, problems);
}

// The game a manifest is checked against: --entry, else its engine.game beside it.
std::string game_of(const Manifest& m, const std::string& entry, std::vector<Problem>& problems) {
  if (!entry.empty()) return entry;
  const J* game = m.engine()->find("game");
  if (game == nullptr) return problems.push_back({"MOL1101", m.engine()->line, "engine.game", "engine.game: no game to check it against: add \"game\", the entry beside the manifest, or pass --entry"}), "";
  if (game->kind != J::Str) return problems.push_back({"MOL1101", game->line, "engine.game", "engine.game: the game's entry, a path from the manifest's folder"}), "";
  return (fs::path(m.folder) / game->text).lexically_normal().string();
}

std::string problem_json(const Problem& p, const std::string& file) {
  Diagnostic d{code_of(p.code), Span{0, p.line, 1, p.line, 1}, p.message};
  std::string j = diagnostic_json(d, file, "error");
  if (!p.field.empty()) j.insert(j.size() - 1, ",\"field\":" + json_string(p.field));
  return j;
}
int report_problems(const std::vector<Problem>& problems, const std::string& file, bool json) {
  if (json) {
    std::string out = "{\"ok\":false,\"diagnostics\":[";
    for (size_t i = 0; i < problems.size(); i += 1) out += (i ? ",\n" : "\n") + problem_json(problems[i], file);
    std::printf("%s]}\n", out.c_str());
  } else {
    for (const Problem& p : problems) {
      const CatalogEntry& c = catalog_entry(code_of(p.code));
      std::printf("%s:%d:1: %s: %s\n  why: %s\n  fix: %s\n", file.c_str(), p.line, c.name, p.message.c_str(), c.why, c.fix);
    }
  }
  return 1;
}

// ------------------------------------------------------------------ the C++ every play build carries
// A C string literal of any text: a manifest's title is the author's, so it never closes a raw string early.
std::string c_string(const std::string& s) {
  std::string o = "\"";
  for (unsigned char c : s) {
    if (c == '"' || c == '\\') o += '\\', o += char(c);
    else if (c == '\n') o += "\\n";
    else if (c < 0x20 || c == 0x7f) {
      char b[8];
      std::snprintf(b, sizeof b, "\\%03o", c);
      o += b;
    } else o += char(c);
  }
  return o + "\"";
}

std::string header_of(Facts& g, const std::string& plan_json) {
  const std::string facts = keel_ext::facts_json(g);
  std::string out =
      "// molten_ext_link.hpp: keel-editor-ext@1 in a play build. Written by molten build --play. Do not edit.\n"
      "// It reads the game's tables through the walker and nothing else: no code of an extension runs here. kFacts is the game\n"
      "// as the extension checker sees it, so the host (native/platform/desktop/src/editor_ext.hpp) can check a manifest it\n"
      "// loads live (`ext load PATH`) as molten would; kPlan holds the extensions built in with --ext, if any. Every column of\n"
      "// every kind and state can be read, and only the ones a feed or view that's on wants are (keel_ext_want).\n"
      "#pragma once\n#include <array>\n#include <cstring>\n#include <string>\n#include <type_traits>\n#include <vector>\n\nnamespace mol_ext {\n\n";
  out += "inline constexpr const char* kFacts = " + c_string(facts) + ";\n";
  out += "inline constexpr const char* kPlan = " + c_string(plan_json) + ";\n\n";
  out += "struct Table {\n  const char *name, *module;\n};\ninline constexpr int kTables = " + std::to_string(g.owners.size()) + ";\ninline constexpr Table kTable[kTables > 0 ? kTables : 1] = {";
  std::string wants;
  int n = 0;
  for (size_t i = 0; i < g.owners.size(); i += 1) {
    out += std::string(i ? ", " : "") + "{" + json_string(g.owners[i].name) + ", " + json_string(g.owners[i].module) + "}";
    for (const GField& f : g.owners[i].fields) {
      if (f.what == "let") continue;
      wants += std::string(n ? ", " : "") + "{" + std::to_string(i) + ", " + json_string(f.name) + "}";
      n += 1;
    }
  }
  if (g.owners.empty()) out += "{\"\", \"\"}";
  out += "};\nstruct Want {\n  int table;\n  const char* column;\n};\ninline constexpr int kWants = " + std::to_string(n) + ";\ninline constexpr Want kWant[kWants > 0 ? kWants : 1] = {" + (n == 0 ? std::string("{0, \"\"}") : wants) + "};\n";
  out += R"CPP(
// One walk of the tables: each wanted column's cells, as the snapshot writes them, and as numbers where they are.
struct Reader {
  int at = -1;
  size_t rows[kTables > 0 ? kTables : 1] = {};
  std::vector<std::string> cells[kWants > 0 ? kWants : 1];
  std::vector<std::array<double, 3>> nums[kWants > 0 ? kWants : 1];
  std::vector<int> parts[kWants > 0 ? kWants : 1];
  void table(const char* name, const char* module, size_t count) {
    at = -1;
    for (int i = 0; i < kTables; i += 1) {
      if (std::strcmp(kTable[i].name, name) == 0 && std::strcmp(kTable[i].module, module) == 0) at = i, rows[i] = count;
    }
  }
  template <class T> static int number(const T& x, std::array<double, 3>& out) {
    if constexpr (std::is_same_v<T, bool>) {
      out[0] = x ? 1 : 0;
      return 1;
    } else if constexpr (std::is_enum_v<T>) {
      out[0] = double(static_cast<std::underlying_type_t<T>>(x));
      return 1;
    } else if constexpr (std::is_arithmetic_v<T>) {
      out[0] = double(x);
      return 1;
    } else if constexpr (requires { x.x; x.y; x.z; }) {
      out[0] = double(x.x), out[1] = double(x.y), out[2] = double(x.z);
      return 3;
    } else {
      return 0;
    }
  }
  template <class C> void column(const char* name, const C& c);
};
inline Reader& read() {
  static Reader r;
  return r;
}
inline std::vector<char>& wanted() {
  static std::vector<char> on(size_t(kWants > 0 ? kWants : 1), 0);
  return on;
}
template <class C> void Reader::column(const char* name, const C& c) {
  if (at < 0) return;
  std::string shown = name;
  if (!shown.empty() && shown.back() == '_') shown.pop_back();
  for (int i = 0; i < kWants; i += 1) {
    if (kWant[i].table != at || wanted()[size_t(i)] == 0 || shown != kWant[i].column) continue;
    const size_t n = std::min(rows[at], size_t(c.size()));
    cells[i].assign(n, std::string()), nums[i].assign(n, {0, 0, 0}), parts[i].assign(n, 0);
    for (size_t r = 0; r < n; r += 1) {
      typename C::value_type x = c[r];
      mol::to_json(cells[i][r], x);
      parts[i][r] = number(x, nums[i][r]);
    }
  }
}

}  // namespace mol_ext

// The host's calls (editor_ext.hpp). keel_ext_read walks the tables once; the rest read what it found.
extern "C" const char* keel_ext_facts() { return mol_ext::kFacts; }
extern "C" const char* keel_ext_plan() { return mol_ext::kPlan; }
extern "C" void keel_ext_want(int want, int on) {
  if (want >= 0 && want < mol_ext::kWants) mol_ext::wanted()[size_t(want)] = char(on != 0);
}
extern "C" void keel_ext_read() {
  mol_ext::read() = mol_ext::Reader{};
  if (molten_game::the_game != nullptr) molten_game::tables(molten_game::the_game->w, mol_ext::read());
}
extern "C" long long keel_ext_tick() { return molten_game::the_game != nullptr ? (long long)molten_game::the_game->w.tick : 0; }
extern "C" long long keel_ext_rows(int table) { return table >= 0 && table < mol_ext::kTables ? (long long)mol_ext::read().rows[table] : 0; }
extern "C" const char* keel_ext_cell(int want, long long row) {
  if (want < 0 || want >= mol_ext::kWants || row < 0 || size_t(row) >= mol_ext::read().cells[want].size()) return "";
  return mol_ext::read().cells[want][size_t(row)].c_str();
}
extern "C" int keel_ext_num(int want, long long row, double* out) {
  if (want < 0 || want >= mol_ext::kWants || row < 0 || size_t(row) >= mol_ext::read().nums[want].size()) return 0;
  for (int k = 0; k < 3; k += 1) out[k] = mol_ext::read().nums[want][size_t(row)][size_t(k)];
  return mol_ext::read().parts[want][size_t(row)];
}
)CPP";
  return out;
}

// ------------------------------------------------------------------ the tools

// Everything a game shows an extension: what `molten ext list` says.
std::string list_json(Facts& g) {
  g.need();
  std::string kinds, states;
  for (const GOwner& o : g.owners) {
    std::string fields;
    for (const GField& f : o.fields) {
      fields += std::string(fields.empty() ? "" : ",") + "{\"name\":" + json_string(f.name) + ",\"what\":" + json_string(f.what) + ",\"type\":" + json_string(f.type) + ",\"feed\":" + (f.what != "let" ? "true" : "false") +
                ",\"position\":" + (f.what != "let" && number_type(f.type) ? "true" : "false") + ",\"range\":" + type_range_json(f.type) + "}";
    }
    const std::string one = "{\"name\":" + json_string(o.name) + ",\"module\":" + json_string(o.module) + ",\"key\":" + (o.key.empty() ? "null" : json_string(o.key)) + ",\"from\":" + (o.from.empty() ? "null" : json_string(o.from)) +
                            ",\"id\":" + json_string(o.what == "state" ? o.name : o.key.empty() ? o.name + "@ROW" : o.name + "#KEY") + ",\"fields\":[" + fields + "]}";
    (o.what == "kind" ? kinds : states) += std::string((o.what == "kind" ? kinds : states).empty() ? "\n" : ",\n") + one;
  }
  std::string tunables, cameras, gens, lines;
  for (const GTunable& t : g.tunables) tunables += (tunables.empty() ? "\n" : ",\n") + t.line_json;
  for (const std::string& c : g.camera_json) cameras += (cameras.empty() ? "\n" : ",\n") + c;
  for (const std::string& x : g.gen_json) gens += (gens.empty() ? "\n" : ",\n") + x;
  for (const LinkLine& l : kLines) lines += std::string(lines.empty() ? "\n" : ",\n") + "{\"line\":" + json_string(l.line) + ",\"reply\":" + json_string(l.reply) + ",\"from\":" + json_string(l.from) + "}";
  return "{\"api\":\"keel-editor-ext@1\",\"entry\":" + json_string(g.entry) + ",\"kinds\":[" + kinds + "],\"states\":[" + states + "],\"tunables\":[" + tunables + "]" +
         (g.tune_why.empty() ? "" : ",\"tunablesWhy\":" + json_string(g.tune_why)) + ",\"cameras\":[" + cameras + "],\"generators\":[" + gens + "]" +
         ",\"sources\":[\"value\",\"column\",\"count\"],\"shapes\":[\"box\",\"line\",\"label\",\"grid\"],\"ops\":[\"tune\",\"seed\",\"select\",\"frame\",\"feed\",\"view\",\"pause\",\"play\",\"step\",\"edit\"],\"argTypes\":[\"number\",\"integer\",\"boolean\",\"id\",\"string\"]" +
         ",\"linkWords\":[\"?\",\"sel\",\"objects\",\"cam\",\"cams\",\"edit\",\"C\",\"P\",\"record\",\"seed\",\"S\",\"L\",\"level\",\"v\",\"g\",\"ui\",\"kit\",\"feed\",\"view\",\"engine\",\"ext\",\"k\",\"c\",\"s\",\"p\",\"n\",\"d\",\"w\",\"l\"]" +
         ",\"lines\":[" + lines + "]}\n";
}

// What the editor draws for a kind: each extension's inspector of it, field by field.
std::string inspect_json(Facts& g, const GOwner& o, const std::vector<Manifest>& ms) {
  std::string out;
  for (const Manifest& m : ms) {
    const keel_ext::J* list = m.engine()->find("inspectors");
    std::map<std::string, std::set<std::string>> feed_fields;
    if (const keel_ext::J* feeds = m.engine()->find("feeds")) {
      for (const keel_ext::J& f : feeds->items) {
        const keel_ext::J* c = f.find("column");
        const keel_ext::J* n = f.find("name");
        if (c == nullptr || n == nullptr || c->find("kind") == nullptr || c->find("kind")->text != o.name) continue;
        for (const keel_ext::J& x : c->find("fields")->items) feed_fields[n->text].insert(x.text);
      }
    }
    for (const keel_ext::J& ins : list != nullptr ? list->items : std::vector<keel_ext::J>{}) {
      if (ins.find("kind")->text != o.name) continue;
      const keel_ext::J* feed = ins.find("feed");
      std::string fields;
      for (const keel_ext::J& f : ins.find("fields")->items) {
        const keel_ext::J* label = f.find("label");
        std::string one;
        if (const keel_ext::J* t = f.find("tunable")) {
          const GTunable* tu = nullptr;
          for (const GTunable& x : g.tunables) {
            if (x.key == t->text || (tu == nullptr && x.name == t->text)) tu = &x;
          }
          if (tu == nullptr) continue;
          one = "{\"tunable\":" + json_string(tu->key) + ",\"label\":" + json_string(label != nullptr ? label->text : tu->name) + ",\"type\":" + json_string(tu->type) + ",\"value\":" + tu->value + ",\"range\":" + tu->range +
                ",\"live\":{\"from\":\"v\",\"why\":\"a tunable is the source's value until v sets it: the editor keeps what it sent\"},\"edit\":{\"via\":\"v\",\"key\":" + json_string(tu->key) + ",\"line\":" + json_string("v " + tu->key + " VALUE") + "}}";
        } else {
          const GField* gf = o.field(f.find("field")->text);
          if (gf == nullptr) continue;
          std::string range = type_range_json(gf->type);
          if (const keel_ext::J* r = f.find("range")) range = "{\"low\":" + r->items[0].text + ",\"high\":" + r->items[1].text + ",\"from\":\"extension\"}";
          const bool fed = feed != nullptr && feed_fields[feed->text].count(gf->name) != 0;
          const std::string live = fed ? "{\"from\":\"feed\",\"feed\":" + json_string(feed->text) + ",\"column\":" + json_string(gf->name) + "}"
                                        : "{\"from\":\"objects\",\"path\":" + json_string("values." + gf->name + ".value") + "}";
          std::string edit;
          if (gf->what == "in" && g.level && o.what == "kind" && !o.key.empty()) {
            edit = "{\"via\":\"molten edit\",\"op\":{\"op\":\"set-field\",\"kind\":" + json_string(o.name) + ",\"key\":\"${key}\",\"field\":" + json_string(gf->name) +
                   ",\"value\":\"${value}\"},\"why\":\"a placed thing's in field is the level's: a row made as it plays has none to edit\"}";
          } else {
            const std::string why = gf->what == "key" ? "a key names the row: delete it and place another"
                                    : gf->what == "in" ? "an in field is set by the spawn that makes the row, and this game has no level to set it in"
                                                       : "a var changes as the game plays: it shows live, and no op sets it";
            edit = "null,\"why\":" + json_string(why);
          }
          one = "{\"field\":" + json_string(gf->name) + ",\"label\":" + json_string(label != nullptr ? label->text : gf->name) + ",\"type\":" + json_string(gf->type) + ",\"what\":" + json_string(gf->what) + ",\"range\":" + range +
                ",\"live\":" + live + ",\"edit\":" + edit + "}";
        }
        fields += (fields.empty() ? "" : ",") + one;
      }
      const keel_ext::J* title = ins.find("title");
      out += std::string(out.empty() ? "\n" : ",\n") + "{\"extension\":" + json_string(m.id) + ",\"title\":" + json_string(title != nullptr ? title->text : o.name) + ",\"feed\":" + (feed != nullptr ? json_string(feed->text) : "null") +
             ",\"fields\":[" + fields + "]}";
    }
  }
  const std::string id = o.what == "state" ? o.name : o.key.empty() ? o.name + "@ROW" : o.name + "#KEY";
  return "{\"api\":\"keel-editor-ext@1\",\"entry\":" + json_string(g.entry) + ",\"kind\":" + json_string(o.name) + ",\"what\":" + json_string(o.what) + ",\"from\":" + (o.from.empty() ? "null" : json_string(o.from)) + ",\"id\":" + json_string(id) + ",\"inspectors\":[" + out + "]}\n";
}

}  // namespace

ExtBuild ext_build(const Project& project, const std::string& entry, const std::string& tunables, const std::vector<std::string>& exts, bool json) {
  ExtBuild out;
  Facts g;
  facts_from_project(project, entry, g);
  tunables_from_json(g, tunables);
  Plan plan{g, {}, {}, {}, {}};
  std::vector<std::string> resolved;
  for (const std::string& at : exts) {
    Manifest m;
    std::vector<Problem> problems;
    std::string one;
    if (read_manifest(at, m, problems)) one = keel_ext::check_engine(m, g, plan, problems);
    if (!problems.empty() || one.empty()) {
      report_problems(problems, m.path.empty() ? at : m.path, json);
      out.failed = true;
      return out;
    }
    resolved.push_back(one);
  }
  out.plan = plan.json(fs::path(entry).filename().string(), resolved);
  out.header = header_of(g, out.plan);
  return out;
}

int run_ext(const Args& a) {
  if (!a.bad.empty()) return usage("unknown option " + a.bad, a.json);
  const std::string verb = a.plain.empty() ? "" : a.plain[0];
  if (verb == "check") {
    if (a.plain.size() != 2) return usage("ext check takes one extension: a folder or its keel-extension.json", a.json);
    Manifest m;
    std::vector<Problem> problems;
    if (!read_manifest(a.plain[1], m, problems)) return report_problems(problems, m.path.empty() ? a.plain[1] : m.path, a.json);
    const std::string entry = game_of(m, a.opt("entry"), problems);
    if (entry.empty()) return report_problems(problems, m.path, a.json);
    Facts g;
    Items items;
    if (!load_facts(entry, g, items)) return report(items, a.json, "error", false);
    Plan plan{g, {}, {}, {}, {}};
    const std::string resolved = keel_ext::check_engine(m, g, plan, problems);
    if (!problems.empty() || resolved.empty()) return report_problems(problems, m.path, a.json);
    std::string why;
    const std::string load = keel_ext::load_kind(m, why);
    if (a.json)
      std::printf("{\"ok\":true,\"api\":\"keel-editor-ext@1\",\"manifest\":%s,\"extension\":%s,\"game\":%s,\"load\":%s,\"why\":%s,\"plan\":%s,\"diagnostics\":[]}\n", json_string(m.path).c_str(), json_string(m.id).c_str(), json_string(entry).c_str(),
                  json_string(load).c_str(), why.empty() ? "null" : json_string(why).c_str(), plan.json(fs::path(entry).filename().string(), {resolved}).c_str());
    else std::printf("%s: %s checks against %s, and loads %s\n", m.path.c_str(), m.id.c_str(), entry.c_str(), load == "live" ? "live (ext load PATH)" : ("with a rebuild: " + why).c_str());
    return 0;
  }
  if (verb == "list") {
    if (a.plain.size() != 2) return usage("ext list takes the game's ENTRY", a.json);
    Facts g;
    Items items;
    if (!load_facts(a.plain[1], g, items)) return report(items, a.json, "error", false);
    const std::string out = list_json(g);
    if (a.json) std::fputs(out.c_str(), stdout);
    else {
      for (const GOwner& o : g.owners) std::printf("%s %s: %zu fields\n", o.what.c_str(), o.name.c_str(), o.fields.size());
      std::printf("%zu tunables, %zu cameras, %zu generators\n", g.tunables.size(), g.cameras.size(), g.gens.size());
    }
    return 0;
  }
  if (verb == "inspect") {
    if (a.plain.size() != 3) return usage("ext inspect takes the game's ENTRY and a KIND, and each extension with --ext DIR", a.json);
    Facts g;
    Items items;
    if (!load_facts(a.plain[1], g, items)) return report(items, a.json, "error", false);
    const GOwner* o = g.owner(a.plain[2]);
    if (o == nullptr) return tool_error(Code::MOL1103, a.plain[1], "the game has no kind or state called " + a.plain[2] + ": `molten ext list` lists them", a.json);
    std::vector<Manifest> ms;
    Plan plan{g, {}, {}, {}, {}};
    for (const std::string& at : a.exts) {
      Manifest m;
      std::vector<Problem> problems;
      if (read_manifest(at, m, problems)) keel_ext::check_engine(m, g, plan, problems);
      if (!problems.empty()) return report_problems(problems, m.path.empty() ? at : m.path, a.json);
      ms.push_back(std::move(m));
    }
    g.need();
    const std::string out = inspect_json(g, *o, ms);
    if (a.json) std::fputs(out.c_str(), stdout);
    else std::printf("%s", out.c_str());
    return 0;
  }
  return usage("ext takes check DIR|MANIFEST [--entry E], list ENTRY, or inspect ENTRY KIND --ext DIR", a.json);
}

}  // namespace molten
