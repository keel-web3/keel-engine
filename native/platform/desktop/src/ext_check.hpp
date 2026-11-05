// keel-editor-ext@1's checker (M19): one copy, shared. molten (compiler/src/ext.cpp) checks a manifest with it for
// `molten ext check` and `molten build --play --ext`, and a play app's host (editor_ext.hpp) checks one with it for
// `ext load PATH`, so a manifest is refused the same way, with the same code and field, wherever it's read. It knows the
// game only as Facts: its kinds and states with their fields, its tunables, cameras, generators and placed things.
// molten makes them from the source; a play build carries them as JSON (keel_ext_facts) for the host. Only the standard
// library here: no molten, no SDL.
#pragma once
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace keel_ext {

inline constexpr const char* kExtApi = "keel-editor-ext@1";

/** A JSON value with the line it starts on: what a manifest is read into, so a problem says where. */
struct J {
  J() noexcept;
  J(const J&);
  J(J&&) noexcept;
  J& operator=(const J&);
  J& operator=(J&&) noexcept;
  ~J();

  enum Kind { Null, Bool, Num, Str, Arr, Obj } kind = Null;
  bool yes = false;
  std::string text;  // A string, or a number as spelled.
  std::vector<J> items;
  std::vector<std::pair<std::string, J>> fields;
  int line = 1;
  const J* find(const std::string& name) const;
};

// Complete J before instantiating the recursive object fields (libstdc++).
inline J::J() noexcept = default;
inline J::J(const J&) = default;
inline J::J(J&&) noexcept = default;
inline J& J::operator=(const J&) = default;
inline J& J::operator=(J&&) noexcept = default;
inline J::~J() = default;
inline const J* J::find(const std::string& name) const {
  for (const auto& [k, v] : fields) {
    if (k == name) return &v;
  }
  return nullptr;
}

inline std::string quote(const std::string& s) {
  std::string o = "\"";
  for (unsigned char c : s) {
    if (c == '"' || c == '\\') o += '\\', o += char(c);
    else if (c == '\n') o += "\\n";
    else if (c == '\r') o += "\\r";
    else if (c == '\t') o += "\\t";
    else if (c < 0x20) {
      char b[8];
      std::snprintf(b, sizeof b, "\\u%04x", c);
      o += b;
    } else o += char(c);
  }
  return o + "\"";
}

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
  bool value(J& out, int depth) {
    ws();
    out.line = line;
    if (depth > 48) return fail("it's nested too deep");
    if (i >= s.size()) return fail("the text ends where a value should be");
    const char c = s[i];
    if (c == '{' || c == '[') {
      const bool obj = c == '{';
      out.kind = obj ? J::Obj : J::Arr;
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
          J v;
          if (!value(v, depth + 1)) return false;
          out.fields.emplace_back(name, std::move(v));
        } else {
          J v;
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
    if (c == '"') return out.kind = J::Str, str(out.text);
    for (const char* word : {"true", "false", "null"}) {
      if (s.compare(i, std::strlen(word), word) == 0) {
        out.kind = word[0] == 'n' ? J::Null : J::Bool, out.yes = word[0] == 't';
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
    out.kind = J::Num, out.text = s.substr(from, i - from);
    return true;
  }
};

inline bool parse_strict(const std::string& text, J& out, std::string& why, int& line) {
  Parser p{text, 0, 1, {}, 1};
  if (!p.value(out, 0)) return why = p.why, line = p.why_line, false;
  p.ws();
  if (p.i != text.size()) return why = "there's more after the JSON value", line = p.line, false;
  return true;
}

inline double num_of(const J& v) { return std::strtod(v.text.c_str(), nullptr); }
inline bool whole_of(const J& v) { return v.kind == J::Num && v.text.find_first_of(".eE") == std::string::npos; }
// Compact JSON, with no spaces: what the host reads, and what the editor gets back.
inline std::string compact(const J& v) {
  switch (v.kind) {
    case J::Null: return "null";
    case J::Bool: return v.yes ? "true" : "false";
    case J::Num: return v.text;
    case J::Str: return quote(v.text);
    case J::Arr: {
      std::string out;
      for (const J& x : v.items) out += (out.empty() ? "" : ",") + compact(x);
      return "[" + out + "]";
    }
    case J::Obj: {
      std::string out;
      for (const auto& [k, x] : v.fields) out += (out.empty() ? "" : ",") + quote(k) + ":" + compact(x);
      return "{" + out + "}";
    }
  }
  return "null";
}
inline std::string number_text(double v) {
  char b[40];
  std::snprintf(b, sizeof b, "%.17g", v);
  return b;
}

// What an `engine.NAME` can't be called: the link's own words. ui is M17's, kit M18's; ext is the live load's.
inline const std::set<std::string>& link_words() {
  static const std::set<std::string> words = {"?", "sel", "objects", "cam", "cams", "edit", "c", "p", "record", "seed", "s", "l", "level", "v", "g", "ui", "kit", "feed", "view", "engine", "ext", "k", "n", "d", "w"};
  return words;
}
inline constexpr const char* kLinkWordList = "? sel objects cam cams edit C P record seed S L level v g ui kit feed view engine ext (and k c s p n d w l)";

// ------------------------------------------------------------------ the game, as an extension sees it
struct GField {
  std::string name, what, type;  // what: key, in, var or let
};
struct GOwner {
  std::string name, module, what, key;  // what: kind or state; key: the key column, empty for none
  std::vector<GField> fields;
  std::string from;  // a derived kind's or state's base (M21), empty for none: its fields are already the expanded ones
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

/** The game: what a check reads, and what a play build's columns are. A column is a kind's or state's key, in or var
 * field (a let isn't kept), numbered across the owners in order: the same numbers in molten and in the play build. */
struct Facts {
  std::string entry;
  std::vector<GOwner> owners;
  std::vector<GTunable> tunables;
  std::string tune_why;
  std::function<void(Facts&)> tunables_from;  // molten reads them only when a check needs them
  std::vector<std::string> cameras, camera_json, gens, gen_json, things;
  bool level = false;
  void need() {
    if (tunables_from) std::exchange(tunables_from, nullptr)(*this);
  }
  const GOwner* owner(const std::string& n) const {
    for (const GOwner& o : owners) {
      if (o.name == n) return &o;
    }
    return nullptr;
  }
  int owner_index(const GOwner& o) const { return int(&o - owners.data()); }
  /** The column of owner t's field, or -1 (a let, or none). */
  int column(int t, const std::string& name) const {
    int n = 0;
    for (std::size_t i = 0; i < owners.size(); i += 1) {
      for (const GField& f : owners[i].fields) {
        if (f.what == "let") continue;
        if (int(i) == t && f.name == name) return n;
        n += 1;
      }
    }
    return -1;
  }
  /** Every table and every column, as a plan lists them. */
  std::string tables_json() const {
    std::string out;
    for (std::size_t i = 0; i < owners.size(); i += 1)
      out += std::string(i ? "," : "") + "{\"kind\":" + quote(owners[i].name) + ",\"module\":" + quote(owners[i].module) + ",\"state\":" + (owners[i].what == "state" ? "true" : "false") +
             ",\"key\":" + std::to_string(owners[i].key.empty() ? -1 : column(int(i), owners[i].key)) + "}";
    return "[" + out + "]";
  }
  std::string wants_json() const {
    std::string out;
    for (std::size_t i = 0; i < owners.size(); i += 1) {
      for (const GField& f : owners[i].fields) {
        if (f.what != "let") out += std::string(out.empty() ? "" : ",") + "{\"table\":" + std::to_string(i) + ",\"column\":" + quote(f.name) + "}";
      }
    }
    return "[" + out + "]";
  }
};

inline bool int_type(const std::string& t, double& lo, double& hi) {
  static const std::map<std::string, std::pair<double, double>> ranges = {
      {"u8", {0, 255}}, {"u16", {0, 65535}}, {"u32", {0, 4294967295.0}}, {"u64", {0, 18446744073709551615.0}}, {"i8", {-128, 127}}, {"i16", {-32768, 32767}},
      {"i32", {-2147483648.0, 2147483647.0}}, {"i64", {-9223372036854775808.0, 9223372036854775807.0}}, {"bool", {0, 1}}};
  auto it = ranges.find(t);
  if (it == ranges.end()) return false;
  lo = it->second.first, hi = it->second.second;
  return true;
}
inline bool number_type(const std::string& t) {
  double lo = 0, hi = 0;
  return (int_type(t, lo, hi) && t != "bool") || t == "f32" || t == "f64" || t == "num" || t == "int" || t == "real" || t == "q4" || t == "q8";
}
inline std::string type_range_json(const std::string& t) {
  double lo = 0, hi = 0;
  if (!int_type(t, lo, hi) || t == "bool") return "null";
  return "{\"low\":" + number_text(lo) + ",\"high\":" + number_text(hi) + ",\"from\":\"type\"}";
}

/** The facts as a play build carries them (keel_ext_facts), and back. */
// What a play build carries of the game. Never its entry's path: a build's bytes don't depend on where the game is.
inline std::string facts_json(Facts& g) {
  g.need();
  std::string owners, tunables, cams, gens, things;
  for (const GOwner& o : g.owners) {
    std::string fields;
    for (const GField& f : o.fields) fields += std::string(fields.empty() ? "" : ",") + "[" + quote(f.name) + "," + quote(f.what) + "," + quote(f.type) + "]";
    owners += std::string(owners.empty() ? "" : ",") + "{\"name\":" + quote(o.name) + ",\"module\":" + quote(o.module) + ",\"what\":" + quote(o.what) + ",\"key\":" + quote(o.key) + ",\"fields\":[" + fields + "]}";
  }
  for (const GTunable& t : g.tunables)
    tunables += std::string(tunables.empty() ? "" : ",") + "{\"key\":" + quote(t.key) + ",\"name\":" + quote(t.name) + ",\"type\":" + quote(t.type) + ",\"value\":" + t.value + ",\"range\":" + t.range + ",\"why\":" + quote(t.why) + "}";
  for (const std::string& c : g.cameras) cams += std::string(cams.empty() ? "" : ",") + quote(c);
  for (const std::string& x : g.gens) gens += std::string(gens.empty() ? "" : ",") + quote(x);
  for (const std::string& x : g.things) things += std::string(things.empty() ? "" : ",") + quote(x);
  return std::string("{\"api\":\"keel-editor-ext@1\",\"level\":") + (g.level ? "true" : "false") + ",\"owners\":[" + owners + "],\"tunables\":[" + tunables + "],\"tunablesWhy\":" + quote(g.tune_why) +
         ",\"cameras\":[" + cams + "],\"gens\":[" + gens + "],\"things\":[" + things + "]}";
}
inline bool facts_from_json(const std::string& text, Facts& g) {
  J j;
  std::string why;
  int line = 1;
  if (!parse_strict(text, j, why, line) || j.kind != J::Obj) return false;
  const auto str = [](const J* v) { return v != nullptr && v->kind == J::Str ? v->text : std::string(); };
  g = Facts{};
  g.level = j.find("level") != nullptr && j.find("level")->yes;
  g.tune_why = str(j.find("tunablesWhy"));
  if (const J* os = j.find("owners")) {
    for (const J& o : os->items) {
      GOwner x{str(o.find("name")), str(o.find("module")), str(o.find("what")), str(o.find("key")), {}, {}};
      if (const J* fs = o.find("fields")) {
        for (const J& f : fs->items) {
          if (f.items.size() == 3) x.fields.push_back({f.items[0].text, f.items[1].text, f.items[2].text});
        }
      }
      g.owners.push_back(std::move(x));
    }
  }
  if (const J* ts = j.find("tunables")) {
    for (const J& t : ts->items) {
      GTunable x;
      x.key = str(t.find("key")), x.name = str(t.find("name")), x.type = str(t.find("type")), x.why = str(t.find("why"));
      if (const J* v = t.find("value")) x.value = compact(*v);
      if (const J* r = t.find("range"); r != nullptr && r->kind == J::Obj) {
        x.range = compact(*r), x.ranged = true;
        if (const J* lo = r->find("low")) x.low = num_of(*lo);
        if (const J* hi = r->find("high")) x.high = num_of(*hi);
      }
      g.tunables.push_back(std::move(x));
    }
  }
  if (const J* list = j.find("cameras")) for (const J& x : list->items) g.cameras.push_back(x.text);
  if (const J* list = j.find("gens")) for (const J& x : list->items) g.gens.push_back(x.text);
  if (const J* list = j.find("things")) for (const J& x : list->items) g.things.push_back(x.text);
  return true;
}

// ------------------------------------------------------------------ the plan a build plays by
/** Which extension has each name in one build (or one play app), and how the checker numbers tables and columns. */
struct Plan {
  Facts& g;
  std::map<std::string, std::string> feeds, views, commands;  // Name: the extension that has it.
  std::set<std::string> ids;
  int table(const GOwner& o) const { return g.owner_index(o); }
  int want(int t, const std::string& column) const { return g.column(t, column); }
  /** Lets an extension go: its names are free again. */
  void release(const std::string& ext) {
    ids.erase(ext);
    for (auto* m : {&feeds, &views, &commands}) {
      for (auto it = m->begin(); it != m->end();) it = it->second == ext ? m->erase(it) : std::next(it);
    }
  }
  std::string json(const std::string& entry, const std::vector<std::string>& exts) const {
    std::string list;
    for (std::size_t i = 0; i < exts.size(); i += 1) list += std::string(i ? "," : "") + exts[i];
    return "{\"api\":\"keel-editor-ext@1\",\"entry\":" + quote(entry) + ",\"tables\":" + g.tables_json() + ",\"wants\":" + g.wants_json() + ",\"extensions\":[" + list + "]}";
  }
};

// ------------------------------------------------------------------ the check
struct Problem {
  std::string code;  // MOL1101 to MOL1106
  int line;
  std::string field, message;
};

inline bool good_name(const std::string& n, bool dots) {
  if (n.empty() || n.size() > 64) return false;
  const auto in = [&](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || (dots && c == '.'); };
  for (char c : n) {
    if (!in(c)) return false;
  }
  return std::isalnum(static_cast<unsigned char>(n.front())) && std::isalnum(static_cast<unsigned char>(n.back()));
}

inline int colour_of(const std::string& s) {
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

  void bad(const char* c, const J& at, const std::string& path, const std::string& message) { out.push_back({c, at.line, path, path + ": " + message}); }
  bool only(const J& o, const std::string& path, std::initializer_list<const char*> keys) {
    if (o.kind != J::Obj) return bad("MOL1101", o, path, "an object goes here"), false;
    bool ok = true;
    std::string all;
    for (const char* k : keys) all += std::string(all.empty() ? "" : ", ") + k;
    for (const auto& [k, v] : o.fields) {
      if (std::none_of(keys.begin(), keys.end(), [&](const char* x) { return k == x; })) bad("MOL1101", v, path + "." + k, "unknown field: this one takes " + all), ok = false;
    }
    return ok;
  }
  const J* text(const J& o, const char* k, const std::string& path, bool need) {
    const J* v = o.find(k);
    if (v == nullptr) {
      if (need) bad("MOL1101", o, path + "." + k, "needed, and missing");
      return nullptr;
    }
    if (v->kind != J::Str) return bad("MOL1101", *v, path + "." + k, "a string goes here"), nullptr;
    return v;
  }
  const J* array(const J& o, const char* k, const std::string& path, bool need, size_t lo, size_t hi) {
    const J* v = o.find(k);
    if (v == nullptr) {
      if (need) bad("MOL1101", o, path + "." + k, "needed, and missing");
      return nullptr;
    }
    if (v->kind != J::Arr) return bad("MOL1101", *v, path + "." + k, "an array goes here"), nullptr;
    if (v->items.size() < lo || v->items.size() > hi)
      return bad("MOL1101", *v, path + "." + k, "takes " + std::to_string(lo) + (hi == lo ? "" : " to " + std::to_string(hi)) + " items, not " + std::to_string(v->items.size())), nullptr;
    return v;
  }
  // A kind or state of the game, by name.
  const GOwner* owner(const J& v, const std::string& path, bool kind_only) {
    if (v.kind != J::Str) return bad("MOL1101", v, path, "a kind's name goes here, as a string"), nullptr;
    const GOwner* o = g.owner(v.text);
    if (o == nullptr) {
      std::string names;
      for (const GOwner& x : g.owners) names += (names.empty() ? "" : ", ") + x.name;
      return bad("MOL1103", v, path, "the game has no kind or state called " + v.text + ": it has " + (names.empty() ? "none" : names)), nullptr;
    }
    if (kind_only && o->what != "kind") return bad("MOL1103", v, path, v.text + " is a state, and this takes a kind"), nullptr;
    return o;
  }
  const GField* field(const GOwner& o, const J& v, const std::string& path, bool number) {
    if (v.kind != J::Str) return bad("MOL1101", v, path, "a field's name goes here, as a string"), nullptr;
    const GField* f = o.field(v.text);
    if (f == nullptr) {
      std::string names;
      for (const GField& x : o.fields) names += (names.empty() ? "" : ", ") + x.name;
      return bad("MOL1103", v, path, o.name + " has no field " + v.text + ": it has " + (names.empty() ? "none" : names)), nullptr;
    }
    if (f->what == "let") return bad("MOL1103", v, path, o.name + "." + f->name + " is a let, worked out and not kept: name a key, in or var"), nullptr;
    if (number && !number_type(f->type)) return bad("MOL1103", v, path, o.name + "." + f->name + " is " + f->type + ", and this takes a number"), nullptr;
    return f;
  }
  // A name every feed, view and command has: the right form, once here, and once in the whole build.
  bool named(const J& at, const std::string& path, const std::string& name, std::map<std::string, std::string>& build, std::set<std::string>* here, const char* what, bool dots) {
    if (!good_name(name, dots)) return bad("MOL1101", at, path, "`" + name + "` isn't a name: lower-case letters and digits, joined by _ or -" + (dots ? std::string(" or .") : std::string()) + ", up to 64"), false;
    if (here != nullptr && !here->insert(name).second) return bad("MOL1101", at, path, std::string("this extension has two ") + what + "s called " + name), false;
    if (auto it = build.find(name); it != build.end() && it->second != ext) return bad("MOL1106", at, path, std::string("the ") + what + " " + name + " is " + it->second + "'s too: each " + what + " has one owner in a build"), false;
    build[name] = ext;
    return true;
  }

  std::string feed(const J& f, const std::string& p) {
    if (!only(f, p, {"name", "title", "every", "value", "column", "count", "profile"})) return "";
    const J* name = text(f, "name", p, true);
    const J* title = text(f, "title", p, false);
    if (name == nullptr || !named(*name, p + ".name", name->text, plan.feeds, &feeds, "feed", true)) return "";
    long long every = 1;
    if (const J* e = f.find("every")) {
      if (!whole_of(*e)) return bad("MOL1101", *e, p + ".every", "a whole number of frames goes here"), "";
      every = std::atoll(e->text.c_str());
      if (every < 1 || every > 3600) return bad("MOL1105", *e, p + ".every", "takes 1 to 3600 frames, not " + e->text), "";
    }
    int sources = 0;
    for (const char* s : {"value", "column", "count", "profile"}) sources += f.find(s) != nullptr;
    if (sources != 1) return bad("MOL1101", f, p, "a feed has one source: value, column or count"), "";
    std::string out = "{\"name\":" + quote(name->text) + ",\"title\":" + quote(title != nullptr ? title->text : name->text) + ",\"every\":" + std::to_string(every);
    if (const J* prof = f.find("profile")) return bad("MOL1101", *prof, p + ".profile", "is the profiler's (M28), and keel-editor-ext@1 doesn't take it yet: name a value, column or count"), "";
    if (const J* v = f.find("value")) {
      const std::string q = p + ".value";
      if (!only(*v, q, {"state", "kind", "key", "field"})) return "";
      const J* st = v->find("state");
      const J* kd = v->find("kind");
      if ((st == nullptr) == (kd == nullptr)) return bad("MOL1101", *v, q, "names a state, or a kind with a key"), "";
      const GOwner* o = st != nullptr ? owner(*st, q + ".state", false) : owner(*kd, q + ".kind", true);
      if (o == nullptr) return "";
      if (st != nullptr && o->what != "state") return bad("MOL1103", *st, q + ".state", o->name + " is a kind: name it as kind, with a key"), "";
      const J* key = v->find("key");
      if (st != nullptr && key != nullptr) return bad("MOL1101", *key, q + ".key", "a state has one row and no key"), "";
      if (kd != nullptr && key == nullptr) return bad("MOL1101", *v, q + ".key", "needed, and missing: the key of the row to read"), "";
      if (kd != nullptr && o->key.empty()) return bad("MOL1103", *kd, q + ".kind", o->name + " has no key, so no one row can be named: feed its column"), "";
      if (key != nullptr && key->kind != J::Num && key->kind != J::Str) return bad("MOL1101", *key, q + ".key", "a key is a number or a string"), "";
      const J* fd = v->find("field");
      if (fd == nullptr) return bad("MOL1101", *v, q + ".field", "needed, and missing"), "";
      const GField* gf = field(*o, *fd, q + ".field", false);
      if (gf == nullptr) return "";
      const int t = plan.table(*o);
      out += ",\"source\":\"value\",\"" + o->what + "\":" + quote(o->name) + ",\"field\":" + quote(gf->name) + ",\"type\":" + quote(gf->type) + ",\"table\":" + std::to_string(t) +
             ",\"want\":" + std::to_string(plan.want(t, gf->name)) + ",\"key\":" + (key != nullptr ? quote(key->text) : "null");
    } else if (const J* c = f.find("column")) {
      const std::string q = p + ".column";
      if (!only(*c, q, {"kind", "fields"})) return "";
      const J* kd = c->find("kind");
      if (kd == nullptr) return bad("MOL1101", *c, q + ".kind", "needed, and missing"), "";
      const GOwner* o = owner(*kd, q + ".kind", false);
      const J* fs = array(*c, "fields", q, true, 1, 32);
      if (o == nullptr || fs == nullptr) return "";
      const int t = plan.table(*o);
      std::string fields, wants;
      std::set<std::string> seen;
      for (size_t i = 0; i < fs->items.size(); i += 1) {
        const GField* gf = field(*o, fs->items[i], q + ".fields[" + std::to_string(i) + "]", false);
        if (gf == nullptr) return "";
        if (!seen.insert(gf->name).second) return bad("MOL1101", fs->items[i], q + ".fields[" + std::to_string(i) + "]", gf->name + " is named twice"), "";
        fields += std::string(fields.empty() ? "" : ",") + quote(gf->name);
        wants += std::string(wants.empty() ? "" : ",") + std::to_string(plan.want(t, gf->name));
      }
      feed_kind[name->text] = o->name, feed_fields[name->text] = seen;
      out += ",\"source\":\"rows\",\"" + o->what + "\":" + quote(o->name) + ",\"table\":" + std::to_string(t) + ",\"fields\":[" + fields + "],\"wants\":[" + wants + "]";
    } else if (const J* n = f.find("count")) {
      const std::string q = p + ".count";
      if (!only(*n, q, {"kind"})) return "";
      const J* kd = n->find("kind");
      if (kd == nullptr) return bad("MOL1101", *n, q + ".kind", "needed, and missing"), "";
      const GOwner* o = owner(*kd, q + ".kind", true);
      if (o == nullptr) return "";
      out += ",\"source\":\"count\",\"kind\":" + quote(o->name) + ",\"table\":" + std::to_string(plan.table(*o));
    }
    return out + "}";
  }

  // A point's parts: each a number, or a number field of the kind.
  std::string parts(const J& o, const char* k, const std::string& p, const GOwner* kind, bool need, size_t lo) {
    const J* a = array(o, k, p, need, lo, 3);
    if (a == nullptr) return need ? "" : "[]";
    std::string out;
    for (size_t i = 0; i < a->items.size(); i += 1) {
      const J& x = a->items[i];
      const std::string q = p + "." + k + "[" + std::to_string(i) + "]";
      if (x.kind == J::Num) {
        out += std::string(out.empty() ? "" : ",") + "{\"num\":" + x.text + "}";
      } else if (x.kind == J::Str && kind != nullptr) {
        const GField* f = field(*kind, x, q, true);
        if (f == nullptr) return "";
        out += std::string(out.empty() ? "" : ",") + "{\"want\":" + std::to_string(plan.want(plan.table(*kind), f->name)) + ",\"field\":" + quote(f->name) + "}";
      } else {
        return bad("MOL1101", x, q, kind != nullptr ? "a number, or a number field's name" : "a number"), "";
      }
    }
    return "[" + out + "]";
  }

  std::string shape(const J& s, const std::string& p) {
    if (s.kind != J::Obj) return bad("MOL1101", s, p, "an object goes here"), "";
    const J* kind = text(s, "shape", p, true);
    if (kind == nullptr) return "";
    const std::string k = kind->text;
    bool ok = true;
    if (k == "box") ok = only(s, p, {"shape", "kind", "at", "size", "plane", "space", "colour"});
    else if (k == "line") ok = only(s, p, {"shape", "kind", "at", "by", "plane", "space", "colour"});
    else if (k == "label") ok = only(s, p, {"shape", "kind", "at", "field", "plane", "space", "colour"});
    else if (k == "grid") ok = only(s, p, {"shape", "cell", "from", "to", "plane", "space", "colour"});
    else return bad("MOL1101", *kind, p + ".shape", "`" + k + "` isn't a shape: box, line, label or grid"), "";
    if (!ok) return "";
    const int defaults = k == "box" ? 0x33ddff : k == "line" ? 0xffffff : k == "label" ? 0xffee55 : 0x808080;
    int colour = defaults;
    if (const J* c = text(s, "colour", p, false)) {
      colour = colour_of(c->text);
      if (colour < 0) return bad("MOL1101", *c, p + ".colour", "a colour is #rrggbb"), "";
    } else if (s.find("colour") != nullptr) {
      return "";
    }
    std::string plane = "xy";
    if (const J* pl = text(s, "plane", p, false)) {
      if (pl->text != "xy" && pl->text != "ground") return bad("MOL1101", *pl, p + ".plane", "a plane is xy (x, y, 0, as a camera reads its target) or ground (x, 0, y, as a level lies)"), "";
      plane = pl->text;
    } else if (s.find("plane") != nullptr) {
      return "";
    }
    // The space its numbers are in: a level's (where the game places things: the app's level_to_world puts them in the
    // world), or the world's. A game on a level reads ground shapes in level space unless told otherwise.
    std::string space = g.level && plane == "ground" ? "level" : "world";
    if (const J* sp = text(s, "space", p, false)) {
      if (sp->text != "world" && sp->text != "level") return bad("MOL1101", *sp, p + ".space", "a space is world or level"), "";
      if (sp->text == "level" && !g.level) return bad("MOL1103", *sp, p + ".space", "the game has no level, so nothing is in level space: say world"), "";
      if (sp->text == "level" && plane != "ground") return bad("MOL1101", *sp, p + ".space", "a level lies on the ground plane: level space takes plane ground"), "";
      space = sp->text;
    } else if (s.find("space") != nullptr) {
      return "";
    }
    std::string out = "{\"shape\":" + quote(k) + ",\"plane\":" + quote(plane) + ",\"space\":" + quote(space) + ",\"colour\":" + std::to_string(colour);
    if (k == "grid") {
      const J* cell = s.find("cell");
      if (cell == nullptr || cell->kind != J::Num) return bad("MOL1101", cell != nullptr ? *cell : s, p + ".cell", "the grid's cell, a number, goes here"), "";
      if (!(num_of(*cell) > 0)) return bad("MOL1105", *cell, p + ".cell", "a cell is more than 0"), "";
      const std::string from = parts(s, "from", p, nullptr, true, 2), to = parts(s, "to", p, nullptr, true, 2);
      if (from.empty() || to.empty()) return "";
      const J& a = *s.find("from");
      const J& b = *s.find("to");
      if (a.items.size() != 2 || b.items.size() != 2) return bad("MOL1101", a.items.size() != 2 ? a : b, p + (a.items.size() != 2 ? ".from" : ".to"), "a grid's corner is two numbers"), "";
      for (int i = 0; i < 2; i += 1) {
        const double span = (num_of(b.items[size_t(i)]) - num_of(a.items[size_t(i)])) / num_of(*cell);
        if (!(span > 0) || span > 256) return bad("MOL1105", b, p + ".to", "a grid runs from `from` up to `to`, in 1 to 256 cells each way"), "";
      }
      return out + ",\"cell\":" + cell->text + ",\"from\":" + compact(a) + ",\"to\":" + compact(b) + "}";
    }
    const J* kd = s.find("kind");
    if (kd == nullptr) return bad("MOL1101", s, p + ".kind", "needed, and missing"), "";
    const GOwner* o = owner(*kd, p + ".kind", false);
    if (o == nullptr) return "";
    const int t = plan.table(*o);
    const std::string at = parts(s, "at", p, o, true, 2);
    if (at.empty()) return "";
    out += ",\"kind\":" + quote(o->name) + ",\"table\":" + std::to_string(t) + ",\"at\":" + at;
    if (k == "box") {
      std::string size = "[1,1,1]";
      if (const J* sz = array(s, "size", p, false, 1, 3)) {
        for (const J& x : sz->items) {
          if (x.kind != J::Num) return bad("MOL1101", x, p + ".size", "a box's size is numbers"), "";
          if (!(num_of(x) > 0)) return bad("MOL1105", x, p + ".size", "a box's size is more than 0"), "";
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
      const J* fd = s.find("field");
      if (fd == nullptr) return bad("MOL1101", s, p + ".field", "needed, and missing: the field the label shows"), "";
      const GField* f = field(*o, *fd, p + ".field", false);
      if (f == nullptr) return "";
      out += ",\"field\":" + quote(f->name) + ",\"want\":" + std::to_string(plan.want(t, f->name));
    }
    return out + "}";
  }

  std::string view(const J& v, const std::string& p) {
    if (!only(v, p, {"name", "title", "shapes"})) return "";
    const J* name = text(v, "name", p, true);
    const J* title = text(v, "title", p, false);
    if (name == nullptr || !named(*name, p + ".name", name->text, plan.views, &views, "view", true)) return "";
    const J* shapes = array(v, "shapes", p, true, 1, 64);
    if (shapes == nullptr) return "";
    std::string list;
    for (size_t i = 0; i < shapes->items.size(); i += 1) {
      const std::string s = shape(shapes->items[i], p + ".shapes[" + std::to_string(i) + "]");
      if (s.empty()) return "";
      list += (list.empty() ? "" : ",") + s;
    }
    return "{\"name\":" + quote(name->text) + ",\"title\":" + quote(title != nullptr ? title->text : name->text) + ",\"shapes\":[" + list + "]}";
  }

  // An object id an op names: the forms the Scene's ids take, of something the game has.
  bool id_form(const std::string& id) {
    if (id.empty() || id.size() > 128) return false;
    for (char c : id) {
      if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == ':' || c == '#' || c == '@' || c == '.' || c == '/' || c == '-')) return false;
    }
    return true;
  }
  bool game_id(const J& v, const std::string& p) {
    const std::string& id = v.text;
    if (!id_form(id)) return bad("MOL1101", v, p, "`" + id + "` isn't an object id: Kind#key, Kind@row, a state, camera:NAME or gen:ID"), false;
    const size_t mark = id.find_first_of("#@");
    if (id.rfind("camera:", 0) == 0) {
      if (std::find(g.cameras.begin(), g.cameras.end(), id.substr(7)) == g.cameras.end()) return bad("MOL1103", v, p, "the game has no camera " + id.substr(7)), false;
    } else if (id.rfind("gen:", 0) == 0) {
      if (std::find(g.gens.begin(), g.gens.end(), id) == g.gens.end()) return bad("MOL1103", v, p, "the game's level places no generator " + id.substr(4)), false;
    } else if (id.rfind("shape#", 0) != 0) {
      const GOwner* o = g.owner(id.substr(0, mark));
      if (o == nullptr) return bad("MOL1103", v, p, "the game has no kind or state called " + id.substr(0, mark)), false;
      if (mark == std::string::npos && o->what != "state") return bad("MOL1101", v, p, o->name + " is a kind: name a row, " + o->name + "#key or " + o->name + "@row"), false;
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
  const J* arg_of(const J& v, const std::string& p, const std::map<std::string, Arg>& args, const Arg*& got, std::initializer_list<const char*> types) {
    got = nullptr;
    if (v.kind != J::Obj) return &v;
    if (!only(v, p, {"arg"})) return nullptr;
    const J* name = v.find("arg");
    if (name == nullptr || name->kind != J::Str) return bad("MOL1101", v, p + ".arg", "an arg's name goes here"), nullptr;
    auto it = args.find(name->text);
    if (it == args.end()) return bad("MOL1101", *name, p + ".arg", "the command has no arg " + name->text), nullptr;
    std::string all;
    for (const char* t : types) all += std::string(all.empty() ? "" : " or ") + t;
    if (std::none_of(types.begin(), types.end(), [&](const char* t) { return it->second.type == t; })) return bad("MOL1101", *name, p + ".arg", name->text + " is " + it->second.type + ", and this takes " + all), nullptr;
    got = &it->second;
    return &v;
  }
  std::string value_json(const J& v, const Arg* a) { return a != nullptr ? "{\"arg\":" + quote(v.find("arg")->text) + "}" : "{\"value\":" + compact(v) + "}"; }

  std::string op(const J& o, const std::string& p, const std::map<std::string, Arg>& args) {
    if (o.kind != J::Obj) return bad("MOL1101", o, p, "an op goes here: {\"op\": ...}"), "";
    const J* name = text(o, "op", p, true);
    if (name == nullptr) return "";
    const std::string n = name->text;
    const Arg* a = nullptr;
    std::string out = "{\"op\":" + quote(n);
    if (n == "tune") {
      if (!only(o, p, {"op", "tunable", "value"})) return "";
      const J* key = text(o, "tunable", p, true);
      if (key == nullptr) return "";
      g.need();
      if (!g.tune_why.empty()) return bad("MOL1103", *key, p + ".tunable", g.tune_why), "";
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
      if (by_name > 1) return bad("MOL1103", *key, p + ".tunable", "more than one module has a tunable " + key->text + ": name it by its key, MODULE.NAME"), "";
      if (t == nullptr) {
        std::string keys;
        for (const GTunable& x : g.tunables) keys += (keys.empty() ? "" : ", ") + x.key;
        return bad("MOL1103", *key, p + ".tunable", "the game has no tunable " + key->text + ": `molten ext list` lists them" + (keys.empty() ? std::string(" (it has none)") : ": " + keys)), "";
      }
      if (!t->why.empty()) return bad("MOL1103", *key, p + ".tunable", t->key + " stays as the source has it: " + t->why), "";
      double lo = 0, hi = 0;
      const bool whole = int_type(t->type, lo, hi);
      const J* v = o.find("value");
      if (v == nullptr) return bad("MOL1101", o, p + ".value", "needed, and missing: a number, {\"arg\": NAME}, or null to put the source's back"), "";
      if (arg_of(*v, p + ".value", args, a, {"number", "integer"}) == nullptr) return "";
      if (a != nullptr) {
        if (whole && a->type != "integer") return bad("MOL1105", *v, p + ".value", t->key + " is " + t->type + ", so its arg is an integer"), "";
        if (t->ranged && (!a->ranged_lo || !a->ranged_hi || a->lo < t->low || a->hi > t->high))
          return bad("MOL1105", *v, p + ".value", "the arg's min and max must sit inside " + number_text(t->low) + ".." + number_text(t->high) + ", the values the compiler proved " + t->key + " for"), "";
      } else if (v->kind == J::Num) {
        if (whole && !whole_of(*v)) return bad("MOL1105", *v, p + ".value", t->key + " is " + t->type + ": a whole number"), "";
        if (t->ranged && (num_of(*v) < t->low || num_of(*v) > t->high)) return bad("MOL1105", *v, p + ".value", v->text + " is outside " + number_text(t->low) + ".." + number_text(t->high) + ", the values the compiler proved " + t->key + " for"), "";
      } else if (v->kind != J::Null) {
        return bad("MOL1101", *v, p + ".value", "a number, {\"arg\": NAME}, or null to put the source's back"), "";
      }
      return out + ",\"tunable\":" + quote(t->key) + ",\"value\":" + value_json(*v, a) + "}";
    }
    if (n == "seed") {
      if (!only(o, p, {"op", "value"})) return "";
      const J* v = o.find("value");
      if (v == nullptr) return bad("MOL1101", o, p + ".value", "needed, and missing: 0 to 4294967295, \"reroll\" or \"random\""), "";
      if (arg_of(*v, p + ".value", args, a, {"integer", "string"}) == nullptr) return "";
      if (a != nullptr && a->type == "integer" && (!a->ranged_lo || !a->ranged_hi || a->lo < 0 || a->hi > 4294967295.0)) return bad("MOL1105", *v, p + ".value", "a seed arg's min and max sit inside 0..4294967295"), "";
      if (a != nullptr && a->type == "string") {
        for (const std::string& w : a->words) {
          if (w != "reroll" && w != "random") return bad("MOL1105", *v, p + ".value", "a seed word is reroll or random, not " + w), "";
        }
      }
      if (a == nullptr && !(v->kind == J::Str && (v->text == "reroll" || v->text == "random")) && !(whole_of(*v) && num_of(*v) >= 0 && num_of(*v) <= 4294967295.0))
        return bad("MOL1105", *v, p + ".value", "a seed is 0 to 4294967295, \"reroll\" or \"random\""), "";
      return out + ",\"value\":" + value_json(*v, a) + "}";
    }
    if (n == "select" || n == "frame") {
      if (!only(o, p, {"op", "id"})) return "";
      const J* v = o.find("id");
      if (v == nullptr) return bad("MOL1101", o, p + ".id", "needed, and missing: an object id or {\"arg\": NAME}"), "";
      if (arg_of(*v, p + ".id", args, a, {"id"}) == nullptr) return "";
      if (a == nullptr && !(v->kind == J::Null && n == "select")) {
        if (v->kind != J::Str) return bad("MOL1101", *v, p + ".id", "an object id goes here" + std::string(n == "select" ? ", or null to clear the selection" : "")), "";
        if (!game_id(*v, p + ".id")) return "";
      }
      return out + ",\"id\":" + value_json(*v, a) + "}";
    }
    if (n == "feed" || n == "view") {
      if (!only(o, p, {"op", "name", "on"})) return "";
      const std::set<std::string>& have = n == "feed" ? feeds : views;
      const J* v = o.find("name");
      if (v == nullptr) return bad("MOL1101", o, p + ".name", "needed, and missing"), "";
      if (arg_of(*v, p + ".name", args, a, {"string"}) == nullptr) return "";
      for (const std::string& w : a != nullptr ? a->words : std::vector<std::string>{v->kind == J::Str ? v->text : std::string()}) {
        if (have.count(w) == 0) return bad("MOL1103", *v, p + ".name", "this extension has no " + n + " " + (w.empty() ? "of that name" : w)), "";
      }
      out += ",\"name\":" + value_json(*v, a);
      const Arg* b = nullptr;
      std::string on = "{\"value\":true}";
      if (const J* x = o.find("on")) {
        if (arg_of(*x, p + ".on", args, b, {"boolean"}) == nullptr) return "";
        if (b == nullptr && x->kind != J::Bool) return bad("MOL1101", *x, p + ".on", "true, false or {\"arg\": NAME}"), "";
        on = value_json(*x, b);
      }
      return out + ",\"on\":" + on + "}";
    }
    if (n == "pause" || n == "play") return only(o, p, {"op"}) ? out + "}" : "";
    if (n == "step") {
      if (!only(o, p, {"op", "ticks"})) return "";
      const J* v = o.find("ticks");
      if (v == nullptr) return out + ",\"ticks\":{\"value\":1}}";
      if (arg_of(*v, p + ".ticks", args, a, {"integer"}) == nullptr) return "";
      if (a != nullptr && (!a->ranged_lo || !a->ranged_hi || a->lo < 1 || a->hi > 600)) return bad("MOL1105", *v, p + ".ticks", "a step arg's min and max sit inside 1..600"), "";
      if (a == nullptr && !(whole_of(*v) && num_of(*v) >= 1 && num_of(*v) <= 600)) return bad("MOL1105", *v, p + ".ticks", "a step is 1 to 600 ticks"), "";
      return out + ",\"ticks\":" + value_json(*v, a) + "}";
    }
    if (n == "edit") {
      if (!only(o, p, {"op", "on"})) return "";
      const J* v = o.find("on");
      if (v == nullptr) return bad("MOL1101", o, p + ".on", "needed, and missing"), "";
      if (arg_of(*v, p + ".on", args, a, {"boolean"}) == nullptr) return "";
      if (a == nullptr && v->kind != J::Bool) return bad("MOL1101", *v, p + ".on", "true, false or {\"arg\": NAME}"), "";
      return out + ",\"on\":" + value_json(*v, a) + "}";
    }
    return bad("MOL1101", *name, p + ".op", "`" + n + "` isn't an op: tune, seed, select, frame, feed, view, pause, play, step or edit"), "";
  }

  std::string command(const J& c, const std::string& p) {
    if (!only(c, p, {"id", "title", "args", "run"})) return "";
    const J* id = text(c, "id", p, true);
    const J* title = text(c, "title", p, true);
    if (id == nullptr || title == nullptr) return "";
    if (id->text.rfind("engine.", 0) != 0) return bad("MOL1104", *id, p + ".id", "`" + id->text + "` isn't under engine.: the editor hands only engine.* commands to the play app (the others are the editor's)"), "";
    const std::string name = id->text.substr(7);
    const std::string first = name.substr(0, name.find('.'));
    std::string lower = first;
    for (char& ch : lower) ch = char(std::tolower(static_cast<unsigned char>(ch)));
    if (link_words().count(lower) != 0) return bad("MOL1104", *id, p + ".id", "engine." + first + " shadows the link's own `" + first + "`: a command can't take a link word's name (" + kLinkWordList + ")"), "";
    if (!named(*id, p + ".id", name, plan.commands, nullptr, "command", true)) return "";
    std::map<std::string, Arg> args;
    std::string args_json = "{";
    if (const J* as = c.find("args")) {
      if (as->kind != J::Obj) return bad("MOL1101", *as, p + ".args", "an object of args goes here: {\"NAME\": {\"type\": ...}}"), "";
      for (const auto& [an, spec] : as->fields) {
        const std::string q = p + ".args." + an;
        if (!good_name(an, false)) return bad("MOL1101", spec, q, "`" + an + "` isn't an arg's name: lower-case letters and digits, joined by _ or -"), "";
        if (!only(spec, q, {"type", "min", "max", "enum", "optional", "description"})) return "";
        const J* type = text(spec, "type", q, true);
        if (type == nullptr) return "";
        Arg arg;
        arg.type = type->text;
        if (arg.type != "number" && arg.type != "integer" && arg.type != "boolean" && arg.type != "id" && arg.type != "string")
          return bad("MOL1101", *type, q + ".type", "`" + arg.type + "` isn't an arg type: number, integer, boolean, id or string"), "";
        for (const char* side : {"min", "max"}) {
          const J* m = spec.find(side);
          if (m == nullptr) continue;
          if (arg.type != "number" && arg.type != "integer") return bad("MOL1101", *m, q + "." + side, "only a number or integer arg has a " + std::string(side)), "";
          if (m->kind != J::Num || (arg.type == "integer" && !whole_of(*m))) return bad("MOL1101", *m, q + "." + side, arg.type == "integer" ? "a whole number goes here" : "a number goes here"), "";
          (side[1] == 'i' ? arg.lo : arg.hi) = num_of(*m);
          (side[1] == 'i' ? arg.ranged_lo : arg.ranged_hi) = true;
        }
        if (arg.ranged_lo && arg.ranged_hi && arg.lo > arg.hi) return bad("MOL1105", spec, q, "its min is more than its max"), "";
        if (const J* e = spec.find("enum")) {
          if (arg.type != "string") return bad("MOL1101", *e, q + ".enum", "only a string arg takes an enum"), "";
          if (e->kind != J::Arr || e->items.empty() || e->items.size() > 64) return bad("MOL1101", *e, q + ".enum", "1 to 64 strings go here"), "";
          for (const J& w : e->items) {
            if (w.kind != J::Str || !good_name(w.text, true)) return bad("MOL1101", w, q + ".enum", "each is a name: lower-case letters and digits, joined by _ - or ."), "";
            arg.words.push_back(w.text);
          }
        } else if (arg.type == "string") {
          return bad("MOL1101", spec, q + ".enum", "a string arg needs an enum: the play app takes only the words it names"), "";
        }
        if (const J* opt = spec.find("optional"); opt != nullptr && opt->kind != J::Bool) return bad("MOL1101", *opt, q + ".optional", "true or false"), "";
        if (const J* d = spec.find("description"); d != nullptr && d->kind != J::Str) return bad("MOL1101", *d, q + ".description", "a string goes here"), "";
        args[an] = arg;
        J kept = spec;
        kept.fields.erase(std::remove_if(kept.fields.begin(), kept.fields.end(), [](const auto& f) { return f.first == "description"; }), kept.fields.end());
        args_json += std::string(args_json.size() > 1 ? "," : "") + quote(an) + ":" + compact(kept);
      }
    }
    const J* run = array(c, "run", p, true, 1, 8);
    if (run == nullptr) return "";
    std::string ops;
    for (size_t i = 0; i < run->items.size(); i += 1) {
      const std::string o = op(run->items[i], p + ".run[" + std::to_string(i) + "]", args);
      if (o.empty()) return "";
      ops += (ops.empty() ? "" : ",") + o;
    }
    return "{\"id\":" + quote(id->text) + ",\"title\":" + quote(title->text) + ",\"args\":" + args_json + "},\"run\":[" + ops + "]}";
  }

  // An inspector: checked here; `molten ext inspect` says what to draw.
  std::string inspector(const J& i, const std::string& p) {
    if (!only(i, p, {"kind", "title", "feed", "fields"})) return "";
    const J* kd = i.find("kind");
    if (kd == nullptr) return bad("MOL1101", i, p + ".kind", "needed, and missing"), "";
    const GOwner* o = owner(*kd, p + ".kind", false);
    if (o == nullptr) return "";
    const J* title = text(i, "title", p, false);
    const J* fd = text(i, "feed", p, false);
    if (fd != nullptr && feed_kind[fd->text] != o->name) return bad("MOL1103", *fd, p + ".feed", "this extension has no column feed of " + o->name + " called " + fd->text), "";
    const J* fields = array(i, "fields", p, true, 1, 64);
    if (fields == nullptr) return "";
    for (size_t k = 0; k < fields->items.size(); k += 1) {
      const J& f = fields->items[k];
      const std::string q = p + ".fields[" + std::to_string(k) + "]";
      if (f.kind != J::Obj) return bad("MOL1101", f, q, "an object goes here: {\"field\": NAME} or {\"tunable\": KEY}"), "";
      if ((f.find("field") == nullptr) == (f.find("tunable") == nullptr)) return bad("MOL1101", f, q, "names a field or a tunable"), "";
      if (const J* l = f.find("label"); l != nullptr && l->kind != J::Str) return bad("MOL1101", *l, q + ".label", "a string goes here"), "";
      if (const J* t = f.find("tunable")) {
        if (!only(f, q, {"tunable", "label"})) return "";
        if (t->kind != J::Str) return bad("MOL1101", *t, q + ".tunable", "a tunable's key goes here"), "";
        g.need();
        if (!g.tune_why.empty()) return bad("MOL1103", *t, q + ".tunable", g.tune_why), "";
        if (std::none_of(g.tunables.begin(), g.tunables.end(), [&](const GTunable& x) { return x.key == t->text || x.name == t->text; })) return bad("MOL1103", *t, q + ".tunable", "the game has no tunable " + t->text + ": `molten ext list` lists them"), "";
        continue;
      }
      if (!only(f, q, {"field", "label", "range"})) return "";
      const GField* gf = field(*o, *f.find("field"), q + ".field", false);
      if (gf == nullptr) return "";
      if (const J* r = f.find("range")) {
        if (r->kind != J::Arr || r->items.size() != 2 || r->items[0].kind != J::Num || r->items[1].kind != J::Num) return bad("MOL1101", *r, q + ".range", "two numbers go here: [low, high]"), "";
        if (!number_type(gf->type)) return bad("MOL1103", *r, q + ".range", o->name + "." + gf->name + " is " + gf->type + ": only a number has a range"), "";
        const double lo = num_of(r->items[0]), hi = num_of(r->items[1]);
        double tlo = 0, thi = 0;
        if (lo > hi) return bad("MOL1105", *r, q + ".range", "its low is more than its high"), "";
        if (int_type(gf->type, tlo, thi) && (lo < tlo || hi > thi)) return bad("MOL1105", *r, q + ".range", "[" + r->items[0].text + ", " + r->items[1].text + "] is outside what " + gf->type + " holds, " + number_text(tlo) + ".." + number_text(thi)), "";
      }
    }
    (void)title;
    return "ok";
  }
};

// A manifest read: its id and its engine object, or the problem that stops it.
struct Manifest {
  std::string id;
  J root;
  const J* engine() const { return root.find("engine"); }
};

/** Reads a manifest's text: JSON, an id, an engine object, and the one version this checker plays. */
inline bool read_manifest(const std::string& text, Manifest& m, std::vector<Problem>& problems) {
  std::string why;
  int line = 1;
  if (!parse_strict(text, m.root, why, line)) return problems.push_back({"MOL1101", line, "", "the manifest isn't JSON: " + why}), false;
  if (m.root.kind != J::Obj) return problems.push_back({"MOL1101", m.root.line, "", "a manifest is a JSON object"}), false;
  const J* id = m.root.find("id");
  if (id == nullptr || id->kind != J::Str || id->text.empty()) return problems.push_back({"MOL1101", id != nullptr ? id->line : 1, "id", "id: the extension's id, a string, is needed (the editor's rules for it are Core's)"}), false;
  m.id = id->text;
  const J* engine = m.engine();
  if (engine == nullptr) return problems.push_back({"MOL1101", 1, "engine", "engine: this manifest has no engine object, so nothing in it is the game's: add one, or leave molten out of it"}), false;
  if (engine->kind != J::Obj) return problems.push_back({"MOL1101", engine->line, "engine", "engine: an object goes here"}), false;
  const J* api = engine->find("api");
  if (api == nullptr) return problems.push_back({"MOL1101", engine->line, "engine.api", std::string("engine.api: needed, and missing: \"") + kExtApi + "\""}), false;
  if (api->kind != J::Str || api->text != kExtApi)
    return problems.push_back({"MOL1102", api->line, "engine.api", "engine.api: this checker plays " + std::string(kExtApi) + ", and the manifest is written for " + (api->kind == J::Str ? api->text : compact(*api)) + ": a manifest names the one version it was written to"}), false;
  return true;
}

/** How an extension gets into a play app: "live" (`ext load PATH`, no rebuild) when every part is data the host plays,
 * which every part of keel-editor-ext@1 is; "rebuild" (`--ext DIR`) for a part compiled in, with why. None is yet. */
inline std::string load_kind(const Manifest&, std::string& why) {
  why.clear();
  return "live";
}

// Checks one manifest's engine object, adds it to the plan, and gives its resolved JSON ("" on a problem).
inline std::string check_engine(const Manifest& m, Facts& g, Plan& plan, std::vector<Problem>& problems) {
  Ck ck{g, plan, problems, m.id, {}, {}, {}, {}};
  const J& e = *m.engine();
  if (!ck.only(e, "engine", {"api", "game", "feeds", "views", "commands", "inspectors"})) return "";
  if (!plan.ids.insert(m.id).second) return problems.push_back({"MOL1106", m.root.find("id")->line, "id", "id: " + m.id + " is in this build twice"}), "";
  std::string feeds, views, commands;
  std::string inspectors;
  if (const J* list = ck.array(e, "feeds", "engine", false, 0, 64)) {
    for (size_t i = 0; i < list->items.size(); i += 1) {
      const std::string f = ck.feed(list->items[i], "engine.feeds[" + std::to_string(i) + "]");
      if (f.empty()) return "";
      feeds += (feeds.empty() ? "" : ",") + f;
    }
  }
  if (const J* list = ck.array(e, "views", "engine", false, 0, 64)) {
    for (size_t i = 0; i < list->items.size(); i += 1) {
      const std::string v = ck.view(list->items[i], "engine.views[" + std::to_string(i) + "]");
      if (v.empty()) return "";
      views += (views.empty() ? "" : ",") + v;
    }
  }
  if (const J* list = ck.array(e, "commands", "engine", false, 0, 64)) {
    for (size_t i = 0; i < list->items.size(); i += 1) {
      const std::string c = ck.command(list->items[i], "engine.commands[" + std::to_string(i) + "]");
      if (c.empty()) return "";
      commands += (commands.empty() ? "" : ",") + c;
    }
  }
  if (const J* list = ck.array(e, "inspectors", "engine", false, 0, 64)) {
    for (size_t i = 0; i < list->items.size(); i += 1) {
      if (ck.inspector(list->items[i], "engine.inspectors[" + std::to_string(i) + "]").empty()) return "";
      inspectors += std::string(inspectors.empty() ? "" : ",") + quote(list->items[i].find("kind")->text);
    }
  }
  for (const char* k : {"feeds", "views", "commands", "inspectors"}) {
    if (e.find(k) != nullptr && e.find(k)->kind != J::Arr) return "";
  }
  if (!problems.empty()) return "";
  return "{\"id\":" + quote(m.id) + ",\"feeds\":[" + feeds + "],\"views\":[" + views + "],\"commands\":[" + commands + "],\"inspectors\":[" + inspectors + "],\"load\":\"live\"}";
}

}  // namespace keel_ext
