// M19: keel-editor-ext@1, the game side of the editor's extensions. ext.hpp says what's here.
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
    {"feed", "feed {\"frame\", \"feeds\"}", "M19"},
    {"feed on NAME", "feed {\"frame\", \"name\", \"on\": true, \"every\", \"source\"}", "M19"},
    {"feed off NAME", "feed {\"frame\", \"name\", \"on\": false}", "M19"},
    {"(each sample of a feed that's on)", "feed {\"name\", \"frame\", \"tick\", \"value\"} | feed {\"name\", \"frame\", \"tick\", \"rows\"}", "M19"},
    {"view", "view {\"frame\", \"views\"}", "M19"},
    {"view on NAME | view off NAME", "view {\"frame\", \"name\", \"on\", \"through\", \"drawn\"}", "M19"},
    {"engine {\"command\", \"run\", \"args\"}", "engine {\"frame\", \"run\", \"command\", \"ok\": true, \"result\"} | engine {\"frame\", \"run\", \"command\", \"ok\": false, \"error\", \"code\", \"field\"}", "M19"},
    {"(anything else)", "Refused LINE: WHY", "play"},
};

// What an `engine.NAME` can't be called: the link's own words. ui is M17's.
const std::set<std::string> kLinkWords = {"?", "sel", "objects", "cam", "cams", "edit", "c", "p", "record", "seed", "s", "l", "level", "v", "g", "ui", "feed", "view", "engine",
                                          "k", "n", "d", "w"};
const char* const kLinkWordList = "? sel objects cam cams edit C P record seed S L level v g ui feed view engine (and k c s p n d w l)";

// ------------------------------------------------------------------ JSON with lines, strict
// A manifest is read with the line each value starts on, so a problem says where; a name given twice is refused.
struct Parser {
  const std::string& s;
  size_t i = 0;
  int line = 1;
  std::string why;
  int why_line = 1;
  void ws() {
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) {
      if (s[i] == '\n') line += 1;
      i += 1;
    }
  }
  bool fail(const std::string& w, int at = 0) {
    if (why.empty()) why = w, why_line = at > 0 ? at : line;
    return false;
  }
  bool str(std::string& out) {
    i += 1;
    while (i < s.size() && s[i] != '"') {
      const char c = s[i++];
      if (static_cast<unsigned char>(c) < 0x20) return fail("a string can't hold a control character or a new line: write \\n");
      if (c != '\\') {
        out += c;
        continue;
      }
      if (i >= s.size()) return fail("the text ends inside a string");
      const char e = s[i++];
      if (e == '"' || e == '\\' || e == '/') out += e;
      else if (e == 'b') out += '\b';
      else if (e == 'f') out += '\f';
      else if (e == 'n') out += '\n';
      else if (e == 'r') out += '\r';
      else if (e == 't') out += '\t';
      else if (e == 'u') {
        unsigned v = 0;
        for (int k = 0; k < 4; k += 1) {
          const char h = i < s.size() ? s[i++] : 'x';
          v <<= 4;
          if (h >= '0' && h <= '9') v |= unsigned(h - '0');
          else if (h >= 'a' && h <= 'f') v |= unsigned(h - 'a' + 10);
          else if (h >= 'A' && h <= 'F') v |= unsigned(h - 'A' + 10);
          else return fail("a \\u escape takes four hex digits");
        }
        if (v < 0x80) out += char(v);
        else if (v < 0x800) out += char(0xc0 | (v >> 6)), out += char(0x80 | (v & 63));
        else out += char(0xe0 | (v >> 12)), out += char(0x80 | ((v >> 6) & 63)), out += char(0x80 | (v & 63));
      } else {
        return fail(std::string("\\") + e + " isn't a JSON escape");
      }
    }
    if (i >= s.size()) return fail("the text ends inside a string");
    i += 1;
    return true;
  }
  bool value(LJ& out, int depth) {
    ws();
    out.line = line;
    if (depth > 48) return fail("it's nested too deep");
    if (i >= s.size()) return fail("the text ends where a value should be");
    const char c = s[i];
    if (c == '{' || c == '[') {
      const bool obj = c == '{';
      out.kind = obj ? LJ::Obj : LJ::Arr;
      i += 1;
      ws();
      if (i < s.size() && s[i] == (obj ? '}' : ']')) return i += 1, true;
      for (;;) {
        ws();
        if (obj) {
          if (i >= s.size() || s[i] != '"') return fail("a field's name is a string in double quotes");
          const int at = line;
          std::string name;
          if (!str(name)) return false;
          if (out.find(name) != nullptr) return fail("\"" + name + "\" is given twice", at);
          ws();
          if (i >= s.size() || s[i] != ':') return fail("a ':' goes after a field's name");
          i += 1;
          LJ v;
          if (!value(v, depth + 1)) return false;
          out.fields.emplace_back(name, std::move(v));
        } else {
          LJ v;
          if (!value(v, depth + 1)) return false;
          out.items.push_back(std::move(v));
        }
        ws();
        if (i < s.size() && s[i] == ',') {
          i += 1;
          continue;
        }
        if (i < s.size() && s[i] == (obj ? '}' : ']')) return i += 1, true;
        return fail(obj ? "a ',' or '}' goes after a field" : "a ',' or ']' goes after an item");
      }
    }
    if (c == '"') return out.kind = LJ::Str, str(out.text);
    for (const char* word : {"true", "false", "null"}) {
      if (s.compare(i, std::strlen(word), word) == 0) {
        out.kind = word[0] == 'n' ? LJ::Null : LJ::Bool, out.yes = word[0] == 't';
        i += std::strlen(word);
        return true;
      }
    }
    const size_t from = i;
    if (i < s.size() && s[i] == '-') i += 1;
    const size_t digits = i;
    while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) i += 1;
    if (i == digits) return fail("this isn't a JSON value");
    if (i < s.size() && s[i] == '.') {
      i += 1;
      const size_t f = i;
      while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) i += 1;
      if (i == f) return fail("a number needs digits after its '.'");
    }
    if (i < s.size() && (s[i] == 'e' || s[i] == 'E')) {
      i += 1;
      if (i < s.size() && (s[i] == '+' || s[i] == '-')) i += 1;
      const size_t f = i;
      while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) i += 1;
      if (i == f) return fail("a number's exponent needs digits");
    }
    out.kind = LJ::Num, out.text = s.substr(from, i - from);
    return true;
  }
};

bool parse_strict(const std::string& text, LJ& out, std::string& why, int& line) {
  Parser p{text};
  if (!p.value(out, 0)) return why = p.why, line = p.why_line, false;
  p.ws();
  if (p.i != text.size()) return why = "there's more after the JSON value", line = p.line, false;
  return true;
}

double num_of(const LJ& v) { return std::strtod(v.text.c_str(), nullptr); }
bool whole_of(const LJ& v) { return v.kind == LJ::Num && v.text.find_first_of(".eE") == std::string::npos; }
// Compact JSON, with no spaces: what the host reads, and what the editor gets back.
std::string compact(const LJ& v) {
  switch (v.kind) {
    case LJ::Null: return "null";
    case LJ::Bool: return v.yes ? "true" : "false";
    case LJ::Num: return v.text;
    case LJ::Str: return json_string(v.text);
    case LJ::Arr: {
      std::string out;
      for (const LJ& x : v.items) out += (out.empty() ? "" : ",") + compact(x);
      return "[" + out + "]";
    }
    case LJ::Obj: {
      std::string out;
      for (const auto& [k, x] : v.fields) out += (out.empty() ? "" : ",") + json_string(k) + ":" + compact(x);
      return "{" + out + "}";
    }
  }
  return "null";
}
std::string number_text(double v) {
  char b[40];
  std::snprintf(b, sizeof b, "%.17g", v);
  return b;
}

// ------------------------------------------------------------------ the game, as an extension sees it
struct GField {
  std::string name, what, type;
};
struct GOwner {
  std::string name, module, what, key;  // what: kind or state; key: the key column, empty for none
  std::vector<GField> fields;
  const GField* field(const std::string& n) const {
    for (const GField& f : fields) {
      if (f.name == n) return &f;
    }
    return nullptr;
  }
};
struct GTunable {
  std::string key, name, type, value = "null", range = "null", why, line_json;
  bool ranged = false;
  double low = 0, high = 0;
};

struct Facts {
  std::string entry;
  Project project;
  std::vector<GOwner> owners;
  bool tuned = false;  // tunables read: they come from a play build's plan, so only when something asks
  std::string tune_why;
  std::vector<GTunable> tunables;
  std::vector<std::string> cameras, camera_json, gens, gen_json, things;
  bool level = false;
  const GOwner* owner(const std::string& n) const {
    for (const GOwner& o : owners) {
      if (o.name == n) return &o;
    }
    return nullptr;
  }
};

bool int_type(const std::string& t, double& lo, double& hi) {
  static const std::map<std::string, std::pair<double, double>> ranges = {
      {"u8", {0, 255}}, {"u16", {0, 65535}}, {"u32", {0, 4294967295.0}}, {"u64", {0, 18446744073709551615.0}}, {"i8", {-128, 127}}, {"i16", {-32768, 32767}},
      {"i32", {-2147483648.0, 2147483647.0}}, {"i64", {-9223372036854775808.0, 9223372036854775807.0}}, {"bool", {0, 1}}};
  auto it = ranges.find(t);
  if (it == ranges.end()) return false;
  lo = it->second.first, hi = it->second.second;
  return true;
}
bool number_type(const std::string& t) {
  double lo = 0, hi = 0;
  return (int_type(t, lo, hi) && t != "bool") || t == "f32" || t == "f64" || t == "num" || t == "int" || t == "real" || t == "q4" || t == "q8";
}
std::string type_range_json(const std::string& t) {
  double lo = 0, hi = 0;
  if (!int_type(t, lo, hi) || t == "bool") return "null";
  return "{\"low\":" + number_text(lo) + ",\"high\":" + number_text(hi) + ",\"from\":\"type\"}";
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

bool load_facts(const std::string& entry, Facts& g, Items& problems) {
  g.entry = entry;
  Diagnostics diags;
  if (load_project({entry}, g.project, diags)) check_project(g.project, diags);
  problems = all_errors(g.project, diags);
  if (!problems.empty()) return false;
  for (auto& m : g.project.modules) {
    for (const DeclP& d : m->decls) {
      if (d->hidden || (d->kind != DK::Kind && d->kind != DK::State)) continue;
      GOwner o{d->name, m->name, d->kind == DK::Kind ? "kind" : "state", "", {}};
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
  for (const CamPlan& c : camera_plan(g.project, nullptr).cams) g.cameras.push_back(c.name), g.camera_json.push_back(camera_json(c));
  if (!g.project.level_text.empty()) {
    g.level = true;
    Level level;
    std::vector<LevelProblem> lp;
    if (read_level(g.project.level_text, level, lp)) {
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
  return true;
}

// The tunables a play build opens to `v`, with the ranges the checker proved them for: read from the play plan.
void load_tunables(Facts& g) {
  if (g.tuned) return;
  g.tuned = true;
  Slice slice;
  std::map<std::string, std::string> files;
  const int code = quietly([&] { return slice_files(g.entry, true, slice, false, true, files); });
  JsonValue j;
  if (code != -1 || !parse_json(slice.tunables, j)) {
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

// ------------------------------------------------------------------ the plan a build plays by
struct PlanTable {
  std::string kind, module;
  bool state = false;
  int key = -1;  // The want of its key column, or -1.
};
struct PlanWant {
  int table = 0;
  std::string column;
};
struct Plan {
  std::vector<PlanTable> tables;
  std::vector<PlanWant> wants;
  std::vector<std::string> exts;  // Each extension, resolved.
  std::map<std::string, std::string> feeds, views, commands;  // Name: the extension that has it.
  std::set<std::string> ids;
  int want(int t, const std::string& column) {
    for (size_t i = 0; i < wants.size(); i += 1) {
      if (wants[i].table == t && wants[i].column == column) return int(i);
    }
    wants.push_back({t, column});
    return int(wants.size()) - 1;
  }
  int table(const GOwner& o) {
    for (size_t i = 0; i < tables.size(); i += 1) {
      if (tables[i].kind == o.name && tables[i].module == o.module) return int(i);
    }
    tables.push_back({o.name, o.module, o.what == "state", -1});
    const int t = int(tables.size()) - 1;
    if (!o.key.empty()) tables[size_t(t)].key = want(t, o.key);
    return t;
  }
  std::string json(const std::string& entry) const {
    std::string out = "{\"api\":\"keel-editor-ext@1\",\"entry\":" + json_string(entry) + ",\"tables\":[";
    for (size_t i = 0; i < tables.size(); i += 1)
      out += std::string(i ? "," : "") + "{\"kind\":" + json_string(tables[i].kind) + ",\"module\":" + json_string(tables[i].module) + ",\"state\":" + (tables[i].state ? "true" : "false") + ",\"key\":" + std::to_string(tables[i].key) + "}";
    out += "],\"wants\":[";
    for (size_t i = 0; i < wants.size(); i += 1) out += std::string(i ? "," : "") + "{\"table\":" + std::to_string(wants[i].table) + ",\"column\":" + json_string(wants[i].column) + "}";
    out += "],\"extensions\":[";
    for (size_t i = 0; i < exts.size(); i += 1) out += std::string(i ? "," : "") + exts[i];
    return out + "]}";
  }
};

// ------------------------------------------------------------------ the check
struct Problem {
  Code code;
  int line;
  std::string field, message;
};

bool good_name(const std::string& n, bool dots) {
  if (n.empty() || n.size() > 64) return false;
  const auto in = [&](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || (dots && c == '.'); };
  for (char c : n) {
    if (!in(c)) return false;
  }
  return std::isalnum(static_cast<unsigned char>(n.front())) && std::isalnum(static_cast<unsigned char>(n.back()));
}

int colour_of(const std::string& s) {
  if (s.size() != 7 || s[0] != '#') return -1;
  int v = 0;
  for (size_t i = 1; i < 7; i += 1) {
    const char h = s[i];
    v <<= 4;
    if (h >= '0' && h <= '9') v |= h - '0';
    else if (h >= 'a' && h <= 'f') v |= h - 'a' + 10;
    else if (h >= 'A' && h <= 'F') v |= h - 'A' + 10;
    else return -1;
  }
  return v;
}

struct Ck {
  Facts& g;
  Plan& plan;
  std::vector<Problem>& out;
  std::string ext;
  std::map<std::string, std::string> feed_kind;  // A rows feed's kind, for an inspector's live values.
  std::map<std::string, std::set<std::string>> feed_fields;
  std::set<std::string> feeds, views;

  void bad(Code c, const LJ& at, const std::string& path, const std::string& message) { out.push_back({c, at.line, path, path + ": " + message}); }
  bool only(const LJ& o, const std::string& path, std::initializer_list<const char*> keys) {
    if (o.kind != LJ::Obj) return bad(Code::MOL1101, o, path, "an object goes here"), false;
    bool ok = true;
    std::string all;
    for (const char* k : keys) all += std::string(all.empty() ? "" : ", ") + k;
    for (const auto& [k, v] : o.fields) {
      if (std::none_of(keys.begin(), keys.end(), [&](const char* x) { return k == x; })) bad(Code::MOL1101, v, path + "." + k, "unknown field: this one takes " + all), ok = false;
    }
    return ok;
  }
  const LJ* text(const LJ& o, const char* k, const std::string& path, bool need) {
    const LJ* v = o.find(k);
    if (v == nullptr) {
      if (need) bad(Code::MOL1101, o, path + "." + k, "needed, and missing");
      return nullptr;
    }
    if (v->kind != LJ::Str) return bad(Code::MOL1101, *v, path + "." + k, "a string goes here"), nullptr;
    return v;
  }
  const LJ* array(const LJ& o, const char* k, const std::string& path, bool need, size_t lo, size_t hi) {
    const LJ* v = o.find(k);
    if (v == nullptr) {
      if (need) bad(Code::MOL1101, o, path + "." + k, "needed, and missing");
      return nullptr;
    }
    if (v->kind != LJ::Arr) return bad(Code::MOL1101, *v, path + "." + k, "an array goes here"), nullptr;
    if (v->items.size() < lo || v->items.size() > hi)
      return bad(Code::MOL1101, *v, path + "." + k, "takes " + std::to_string(lo) + (hi == lo ? "" : " to " + std::to_string(hi)) + " items, not " + std::to_string(v->items.size())), nullptr;
    return v;
  }
  // A kind or state of the game, by name.
  const GOwner* owner(const LJ& v, const std::string& path, bool kind_only) {
    if (v.kind != LJ::Str) return bad(Code::MOL1101, v, path, "a kind's name goes here, as a string"), nullptr;
    const GOwner* o = g.owner(v.text);
    if (o == nullptr) {
      std::string names;
      for (const GOwner& x : g.owners) names += (names.empty() ? "" : ", ") + x.name;
      return bad(Code::MOL1103, v, path, "the game has no kind or state called " + v.text + ": it has " + (names.empty() ? "none" : names)), nullptr;
    }
    if (kind_only && o->what != "kind") return bad(Code::MOL1103, v, path, v.text + " is a state, and this takes a kind"), nullptr;
    return o;
  }
  const GField* field(const GOwner& o, const LJ& v, const std::string& path, bool number) {
    if (v.kind != LJ::Str) return bad(Code::MOL1101, v, path, "a field's name goes here, as a string"), nullptr;
    const GField* f = o.field(v.text);
    if (f == nullptr) {
      std::string names;
      for (const GField& x : o.fields) names += (names.empty() ? "" : ", ") + x.name;
      return bad(Code::MOL1103, v, path, o.name + " has no field " + v.text + ": it has " + (names.empty() ? "none" : names)), nullptr;
    }
    if (f->what == "let") return bad(Code::MOL1103, v, path, o.name + "." + f->name + " is a let, worked out and not kept: name a key, in or var"), nullptr;
    if (number && !number_type(f->type)) return bad(Code::MOL1103, v, path, o.name + "." + f->name + " is " + f->type + ", and this takes a number"), nullptr;
    return f;
  }
  // A name every feed, view and command has: the right form, once here, and once in the whole build.
  bool named(const LJ& at, const std::string& path, const std::string& name, std::map<std::string, std::string>& build, std::set<std::string>* here, const char* what, bool dots) {
    if (!good_name(name, dots)) return bad(Code::MOL1101, at, path, "`" + name + "` isn't a name: lower-case letters and digits, joined by _ or -" + (dots ? std::string(" or .") : std::string()) + ", up to 64"), false;
    if (here != nullptr && !here->insert(name).second) return bad(Code::MOL1101, at, path, std::string("this extension has two ") + what + "s called " + name), false;
    if (auto it = build.find(name); it != build.end() && it->second != ext) return bad(Code::MOL1106, at, path, std::string("the ") + what + " " + name + " is " + it->second + "'s too: each " + what + " has one owner in a build"), false;
    build[name] = ext;
    return true;
  }

  std::string feed(const LJ& f, const std::string& p) {
    if (!only(f, p, {"name", "title", "every", "value", "column", "count", "profile"})) return "";
    const LJ* name = text(f, "name", p, true);
    const LJ* title = text(f, "title", p, false);
    if (name == nullptr || !named(*name, p + ".name", name->text, plan.feeds, &feeds, "feed", true)) return "";
    long long every = 1;
    if (const LJ* e = f.find("every")) {
      if (!whole_of(*e)) return bad(Code::MOL1101, *e, p + ".every", "a whole number of frames goes here"), "";
      every = std::atoll(e->text.c_str());
      if (every < 1 || every > 3600) return bad(Code::MOL1105, *e, p + ".every", "takes 1 to 3600 frames, not " + e->text), "";
    }
    int sources = 0;
    for (const char* s : {"value", "column", "count", "profile"}) sources += f.find(s) != nullptr;
    if (sources != 1) return bad(Code::MOL1101, f, p, "a feed has one source: value, column or count"), "";
    std::string out = "{\"name\":" + json_string(name->text) + ",\"title\":" + json_string(title != nullptr ? title->text : name->text) + ",\"every\":" + std::to_string(every);
    if (const LJ* prof = f.find("profile")) return bad(Code::MOL1101, *prof, p + ".profile", "is the profiler's (M28), and keel-editor-ext@1 doesn't take it yet: name a value, column or count"), "";
    if (const LJ* v = f.find("value")) {
      const std::string q = p + ".value";
      if (!only(*v, q, {"state", "kind", "key", "field"})) return "";
      const LJ* st = v->find("state");
      const LJ* kd = v->find("kind");
      if ((st == nullptr) == (kd == nullptr)) return bad(Code::MOL1101, *v, q, "names a state, or a kind with a key"), "";
      const GOwner* o = st != nullptr ? owner(*st, q + ".state", false) : owner(*kd, q + ".kind", true);
      if (o == nullptr) return "";
      if (st != nullptr && o->what != "state") return bad(Code::MOL1103, *st, q + ".state", o->name + " is a kind: name it as kind, with a key"), "";
      const LJ* key = v->find("key");
      if (st != nullptr && key != nullptr) return bad(Code::MOL1101, *key, q + ".key", "a state has one row and no key"), "";
      if (kd != nullptr && key == nullptr) return bad(Code::MOL1101, *v, q + ".key", "needed, and missing: the key of the row to read"), "";
      if (kd != nullptr && o->key.empty()) return bad(Code::MOL1103, *kd, q + ".kind", o->name + " has no key, so no one row can be named: feed its column"), "";
      if (key != nullptr && key->kind != LJ::Num && key->kind != LJ::Str) return bad(Code::MOL1101, *key, q + ".key", "a key is a number or a string"), "";
      const LJ* fd = v->find("field");
      if (fd == nullptr) return bad(Code::MOL1101, *v, q + ".field", "needed, and missing"), "";
      const GField* gf = field(*o, *fd, q + ".field", false);
      if (gf == nullptr) return "";
      const int t = plan.table(*o);
      out += ",\"source\":\"value\",\"" + o->what + "\":" + json_string(o->name) + ",\"field\":" + json_string(gf->name) + ",\"type\":" + json_string(gf->type) + ",\"table\":" + std::to_string(t) +
             ",\"want\":" + std::to_string(plan.want(t, gf->name)) + ",\"key\":" + (key != nullptr ? json_string(key->text) : "null");
    } else if (const LJ* c = f.find("column")) {
      const std::string q = p + ".column";
      if (!only(*c, q, {"kind", "fields"})) return "";
      const LJ* kd = c->find("kind");
      if (kd == nullptr) return bad(Code::MOL1101, *c, q + ".kind", "needed, and missing"), "";
      const GOwner* o = owner(*kd, q + ".kind", false);
      const LJ* fs = array(*c, "fields", q, true, 1, 32);
      if (o == nullptr || fs == nullptr) return "";
      const int t = plan.table(*o);
      std::string fields, wants;
      std::set<std::string> seen;
      for (size_t i = 0; i < fs->items.size(); i += 1) {
        const GField* gf = field(*o, fs->items[i], q + ".fields[" + std::to_string(i) + "]", false);
        if (gf == nullptr) return "";
        if (!seen.insert(gf->name).second) return bad(Code::MOL1101, fs->items[i], q + ".fields[" + std::to_string(i) + "]", gf->name + " is named twice"), "";
        fields += std::string(fields.empty() ? "" : ",") + json_string(gf->name);
        wants += std::string(wants.empty() ? "" : ",") + std::to_string(plan.want(t, gf->name));
      }
      feed_kind[name->text] = o->name, feed_fields[name->text] = seen;
      out += ",\"source\":\"rows\",\"" + o->what + "\":" + json_string(o->name) + ",\"table\":" + std::to_string(t) + ",\"fields\":[" + fields + "],\"wants\":[" + wants + "]";
    } else if (const LJ* n = f.find("count")) {
      const std::string q = p + ".count";
      if (!only(*n, q, {"kind"})) return "";
      const LJ* kd = n->find("kind");
      if (kd == nullptr) return bad(Code::MOL1101, *n, q + ".kind", "needed, and missing"), "";
      const GOwner* o = owner(*kd, q + ".kind", true);
      if (o == nullptr) return "";
      out += ",\"source\":\"count\",\"kind\":" + json_string(o->name) + ",\"table\":" + std::to_string(plan.table(*o));
    }
    return out + "}";
  }

  // A point's parts: each a number, or a number field of the kind.
  std::string parts(const LJ& o, const char* k, const std::string& p, const GOwner* kind, bool need, size_t lo) {
    const LJ* a = array(o, k, p, need, lo, 3);
    if (a == nullptr) return need ? "" : "[]";
    std::string out;
    for (size_t i = 0; i < a->items.size(); i += 1) {
      const LJ& x = a->items[i];
      const std::string q = p + "." + k + "[" + std::to_string(i) + "]";
      if (x.kind == LJ::Num) {
        out += std::string(out.empty() ? "" : ",") + "{\"num\":" + x.text + "}";
      } else if (x.kind == LJ::Str && kind != nullptr) {
        const GField* f = field(*kind, x, q, true);
        if (f == nullptr) return "";
        out += std::string(out.empty() ? "" : ",") + "{\"want\":" + std::to_string(plan.want(plan.table(*kind), f->name)) + ",\"field\":" + json_string(f->name) + "}";
      } else {
        return bad(Code::MOL1101, x, q, kind != nullptr ? "a number, or a number field's name" : "a number"), "";
      }
    }
    return "[" + out + "]";
  }

  std::string shape(const LJ& s, const std::string& p) {
    if (s.kind != LJ::Obj) return bad(Code::MOL1101, s, p, "an object goes here"), "";
    const LJ* kind = text(s, "shape", p, true);
    if (kind == nullptr) return "";
    const std::string k = kind->text;
    bool ok = true;
    if (k == "box") ok = only(s, p, {"shape", "kind", "at", "size", "plane", "colour"});
    else if (k == "line") ok = only(s, p, {"shape", "kind", "at", "by", "plane", "colour"});
    else if (k == "label") ok = only(s, p, {"shape", "kind", "at", "field", "plane", "colour"});
    else if (k == "grid") ok = only(s, p, {"shape", "cell", "from", "to", "plane", "colour"});
    else return bad(Code::MOL1101, *kind, p + ".shape", "`" + k + "` isn't a shape: box, line, label or grid"), "";
    if (!ok) return "";
    const int defaults = k == "box" ? 0x33ddff : k == "line" ? 0xffffff : k == "label" ? 0xffee55 : 0x808080;
    int colour = defaults;
    if (const LJ* c = text(s, "colour", p, false)) {
      colour = colour_of(c->text);
      if (colour < 0) return bad(Code::MOL1101, *c, p + ".colour", "a colour is #rrggbb"), "";
    } else if (s.find("colour") != nullptr) {
      return "";
    }
    std::string plane = "xy";
    if (const LJ* pl = text(s, "plane", p, false)) {
      if (pl->text != "xy" && pl->text != "ground") return bad(Code::MOL1101, *pl, p + ".plane", "a plane is xy (x, y, 0, as a camera reads its target) or ground (x, 0, y, as a level lies)"), "";
      plane = pl->text;
    } else if (s.find("plane") != nullptr) {
      return "";
    }
    std::string out = "{\"shape\":" + json_string(k) + ",\"plane\":" + json_string(plane) + ",\"colour\":" + std::to_string(colour);
    if (k == "grid") {
      const LJ* cell = s.find("cell");
      if (cell == nullptr || cell->kind != LJ::Num) return bad(Code::MOL1101, cell != nullptr ? *cell : s, p + ".cell", "the grid's cell, a number, goes here"), "";
      if (!(num_of(*cell) > 0)) return bad(Code::MOL1105, *cell, p + ".cell", "a cell is more than 0"), "";
      const std::string from = parts(s, "from", p, nullptr, true, 2), to = parts(s, "to", p, nullptr, true, 2);
      if (from.empty() || to.empty()) return "";
      const LJ& a = *s.find("from");
      const LJ& b = *s.find("to");
      if (a.items.size() != 2 || b.items.size() != 2) return bad(Code::MOL1101, a.items.size() != 2 ? a : b, p + (a.items.size() != 2 ? ".from" : ".to"), "a grid's corner is two numbers"), "";
      for (int i = 0; i < 2; i += 1) {
        const double span = (num_of(b.items[size_t(i)]) - num_of(a.items[size_t(i)])) / num_of(*cell);
        if (!(span > 0) || span > 256) return bad(Code::MOL1105, b, p + ".to", "a grid runs from `from` up to `to`, in 1 to 256 cells each way"), "";
      }
      return out + ",\"cell\":" + cell->text + ",\"from\":" + compact(a) + ",\"to\":" + compact(b) + "}";
    }
    const LJ* kd = s.find("kind");
    if (kd == nullptr) return bad(Code::MOL1101, s, p + ".kind", "needed, and missing"), "";
    const GOwner* o = owner(*kd, p + ".kind", false);
    if (o == nullptr) return "";
    const int t = plan.table(*o);
    const std::string at = parts(s, "at", p, o, true, 2);
    if (at.empty()) return "";
    out += ",\"kind\":" + json_string(o->name) + ",\"table\":" + std::to_string(t) + ",\"at\":" + at;
    if (k == "box") {
      std::string size = "[1,1,1]";
      if (const LJ* sz = array(s, "size", p, false, 1, 3)) {
        for (const LJ& x : sz->items) {
          if (x.kind != LJ::Num) return bad(Code::MOL1101, x, p + ".size", "a box's size is numbers"), "";
          if (!(num_of(x) > 0)) return bad(Code::MOL1105, x, p + ".size", "a box's size is more than 0"), "";
        }
        size = sz->items.size() == 1 ? "[" + sz->items[0].text + "," + sz->items[0].text + "," + sz->items[0].text + "]" : compact(*sz);
        if (sz->items.size() == 2) size = "[" + sz->items[0].text + "," + sz->items[1].text + ",0]";
      } else if (s.find("size") != nullptr) {
        return "";
      }
      out += ",\"size\":" + size;
    } else if (k == "line") {
      const std::string by = parts(s, "by", p, o, true, 2);
      if (by.empty()) return "";
      out += ",\"by\":" + by;
    } else {
      const LJ* fd = s.find("field");
      if (fd == nullptr) return bad(Code::MOL1101, s, p + ".field", "needed, and missing: the field the label shows"), "";
      const GField* f = field(*o, *fd, p + ".field", false);
      if (f == nullptr) return "";
      out += ",\"field\":" + json_string(f->name) + ",\"want\":" + std::to_string(plan.want(t, f->name));
    }
    return out + "}";
  }

  std::string view(const LJ& v, const std::string& p) {
    if (!only(v, p, {"name", "title", "shapes"})) return "";
    const LJ* name = text(v, "name", p, true);
    const LJ* title = text(v, "title", p, false);
    if (name == nullptr || !named(*name, p + ".name", name->text, plan.views, &views, "view", true)) return "";
    const LJ* shapes = array(v, "shapes", p, true, 1, 64);
    if (shapes == nullptr) return "";
    std::string list;
    for (size_t i = 0; i < shapes->items.size(); i += 1) {
      const std::string s = shape(shapes->items[i], p + ".shapes[" + std::to_string(i) + "]");
      if (s.empty()) return "";
      list += (list.empty() ? "" : ",") + s;
    }
    return "{\"name\":" + json_string(name->text) + ",\"title\":" + json_string(title != nullptr ? title->text : name->text) + ",\"shapes\":[" + list + "]}";
  }

  // An object id an op names: the forms the Scene's ids take, of something the game has.
  bool id_form(const std::string& id) {
    if (id.empty() || id.size() > 128) return false;
    for (char c : id) {
      if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == ':' || c == '#' || c == '@' || c == '.' || c == '/' || c == '-')) return false;
    }
    return true;
  }
  bool game_id(const LJ& v, const std::string& p) {
    const std::string& id = v.text;
    if (!id_form(id)) return bad(Code::MOL1101, v, p, "`" + id + "` isn't an object id: Kind#key, Kind@row, a state, camera:NAME or gen:ID"), false;
    const size_t mark = id.find_first_of("#@");
    if (id.rfind("camera:", 0) == 0) {
      if (std::find(g.cameras.begin(), g.cameras.end(), id.substr(7)) == g.cameras.end()) return bad(Code::MOL1103, v, p, "the game has no camera " + id.substr(7)), false;
    } else if (id.rfind("gen:", 0) == 0) {
      if (std::find(g.gens.begin(), g.gens.end(), id) == g.gens.end()) return bad(Code::MOL1103, v, p, "the game's level places no generator " + id.substr(4)), false;
    } else if (id.rfind("shape#", 0) != 0) {
      const GOwner* o = g.owner(id.substr(0, mark));
      if (o == nullptr) return bad(Code::MOL1103, v, p, "the game has no kind or state called " + id.substr(0, mark)), false;
      if (mark == std::string::npos && o->what != "state") return bad(Code::MOL1101, v, p, o->name + " is a kind: name a row, " + o->name + "#key or " + o->name + "@row"), false;
    }
    return true;
  }

  // A value an op takes: a constant, or {"arg": NAME} naming one of the command's args of a type it takes.
  struct Arg {
    std::string type;
    bool ranged_lo = false, ranged_hi = false;
    double lo = 0, hi = 0;
    std::vector<std::string> words;
  };
  const LJ* arg_of(const LJ& v, const std::string& p, const std::map<std::string, Arg>& args, const Arg*& got, std::initializer_list<const char*> types) {
    got = nullptr;
    if (v.kind != LJ::Obj) return &v;
    if (!only(v, p, {"arg"})) return nullptr;
    const LJ* name = v.find("arg");
    if (name == nullptr || name->kind != LJ::Str) return bad(Code::MOL1101, v, p + ".arg", "an arg's name goes here"), nullptr;
    auto it = args.find(name->text);
    if (it == args.end()) return bad(Code::MOL1101, *name, p + ".arg", "the command has no arg " + name->text), nullptr;
    std::string all;
    for (const char* t : types) all += std::string(all.empty() ? "" : " or ") + t;
    if (std::none_of(types.begin(), types.end(), [&](const char* t) { return it->second.type == t; })) return bad(Code::MOL1101, *name, p + ".arg", name->text + " is " + it->second.type + ", and this takes " + all), nullptr;
    got = &it->second;
    return &v;
  }
  std::string value_json(const LJ& v, const Arg* a) { return a != nullptr ? "{\"arg\":" + json_string(v.find("arg")->text) + "}" : "{\"value\":" + compact(v) + "}"; }

  std::string op(const LJ& o, const std::string& p, const std::map<std::string, Arg>& args) {
    if (o.kind != LJ::Obj) return bad(Code::MOL1101, o, p, "an op goes here: {\"op\": ...}"), "";
    const LJ* name = text(o, "op", p, true);
    if (name == nullptr) return "";
    const std::string n = name->text;
    const Arg* a = nullptr;
    std::string out = "{\"op\":" + json_string(n);
    if (n == "tune") {
      if (!only(o, p, {"op", "tunable", "value"})) return "";
      const LJ* key = text(o, "tunable", p, true);
      if (key == nullptr) return "";
      load_tunables(g);
      if (!g.tune_why.empty()) return bad(Code::MOL1103, *key, p + ".tunable", g.tune_why), "";
      const GTunable* t = nullptr;
      for (const GTunable& x : g.tunables) {
        if (x.key == key->text) t = &x;
      }
      int by_name = 0;
      for (const GTunable& x : g.tunables) {
        if (t == nullptr && x.name == key->text) by_name += 1;
      }
      for (const GTunable& x : g.tunables) {
        if (t == nullptr && by_name == 1 && x.name == key->text) t = &x;
      }
      if (by_name > 1) return bad(Code::MOL1103, *key, p + ".tunable", "more than one module has a tunable " + key->text + ": name it by its key, MODULE.NAME"), "";
      if (t == nullptr) {
        std::string keys;
        for (const GTunable& x : g.tunables) keys += (keys.empty() ? "" : ", ") + x.key;
        return bad(Code::MOL1103, *key, p + ".tunable", "the game has no tunable " + key->text + ": `molten ext list` lists them" + (keys.empty() ? std::string(" (it has none)") : ": " + keys)), "";
      }
      if (!t->why.empty()) return bad(Code::MOL1103, *key, p + ".tunable", t->key + " stays as the source has it: " + t->why), "";
      double lo = 0, hi = 0;
      const bool whole = int_type(t->type, lo, hi);
      const LJ* v = o.find("value");
      if (v == nullptr) return bad(Code::MOL1101, o, p + ".value", "needed, and missing: a number, {\"arg\": NAME}, or null to put the source's back"), "";
      if (arg_of(*v, p + ".value", args, a, {"number", "integer"}) == nullptr) return "";
      if (a != nullptr) {
        if (whole && a->type != "integer") return bad(Code::MOL1105, *v, p + ".value", t->key + " is " + t->type + ", so its arg is an integer"), "";
        if (t->ranged && (!a->ranged_lo || !a->ranged_hi || a->lo < t->low || a->hi > t->high))
          return bad(Code::MOL1105, *v, p + ".value", "the arg's min and max must sit inside " + number_text(t->low) + ".." + number_text(t->high) + ", the values the compiler proved " + t->key + " for"), "";
      } else if (v->kind == LJ::Num) {
        if (whole && !whole_of(*v)) return bad(Code::MOL1105, *v, p + ".value", t->key + " is " + t->type + ": a whole number"), "";
        if (t->ranged && (num_of(*v) < t->low || num_of(*v) > t->high)) return bad(Code::MOL1105, *v, p + ".value", v->text + " is outside " + number_text(t->low) + ".." + number_text(t->high) + ", the values the compiler proved " + t->key + " for"), "";
      } else if (v->kind != LJ::Null) {
        return bad(Code::MOL1101, *v, p + ".value", "a number, {\"arg\": NAME}, or null to put the source's back"), "";
      }
      return out + ",\"tunable\":" + json_string(t->key) + ",\"value\":" + value_json(*v, a) + "}";
    }
    if (n == "seed") {
      if (!only(o, p, {"op", "value"})) return "";
      const LJ* v = o.find("value");
      if (v == nullptr) return bad(Code::MOL1101, o, p + ".value", "needed, and missing: 0 to 4294967295, \"reroll\" or \"random\""), "";
      if (arg_of(*v, p + ".value", args, a, {"integer", "string"}) == nullptr) return "";
      if (a != nullptr && a->type == "integer" && (!a->ranged_lo || !a->ranged_hi || a->lo < 0 || a->hi > 4294967295.0)) return bad(Code::MOL1105, *v, p + ".value", "a seed arg's min and max sit inside 0..4294967295"), "";
      if (a != nullptr && a->type == "string") {
        for (const std::string& w : a->words) {
          if (w != "reroll" && w != "random") return bad(Code::MOL1105, *v, p + ".value", "a seed word is reroll or random, not " + w), "";
        }
      }
      if (a == nullptr && !(v->kind == LJ::Str && (v->text == "reroll" || v->text == "random")) && !(whole_of(*v) && num_of(*v) >= 0 && num_of(*v) <= 4294967295.0))
        return bad(Code::MOL1105, *v, p + ".value", "a seed is 0 to 4294967295, \"reroll\" or \"random\""), "";
      return out + ",\"value\":" + value_json(*v, a) + "}";
    }
    if (n == "select" || n == "frame") {
      if (!only(o, p, {"op", "id"})) return "";
      const LJ* v = o.find("id");
      if (v == nullptr) return bad(Code::MOL1101, o, p + ".id", "needed, and missing: an object id or {\"arg\": NAME}"), "";
      if (arg_of(*v, p + ".id", args, a, {"id"}) == nullptr) return "";
      if (a == nullptr && !(v->kind == LJ::Null && n == "select")) {
        if (v->kind != LJ::Str) return bad(Code::MOL1101, *v, p + ".id", "an object id goes here" + std::string(n == "select" ? ", or null to clear the selection" : "")), "";
        if (!game_id(*v, p + ".id")) return "";
      }
      return out + ",\"id\":" + value_json(*v, a) + "}";
    }
    if (n == "feed" || n == "view") {
      if (!only(o, p, {"op", "name", "on"})) return "";
      const std::set<std::string>& have = n == "feed" ? feeds : views;
      const LJ* v = o.find("name");
      if (v == nullptr) return bad(Code::MOL1101, o, p + ".name", "needed, and missing"), "";
      if (arg_of(*v, p + ".name", args, a, {"string"}) == nullptr) return "";
      for (const std::string& w : a != nullptr ? a->words : std::vector<std::string>{v->kind == LJ::Str ? v->text : std::string()}) {
        if (have.count(w) == 0) return bad(Code::MOL1103, *v, p + ".name", "this extension has no " + n + " " + (w.empty() ? "of that name" : w)), "";
      }
      out += ",\"name\":" + value_json(*v, a);
      const Arg* b = nullptr;
      std::string on = "{\"value\":true}";
      if (const LJ* x = o.find("on")) {
        if (arg_of(*x, p + ".on", args, b, {"boolean"}) == nullptr) return "";
        if (b == nullptr && x->kind != LJ::Bool) return bad(Code::MOL1101, *x, p + ".on", "true, false or {\"arg\": NAME}"), "";
        on = value_json(*x, b);
      }
      return out + ",\"on\":" + on + "}";
    }
    if (n == "pause" || n == "play") return only(o, p, {"op"}) ? out + "}" : "";
    if (n == "step") {
      if (!only(o, p, {"op", "ticks"})) return "";
      const LJ* v = o.find("ticks");
      if (v == nullptr) return out + ",\"ticks\":{\"value\":1}}";
      if (arg_of(*v, p + ".ticks", args, a, {"integer"}) == nullptr) return "";
      if (a != nullptr && (!a->ranged_lo || !a->ranged_hi || a->lo < 1 || a->hi > 600)) return bad(Code::MOL1105, *v, p + ".ticks", "a step arg's min and max sit inside 1..600"), "";
      if (a == nullptr && !(whole_of(*v) && num_of(*v) >= 1 && num_of(*v) <= 600)) return bad(Code::MOL1105, *v, p + ".ticks", "a step is 1 to 600 ticks"), "";
      return out + ",\"ticks\":" + value_json(*v, a) + "}";
    }
    if (n == "edit") {
      if (!only(o, p, {"op", "on"})) return "";
      const LJ* v = o.find("on");
      if (v == nullptr) return bad(Code::MOL1101, o, p + ".on", "needed, and missing"), "";
      if (arg_of(*v, p + ".on", args, a, {"boolean"}) == nullptr) return "";
      if (a == nullptr && v->kind != LJ::Bool) return bad(Code::MOL1101, *v, p + ".on", "true, false or {\"arg\": NAME}"), "";
      return out + ",\"on\":" + value_json(*v, a) + "}";
    }
    return bad(Code::MOL1101, *name, p + ".op", "`" + n + "` isn't an op: tune, seed, select, frame, feed, view, pause, play, step or edit"), "";
  }

  std::string command(const LJ& c, const std::string& p) {
    if (!only(c, p, {"id", "title", "args", "run"})) return "";
    const LJ* id = text(c, "id", p, true);
    const LJ* title = text(c, "title", p, true);
    if (id == nullptr || title == nullptr) return "";
    if (id->text.rfind("engine.", 0) != 0) return bad(Code::MOL1104, *id, p + ".id", "`" + id->text + "` isn't under engine.: the editor hands only engine.* commands to the play app (the others are the editor's)"), "";
    const std::string name = id->text.substr(7);
    const std::string first = name.substr(0, name.find('.'));
    std::string lower = first;
    for (char& ch : lower) ch = char(std::tolower(static_cast<unsigned char>(ch)));
    if (kLinkWords.count(lower) != 0) return bad(Code::MOL1104, *id, p + ".id", "engine." + first + " shadows the link's own `" + first + "`: a command can't take a link word's name (" + kLinkWordList + ")"), "";
    if (!named(*id, p + ".id", name, plan.commands, nullptr, "command", true)) return "";
    std::map<std::string, Arg> args;
    std::string args_json = "{";
    if (const LJ* as = c.find("args")) {
      if (as->kind != LJ::Obj) return bad(Code::MOL1101, *as, p + ".args", "an object of args goes here: {\"NAME\": {\"type\": ...}}"), "";
      for (const auto& [an, spec] : as->fields) {
        const std::string q = p + ".args." + an;
        if (!good_name(an, false)) return bad(Code::MOL1101, spec, q, "`" + an + "` isn't an arg's name: lower-case letters and digits, joined by _ or -"), "";
        if (!only(spec, q, {"type", "min", "max", "enum", "optional", "description"})) return "";
        const LJ* type = text(spec, "type", q, true);
        if (type == nullptr) return "";
        Arg arg;
        arg.type = type->text;
        if (arg.type != "number" && arg.type != "integer" && arg.type != "boolean" && arg.type != "id" && arg.type != "string")
          return bad(Code::MOL1101, *type, q + ".type", "`" + arg.type + "` isn't an arg type: number, integer, boolean, id or string"), "";
        for (const char* side : {"min", "max"}) {
          const LJ* m = spec.find(side);
          if (m == nullptr) continue;
          if (arg.type != "number" && arg.type != "integer") return bad(Code::MOL1101, *m, q + "." + side, "only a number or integer arg has a " + std::string(side)), "";
          if (m->kind != LJ::Num || (arg.type == "integer" && !whole_of(*m))) return bad(Code::MOL1101, *m, q + "." + side, arg.type == "integer" ? "a whole number goes here" : "a number goes here"), "";
          (side[1] == 'i' ? arg.lo : arg.hi) = num_of(*m);
          (side[1] == 'i' ? arg.ranged_lo : arg.ranged_hi) = true;
        }
        if (arg.ranged_lo && arg.ranged_hi && arg.lo > arg.hi) return bad(Code::MOL1105, spec, q, "its min is more than its max"), "";
        if (const LJ* e = spec.find("enum")) {
          if (arg.type != "string") return bad(Code::MOL1101, *e, q + ".enum", "only a string arg takes an enum"), "";
          if (e->kind != LJ::Arr || e->items.empty() || e->items.size() > 64) return bad(Code::MOL1101, *e, q + ".enum", "1 to 64 strings go here"), "";
          for (const LJ& w : e->items) {
            if (w.kind != LJ::Str || !good_name(w.text, true)) return bad(Code::MOL1101, w, q + ".enum", "each is a name: lower-case letters and digits, joined by _ - or ."), "";
            arg.words.push_back(w.text);
          }
        } else if (arg.type == "string") {
          return bad(Code::MOL1101, spec, q + ".enum", "a string arg needs an enum: the play app takes only the words it names"), "";
        }
        if (const LJ* opt = spec.find("optional"); opt != nullptr && opt->kind != LJ::Bool) return bad(Code::MOL1101, *opt, q + ".optional", "true or false"), "";
        if (const LJ* d = spec.find("description"); d != nullptr && d->kind != LJ::Str) return bad(Code::MOL1101, *d, q + ".description", "a string goes here"), "";
        args[an] = arg;
        LJ kept = spec;
        kept.fields.erase(std::remove_if(kept.fields.begin(), kept.fields.end(), [](const auto& f) { return f.first == "description"; }), kept.fields.end());
        args_json += std::string(args_json.size() > 1 ? "," : "") + json_string(an) + ":" + compact(kept);
      }
    }
    const LJ* run = array(c, "run", p, true, 1, 8);
    if (run == nullptr) return "";
    std::string ops;
    for (size_t i = 0; i < run->items.size(); i += 1) {
      const std::string o = op(run->items[i], p + ".run[" + std::to_string(i) + "]", args);
      if (o.empty()) return "";
      ops += (ops.empty() ? "" : ",") + o;
    }
    return "{\"id\":" + json_string(id->text) + ",\"title\":" + json_string(title->text) + ",\"args\":" + args_json + "},\"run\":[" + ops + "]}";
  }

  // An inspector: checked here; `molten ext inspect` says what to draw.
  std::string inspector(const LJ& i, const std::string& p) {
    if (!only(i, p, {"kind", "title", "feed", "fields"})) return "";
    const LJ* kd = i.find("kind");
    if (kd == nullptr) return bad(Code::MOL1101, i, p + ".kind", "needed, and missing"), "";
    const GOwner* o = owner(*kd, p + ".kind", false);
    if (o == nullptr) return "";
    const LJ* title = text(i, "title", p, false);
    const LJ* fd = text(i, "feed", p, false);
    if (fd != nullptr && feed_kind[fd->text] != o->name) return bad(Code::MOL1103, *fd, p + ".feed", "this extension has no column feed of " + o->name + " called " + fd->text), "";
    const LJ* fields = array(i, "fields", p, true, 1, 64);
    if (fields == nullptr) return "";
    for (size_t k = 0; k < fields->items.size(); k += 1) {
      const LJ& f = fields->items[k];
      const std::string q = p + ".fields[" + std::to_string(k) + "]";
      if (f.kind != LJ::Obj) return bad(Code::MOL1101, f, q, "an object goes here: {\"field\": NAME} or {\"tunable\": KEY}"), "";
      if ((f.find("field") == nullptr) == (f.find("tunable") == nullptr)) return bad(Code::MOL1101, f, q, "names a field or a tunable"), "";
      if (const LJ* l = f.find("label"); l != nullptr && l->kind != LJ::Str) return bad(Code::MOL1101, *l, q + ".label", "a string goes here"), "";
      if (const LJ* t = f.find("tunable")) {
        if (!only(f, q, {"tunable", "label"})) return "";
        if (t->kind != LJ::Str) return bad(Code::MOL1101, *t, q + ".tunable", "a tunable's key goes here"), "";
        load_tunables(g);
        if (!g.tune_why.empty()) return bad(Code::MOL1103, *t, q + ".tunable", g.tune_why), "";
        if (std::none_of(g.tunables.begin(), g.tunables.end(), [&](const GTunable& x) { return x.key == t->text || x.name == t->text; })) return bad(Code::MOL1103, *t, q + ".tunable", "the game has no tunable " + t->text + ": `molten ext list` lists them"), "";
        continue;
      }
      if (!only(f, q, {"field", "label", "range"})) return "";
      const GField* gf = field(*o, *f.find("field"), q + ".field", false);
      if (gf == nullptr) return "";
      if (const LJ* r = f.find("range")) {
        if (r->kind != LJ::Arr || r->items.size() != 2 || r->items[0].kind != LJ::Num || r->items[1].kind != LJ::Num) return bad(Code::MOL1101, *r, q + ".range", "two numbers go here: [low, high]"), "";
        if (!number_type(gf->type)) return bad(Code::MOL1103, *r, q + ".range", o->name + "." + gf->name + " is " + gf->type + ": only a number has a range"), "";
        const double lo = num_of(r->items[0]), hi = num_of(r->items[1]);
        double tlo = 0, thi = 0;
        if (lo > hi) return bad(Code::MOL1105, *r, q + ".range", "its low is more than its high"), "";
        if (int_type(gf->type, tlo, thi) && (lo < tlo || hi > thi)) return bad(Code::MOL1105, *r, q + ".range", "[" + r->items[0].text + ", " + r->items[1].text + "] is outside what " + gf->type + " holds, " + number_text(tlo) + ".." + number_text(thi)), "";
      }
    }
    (void)title;
    return "ok";
  }
};

// A manifest read: its id and its engine object, or the problem that stops it.
struct Manifest {
  std::string path, folder, id;
  LJ root;
  const LJ* engine = nullptr;
};

bool read_manifest(const std::string& at, Manifest& m, std::vector<Problem>& problems) {
  fs::path p(at);
  std::error_code ec;
  if (fs::is_directory(p, ec)) p /= "keel-extension.json";
  m.path = p.lexically_normal().string(), m.folder = p.parent_path().string();
  bool ok = false;
  const std::string text = read_file(m.path, &ok);
  if (!ok) return problems.push_back({Code::MOL1101, 1, "", "can't read " + m.path + ": an extension is a folder with a keel-extension.json"}), false;
  std::string why;
  int line = 1;
  if (!parse_strict(text, m.root, why, line)) return problems.push_back({Code::MOL1101, line, "", "the manifest isn't JSON: " + why}), false;
  if (m.root.kind != LJ::Obj) return problems.push_back({Code::MOL1101, m.root.line, "", "a manifest is a JSON object"}), false;
  const LJ* id = m.root.find("id");
  if (id == nullptr || id->kind != LJ::Str || id->text.empty()) return problems.push_back({Code::MOL1101, id != nullptr ? id->line : 1, "id", "id: the extension's id, a string, is needed (the editor's rules for it are Core's)"}), false;
  m.id = id->text;
  m.engine = m.root.find("engine");
  if (m.engine == nullptr) return problems.push_back({Code::MOL1101, 1, "engine", "engine: this manifest has no engine object, so nothing in it is the game's: add one, or leave molten out of it"}), false;
  if (m.engine->kind != LJ::Obj) return problems.push_back({Code::MOL1101, m.engine->line, "engine", "engine: an object goes here"}), false;
  const LJ* api = m.engine->find("api");
  if (api == nullptr) return problems.push_back({Code::MOL1101, m.engine->line, "engine.api", std::string("engine.api: needed, and missing: \"") + kExtApi + "\""}), false;
  if (api->kind != LJ::Str || api->text != kExtApi)
    return problems.push_back({Code::MOL1102, api->line, "engine.api", "engine.api: this molten plays " + std::string(kExtApi) + ", and the manifest is written for " + (api->kind == LJ::Str ? api->text : compact(*api)) + ": a manifest names the one version it was written to"}), false;
  return true;
}

// The game a manifest is checked against: --entry, else its engine.game beside it.
std::string game_of(const Manifest& m, const std::string& entry, std::vector<Problem>& problems) {
  if (!entry.empty()) return entry;
  const LJ* game = m.engine->find("game");
  if (game == nullptr) return problems.push_back({Code::MOL1101, m.engine->line, "engine.game", "engine.game: no game to check it against: add \"game\", the entry beside the manifest, or pass --entry"}), "";
  if (game->kind != LJ::Str) return problems.push_back({Code::MOL1101, game->line, "engine.game", "engine.game: the game's entry, a path from the manifest's folder"}), "";
  return (fs::path(m.folder) / game->text).lexically_normal().string();
}

// Checks one manifest's engine object, adds it to the plan, and gives its resolved JSON ("" on a problem).
std::string check_engine(const Manifest& m, Facts& g, Plan& plan, std::vector<Problem>& problems) {
  Ck ck{g, plan, problems, m.id, {}, {}, {}, {}};
  const LJ& e = *m.engine;
  if (!ck.only(e, "engine", {"api", "game", "feeds", "views", "commands", "inspectors"})) return "";
  if (!plan.ids.insert(m.id).second) return problems.push_back({Code::MOL1106, m.root.find("id")->line, "id", "id: " + m.id + " is in this build twice"}), "";
  std::string feeds, views, commands;
  int inspectors = 0;
  if (const LJ* list = ck.array(e, "feeds", "engine", false, 0, 64)) {
    for (size_t i = 0; i < list->items.size(); i += 1) {
      const std::string f = ck.feed(list->items[i], "engine.feeds[" + std::to_string(i) + "]");
      if (f.empty()) return "";
      feeds += (feeds.empty() ? "" : ",") + f;
    }
  }
  if (const LJ* list = ck.array(e, "views", "engine", false, 0, 64)) {
    for (size_t i = 0; i < list->items.size(); i += 1) {
      const std::string v = ck.view(list->items[i], "engine.views[" + std::to_string(i) + "]");
      if (v.empty()) return "";
      views += (views.empty() ? "" : ",") + v;
    }
  }
  if (const LJ* list = ck.array(e, "commands", "engine", false, 0, 64)) {
    for (size_t i = 0; i < list->items.size(); i += 1) {
      const std::string c = ck.command(list->items[i], "engine.commands[" + std::to_string(i) + "]");
      if (c.empty()) return "";
      commands += (commands.empty() ? "" : ",") + c;
    }
  }
  if (const LJ* list = ck.array(e, "inspectors", "engine", false, 0, 64)) {
    for (size_t i = 0; i < list->items.size(); i += 1) {
      if (ck.inspector(list->items[i], "engine.inspectors[" + std::to_string(i) + "]").empty()) return "";
      inspectors += 1;
    }
  }
  for (const char* k : {"feeds", "views", "commands", "inspectors"}) {
    if (e.find(k) != nullptr && e.find(k)->kind != LJ::Arr) return "";
  }
  if (!problems.empty()) return "";
  return "{\"id\":" + json_string(m.id) + ",\"feeds\":[" + feeds + "],\"views\":[" + views + "],\"commands\":[" + commands + "],\"inspectors\":" + std::to_string(inspectors) + "}";
}

std::string problem_json(const Problem& p, const std::string& file) {
  Diagnostic d{p.code, Span{0, p.line, 1, p.line, 1}, p.message};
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
      const CatalogEntry& c = catalog_entry(p.code);
      std::printf("%s:%d:1: %s: %s\n  why: %s\n  fix: %s\n", file.c_str(), p.line, c.name, p.message.c_str(), c.why, c.fix);
    }
  }
  return 1;
}

// ------------------------------------------------------------------ the C++ a play build carries
std::string header_of(const Plan& plan, const std::string& plan_json) {
  std::string out =
      "// molten_ext_link.hpp: keel-editor-ext@1, the editor extensions this play build carries (molten build --play --ext DIR).\n"
      "// Written by molten build --play. Do not edit. It reads the game's tables through the walker and nothing else: no code\n"
      "// of an extension runs here. The host (native/platform/desktop/src/editor_ext.hpp) reads kPlan for its feeds, views and\n"
      "// engine.* commands, and these calls for the values.\n"
      "#pragma once\n#include <array>\n#include <cstring>\n#include <string>\n#include <type_traits>\n#include <vector>\n\nnamespace mol_ext {\n\n";
  // The plan, raw: a delimiter no JSON string holds unescaped.
  out += "inline constexpr const char* kPlan = R\"MOLTENEXT(" + plan_json + ")MOLTENEXT\";\n\n";
  out += "struct Table {\n  const char *name, *module;\n};\ninline constexpr int kTables = " + std::to_string(plan.tables.size()) + ";\ninline constexpr Table kTable[kTables > 0 ? kTables : 1] = {";
  for (size_t i = 0; i < plan.tables.size(); i += 1) out += std::string(i ? ", " : "") + "{" + json_string(plan.tables[i].kind) + ", " + json_string(plan.tables[i].module) + "}";
  if (plan.tables.empty()) out += "{\"\", \"\"}";
  out += "};\nstruct Want {\n  int table;\n  const char* column;\n};\ninline constexpr int kWants = " + std::to_string(plan.wants.size()) + ";\ninline constexpr Want kWant[kWants > 0 ? kWants : 1] = {";
  for (size_t i = 0; i < plan.wants.size(); i += 1) out += std::string(i ? ", " : "") + "{" + std::to_string(plan.wants[i].table) + ", " + json_string(plan.wants[i].column) + "}";
  if (plan.wants.empty()) out += "{0, \"\"}";
  out += "};\n";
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
  template <class C> void column(const char* name, const C& c) {
    if (at < 0) return;
    std::string shown = name;
    if (!shown.empty() && shown.back() == '_') shown.pop_back();
    for (int i = 0; i < kWants; i += 1) {
      if (kWant[i].table != at || shown != kWant[i].column) continue;
      const size_t n = std::min(rows[at], size_t(c.size()));
      cells[i].assign(n, std::string()), nums[i].assign(n, {0, 0, 0}), parts[i].assign(n, 0);
      for (size_t r = 0; r < n; r += 1) {
        typename C::value_type x = c[r];
        mol::to_json(cells[i][r], x);
        parts[i][r] = number(x, nums[i][r]);
      }
    }
  }
};
inline Reader& read() {
  static Reader r;
  return r;
}

}  // namespace mol_ext

// The host's calls (editor_ext.hpp). keel_ext_read walks the tables once; the rest read what it found.
extern "C" const char* keel_ext_plan() { return mol_ext::kPlan; }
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
  load_tunables(g);
  std::string kinds, states;
  for (const GOwner& o : g.owners) {
    std::string fields;
    for (const GField& f : o.fields) {
      fields += std::string(fields.empty() ? "" : ",") + "{\"name\":" + json_string(f.name) + ",\"what\":" + json_string(f.what) + ",\"type\":" + json_string(f.type) + ",\"feed\":" + (f.what != "let" ? "true" : "false") +
                ",\"position\":" + (f.what != "let" && number_type(f.type) ? "true" : "false") + ",\"range\":" + type_range_json(f.type) + "}";
    }
    const std::string one = "{\"name\":" + json_string(o.name) + ",\"module\":" + json_string(o.module) + ",\"key\":" + (o.key.empty() ? "null" : json_string(o.key)) +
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
         ",\"linkWords\":[\"?\",\"sel\",\"objects\",\"cam\",\"cams\",\"edit\",\"C\",\"P\",\"record\",\"seed\",\"S\",\"L\",\"level\",\"v\",\"g\",\"ui\",\"feed\",\"view\",\"engine\",\"k\",\"c\",\"s\",\"p\",\"n\",\"d\",\"w\",\"l\"]" +
         ",\"lines\":[" + lines + "]}\n";
}

// What the editor draws for a kind: each extension's inspector of it, field by field.
std::string inspect_json(Facts& g, const GOwner& o, const std::vector<Manifest>& ms) {
  std::string out;
  for (const Manifest& m : ms) {
    const LJ* list = m.engine->find("inspectors");
    std::map<std::string, std::set<std::string>> feed_fields;
    if (const LJ* feeds = m.engine->find("feeds")) {
      for (const LJ& f : feeds->items) {
        const LJ* c = f.find("column");
        const LJ* n = f.find("name");
        if (c == nullptr || n == nullptr || c->find("kind") == nullptr || c->find("kind")->text != o.name) continue;
        for (const LJ& x : c->find("fields")->items) feed_fields[n->text].insert(x.text);
      }
    }
    for (const LJ& ins : list != nullptr ? list->items : std::vector<LJ>{}) {
      if (ins.find("kind")->text != o.name) continue;
      const LJ* feed = ins.find("feed");
      std::string fields;
      for (const LJ& f : ins.find("fields")->items) {
        const LJ* label = f.find("label");
        std::string one;
        if (const LJ* t = f.find("tunable")) {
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
          if (const LJ* r = f.find("range")) range = "{\"low\":" + r->items[0].text + ",\"high\":" + r->items[1].text + ",\"from\":\"extension\"}";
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
      const LJ* title = ins.find("title");
      out += std::string(out.empty() ? "\n" : ",\n") + "{\"extension\":" + json_string(m.id) + ",\"title\":" + json_string(title != nullptr ? title->text : o.name) + ",\"feed\":" + (feed != nullptr ? json_string(feed->text) : "null") +
             ",\"fields\":[" + fields + "]}";
    }
  }
  const std::string id = o.what == "state" ? o.name : o.key.empty() ? o.name + "@ROW" : o.name + "#KEY";
  return "{\"api\":\"keel-editor-ext@1\",\"entry\":" + json_string(g.entry) + ",\"kind\":" + json_string(o.name) + ",\"what\":" + json_string(o.what) + ",\"id\":" + json_string(id) + ",\"inspectors\":[" + out + "]}\n";
}

}  // namespace

ExtBuild ext_build(const std::string& entry, const std::vector<std::string>& exts, bool json) {
  ExtBuild out;
  if (exts.empty()) return out;
  Facts g;
  Items items;
  if (!load_facts(entry, g, items)) {
    report(items, json, "error", false);
    out.failed = true;
    return out;
  }
  Plan plan;
  for (const std::string& at : exts) {
    Manifest m;
    std::vector<Problem> problems;
    std::string resolved;
    if (read_manifest(at, m, problems)) resolved = check_engine(m, g, plan, problems);
    if (!problems.empty() || resolved.empty()) {
      report_problems(problems, m.path.empty() ? at : m.path, json);
      out.failed = true;
      return out;
    }
    plan.exts.push_back(resolved);
  }
  out.plan = plan.json(fs::path(entry).filename().string());
  out.header = header_of(plan, out.plan);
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
    Plan plan;
    const std::string resolved = check_engine(m, g, plan, problems);
    if (!problems.empty() || resolved.empty()) return report_problems(problems, m.path, a.json);
    plan.exts.push_back(resolved);
    if (a.json) std::printf("{\"ok\":true,\"api\":\"keel-editor-ext@1\",\"manifest\":%s,\"extension\":%s,\"game\":%s,\"plan\":%s,\"diagnostics\":[]}\n", json_string(m.path).c_str(), json_string(m.id).c_str(), json_string(entry).c_str(),
                           plan.json(fs::path(entry).filename().string()).c_str());
    else std::printf("%s: %s checks against %s\n", m.path.c_str(), m.id.c_str(), entry.c_str());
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
    Plan plan;
    for (const std::string& at : a.exts) {
      Manifest m;
      std::vector<Problem> problems;
      if (read_manifest(at, m, problems)) check_engine(m, g, plan, problems);
      if (!problems.empty()) return report_problems(problems, m.path.empty() ? at : m.path, a.json);
      ms.push_back(std::move(m));
    }
    load_tunables(g);
    // A manifest's LJ lives in the vector now: find its engine again.
    for (Manifest& m : ms) m.engine = m.root.find("engine");
    const std::string out = inspect_json(g, *o, ms);
    if (a.json) std::fputs(out.c_str(), stdout);
    else std::printf("%s", out.c_str());
    return 0;
  }
  return usage("ext takes check DIR|MANIFEST [--entry E], list ENTRY, or inspect ENTRY KIND --ext DIR", a.json);
}

}  // namespace molten
