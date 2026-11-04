// A play build's class views: molten_view.hpp, molten_view_link.hpp and views.json. See views.hpp.
#include "views.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>

#include "diag.hpp"
#include "json.hpp"
#include "json_read.hpp"
#include "project_file.hpp"
#include "tools.hpp"
#include "project.hpp"
#include "target.hpp"
#include "targets.hpp"
#include "weights.hpp"

namespace fs = std::filesystem;

namespace molten {

namespace {

// The classes a view can be drawn as, each with the machine that stands for it when molten.json enables none of it.
struct ViewClass {
  const char* id;
  const char* name;  // What the editor calls it.
  const char* machine;
};
const ViewClass kClasses[] = {
    {"tiles-8", "tiles-8", "gbc"},          {"tiles-16", "tiles-16", "snes"},        {"early-3d", "early-3d", "n64"},
    {"fixed-gpu", "fixed-gpu", "ps2"},      {"early-shaders", "early-shaders", "ps3"}, {"modern-gpu", "modern", "steam-mac"},
};

// Where a line is, from the entry's folder, as tunables.json says it.
std::string file_from(const Project& project, const Decl& d, const std::string& entry) {
  std::string path = project.files[size_t(d.span.file)].path;
  std::error_code ec;
  fs::path from = fs::absolute(fs::path(entry), ec).parent_path();
  fs::path rel = fs::absolute(path, ec).lexically_relative(from);
  return rel.empty() ? path : rel.generic_string();
}

// A fact as a whole number, or 0 for "any", "none" or missing: the editor's own size, or no limit.
long long fact(const TargetProfile& t, const char* name) {
  const JsonValue* v = t.facts.find(name);
  return v != nullptr && v->kind == JsonValue::Num ? v->whole() : 0;
}
std::string fact_text(const TargetProfile& t, const char* name) {
  const JsonValue* v = t.facts.find(name);
  return v == nullptr ? "" : v->text;
}

// What a depth keeps of each channel, as the host's editor_view.hpp cuts it.
std::string depth_words(long long depth) {
  if (depth == 2) return "4 greys";
  if (depth == 16) return "16-bit colour, 5, 6 and 5 bits a channel";
  if (depth <= 0 || depth >= 24) return "24-bit colour";
  return std::to_string(depth) + "-bit colour, " + std::to_string(depth / 3) + " bits a channel";
}

std::string cpp_string(const std::string& s) {
  std::string out = "\"";
  for (char c : s) {
    if (c == '"' || c == '\\') out += '\\', out += c;
    else if (c == '\n') out += "\\n";
    else out += c;
  }
  return out + "\"";
}

struct Drawn {
  std::string name;  // The class or machine the editor asks for.
  std::vector<std::string> also;
  const TargetProfile* machine = nullptr;
  const TargetClass* cls = nullptr;
  long long width = 0, height = 0, depth = 24, colours = 0;
  std::string drop;  // One '0' or '1' a line.
  std::string said;  // The reply's JSON.
};

}  // namespace

void view_files(const ViewLines& views, const Project& project, const std::string& entry, std::string& header, std::string& link, std::string& json) {
  const size_t n = views.lines.size();

  // The machines: each class's stand-in, and every one molten.json enables.
  bool from_project = false;
  std::vector<const TargetProfile*> enabled;
  {
    KeepActive keep;
    enabled = enabled_pipelines({entry}, "", from_project);
  }
  if (!from_project) enabled.clear();
  std::vector<const TargetProfile*> pipes;
  std::vector<std::pair<const ViewClass*, const TargetProfile*>> stands;
  for (const ViewClass& c : kClasses) {
    const TargetProfile* pick = nullptr;
    for (const TargetProfile* t : enabled) {
      if (pick == nullptr && t->cls == c.id) pick = t;
    }
    if (pick == nullptr) pick = target_list().find(c.machine);
    if (pick == nullptr) continue;
    stands.emplace_back(&c, pick);
    if (std::find(pipes.begin(), pipes.end(), pick) == pipes.end()) pipes.push_back(pick);
  }
  for (const TargetProfile* t : enabled) {
    if (std::find(pipes.begin(), pipes.end(), t) == pipes.end()) pipes.push_back(t);
  }

  // Each line on each of them, as `molten support` has it.
  SupportGrid grid;
  {
    KeepActive keep;
    grid = support_grid({entry}, pipes, true);
  }
  std::string no_grid;
  if (!grid.loaded || !grid.errors.empty()) no_grid = grid.errors.empty() ? "the game didn't load for it" : grid.errors[0].first.message;
  std::map<std::pair<std::string, int>, const SupportRow*> rows;
  for (const SupportRow& r : grid.rows) rows.emplace(std::make_pair(r.path, r.line), &r);

  std::string lines_json, things;
  for (size_t i = 0; i < n; i += 1) {
    const ViewLine& l = views.lines[i];
    const std::string fields = "\"id\": " + std::to_string(i) + ", \"what\": " + json_string(l.what) + ", \"table\": " + json_string(l.table) + ", \"module\": " + json_string(l.module->name) +
                               ", \"file\": " + json_string(file_from(project, *l.decl, entry)) + ", \"line\": " + std::to_string(l.decl->span.line) + ", \"path\": " + json_string(l.path);
    lines_json += std::string(i ? ",\n    " : "\n    ") + "{" + fields + "}";
    things += "    " + cpp_string(fields) + ",\n";
  }

  std::vector<Drawn> drawn;
  const auto make = [&](const std::string& name, const TargetProfile& t) {
    Drawn d;
    d.name = name;
    d.machine = &t;
    d.cls = find_class(t.cls);
    d.width = fact(t, "width"), d.height = fact(t, "height"), d.depth = fact(t, "depth"), d.colours = fact(t, "colours");
    if (d.depth == 0) d.depth = 24;
    d.drop.assign(n, '0');
    const bool cut = d.cls != nullptr && !d.cls->cut.empty();
    size_t p = grid.pipelines.size();
    for (size_t i = 0; i < grid.pipelines.size(); i += 1) {
      if (grid.pipelines[i].id == t.id) p = i;
    }
    std::string dropped, shared, differs;
    int drops = 0, swaps = 0;
    const auto item = [&](const ViewLine& l, const SupportCell* c) {
      return "{\"path\": " + json_string(l.path) + ", \"file\": " + json_string(file_from(project, *l.decl, entry)) + ", \"line\": " + std::to_string(l.decl->span.line) +
             (c == nullptr ? std::string() : ", \"outcome\": " + json_string(c->outcome) + ", \"why\": " + json_string(c->why)) + "}";
    };
    for (size_t i = 0; i < n && p < grid.pipelines.size(); i += 1) {
      const ViewLine& l = views.lines[i];
      auto it = rows.find({l.path, l.decl->span.line});
      if (it == rows.end() || p >= it->second->cells.size()) continue;
      const SupportCell& c = it->second->cells[p];
      if (c.outcome == "dropped") {
        d.drop[i] = '1';
        dropped += std::string(drops++ ? ", " : "") + item(l, &c);
      } else if (c.outcome == "hybrid" || c.outcome == "custom" || c.outcome == "failed") {
        shared += std::string(swaps++ ? ", " : "") + item(l, &c);
      }
    }
    const auto say = [&](const std::string& s) { differs += std::string(differs.empty() ? "" : ", ") + json_string(s); };
    const std::string size = d.width > 0 ? std::to_string(d.width) + "x" + std::to_string(d.height) : "the editor's size";
    if (cut) {
      say("rules: the shared game's, as the modern view plays them, so the digest is the modern one at every tick; the cut's own rules and tables (its whole pieces) run only on " + t.id);
      say("art: the shared game's, drawn at " + size + ", not the sheets and meshes `molten art --target " + t.id + "` bakes");
    }
    if (d.depth < 24 || d.colours > 0) {
      say("colour: " + depth_words(d.depth) + (d.colours > 0 ? ", and each frame cut to its " + std::to_string(d.colours) + " most used colours" : std::string()) +
          "; the machine's own palette rules (palettes a tile or sprite, a fixed master palette) aren't applied");
    }
    if (swaps > 0) say(std::to_string(swaps) + " lines are " + t.id + "'s own there (hybrid or custom): drawn here as the shared game's, listed in `shared`");
    if (cut && fact_text(t, "draws") != "tiles") say("polygons: every triangle the shared art has, with no budget, depth sort or fixed-function light of " + t.id);
    if (cut && fact_text(t, "draws") == "tiles") say("tiles: drawn as pictures, with no tile grid, sprite limits or layers");
    if (!no_grid.empty()) say("no support grid: " + no_grid + ": every line is drawn");
    else if (p < grid.pipelines.size() && !grid.pipelines[p].problems.empty()) {
      const Diagnostic& q = grid.pipelines[p].problems[0];
      say("its build doesn't hold here (" + std::string(catalog_entry(q.code).name) + ": " + q.message + "): the lines it can't hold are drawn as the shared game's");
    }
    std::string group = "null";
    if (p < grid.pipelines.size()) {
      const SupportPipeline& sp = grid.pipelines[p];
      group = "{\"name\": " + json_string(sp.group) + ", \"label\": " + json_string(sp.group_label) + ", \"from\": " + json_string(sp.group_from) + "}";
    }
    d.said = "{\"class\": " + json_string(t.cls == "modern-gpu" ? "modern" : t.cls) + ", \"as\": " + json_string(name) + ", \"machine\": " + json_string(t.id) + ", \"label\": " + json_string(t.label) +
             ", \"group\": " + group + ", \"width\": " + std::to_string(d.width) + ", \"height\": " + std::to_string(d.height) + ", \"depth\": " + std::to_string(d.depth) +
             ", \"colours\": " + std::to_string(d.colours) + ", \"draws\": " + json_string(fact_text(t, "draws")) + ", \"lines\": " + std::to_string(n) + ", \"drawn\": " + std::to_string(int(n) - drops) +
             ", \"dropped\": [" + dropped + "], \"shared\": [" + shared + "], \"differs\": [" + differs + "]}";
    return d;
  };
  for (const auto& [c, t] : stands) drawn.push_back(make(c->name, *t));
  for (Drawn& d : drawn) {
    if (std::string(d.machine->cls) == "modern-gpu") d.also.push_back("modern-gpu");
  }
  for (const TargetProfile* t : pipes) {
    bool stands_in = false;
    for (Drawn& d : drawn) {
      if (d.machine == t && d.name != t->id && std::find(d.also.begin(), d.also.end(), t->id) == d.also.end()) d.also.push_back(t->id), stands_in = true;
    }
    if (!stands_in) drawn.push_back(make(t->id, *t));
  }

  std::string names;
  for (const Drawn& d : drawn) {
    names += std::string(names.empty() ? "" : ", ") + d.name;
  }

  header = "// molten_view.hpp: this play build's drawn lines, for the editor's class views. Written by the molten tools. Do not edit.\n"
           "// Every draw, show and screen asks mol_view::on first, with its line's id and row: a class view drops the lines its\n"
           "// pipeline drops. Nothing here is read by a step, so a view never changes the game. MOLTEN.md, \"Class views (EW)\".\n"
           "#pragma once\n#include <cstddef>\n#include <cstdint>\n"
           "// A pick counts the calls one draw makes, keeps which line and row each was with `census`, and leaves out those from\n"
           "// `skip_from` up to `skip_to`, to find the one that drew a pixel.\n"
           "#include <vector>\n\nnamespace mol_view {\n\n"
           "inline constexpr int kLines = " + std::to_string(n) + ";\n"
           "// 1 for a line the class being drawn drops.\n"
           "inline uint8_t dropped[kLines > 0 ? kLines : 1] = {};\n"
           "inline long long calls = 0, skip_from = 0, skip_to = 0;\n"
           "inline bool census = false;\n"
           "struct Call {\n  int line;\n  size_t row;\n};\n"
           "inline std::vector<Call> called;\n\n"
           "inline bool on(int line, size_t row) {\n"
           "  if (dropped[line] != 0) return false;\n"
           "  const long long at = calls++;\n"
           "  if (census) called.push_back({line, row});\n"
           "  return at < skip_from || at >= skip_to;\n"
           "}\n\n}  // namespace mol_view\n";

  std::string table;
  for (const Drawn& d : drawn) {
    std::vector<std::string> all = {d.name};
    all.insert(all.end(), d.also.begin(), d.also.end());
    for (const std::string& name : all) {
      table += "    {" + cpp_string(name) + ", " + std::to_string(d.width) + ", " + std::to_string(d.height) + ", " + std::to_string(d.depth) + ", " + std::to_string(d.colours) + ", " + cpp_string(d.drop) +
               ", " + cpp_string(d.said) + "},\n";
    }
  }
  link = "// molten_view_link.hpp: the C calls the desktop host makes for a class view. Written by the molten tools. Do not edit.\n"
         "// keel_view_class takes a class (tiles-8, tiles-16, early-3d, fixed-gpu, early-shaders, modern) or a machine molten.json\n"
         "// enables, and says what it draws as JSON. keel_view_size is its picture: a size of 0 is the editor's, a depth of 24 and 0\n"
         "// colours keep every colour.\n"
         "#pragma once\n#include <cstring>\n#include <string>\n\n#include \"molten_view.hpp\"\n\nnamespace mol_view {\n\n"
         "struct Rules {\n  const char* name;\n  int width, height, depth, colours;\n  const char* drop;\n  const char* said;\n};\n"
         "inline const Rules kRules[] = {\n" + table + "};\n"
         "inline const Rules* drawing = nullptr;\n"
         "// Each line's id, what it is, its table and module, and where it's written.\n"
         "inline const char* const kThings[] = {\n" + things + "    \"\"};\n\n}  // namespace mol_view\n\n"
         "extern \"C\" int keel_view_class(const char* name, const char** said) {\n"
         "  for (const mol_view::Rules& r : mol_view::kRules) {\n"
         "    if (std::strcmp(r.name, name) != 0) continue;\n"
         "    for (int i = 0; i < mol_view::kLines; i += 1) mol_view::dropped[i] = r.drop[i] == '1';\n"
         "    mol_view::drawing = &r;\n"
         "    *said = r.said;\n"
         "    return 1;\n"
         "  }\n"
         "  static std::string why;\n"
         "  why = std::string(\"no class or machine called \") + name + \" is in this build: it draws as " + names + "\";\n"
         "  *said = why.c_str();\n"
         "  return 0;\n"
         "}\n"
         "extern \"C\" void keel_view_begin(int census, long long skip_from, long long skip_to) {\n"
         "  mol_view::calls = 0, mol_view::census = census != 0, mol_view::skip_from = skip_from, mol_view::skip_to = skip_to;\n"
         "  if (census != 0) mol_view::called.clear();\n"
         "}\n"
         "extern \"C\" long long keel_view_calls() { return mol_view::calls; }\n"
         "// The line and row a census call drew, as JSON fields: id, what, table, module, file, line, path and row. Empty if none.\n"
         "extern \"C\" const char* keel_view_thing(long long call) {\n"
         "  static std::string out;\n"
         "  if (call < 0 || call >= (long long)mol_view::called.size()) return \"\";\n"
         "  const mol_view::Call& c = mol_view::called[size_t(call)];\n"
         "  out = std::string(mol_view::kThings[c.line]) + \", \\\"row\\\": \" + std::to_string(c.row);\n"
         "  return out.c_str();\n"
         "}\n"
         "extern \"C\" void keel_view_size(int* width, int* height, int* depth, int* colours) {\n"
         "  const mol_view::Rules* r = mol_view::drawing;\n"
         "  *width = r ? r->width : 0, *height = r ? r->height : 0, *depth = r ? r->depth : 24, *colours = r ? r->colours : 0;\n"
         "}\n";

  // The places a `P NAME` goes to: start, then each screen and each scene, by the test the lowering wrote.
  std::string place_table, place_tests, places_json = "\n    {\"name\": \"start\", \"kind\": \"start\", \"link\": \"P start\", \"why\": \"the fresh game at tick 0, with start.json's inputs\"}";
  for (size_t i = 0; i < views.places.size(); i += 1) {
    const ViewPlace& v = views.places[i];
    place_table += "    {" + cpp_string(v.name) + ", " + cpp_string(v.kind) + "},\n";
    place_tests += "    case " + std::to_string(i) + ": return " + v.test + ";\n";
    places_json += ",\n    {\"name\": " + json_string(v.name) + ", \"kind\": " + json_string(v.kind) + ", \"module\": " + json_string(v.module->name) + ", \"file\": " + json_string(file_from(project, *v.decl, entry)) +
                   ", \"line\": " + std::to_string(v.decl->span.line) + ", \"when\": " + json_string(v.when) + ", \"link\": " + json_string("P " + v.name) + "}";
  }
  link += "\n// The places `P NAME` goes to, besides start: the first tick of the tape where each one's test holds.\n"
          "namespace mol_view {\nstruct Place {\n  const char* name;\n  const char* kind;\n};\n"
          "inline const Place kPlaces[] = {\n" + place_table + "    {\"\", \"\"}};\n}  // namespace mol_view\n"
          "extern \"C\" int keel_place_count() { return " + std::to_string(views.places.size()) + "; }\n"
          "extern \"C\" const char* keel_place_name(int i) { return i >= 0 && i < keel_place_count() ? mol_view::kPlaces[i].name : \"\"; }\n"
          "extern \"C\" int keel_place_shows(int i) {\n"
          "  if (molten_game::the_game == nullptr) return 0;\n"
          "  const molten_world::World& w = molten_game::the_game->w;\n  (void)w;\n"
          "  switch (i) {\n" + place_tests + "    default: return 0;\n  }\n}\n";

  std::string classes;
  for (const Drawn& d : drawn) {
    std::string also;
    for (const std::string& a : d.also) also += std::string(also.empty() ? "" : ", ") + json_string(a);
    classes += std::string(classes.empty() ? "\n    " : ",\n    ") + "{\"names\": [" + json_string(d.name) + (also.empty() ? "" : ", " + also) + "], \"view\": " + d.said + "}";
  }
  json = "{\n  \"schema\": \"molten-views@1\",\n  \"entry\": " + json_string(fs::path(entry).filename().string()) + ",\n  \"lines\": [" + lines_json + (n ? "\n  " : "") + "],\n  \"views\": [" + classes +
         (classes.empty() ? "" : "\n  ") + "],\n  \"places\": [" + places_json + "\n  ]\n}\n";
}

namespace {

std::string rel_to(const fs::path& file, const fs::path& from) {
  std::error_code ec;
  fs::path rel = fs::absolute(file, ec).lexically_relative(fs::absolute(from, ec));
  return rel.empty() ? file.generic_string() : rel.generic_string();
}

std::vector<fs::path> files_in(const fs::path& dir, const std::string& ending) {
  std::vector<fs::path> out;
  std::error_code ec;
  for (const auto& f : fs::directory_iterator(dir, ec)) {
    const std::string name = f.path().filename().string();
    if (f.is_regular_file(ec) && name.size() > ending.size() && name.compare(name.size() - ending.size(), ending.size(), ending) == 0) out.push_back(f.path());
  }
  std::sort(out.begin(), out.end());
  return out;
}

}  // namespace

int run_places(const Args& a) {
  if (!a.bad.empty() || a.plain.size() != 1) return usage("places takes one entry .mol, and --json", a.json);
  const std::string entry = a.plain[0];
  Slice slice;
  std::map<std::string, std::string> files;
  {
    KeepActive keep;
    const int code = slice_files(entry, a.json, slice, false, true, files);
    if (code != -1) return code;
  }
  JsonValue built;
  parse_json(slice.views, built);
  std::vector<std::string> places;
  if (const JsonValue* list = built.find("places")) {
    for (const JsonValue& p : list->items) places.push_back(write_json(p));
  }
  const fs::path here = fs::absolute(fs::path(entry)).parent_path();
  ProjectFile layout = find_project_file(entry);
  const fs::path root = layout.found ? fs::path(layout.dir) : here;
  // Kept states: molten-state@1 files beside the entry, and in the project's tapes/ and states/ folders.
  std::set<fs::path> looked;
  for (const fs::path& dir : {here, root / "tapes", root / "states"}) {
    if (!looked.insert(fs::weakly_canonical(dir)).second) continue;
    for (const fs::path& f : files_in(dir, ".state")) {
      JsonValue st;
      if (!parse_json(read_file(f.string()), st) || st.str("schema") != "molten-state@1" || st.str("entry") != base_name(entry)) continue;
      const bool fits = st.str("source") == slice.source;
      places.push_back("{\"name\":" + json_string(f.stem().string()) + ",\"kind\":\"state\",\"file\":" + json_string(rel_to(f, here)) + ",\"tick\":" + std::to_string(st.num("tick")) +
                       ",\"fits\":" + (fits ? "true" : "false") + ",\"link\":" + json_string("L " + fs::absolute(f).string()) +
                       (fits ? std::string() : ",\"why\":\"it was saved from other sources: L refuses it until they're the same again\"") + "}");
    }
  }
  // The editor's moments: a tape and a tick on it, by name.
  JsonValue moments;
  if (parse_json(read_file((root / "tapes" / "moments.json").string()), moments)) {
    for (const JsonValue& m : moments.items) {
      const fs::path tape = root / "tapes" / (m.str("tape") + ".tape");
      const bool there = fs::exists(tape);
      places.push_back("{\"name\":" + json_string(m.str("name")) + ",\"kind\":\"moment\",\"tape\":" + json_string(rel_to(tape, here)) + ",\"tick\":" + std::to_string(m.num("tick")) + ",\"link\":" +
                       (there ? "[" + json_string("l " + fs::absolute(tape).string()) + "," + json_string("g " + std::to_string(m.num("tick"))) + "]" : std::string("null,\"why\":\"its tape isn't in tapes/\"")) + "}");
    }
  }
  // Levels (M15, sprint/levels): the hook. A molten-level@1 file beside the entry is listed, with no link. Once M15 merges,
  // mark the one the entry's `level "NAME.level.json"` names as the game's own, and give each the link line M15's play
  // build takes, `level /abs/NAME.level.json` (it plays from tick 0 at the next g), so link becomes that line.
  for (const fs::path& f : files_in(here, ".level.json")) {
    JsonValue lv;
    if (!parse_json(read_file(f.string()), lv) || lv.str("schema") != "molten-level@1") continue;
    const std::string name = f.filename().string();
    places.push_back("{\"name\":" + json_string(name.substr(0, name.size() - 11)) + ",\"kind\":\"level\",\"file\":" + json_string(rel_to(f, here)) +
                     ",\"link\":null,\"why\":\"a level is listed; going to one waits for M15's level link line (sprint/levels)\"}");
  }
  if (a.json) {
    std::string out = "{\"schema\":\"molten-places@1\",\"entry\":" + json_string(base_name(entry)) + ",\"source\":" + json_string(slice.source) + ",\"places\":[";
    for (size_t i = 0; i < places.size(); i += 1) out += std::string(i ? ",\n" : "\n") + places[i];
    std::printf("%s\n]}\n", out.c_str());
    return 0;
  }
  for (const std::string& p : places) {
    JsonValue v;
    parse_json(p, v);
    const JsonValue* link = v.find("link");
    std::string go = link == nullptr || link->kind == JsonValue::Null ? v.str("why") : link->kind == JsonValue::Str ? link->text : link->items[0].text + "; " + link->items[1].text;
    std::printf("%-8s %-30s %s\n", v.str("kind").c_str(), v.str("name").c_str(), go.c_str());
  }
  return 0;
}

}  // namespace molten
