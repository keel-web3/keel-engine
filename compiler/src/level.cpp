// molten-level@1: reading, the canonical writer, checks against the game, edits with their inverse, and the palette.
// One edit is one undo step: it's checked before it's written, refused when it brings a problem the level didn't have,
// written to files beside the old ones and renamed over them, and it answers with the op that undoes it.
#include "level.hpp"
#include "level_xform.hpp"
#include "behaviours.hpp"
#include "behaviour_tools.hpp"
#include "behaviour_runtime.hpp"
#include "scene_solve.hpp"

#include <unistd.h>

#include <algorithm>
#include <functional>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <sstream>
#include <set>

#include "check.hpp"
#include "format.hpp"
#include "json.hpp"
#include "project_file.hpp"
#include "target.hpp"
#include "targets.hpp"
#include "tools.hpp"

namespace fs = std::filesystem;

namespace molten {

LJ::LJ() noexcept = default;
LJ::LJ(const LJ&) = default;
LJ::LJ(LJ&&) noexcept = default;
LJ& LJ::operator=(const LJ&) = default;
LJ& LJ::operator=(LJ&&) noexcept = default;
LJ::~LJ() = default;

std::string diagnostic_json(const Diagnostic& d, const std::string& file, const char* severity);
void print_diagnostic(const Diagnostic& d, const std::string& file);

// Set while a level command loads its game: it checks the level itself, with the text it's about to write.
bool g_level_skip = false;
std::string g_level_path;
bool g_level_taken = false;

const LJ* LJ::find(const std::string& name) const {
  for (const auto& f : fields) {
    if (f.first == name) return &f.second;
  }
  return nullptr;
}

namespace {

// --- JSON with lines. ---

class Reader {
 public:
  explicit Reader(const std::string& s) : s_(s) {}
  bool whole(LJ& out, std::string& why) {
    if (!value(out, 0)) {
      why = why_.empty() ? "it isn't JSON" : why_;
      why += " (line " + std::to_string(line_) + ")";
      return false;
    }
    space();
    if (i_ != s_.size()) {
      why = "there's more after the value (line " + std::to_string(line_) + ")";
      return false;
    }
    return true;
  }

 private:
  void space() {
    while (i_ < s_.size() && (s_[i_] == ' ' || s_[i_] == '\n' || s_[i_] == '\t' || s_[i_] == '\r')) {
      if (s_[i_] == '\n') line_ += 1;
      i_ += 1;
    }
  }
  bool str(std::string& out) {
    if (i_ >= s_.size() || s_[i_] != '"') return false;
    i_ += 1;
    while (i_ < s_.size() && s_[i_] != '"') {
      char c = s_[i_];
      if (c == '\n') return false;
      if (c == '\\') {
        if (i_ + 1 >= s_.size()) return false;
        char e = s_[i_ + 1];
        i_ += 2;
        if (e == 'n') out += '\n';
        else if (e == 't') out += '\t';
        else if (e == 'r') out += '\r';
        else if (e == 'b') out += '\b';
        else if (e == 'f') out += '\f';
        else if (e == 'u') {
          if (i_ + 4 > s_.size()) return false;
          unsigned v = unsigned(std::strtoul(s_.substr(i_, 4).c_str(), nullptr, 16));
          i_ += 4;
          if (v < 0x80) out += char(v);
          else if (v < 0x800) out += char(0xc0 | (v >> 6)), out += char(0x80 | (v & 63));
          else out += char(0xe0 | (v >> 12)), out += char(0x80 | ((v >> 6) & 63)), out += char(0x80 | (v & 63));
        } else out += e;
        continue;
      }
      out += c;
      i_ += 1;
    }
    if (i_ >= s_.size()) return false;
    i_ += 1;
    return true;
  }
  bool value(LJ& v, int depth) {
    if (depth > 64) return false;
    space();
    v.line = line_;
    if (i_ >= s_.size()) return false;
    char c = s_[i_];
    if (c == '{') {
      v.kind = LJ::Obj;
      i_ += 1;
      space();
      if (i_ < s_.size() && s_[i_] == '}') return i_ += 1, true;
      while (true) {
        space();
        std::string name;
        if (!str(name)) return false;
        for (const auto& f : v.fields) {
          if (f.first == name) {
            why_ = "\"" + name + "\" is given twice";
            return false;
          }
        }
        space();
        if (i_ >= s_.size() || s_[i_] != ':') return false;
        i_ += 1;
        LJ item;
        if (!value(item, depth + 1)) return false;
        v.fields.emplace_back(name, std::move(item));
        space();
        if (i_ < s_.size() && s_[i_] == ',') { i_ += 1; continue; }
        if (i_ < s_.size() && s_[i_] == '}') return i_ += 1, true;
        return false;
      }
    }
    if (c == '[') {
      v.kind = LJ::Arr;
      i_ += 1;
      space();
      if (i_ < s_.size() && s_[i_] == ']') return i_ += 1, true;
      while (true) {
        LJ item;
        if (!value(item, depth + 1)) return false;
        v.items.push_back(std::move(item));
        space();
        if (i_ < s_.size() && s_[i_] == ',') { i_ += 1; continue; }
        if (i_ < s_.size() && s_[i_] == ']') return i_ += 1, true;
        return false;
      }
    }
    if (c == '"') {
      v.kind = LJ::Str;
      return str(v.text);
    }
    if (s_.compare(i_, 4, "true") == 0) return v.kind = LJ::Bool, v.yes = true, i_ += 4, true;
    if (s_.compare(i_, 5, "false") == 0) return v.kind = LJ::Bool, i_ += 5, true;
    if (s_.compare(i_, 4, "null") == 0) return v.kind = LJ::Null, i_ += 4, true;
    size_t from = i_;
    if (i_ < s_.size() && s_[i_] == '-') i_ += 1;
    while (i_ < s_.size() && std::strchr("0123456789.eE+-", s_[i_]) != nullptr) i_ += 1;
    if (from == i_) return false;
    v.kind = LJ::Num;
    v.text = s_.substr(from, i_ - from);
    char* end = nullptr;
    std::strtod(v.text.c_str(), &end);
    return end == v.text.c_str() + v.text.size();
  }

  const std::string& s_;
  size_t i_ = 0;
  int line_ = 1;
  std::string why_;
};

LJ num(long long n) {
  LJ v;
  v.kind = LJ::Num;
  v.text = std::to_string(n);
  return v;
}
LJ str(const std::string& s) {
  LJ v;
  v.kind = LJ::Str;
  v.text = s;
  return v;
}
LJ boolean(bool b) {
  LJ v;
  v.kind = LJ::Bool;
  v.yes = b;
  return v;
}
LJ obj(std::vector<std::pair<std::string, LJ>> fields) {
  LJ v;
  v.kind = LJ::Obj;
  v.fields = std::move(fields);
  return v;
}
LJ arr(std::vector<LJ> items) {
  LJ v;
  v.kind = LJ::Arr;
  v.items = std::move(items);
  return v;
}

bool is_whole(const LJ& v) { return v.kind == LJ::Num && v.text.find_first_of(".eE") == std::string::npos; }
long long whole(const LJ& v) { return std::strtoll(v.text.c_str(), nullptr, 10); }
bool same(const LJ& a, const LJ& b) { return write_lj(a) == write_lj(b); }

// Numbers before text, numbers by value: keys and ids sort as a person reads them.
bool before(const LJ& a, const LJ& b) {
  if (a.kind == LJ::Num && b.kind == LJ::Num) {
    double x = std::strtod(a.text.c_str(), nullptr), y = std::strtod(b.text.c_str(), nullptr);
    if (x != y) return x < y;
    return a.text < b.text;
  }
  if (a.kind != b.kind) return a.kind == LJ::Num;
  return write_lj(a) < write_lj(b);
}

bool lower_snake(const std::string& s) {
  if (s.empty() || !(s[0] >= 'a' && s[0] <= 'z')) return false;
  for (char c : s) {
    if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return false;
  }
  return true;
}

void sort_fields(std::vector<std::pair<std::string, LJ>>& f) {
  std::sort(f.begin(), f.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
}

}  // namespace

bool parse_lj(const std::string& text, LJ& out, std::string& why) { return Reader(text).whole(out, why); }

std::string write_lj(const LJ& v) {
  switch (v.kind) {
    case LJ::Null: return "null";
    case LJ::Bool: return v.yes ? "true" : "false";
    case LJ::Num: return v.text;
    case LJ::Str: return json_string(v.text);
    case LJ::Arr: {
      std::string out = "[";
      for (size_t i = 0; i < v.items.size(); i += 1) out += (i > 0 ? ", " : "") + write_lj(v.items[i]);
      return out + "]";
    }
    case LJ::Obj: {
      std::string out = "{";
      for (size_t i = 0; i < v.fields.size(); i += 1) out += (i > 0 ? ", " : "") + json_string(v.fields[i].first) + ": " + write_lj(v.fields[i].second);
      return out + "}";
    }
  }
  return "null";
}

// --- The level's shape. ---

namespace {

struct Shape {
  std::vector<LevelProblem>& out;
  void bad(int line, const std::string& message) { out.push_back({Code::MOL0801, line, message}); }
  // Only these keys, so nothing a writer would drop is ever read.
  bool keys(const LJ& o, std::initializer_list<const char*> allowed, const std::string& what) {
    if (o.kind != LJ::Obj) {
      bad(o.line, what + " is an object");
      return false;
    }
    for (const auto& f : o.fields) {
      bool known = false;
      for (const char* a : allowed) known = known || f.first == a;
      if (!known) bad(o.line, what + " has no \"" + f.first + "\": it takes " + [&] {
        std::string list;
        for (const char* a : allowed) list += std::string(list.empty() ? "" : ", ") + a;
        return list;
      }());
    }
    return true;
  }
  bool point(const LJ* p, const std::string& what, bool world = false) {
    if (p == nullptr) return false;
    if (p->kind != LJ::Arr || (p->items.size() != 2 && !(world && p->items.size() == 3)) || std::any_of(p->items.begin(), p->items.end(), [](const LJ& v) { return v.kind != LJ::Num; })) {
      bad(p->line, what + (world ? " is [x, y] or [x, y, z]" : " is [x, y]"));
      return false;
    }
    return true;
  }
  std::vector<std::pair<std::string, LJ>> map(const LJ* m, const std::string& what) {
    if (m == nullptr) return {};
    if (m->kind != LJ::Obj) {
      bad(m->line, what + " is an object of names and values");
      return {};
    }
    auto f = m->fields;
    sort_fields(f);
    return f;
  }
  std::string text(const LJ* v, const std::string& what, bool needed = true) {
    if (v == nullptr || v->kind != LJ::Str || v->text.empty()) {
      if (needed || v != nullptr) bad(v != nullptr ? v->line : 0, what + " is a name in quotes");
      return "";
    }
    return v->text;
  }
  void gen_fields(const LJ& g, LevelGen& out, bool terrain) {
    out.line = g.line;
    out.gen = text(g.find("gen"), (terrain ? "terrain's" : "a generator's") + std::string(" \"gen\""), !terrain);
    // A kind generator (no colon) is the game's own, so it has no catalog version to keep.
    if ((!out.gen.empty() && out.gen.find(':') != std::string::npos) || g.find("version") != nullptr || terrain) {
      if (!out.gen.empty() || g.find("version") != nullptr) out.version = text(g.find("version"), out.gen + "'s \"version\"");
    }
    if (const LJ* s = g.find("seed")) out.seed = *s;
    if (!out.gen.empty() && !is_whole(out.seed)) bad(g.line, out.gen + "'s \"seed\" is a whole number");
    out.params = map(g.find("params"), out.gen + "'s \"params\"");
    if (const LJ* at = g.find("at"); point(at, out.gen + "'s \"at\"", !terrain && out.gen.find(':') == std::string::npos)) out.at = *at;
    if (const LJ* r = g.find("region")) out.region = text(r, out.gen + "'s \"region\"");
    if (const LJ* d = g.find("density")) out.density = *d;
    if (out.density.kind != LJ::Null && out.density.kind != LJ::Num) bad(g.line, out.gen + "'s \"density\" is a number");
    for (auto [name, to] : {std::pair<const char*, LJ*>{"count", &out.count}, {"key", &out.key}, {"radius", &out.radius}, {"apart", &out.apart}, {"locked", &out.locked}, {"from", &out.from}}) {
      if (const LJ* v = g.find(name)) *to = *v;
    }
    if (out.locked.kind == LJ::Arr && out.locked.items.empty()) out.locked = LJ{};  // None locked is no list.
  }
};

// A thing's rot, scale and parent, in their one form: [y, 0, 0] is y, [s, s, s] is s, a rot of 0 and a scale of 1 are no
// rot and no scale, and a parent is {"kind", "key"}. What isn't one of them is kept as it is, for the check to name.
void xform_fields(const LJ& t, LevelThing& x) {
  auto at = [](const LJ& v, mol_xform::i64 unit, mol_xform::i64& u) { return v.kind == LJ::Num && mol_xform::units(v.text, unit, u, nullptr); };
  const bool world = mol_scene::world_row(t);
  mol_xform::i64 a = 0, b = 0, c = 0;
  if (const LJ* r = t.find("rot")) {
    x.rot = *r;
    if (r->kind == LJ::Arr && r->items.size() == 3 && at(r->items[1], mol_xform::kTurn, b) && at(r->items[2], mol_xform::kTurn, c) && b == 0 && c == 0) x.rot = r->items[0];
    if (!world && at(x.rot, mol_xform::kTurn, a) && a == 0) x.rot = LJ{};
  }
  if (const LJ* sc = t.find("scale")) {
    x.scale = *sc;
    if (sc->kind == LJ::Arr && sc->items.size() == 3 && at(sc->items[0], mol_xform::kSpot, a) && at(sc->items[1], mol_xform::kSpot, b) && at(sc->items[2], mol_xform::kSpot, c) && a == b && b == c) x.scale = sc->items[0];
    if (!world && at(x.scale, mol_xform::kSpot, a) && a == mol_xform::kSpot) x.scale = LJ{};
  }
  if (const LJ* p = t.find("parent")) {
    x.parent = *p;
    const LJ* k = p->find("kind");
    const LJ* key = p->find("key");
    if (p->kind == LJ::Obj && p->fields.size() == 2 && k != nullptr && key != nullptr) x.parent = obj({{"kind", *k}, {"key", *key}});
  }
}

}  // namespace

bool read_level(const std::string& text, Level& out, std::vector<LevelProblem>& problems) {
  out = Level{};
  LJ root;
  std::string why;
  if (!parse_lj(text, root, why)) {
    problems.push_back({Code::MOL0801, 1, "the level isn't JSON: " + why});
    return false;
  }
  size_t had = problems.size();
  Shape s{problems};
  if (!s.keys(root, {"schema", "size", "seed", "biomes", "teams", "players", "things", "gens", "regions", "terrain", "behaviours"}, "the level")) return false;
  const LJ* schema = root.find("schema");
  if (schema == nullptr || schema->kind != LJ::Str || schema->text != "molten-level@1") {
    s.bad(schema != nullptr ? schema->line : 1, "\"schema\" is \"molten-level@1\"");
    return false;
  }
  auto provenance = [&](const LJ& row, const char* expected, const char* retired) {
    const LJ* f = row.find("from");
    if (f == nullptr) return;
    const LJ* v = f->find("version");
    if (f->kind != LJ::Obj || v == nullptr || v->kind != LJ::Str || v->text != expected)
      s.bad(f->line, std::string("unsupported bake provenance (retired ") + retired + "); recreate and re-Bake from source (expected " + expected + ")");
  };
  if (const LJ* rows = root.find("things")) for (const LJ& row : rows->items) provenance(row, "molten-spawn@2", "molten-spawn@1");
  if (const LJ* rows = root.find("gens")) for (const LJ& row : rows->items) provenance(row, "molten-gen@2", "molten-gen@1");
  if (const LJ* terrain = root.find("terrain")) provenance(*terrain, "molten-gen@2", "molten-gen@1");
  const LJ* size = root.find("size");
  if (size == nullptr || size->kind != LJ::Arr || size->items.size() != 2 || !is_whole(size->items[0]) || !is_whole(size->items[1]) || whole(size->items[0]) < 1 || whole(size->items[1]) < 1 || whole(size->items[0]) > 65536 || whole(size->items[1]) > 65536) {
    s.bad(size != nullptr ? size->line : 1, "\"size\" is [width, height] in cells, each 1 to 65536");
    return false;
  }
  out.width = size->items[0];
  out.height = size->items[1];
  if (const LJ* seed = root.find("seed")) {
    const bool digits = seed->kind == LJ::Num && !seed->text.empty() && seed->text.size() <= 10 && seed->text.find_first_not_of("0123456789") == std::string::npos;
    if (!digits || std::strtoull(seed->text.c_str(), nullptr, 10) > 0xffffffffULL) s.bad(seed->line, "\"seed\" is a whole number from 0 to 4294967295");
    else out.seed = *seed;
  }
  auto list = [&](const char* name) -> std::vector<LJ> {
    const LJ* l = root.find(name);
    if (l == nullptr) return {};
    if (l->kind != LJ::Arr) {
      s.bad(l->line, std::string("\"") + name + "\" is a list");
      return {};
    }
    return l->items;
  };
  auto entries = [&](const char* name, std::vector<LevelEntry>& to, bool player) {
    for (const LJ& e : list(name)) {
      std::string what = std::string("a ") + (player ? "player" : name == std::string("teams") ? "team" : "biome");
      if (!s.keys(e, player ? std::initializer_list<const char*>{"id", "name", "team", "start"} : std::initializer_list<const char*>{"id", "name"}, what)) continue;
      LevelEntry x;
      x.line = e.line;
      if (const LJ* id = e.find("id"); id != nullptr && is_whole(*id) && whole(*id) > 0) x.id = *id;
      else s.bad(e.line, what + "'s \"id\" is a whole number from 1");
      x.name = s.text(e.find("name"), what + "'s \"name\"");
      if (const LJ* t = e.find("team")) x.team = *t;
      if (const LJ* st = e.find("start"); s.point(st, "a start spot")) x.start = *st;
      to.push_back(std::move(x));
    }
    std::stable_sort(to.begin(), to.end(), [](const LevelEntry& a, const LevelEntry& b) { return before(a.id, b.id); });
  };
  entries("biomes", out.biomes, false);
  entries("teams", out.teams, false);
  entries("players", out.players, true);
  if (const LJ* rows = root.find("behaviours")) {
    out.behaviours_present = true;
    if (rows->kind != LJ::Arr) problems.push_back({Code::MOL1603, rows->line, "behaviours is an array"});
    else {
      std::set<unsigned long long> ids;
      for (const LJ& row : rows->items) {
        if (std::string why = mol_behaviour::shape(row); !why.empty()) problems.push_back({Code::MOL1603, row.line, mol_behaviour::context(row) + ": " + why});
        else if (!ids.insert((unsigned long long)mol_behaviour::number(mol_behaviour::get(row, "id"))).second)
          problems.push_back({Code::MOL1603, row.line, mol_behaviour::context(row) + ": duplicate attachment id"});
        out.behaviours.push_back(row);
      }
    }
  }
  for (const LJ& t : list("things")) {
    if (!s.keys(t, {"kind", "key", "owner", "at", "rot", "scale", "parent", "fields", "locked", "spawn", "from"}, "a placed thing")) continue;
    LevelThing x;
    x.line = t.line;
    x.kind = s.text(t.find("kind"), "a placed thing's \"kind\"");
    if (const LJ* k = t.find("key"); k != nullptr && (k->kind == LJ::Num || k->kind == LJ::Str)) x.key = *k;
    else s.bad(t.line, x.kind + "'s \"key\" is a number or a name");
    if (const LJ* o = t.find("owner")) x.owner = *o;
    if (const LJ* at = t.find("at"); s.point(at, x.kind + "'s \"at\"", true)) x.at = *at;
    x.fields = s.map(t.find("fields"), x.kind + "'s \"fields\"");
    if (const LJ* l = t.find("locked"); l != nullptr && !(l->kind == LJ::Bool && !l->yes)) x.locked = *l;  // false is not there.
    if (const LJ* sp = t.find("spawn")) x.spawn = *sp;
    if (const LJ* f = t.find("from")) x.from = *f;
    xform_fields(t, x);
    if (x.locked.kind != LJ::Null && x.locked.kind != LJ::Bool) s.bad(t.line, x.kind + "'s \"locked\" is true or false");
    if (x.spawn.kind != LJ::Null) {
      if (s.keys(x.spawn, {"region", "anchor", "radius", "offset", "point", "player", "apart"}, x.kind + "'s \"spawn\"")) sort_fields(x.spawn.fields);
    }
    if (x.from.kind != LJ::Null && s.keys(x.from, {"gen", "id", "version", "seed", "key"}, x.kind + "'s \"from\"")) sort_fields(x.from.fields);
    out.things.push_back(std::move(x));
  }
  std::stable_sort(out.things.begin(), out.things.end(), [](const LevelThing& a, const LevelThing& b) { return a.kind != b.kind ? a.kind < b.kind : before(a.key, b.key); });
  for (const LJ& g : list("gens")) {
    if (!s.keys(g, {"id", "gen", "version", "seed", "params", "at", "region", "density", "count", "key", "radius", "apart", "locked", "from"}, "a placed generator")) continue;
    LevelGen x;
    x.id = s.text(g.find("id"), "a placed generator's \"id\"");
    s.gen_fields(g, x, false);
    out.gens.push_back(std::move(x));
  }
  std::stable_sort(out.gens.begin(), out.gens.end(), [](const LevelGen& a, const LevelGen& b) { return a.id < b.id; });
  for (const LJ& r : list("regions")) {
    if (!s.keys(r, {"name", "rect", "polygon", "biome"}, "a region")) continue;
    LevelRegion x;
    x.line = r.line;
    x.name = s.text(r.find("name"), "a region's \"name\"");
    const LJ* rect = r.find("rect");
    const LJ* poly = r.find("polygon");
    if ((rect == nullptr) == (poly == nullptr)) s.bad(r.line, "region " + x.name + " has a \"rect\" or a \"polygon\"");
    else if (rect != nullptr) {
      if (rect->kind != LJ::Arr || rect->items.size() != 4 || std::any_of(rect->items.begin(), rect->items.end(), [](const LJ& n) { return n.kind != LJ::Num; })) s.bad(r.line, "region " + x.name + "'s \"rect\" is [x0, y0, x1, y1]");
      else x.points = rect->items;
    } else {
      x.polygon = true;
      if (poly->kind != LJ::Arr) s.bad(r.line, "region " + x.name + "'s \"polygon\" is a list of [x, y]");
      else
        for (const LJ& p : poly->items) {
          if (s.point(&p, "region " + x.name + "'s corner")) x.points.push_back(p);
        }
    }
    if (const LJ* b = r.find("biome")) x.biome = *b;
    out.regions.push_back(std::move(x));
  }
  std::stable_sort(out.regions.begin(), out.regions.end(), [](const LevelRegion& a, const LevelRegion& b) { return a.name < b.name; });
  if (const LJ* t = root.find("terrain")) {
    if (s.keys(*t, {"gen", "version", "seed", "params", "layers", "locked", "from"}, "terrain")) {
      out.has_terrain = true;
      s.gen_fields(*t, out.terrain, true);
      out.terrain.id = "terrain";
      if (const LJ* layers = t->find("layers"); layers != nullptr && layers->kind == LJ::Arr) {
        for (const LJ& l : layers->items) {
          if (!s.keys(l, {"name", "fill", "chunks"}, "a layer")) continue;
          LevelLayer x;
          x.line = l.line;
          x.name = s.text(l.find("name"), "a layer's \"name\"");
          const LJ* fill = l.find("fill");
          if (fill != nullptr && is_whole(*fill) && whole(*fill) >= 0 && whole(*fill) <= 255) x.fill = int(whole(*fill));
          else s.bad(l.line, "layer " + x.name + "'s \"fill\" is 0 to 255");
          if (const LJ* chunks = l.find("chunks"); chunks != nullptr && chunks->kind == LJ::Arr) {
            for (const LJ& c : chunks->items) {
              if (!s.keys(c, {"at", "digest"}, "a chunk")) continue;
              LevelChunk k;
              k.line = c.line;
              const LJ* at = c.find("at");
              if (s.point(at, "a chunk's \"at\"") && is_whole(at->items[0]) && is_whole(at->items[1])) k.cx = int(whole(at->items[0])), k.cy = int(whole(at->items[1]));
              else s.bad(c.line, "a chunk's \"at\" is its chunk column and row");
              k.digest = s.text(c.find("digest"), "a chunk's \"digest\"");
              x.chunks.push_back(std::move(k));
            }
          } else {
            s.bad(l.line, "layer " + x.name + " has a \"chunks\" list");
          }
          std::stable_sort(x.chunks.begin(), x.chunks.end(), [](const LevelChunk& a, const LevelChunk& b) { return a.cy != b.cy ? a.cy < b.cy : a.cx < b.cx; });
          out.layers.push_back(std::move(x));
        }
      } else if (t->find("layers") != nullptr) {
        s.bad(t->line, "terrain's \"layers\" is a list");
      }
      std::stable_sort(out.layers.begin(), out.layers.end(), [](const LevelLayer& a, const LevelLayer& b) { return a.name < b.name; });
    }
  }
  return problems.size() == had;
}

namespace {

LJ gen_object(const LevelGen& g, bool terrain) {
  std::vector<std::pair<std::string, LJ>> f;
  if (!terrain) f.emplace_back("id", str(g.id));
  if (!g.gen.empty()) {
    f.emplace_back("gen", str(g.gen));
    if (!g.version.empty() || g.gen.find(':') != std::string::npos) f.emplace_back("version", str(g.version));
    f.emplace_back("seed", g.seed);
  }
  if (g.count.kind != LJ::Null) f.emplace_back("count", g.count);
  if (g.key.kind != LJ::Null) f.emplace_back("key", g.key);
  if (g.at.kind != LJ::Null) f.emplace_back("at", g.at);
  if (!g.region.empty()) f.emplace_back("region", str(g.region));
  if (g.density.kind != LJ::Null) f.emplace_back("density", g.density);
  if (g.radius.kind != LJ::Null) f.emplace_back("radius", g.radius);
  if (g.apart.kind != LJ::Null) f.emplace_back("apart", g.apart);
  if (!g.params.empty()) f.emplace_back("params", obj(g.params));
  if (g.locked.kind != LJ::Null) f.emplace_back("locked", g.locked);
  if (g.from.kind != LJ::Null) f.emplace_back("from", g.from);
  return obj(std::move(f));
}

LJ thing_object(const LevelThing& t) {
  std::vector<std::pair<std::string, LJ>> f = {{"kind", str(t.kind)}, {"key", t.key}};
  if (t.owner.kind != LJ::Null) f.emplace_back("owner", t.owner);
  if (t.at.kind != LJ::Null) f.emplace_back("at", t.at);
  if (t.rot.kind != LJ::Null) f.emplace_back("rot", t.rot);
  if (t.scale.kind != LJ::Null) f.emplace_back("scale", t.scale);
  if (t.parent.kind != LJ::Null) f.emplace_back("parent", t.parent);
  if (!t.fields.empty()) f.emplace_back("fields", obj(t.fields));
  if (t.locked.kind != LJ::Null) f.emplace_back("locked", t.locked);
  if (t.spawn.kind != LJ::Null) f.emplace_back("spawn", t.spawn);
  if (t.from.kind != LJ::Null) f.emplace_back("from", t.from);
  return obj(std::move(f));
}

LJ region_object(const LevelRegion& r) {
  std::vector<std::pair<std::string, LJ>> f = {{"name", str(r.name)}, {r.polygon ? "polygon" : "rect", arr(r.points)}};
  if (r.biome.kind != LJ::Null) f.emplace_back("biome", r.biome);
  return obj(std::move(f));
}

LJ entry_object(const LevelEntry& e) {
  std::vector<std::pair<std::string, LJ>> f = {{"id", e.id}, {"name", str(e.name)}};
  if (e.team.kind != LJ::Null) f.emplace_back("team", e.team);
  if (e.start.kind != LJ::Null) f.emplace_back("start", e.start);
  return obj(std::move(f));
}

std::string lines(const std::vector<LJ>& items, const std::string& pad) {
  if (items.empty()) return "[]";
  std::string out = "[\n";
  for (size_t i = 0; i < items.size(); i += 1) out += pad + "  " + write_lj(items[i]) + (i + 1 < items.size() ? ",\n" : "\n");
  return out + pad + "]";
}

}  // namespace

std::string write_level(Level& level) {
  std::vector<LJ> biomes, teams, players, things, gens, regions;
  for (const LevelEntry& e : level.biomes) biomes.push_back(entry_object(e));
  for (const LevelEntry& e : level.teams) teams.push_back(entry_object(e));
  for (const LevelEntry& e : level.players) players.push_back(entry_object(e));
  for (const LevelThing& t : level.things) things.push_back(thing_object(t));
  for (const LevelGen& g : level.gens) gens.push_back(gen_object(g, false));
  for (const LevelRegion& r : level.regions) regions.push_back(region_object(r));
  std::string out = "{\n  \"schema\": \"molten-level@1\",\n  \"size\": [" + level.width.text + ", " + level.height.text + "],\n";
  if (level.seed.kind != LJ::Null) out += "  \"seed\": " + level.seed.text + ",\n";
  out += "  \"biomes\": " + lines(biomes, "  ") + ",\n";
  out += "  \"teams\": " + lines(teams, "  ") + ",\n";
  out += "  \"players\": " + lines(players, "  ") + ",\n";
  out += "  \"things\": " + lines(things, "  ") + ",\n";
  if (level.behaviours_present || !level.behaviours.empty()) out += "  \"behaviours\": " + lines(level.behaviours, "  ") + ",\n";
  out += "  \"gens\": " + lines(gens, "  ") + ",\n";
  out += "  \"regions\": " + lines(regions, "  ") + ",\n";
  out += "  \"terrain\": {\n";
  LJ head = gen_object(level.terrain, true);
  for (const auto& [name, value] : head.fields) out += "    " + json_string(name) + ": " + write_lj(value) + ",\n";
  out += "    \"layers\": ";
  if (level.layers.empty()) {
    out += "[]\n";
  } else {
    out += "[\n";
    for (size_t i = 0; i < level.layers.size(); i += 1) {
      const LevelLayer& l = level.layers[i];
      std::vector<LJ> chunks;
      for (const LevelChunk& c : l.chunks) chunks.push_back(obj({{"at", arr({num(c.cx), num(c.cy)})}, {"digest", str(c.digest)}}));
      out += "      {\"name\": " + json_string(l.name) + ", \"fill\": " + std::to_string(l.fill) + ", \"chunks\": " + lines(chunks, "      ") + "}" + (i + 1 < level.layers.size() ? ",\n" : "\n");
    }
    out += "    ]\n";
  }
  return out + "  }\n}\n";
}

std::string chunk_path(const std::string& level_path, const std::string& layer, int cx, int cy) {
  fs::path p(level_path);
  std::string stem = p.filename().string();
  for (const char* tail : {".level.json", ".json"}) {
    size_t n = std::strlen(tail);
    if (stem.size() > n && stem.compare(stem.size() - n, n, tail) == 0) {
      stem = stem.substr(0, stem.size() - n);
      break;
    }
  }
  return (p.parent_path() / (stem + ".chunks") / layer / (std::to_string(cx) + "_" + std::to_string(cy) + ".hex")).string();
}

// --- Chunks: files on disk, under what an edit is about to write. ---

namespace {

struct Chunks {
  std::string level_path;
  std::map<std::string, std::optional<std::string>> overlay;  // path -> new text, or nullopt for gone.
  bool read(const std::string& path, std::string& text) {
    auto it = overlay.find(path);
    if (it != overlay.end()) {
      if (!it->second) return false;
      text = *it->second;
      return true;
    }
    bool ok = false;
    text = read_file(path, &ok);
    return ok;
  }
};

std::string digest_of(const std::string& text) { return sha256(text).substr(0, 16); }

// 32 lines of 64 hex digits, a row of cells each.
bool cells_of(const std::string& text, std::vector<int>& cells) {
  cells.assign(kChunk * kChunk, 0);
  if (text.size() != size_t(kChunk * (kChunk * 2 + 1))) return false;
  for (int y = 0; y < kChunk; y += 1) {
    for (int x = 0; x < kChunk; x += 1) {
      char hi = text[size_t(y * (kChunk * 2 + 1) + x * 2)], lo = text[size_t(y * (kChunk * 2 + 1) + x * 2 + 1)];
      auto hex = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; };
      if (hex(hi) < 0 || hex(lo) < 0) return false;
      cells[size_t(y * kChunk + x)] = hex(hi) * 16 + hex(lo);
    }
    if (text[size_t(y * (kChunk * 2 + 1) + kChunk * 2)] != '\n') return false;
  }
  return true;
}

std::string text_of(const std::vector<int>& cells) {
  static const char* digits = "0123456789abcdef";
  std::string out;
  for (int y = 0; y < kChunk; y += 1) {
    for (int x = 0; x < kChunk; x += 1) {
      int v = cells[size_t(y * kChunk + x)];
      out += digits[v >> 4];
      out += digits[v & 15];
    }
    out += '\n';
  }
  return out;
}

// --- Values against the game's types. ---

// A decimal spelling as an exact fraction: value = m * 10^p. False when it's too long to hold.
bool decimal(const std::string& text, Exact& m, int& p) {
  m = 0;
  p = 0;
  size_t i = 0;
  bool neg = false;
  if (i < text.size() && (text[i] == '-' || text[i] == '+')) neg = text[i] == '-', i += 1;
  int digits = 0;
  bool dot = false;
  for (; i < text.size() && text[i] != 'e' && text[i] != 'E'; i += 1) {
    if (text[i] == '.') {
      dot = true;
      continue;
    }
    if (text[i] < '0' || text[i] > '9') return false;
    if (m != 0 || text[i] != '0') digits += 1;
    if (digits > 30) return false;
    m = m * 10 + (text[i] - '0');
    if (dot) p -= 1;
  }
  if (i < text.size()) p += std::atoi(text.c_str() + i + 1);
  if (p > 30 || p < -60) return false;
  if (neg) m = -m;
  return true;
}

// The raw value of a number in a type with `frac` fraction bits, or false when it isn't a whole step.
bool raw_of(const std::string& text, int frac, Exact& raw) {
  Exact m;
  int p;
  if (!decimal(text, m, p)) return false;
  Exact v = m;
  for (int k = 0; k < frac; k += 1) v *= 2;
  for (; p > 0; p -= 1) v *= 10;
  for (; p < 0; p += 1) {
    if (v % 10 != 0) return false;
    v /= 10;
  }
  raw = v;
  return true;
}

std::string type_name(const Type* t) {
  if (t == nullptr) return "?";
  if (t->kind == TK::Optional) return type_name(t->elem) + "?";
  if (t->kind == TK::Array) return "[" + type_name(t->elem) + "; " + std::to_string(t->size) + "]";
  if (t->kind == TK::List) return "[" + type_name(t->elem) + "]";
  if (t->ranged) return (t->frac > 0 ? "real in " : "int in ") + number_text(t->lo, t->frac) + ".." + number_text(t->hi, t->frac);
  return t->name.empty() && t->decl != nullptr ? t->decl->name : t->name;
}

bool quaternion(const Type* t);

// Empty when `v` is a value of `t` as a level writes one, else why not.
std::string fits(const LJ& v, const Type* t, bool top) {
  if (t == nullptr || t->kind == TK::Error) return "";
  switch (t->kind) {
    case TK::Bool: return v.kind == LJ::Bool ? "" : "it's a bool: true or false";
    case TK::Text: return v.kind == LJ::Str ? "" : "it's text, in quotes";
    case TK::Enum: {
      if (v.kind == LJ::Str && t->decl != nullptr && std::find(t->decl->names.begin(), t->decl->names.end(), v.text) != t->decl->names.end()) return "";
      std::string names;
      if (t->decl != nullptr)
        for (const std::string& n : t->decl->names) names += (names.empty() ? "" : ", ") + n;
      return "it's one of " + names + ", in quotes";
    }
    case TK::Optional:
      return v.kind == LJ::Null ? "" : fits(v, t->elem, top);
    case TK::Float:
      return v.kind == LJ::Num ? "" : "it's a number";
    case TK::Int: {
      if (v.kind != LJ::Num) return "it's a number";
      if (t->frac > 0 && !top) return "fixed point is placed only as a field of its own";
      Exact raw;
      if (t->frac == 0 && v.text.find_first_of(".eE") != std::string::npos) return "it's a whole number";
      if (!raw_of(v.text, t->frac, raw)) return "it's a step of 1/" + std::to_string(1 << t->frac);
      Bounds b = bounds_of(t);
      if (raw < b.lo || raw > b.hi) return "it's " + number_text(b.lo, t->frac) + " to " + number_text(b.hi, t->frac);
      return "";
    }
    case TK::Vec3:
      if (v.kind != LJ::Arr || v.items.size() != 3 || std::any_of(v.items.begin(), v.items.end(), [](const LJ& n) { return n.kind != LJ::Num; })) return "it's [x, y, z]";
      return "";
    case TK::Array:
    case TK::List: {
      if (v.kind != LJ::Arr) return "it's a list";
      if (t->kind == TK::Array && long(v.items.size()) != t->size) return "it holds " + std::to_string(t->size);
      for (const LJ& item : v.items) {
        std::string why = fits(item, t->elem, false);
        if (!why.empty()) return "an item: " + why;
      }
      return "";
    }
    case TK::Struct: {
      if (v.kind != LJ::Obj || t->decl == nullptr) return "it's an object of its fields";
      if (!quaternion(t)) return "";
      for (const DeclP& m : t->decl->members) {
        const LJ* f = v.find(m->name);
        if (f == nullptr) return "it's missing " + m->name;
        if (std::string why = fits(*f, m->vtype, false); !why.empty()) return m->name + ": " + why;
      }
      for (const auto& f : v.fields) {
        bool known = false; for (const DeclP& m : t->decl->members) known = known || m->name == f.first;
        if (!known) return "it has no " + f.first;
      }
      return "";
    }
    default:
      return "a level can't hold a " + type_name(t);
  }
}

std::string where(const LJ& v) { return write_lj(v); }

Decl* member(Decl& kind, DK dk, const std::string& name) {
  for (DeclP& m : kind.members) {
    if (m->kind == dk && m->name == name) return m.get();
  }
  return nullptr;
}

Decl* key_of(Decl& kind) {
  for (DeclP& m : kind.members) {
    if (m->kind == DK::Key) return m.get();
  }
  return nullptr;
}

// Where at goes: a world Vec3 (with no second field), or the existing pair of map inputs.
std::pair<Decl*, Decl*> at_fields(Decl& kind) {
  if (Decl* at = member(kind, DK::In, "at"); at != nullptr && at->vtype != nullptr && at->vtype->kind == TK::Vec3) return {at, nullptr};
  if (Decl* x = member(kind, DK::In, "x"); x != nullptr && member(kind, DK::In, "y") != nullptr) return {x, member(kind, DK::In, "y")};
  if (Decl* x = member(kind, DK::In, "start_x"); x != nullptr && member(kind, DK::In, "start_y") != nullptr) return {x, member(kind, DK::In, "start_y")};
  return {nullptr, nullptr};
}

bool world_kind(Decl& kind) { auto [x, y] = at_fields(kind); return x != nullptr && y == nullptr; }
bool quaternion(const Type* t) {
  if (t == nullptr || t->kind != TK::Struct || t->decl == nullptr || t->decl->members.size() != 4) return false;
  for (const char* name : {"x", "y", "z", "w"}) {
    bool found = false;
    for (const DeclP& m : t->decl->members) if (m->name == name && m->vtype != nullptr && m->vtype->kind == TK::Float) found = true;
    if (!found) return false;
  }
  return true;
}
bool world_override(const LevelThing& t, int what) { return what == 11 ? t.rot.kind != LJ::Null : what >= 5 && what <= 10 ? t.scale.kind != LJ::Null : false; }

std::vector<Decl*> kinds_named(const Project& p, const std::string& name) {
  std::vector<Decl*> out;
  for (const auto& m : p.modules) {
    for (const DeclP& d : m->decls) {
      if (d->kind == DK::Kind && d->name == name) out.push_back(d.get());
    }
  }
  return out;
}

const GenInfo* gen_named(const std::vector<GenInfo>& gens, const std::string& id) {
  for (const GenInfo& g : gens) {
    if (g.id == id) return &g;
  }
  return nullptr;
}

// Empty when `v` is a value of a generator's param, else why not.
std::string param_fits(const LJ& v, const GenParam& p, const std::vector<std::string>& biomes) {
  auto range = [&]() -> std::string {
    double x = std::strtod(v.text.c_str(), nullptr);
    if ((!p.low.empty() && x < std::strtod(p.low.c_str(), nullptr)) || (!p.high.empty() && x > std::strtod(p.high.c_str(), nullptr)))
      return "it's " + (p.low.empty() ? std::string("at most ") + p.high : p.high.empty() ? "at least " + p.low : p.low + " to " + p.high);
    return "";
  };
  if (p.type == "f64" || p.type == "f32") return v.kind != LJ::Num ? "it's a number" : range();
  if (p.type == "i32" || p.type == "u32") {
    if (!is_whole(v)) return "it's a whole number";
    if (p.type == "u32" && (v.text[0] == '-' || std::strtoull(v.text.c_str(), nullptr, 10) > 0xffffffffULL)) return "it's 0 to 4294967295";
    if (p.type == "i32" && (std::strtoll(v.text.c_str(), nullptr, 10) < -2147483648LL || std::strtoll(v.text.c_str(), nullptr, 10) > 2147483647LL)) return "it fits in 32 bits";
    return range();
  }
  if (p.type == "bool") return v.kind == LJ::Bool ? "" : "it's true or false";
  if (p.type == "text") return v.kind == LJ::Str ? "" : "it's text, in quotes";
  if (p.type == "biome") {
    if (v.kind != LJ::Str) return "it's a biome's name, in quotes";
    if (!biomes.empty() && std::find(biomes.begin(), biomes.end(), v.text) == biomes.end()) return "keel/biome has no biome " + v.text;
    return "";
  }
  if (p.type == "enum") {
    if (v.kind == LJ::Str && std::find(p.values.begin(), p.values.end(), v.text) != p.values.end()) return "";
    std::string l;
    for (const std::string& x : p.values) l += (l.empty() ? "" : ", ") + x;
    return "it's one of " + l + ", in quotes";
  }
  return "its type " + p.type + " isn't one a level holds";
}

// GENERATORS.md's categories. Terrain is ground that a level's terrain is made from.
const char* const kCategories[] = {"ground", "water", "flora", "fauna", "people", "structure", "settlement", "road", "vehicle", "prop", "sky", "material"};

LJ num(long long n);

// True when the level uses the scene: a seed, a kind generator or a spawn rule.
bool scene_of(const Level& level) {
  if (level.seed.kind != LJ::Null) return true;
  for (const LevelGen& g : level.gens) {
    if (!g.gen.empty() && g.gen.find(':') == std::string::npos) return true;
  }
  for (const LevelThing& t : level.things) {
    if (t.spawn.kind != LJ::Null) return true;
  }
  return false;
}

// The walk layer, as the solver reads it: its fill and each painted chunk's text. None: every cell is walkable.
mol_scene::Walk walk_of(const Level& level, Chunks& chunks) {
  mol_scene::Walk w;
  for (const LevelLayer& l : level.layers) {
    if (l.name != "walk") continue;
    w.fill = l.fill;
    for (const LevelChunk& c : l.chunks) {
      std::string body;
      if (chunks.read(chunk_path(chunks.level_path, l.name, c.cx, c.cy), body)) w.chunks[(long long)c.cy * 65536 + c.cx] = body;
    }
  }
  return w;
}

// The line of what a note ("KIND KEY: why") is about: the thing, or the generator whose rows hold that key.
int scene_line(const Level& level, const std::string& note) {
  const std::string head = note.substr(0, note.find(':'));
  const std::string kind = head.substr(0, head.find(' ')), key = head.substr(head.find(' ') + 1);
  for (const LevelThing& t : level.things) {
    if (t.kind == kind && t.key.text == key) return t.line;
  }
  for (const LevelGen& g : level.gens) {
    const long long k = std::strtoll(key.c_str(), nullptr, 10), k0 = g.key.kind == LJ::Num ? std::strtoll(g.key.text.c_str(), nullptr, 10) : 1;
    if (g.gen == kind && k >= k0 && k < k0 + std::strtoll(g.count.text.c_str(), nullptr, 10)) return g.line;
  }
  return 1;
}

// --- Transforms (EU1): a placed thing's rot, scale and parent. level_xform.hpp has the maths. ---

// What a kind's field takes of a placed thing's world transform, by name: 0 x, 1 y (its at fields), 2 yaw, 3 pitch,
// 4 roll, 5 scale, 6 scale_x, 7 scale_y, 8 scale_z, 9 rot (a vec3: yaw, pitch, roll), 10 scale (a vec3: x, up, y),
// 11 world turn (a structural quaternion). -1 for
// none. A field of another type than a number (or a vec3 for 9 and 10) takes nothing: it's an ordinary field.
int taken_by(Decl& kind, const std::string& field) {
  Decl* m = member(kind, DK::In, field);
  if (m == nullptr || m->vtype == nullptr) return -1;
  const TK tk = m->vtype->kind;
  const bool number = tk == TK::Float || tk == TK::Int;
  auto [x, y] = at_fields(kind);
  if (m == x && y != nullptr) return 0;
  if (m == y) return 1;
  if (number && field == "yaw") return 2;
  if (number && field == "pitch") return 3;
  if (number && field == "roll") return 4;
  if (number && field == "scale") return 5;
  if (number && field == "scale_x") return 6;
  if (number && field == "scale_y") return 7;
  if (number && field == "scale_z") return 8;
  if (field == "turn" && world_kind(kind) && quaternion(m->vtype)) return 11;
  if (tk == TK::Vec3 && field == "rot") return 9;
  if (tk == TK::Vec3 && field == "scale") return 10;
  return -1;
}

// How a field's value is written: -1 a real (decimal text), 0 a whole number (rounded half away from zero), F > 0 fixed
// point with F fraction bits (its raw value), -2 a vec3 of reals.
int value_kind(const Type* t) {
  if (t == nullptr) return -1;
  if (t->kind == TK::Vec3) return -2;
  if (t->kind == TK::Int) return t->frac;
  return -1;
}

struct Takes {
  std::string field;
  int what = -1, kind = -1;
};
std::vector<Takes> takes_of(Decl& kind) {
  std::vector<Takes> out;
  for (DeclP& m : kind.members) {
    if (m->kind != DK::In) continue;
    const int what = taken_by(kind, m->name);
    if (what >= 0) out.push_back({m->name, what, value_kind(m->vtype)});
  }
  return out;
}

// A world value as a level writes it for a field (`kind` as Takes'): a real or a whole number as take gives it, and fixed
// point as the number its raw value is, so it's a step of the field's type.
std::string spelled_take(const mol_xform::Xf& w, int what, int kind) {
  const std::string v = mol_world::take(w, what, kind);
  return kind > 0 ? number_text(Exact(std::strtoll(v.c_str(), nullptr, 10)), kind) : v;
}

// The level's things as the game spawns them at the level's own seed, each with its world transform: the scene solves
// the things with no parent (a parented one takes no part in it), then each parented thing follows its parent. `notes`
// are what the scene couldn't make.
LJ without_children(const LJ& root) {
  std::vector<LJ> children;
  return mol_xform::rooted(root, children);
}

std::vector<LJ> placed_worlds(const std::string& text, const Level& level, Chunks& chunks, std::map<std::string, mol_xform::Xf>& worlds, std::string& why) {
  LJ whole_level;
  std::string bad;
  parse_lj(text, whole_level, bad);
  std::vector<LJ> children;
  const LJ root = mol_xform::rooted(whole_level, children);
  std::vector<std::string> notes;
  std::vector<LJ> things;
  if (scene_of(level)) things = mol_scene::world_things(root, -1, walk_of(level, chunks), notes);
  else if (const LJ* t = root.find("things")) things = t->items;
  things.insert(things.end(), children.begin(), children.end());
  why = mol_world::place(things, worlds, &notes);
  return things;
}

void xform_problems(const Level& level, const std::string& source, Chunks& chunks, const Project* game, std::vector<LevelProblem>& out) {
  using namespace mol_xform;
  auto bad = [&](int line, const std::string& m, Code c) { out.push_back({c, line, m}); };
  auto notice = [&](int line, const std::string& m) { out.push_back({Code::MOL1404, line, m, true}); };
  const size_t had = out.size();
  std::map<std::string, const LevelThing*> things;
  for (const LevelThing& t : level.things) things[t.kind + " " + t.key.text] = &t;
  std::set<std::string> parents;
  for (const LevelThing& t : level.things) {
    const LJ* k = t.parent.kind == LJ::Obj ? t.parent.find("kind") : nullptr;
    const LJ* key = t.parent.kind == LJ::Obj ? t.parent.find("key") : nullptr;
    if (k != nullptr && key != nullptr) parents.insert(k->text + " " + key->text);
  }
  // The values, each in its one shape and to its step, so every engine reads the same number.
  for (const LevelThing& t : level.things) {
    const std::string name = t.kind + " " + where(t.key);
    const bool parented = t.parent.kind != LJ::Null;
    if (mol_world::point(t.at) && (parented || parents.count(t.kind + " " + t.key.text))) bad(t.line, name + ": 3D parenting is unsupported", Code::MOL1401);
    auto exact = [&](const LJ& v, i64 unit, i64 lo, i64 hi, const std::string& what, const std::string& range) {
      i64 u = 0;
      bool whole = true;
      if (v.kind != LJ::Num || !units(v.text, unit, u, &whole) || !whole || u < lo || u > hi) {
        bad(t.line, name + "'s " + what + " " + where(v) + " is " + range + ", to a " + (unit == kTurn ? "thousandth" : "ten-thousandth"), Code::MOL1401);
        return false;
      }
      return true;
    };
    if (t.rot.kind == LJ::Arr && t.rot.items.size() == 3) {
      for (const LJ& v : t.rot.items) exact(v, kTurn, -kMostTurn, kMostTurn, "rot", "degrees from -360 to 360");
    } else if (t.rot.kind != LJ::Null) {
      if (t.rot.kind != LJ::Num) bad(t.line, name + "'s rot is degrees: a yaw, or [yaw, pitch, roll]", Code::MOL1401);
      else exact(t.rot, kTurn, -kMostTurn, kMostTurn, "rot", "degrees from -360 to 360");
    }
    if (t.scale.kind == LJ::Arr && t.scale.items.size() == 3) {
      for (const LJ& v : t.scale.items) exact(v, kSpot, kLeastScale, kMostScale, "scale", "0.001 to 1000");
    } else if (t.scale.kind != LJ::Null) {
      if (t.scale.kind != LJ::Num) bad(t.line, name + "'s scale is a factor, or [x, up, y]", Code::MOL1401);
      else exact(t.scale, kSpot, kLeastScale, kMostScale, "scale", "0.001 to 1000");
    }
    if (parented) {
      const LJ* k = t.parent.kind == LJ::Obj ? t.parent.find("kind") : nullptr;
      const LJ* key = t.parent.kind == LJ::Obj ? t.parent.find("key") : nullptr;
      if (k == nullptr || key == nullptr || k->kind != LJ::Str || (key->kind != LJ::Num && key->kind != LJ::Str) || t.parent.fields.size() != 2) {
        bad(t.line, name + "'s parent is {\"kind\", \"key\"}: another thing the level places", Code::MOL1401);
      } else if (things.count(k->text + " " + key->text) == 0) {
        bool row = false;
        for (const LevelGen& g : level.gens) row = row || g.gen == k->text;
        bad(t.line, name + "'s parent " + k->text + " " + where(*key) + " isn't placed" + (row ? ": a generator's row is a parent once it's baked" : ""), Code::MOL1402);
      }
      if (t.spawn.kind != LJ::Null) bad(t.line, name + " has a parent and a spawn rule: a parented thing is placed from its parent, so it has no spawn rule", Code::MOL1401);
    }
    if ((parented || parents.count(t.kind + " " + t.key.text) != 0) && t.at.kind == LJ::Arr && t.at.items.size() == 2) {
      for (const LJ& v : t.at.items) exact(v, kSpot, -kFar, kFar, parented ? "at (from its parent)" : "at", "within 214748 cells");
    }
  }
  // Loops: a thing whose parents come back round to it.
  std::set<std::string> said;
  for (const LevelThing& t : level.things) {
    std::vector<std::string> chain;
    std::string at = t.kind + " " + t.key.text;
    while (true) {
      if (std::find(chain.begin(), chain.end(), at) != chain.end()) {
        if (at != t.kind + " " + t.key.text) break;  // It joins a loop it isn't in: that loop's own things say it.
        std::vector<std::string> loop = chain;
        std::sort(loop.begin(), loop.end());
        std::string list;
        for (const std::string& n : chain) list += n + " -> ";
        if (said.insert(loop.front() + "|" + std::to_string(loop.size())).second)
          bad(t.line, chain.size() == 1 ? at + " is its own parent" : "the parents go round in a loop: " + list + at, Code::MOL1403);
        break;
      }
      auto it = things.find(at);
      if (it == things.end() || it->second->parent.kind != LJ::Obj) break;
      chain.push_back(at);
      const LJ* k = it->second->parent.find("kind");
      const LJ* key = it->second->parent.find("key");
      if (k == nullptr || key == nullptr) break;
      at = k->text + " " + key->text;
    }
  }
  if (out.size() != had) return;
  // The world each makes, at the level's own seed.
  std::map<std::string, Xf> worlds;
  std::string why;
  placed_worlds(source, level, chunks, worlds, why);
  if (!why.empty()) {
    const std::string head = why.substr(0, why.find_first_of(":'"));
    auto it = things.find(head);
    bad(it != things.end() ? it->second->line : 1, why, Code::MOL1401);
    return;
  }
  const long long width = whole(level.width), height = whole(level.height);
  for (const LevelThing& t : level.things) {
    const std::string id = t.kind + " " + t.key.text, name = t.kind + " " + where(t.key);
    auto it = worlds.find(id);
    if (it == worlds.end()) continue;  // Not made at this seed: MOL0809 says why.
    const Xf& w = it->second;
    const std::string spot = "[" + text(w.x, kSpot) + ", " + text(w.y, kSpot) + "]";
    if (t.parent.kind != LJ::Null && (w.x < 0 || w.y < 0 || w.x >= width * kSpot || w.y >= height * kSpot)) bad(t.line, name + "'s world spot " + spot + " (its parent's, and its at from there) is outside the level", Code::MOL0801);
    if (parents.count(id) != 0 && (w.pitch != 0 || w.roll != 0)) notice(t.line, name + " has pitch or roll, and its children take only its yaw and scale: a level is a map, with no height for a child to rise to");
    const bool turned = t.parent.kind != LJ::Null || t.rot.kind != LJ::Null || t.scale.kind != LJ::Null;
    if (game == nullptr || game->lowers_cut) continue;
    if (mol_scene::world_row(thing_object(t))) {
      if (t.at.kind != LJ::Null) if (std::string why = mol_world::spot(t.at); !why.empty()) bad(t.line, name + ": " + why, Code::MOL1401);
      const auto kinds = kinds_named(*game, t.kind);
      if (kinds.size() == 1 && world_kind(*kinds[0])) {
        Decl& kind = *kinds[0];
        if (t.rot.kind != LJ::Null && taken_by(kind, "turn") != 11) bad(t.line, name + ": rot requires in turn with floating x/y/z/w quaternion fields", Code::MOL1401);
        if (t.scale.kind != LJ::Null && taken_by(kind, "scale") < 0) bad(t.line, name + ": scale requires a numeric or Vec3 in scale", Code::MOL1401);
        if (taken_by(kind, "scale") == 5 && (w.sx != w.sy || w.sy != w.sz)) bad(t.line, name + ": nonuniform world scale cannot fit scalar in scale", Code::MOL1401);
        continue;
      }
    }
    if (!turned) continue;
    std::vector<Decl*> found = kinds_named(*game, t.kind);
    if (found.size() != 1) continue;  // The built-in shape draws its whole transform; another is MOL0802's.
    Decl& kind = *found[0];
    std::vector<Takes> takes = takes_of(kind);
    auto has = [&](int what) {
      for (const Takes& k : takes) {
        if (k.what == what) return true;
      }
      return false;
    };
    std::vector<std::string> left;
    if (t.parent.kind != LJ::Null && !has(0)) left.push_back("its world spot " + spot + ": " + t.kind + " has no `in x` and `in y` (or `in start_x` and `in start_y`)");
    if (w.yaw != 0 && !has(2) && !has(9)) left.push_back("its yaw " + text(w.yaw, kTurn) + ": " + t.kind + " has no `in yaw` (or `in rot: vec3`), so it spawns unturned");
    if (w.pitch != 0 && !has(3) && !has(9)) left.push_back("its pitch " + text(w.pitch, kTurn) + ": " + t.kind + " has no `in pitch` (or `in rot: vec3`)");
    if (w.roll != 0 && !has(4) && !has(9)) left.push_back("its roll " + text(w.roll, kTurn) + ": " + t.kind + " has no `in roll` (or `in rot: vec3`)");
    const bool uniform = w.sx == w.sy && w.sy == w.sz, axes = has(6) || has(7) || has(8) || has(10);
    const std::string scale = uniform ? text(w.sx, kSpot) : "[" + text(w.sx, kSpot) + ", " + text(w.sy, kSpot) + ", " + text(w.sz, kSpot) + "]";
    if ((w.sx != kSpot || w.sy != kSpot || w.sz != kSpot) && !has(5) && !axes) left.push_back("its scale " + scale + ": " + t.kind + " has no `in scale` (or `in scale_x`, `in scale_y` and `in scale_z`), so it spawns at its own size");
    else if (!uniform && !axes) left.push_back("its scale " + scale + " isn't one number: " + t.kind + "'s `in scale` takes its x, " + text(w.sx, kSpot) + ", and not its up and y");
    else if (axes) {
      if (w.sx != kSpot && !has(6) && !has(10)) left.push_back("its scale's x " + text(w.sx, kSpot) + ": " + t.kind + " has no `in scale_x`");
      if (w.sy != kSpot && !has(7) && !has(10)) left.push_back("its scale's up " + text(w.sy, kSpot) + ": " + t.kind + " has no `in scale_y`");
      if (w.sz != kSpot && !has(8) && !has(10)) left.push_back("its scale's y " + text(w.sz, kSpot) + ": " + t.kind + " has no `in scale_z`");
    }
    for (const std::string& l : left) notice(t.line, name + " doesn't take " + l);
    for (const Takes& k : takes) {
      if (k.what <= 1 && t.parent.kind == LJ::Null) continue;  // Its own at, checked as any at is.
      Decl* field = member(kind, DK::In, k.field);
      const std::string v = spelled_take(w, k.what, k.kind);
      LJ value;
      std::string unread;
      parse_lj(v, value, unread);
      if (std::string fit = fits(value, field->vtype, true); !fit.empty()) {
        bad(t.line, name + ": its world " + k.field + " " + v + " doesn't fit " + k.field + ": " + fit, Code::MOL0803);
        continue;
      }
      // A whole-number field takes it rounded, and says so.
      if (k.kind == 0 && mol_xform::take(w, k.what, -1).find('.') != std::string::npos) notice(t.line, name + "'s " + k.field + " is a whole number, so it takes " + mol_xform::take(w, k.what, -1) + " as " + v);
    }
  }
}

// Everything wrong with a level as text, against the game when there's one. Lines are the text's.
std::vector<LevelProblem> level_problems(const std::string& text, Chunks& chunks, const Project* game, const Palette* pal, Level* keep = nullptr) {
  std::vector<LevelProblem> out;
  Level level;
  if (!read_level(text, level, out)) return out;
  if (game != nullptr && has_behaviours(*game)) {
    LJ root; std::string why; parse_lj(text, root, why);
    const LJ* record = nullptr;
    if (std::string problem = mol_behaviour::outside(root, behaviour_schema(*game, false), &record); !problem.empty()) {
      out.push_back({Code::MOL1603, record != nullptr ? record->line : 1, problem});
      return out;
    }
  }
  auto bad = [&](int line, const std::string& m, Code c = Code::MOL0801) { out.push_back({c, line, m}); };
  long long width = whole(level.width), height = whole(level.height);
  auto inside = [&](const LJ& at) {
    double x = std::strtod(at.items[0].text.c_str(), nullptr), y = std::strtod(at.items[1].text.c_str(), nullptr);
    return x >= 0 && y >= 0 && x < double(width) && y < double(height);
  };
  auto ids = [&](const std::vector<LevelEntry>& list, const char* what) {
    std::set<std::string> seen;
    for (const LevelEntry& e : list) {
      if (!seen.insert(e.id.text).second) bad(e.line, std::string(what) + " " + e.id.text + " is listed twice");
    }
    return seen;
  };
  std::set<std::string> biome_ids = ids(level.biomes, "biome"), team_ids = ids(level.teams, "team"), player_ids = ids(level.players, "player");
  for (const LevelEntry& b : level.biomes) {
    if (pal != nullptr && !pal->biomes.empty() && std::find(pal->biomes.begin(), pal->biomes.end(), b.name) == pal->biomes.end())
      bad(b.line, "biome " + b.id.text + " is " + b.name + ", and keel/biome has no biome by that name", Code::MOL0806);
  }
  for (const LevelEntry& p : level.players) {
    if (p.team.kind != LJ::Null && team_ids.count(p.team.text) == 0) bad(p.line, "player " + p.id.text + "'s team " + where(p.team) + " isn't in \"teams\"");
    if (p.start.kind != LJ::Null && !inside(p.start)) bad(p.line, "player " + p.id.text + "'s start " + where(p.start) + " is outside the level");
  }
  std::set<std::string> regions;
  for (const LevelRegion& r : level.regions) {
    if (!lower_snake(r.name)) bad(r.line, "region \"" + r.name + "\" is named in lower_snake, so a rule can name it");
    if (!regions.insert(r.name).second) bad(r.line, "region " + r.name + " is listed twice");
    if (!r.polygon && r.points.size() == 4 && !(std::strtod(r.points[0].text.c_str(), nullptr) < std::strtod(r.points[2].text.c_str(), nullptr) && std::strtod(r.points[1].text.c_str(), nullptr) < std::strtod(r.points[3].text.c_str(), nullptr)))
      bad(r.line, "region " + r.name + "'s rect goes from its low corner to its high one: x0 < x1 and y0 < y1");
    if (r.polygon && r.points.size() < 3) bad(r.line, "region " + r.name + "'s polygon has 3 corners at least");
    if (r.biome.kind != LJ::Null && biome_ids.count(r.biome.text) == 0) bad(r.line, "region " + r.name + "'s biome " + where(r.biome) + " isn't in \"biomes\"");
  }
  // Placed things.
  std::set<std::string> things;
  for (const LevelThing& t : level.things) {
    std::string name = t.kind + " " + where(t.key);
    if (!things.insert(t.kind + "\n" + write_lj(t.key)).second) bad(t.line, name + " is placed twice: a key is one row");
    // A parented thing's at is from its parent: xform_problems checks its world spot instead.
    const bool parented = t.parent.kind != LJ::Null, turned = parented || t.rot.kind != LJ::Null || t.scale.kind != LJ::Null;
    if (t.at.kind != LJ::Null && t.at.items.size() == 2 && !parented && !inside(t.at)) bad(t.line, name + " at " + where(t.at) + " is outside the level");
    if (t.owner.kind != LJ::Null && !level.players.empty() && player_ids.count(t.owner.text) == 0) bad(t.line, name + "'s owner " + where(t.owner) + " isn't in \"players\"");
    // A cut holds its own kinds: check_cut_level maps the things onto them, and the full game's check has these.
    if (game == nullptr || game->lowers_cut) continue;
    std::vector<Decl*> found = kinds_named(*game, t.kind);
    if (t.kind == "shape" && found.empty()) {
      // The built-in kind: an editor-placed shape, a packages/shapes node the game hands its app to draw.
      if (mol_world::point(t.at)) bad(t.line, name + ": a built-in shape takes map at [x,y], not world at [x,y,z]", Code::MOL0803);
      LJ node;
      for (const auto& [field, value] : t.fields) {
        if (field == "node") node = value;
      }
      std::function<std::string(const LJ&)> node_why = [&](const LJ& n) -> std::string {
        if (n.kind != LJ::Obj) return "a node is an object";
        const LJ* sh = n.find("shape");
        const LJ* op = n.find("op");
        if ((sh == nullptr) == (op == nullptr)) return "a node has a \"shape\" (a packages/shapes id) or an \"op\" over \"parts\"";
        if (sh != nullptr) return sh->kind == LJ::Str && !sh->text.empty() ? "" : "its \"shape\" is a packages/shapes id, as \"box\"";
        if (op->kind != LJ::Str || (op->text != "union" && op->text != "smooth" && op->text != "cut" && op->text != "intersect")) return "its \"op\" is union, smooth, cut or intersect";
        const LJ* parts = n.find("parts");
        if (parts == nullptr || parts->kind != LJ::Arr || parts->items.empty()) return "an op has \"parts\", a list of nodes";
        for (const LJ& part : parts->items) {
          std::string why = node_why(part);
          if (!why.empty()) return "a part: " + why;
        }
        return "";
      };
      for (const auto& [field, value] : t.fields) {
        if (field != "node") bad(t.line, name + ": a shape's only field is \"node\", the packages/shapes node it draws", Code::MOL0803);
      }
      if (node.kind == LJ::Null) bad(t.line, name + " has no \"fields\": {\"node\": ...}, the packages/shapes node it draws", Code::MOL0803);
      else if (std::string why = node_why(node); !why.empty()) bad(t.line, name + "'s node: " + why, Code::MOL0803);
      if (t.at.kind == LJ::Null && t.spawn.kind == LJ::Null && !parented) bad(t.line, name + " is a shape placed \"at\" [x, y], or by a \"spawn\" rule", Code::MOL0803);
      if (t.owner.kind != LJ::Null) bad(t.line, name + ": a shape has no owner", Code::MOL0803);
      continue;
    }
    if (found.size() != 1) {
      bad(t.line, found.empty() ? "the game has no kind " + t.kind + " to place" : "two modules have a kind " + t.kind + ": a level names one", Code::MOL0802);
      continue;
    }
    Decl& kind = *found[0];
    const bool world = world_kind(kind);
    if (std::string why = mol_world::record(thing_object(t), world, taken_by(kind, "turn") == 11, taken_by(kind, "scale") == 5, taken_by(kind, "scale") == 5 || taken_by(kind, "scale") == 10); !why.empty()) bad(t.line, name + ": " + why, Code::MOL1401);
    Decl* key = key_of(kind);
    if (key == nullptr) {
      bad(t.line, t.kind + " has no key, so it can't be placed: give it `key id: u32`", Code::MOL0802);
      continue;
    }
    auto fit = [&](const LJ& v, Decl* field, const std::string& what) {
      std::string why = fits(v, field->vtype, true);
      if (!why.empty()) bad(t.line, name + ": " + what + " " + where(v) + " doesn't fit " + field->name + ": " + why, Code::MOL0803);
    };
    fit(t.key, key, "key");
    std::set<std::string> given;
    auto [x, y] = at_fields(kind);
    if (world) {
      if (parented) bad(t.line, name + ": 3D parenting is unsupported", Code::MOL1401);
      if (t.at.kind != LJ::Null) { fit(t.at, x, "at"); given.insert(x->name); }
      else if (t.spawn.kind != LJ::Null) given.insert(x->name);
    } else if (parented) {
      if (x != nullptr) given.insert(x->name), given.insert(y->name);
    } else if (t.at.kind != LJ::Null) {
      if (x == nullptr || t.at.items.size() != 2) bad(t.line, name + " has at which does not fit its map inputs", Code::MOL0803);
      else fit(t.at.items[0], x, "at"), fit(t.at.items[1], y, "at"), given.insert(x->name), given.insert(y->name);
    } else if (t.spawn.kind != LJ::Null) {
      if (x == nullptr) bad(t.line, name + " has a spawn rule but no position inputs", Code::MOL0803);
      else given.insert(x->name), given.insert(y->name);
    }
    if (t.owner.kind != LJ::Null) {
      if (Decl* o = member(kind, DK::In, "owner")) fit(t.owner, o, "owner"), given.insert("owner");
      else bad(t.line, name + " has an owner, and " + t.kind + " has no `in owner` for it", Code::MOL0803);
    }
    for (const auto& [field, value] : t.fields) {
      Decl* in = member(kind, DK::In, field);
      if (in == nullptr) {
        bad(t.line, name + ": " + t.kind + " has no `in " + field + "`: a placed thing sets its key and in fields", Code::MOL0803);
        continue;
      }
      if (!given.insert(field).second) {
        bad(t.line, name + ": " + field + " is given by \"" + (field == "owner" ? "owner" : "at") + "\" already", Code::MOL0803);
        continue;
      }
      if (!world && turned && taken_by(kind, field) >= 2) {
        bad(t.line, name + ": " + field + " is given by its transform (its rot, scale and parent) already", Code::MOL0803);
        continue;
      }
      fit(value, in, "field " + field + " =");
    }
    for (DeclP& m : kind.members) {
      if (m->kind == DK::In && given.count(m->name) == 0 && !(world ? world_override(t, taken_by(kind, m->name)) : turned && taken_by(kind, m->name) >= 2)) bad(t.line, name + " is missing `" + m->name + "`: every in field is set when it's placed" + (taken_by(kind, m->name) >= 2 ? std::string(" (with no rot, scale or parent its fields give it: set it in fields in the same batch)") : std::string()), Code::MOL0803);
    }
  }
  xform_problems(level, text, chunks, game, out);
  // Spawn rules: what they name is there, and their numbers are numbers.
  for (const LevelThing& t : level.things) {
    const std::string name = t.kind + " " + where(t.key);
    if (t.spawn.kind == LJ::Null) continue;
    if (t.spawn.kind != LJ::Obj) {
      bad(t.line, name + "'s \"spawn\" is an object: {\"region\"}, {\"anchor\", \"radius\" or \"offset\"}, {\"point\", \"radius\"} or {\"player\", \"radius\"}");
      continue;
    }
    bool world = mol_scene::world_row(thing_object(t));
    if (game != nullptr) { const auto kinds = kinds_named(*game, t.kind); if (kinds.size() == 1) world = world_kind(*kinds[0]); }
    if (world) {
      const LJ* point = t.spawn.find("point"), *offset = t.spawn.find("offset"), *anchor = t.spawn.find("anchor");
      if ((point != nullptr) == (anchor != nullptr) || t.spawn.find("region") || t.spawn.find("player")) bad(t.line, name + ": world spawn needs a point [x,y,z] or anchor with offset [dx,dy,dz]");
      if (point != nullptr) { if (std::string why = mol_world::spot(*point); !why.empty()) bad(t.line, name + ": " + why); if (offset) bad(t.line, name + ": offset needs an anchor"); }
      if (anchor != nullptr && (anchor->kind != LJ::Obj || anchor->find("kind") == nullptr || anchor->find("key") == nullptr || offset == nullptr)) bad(t.line, name + ": world anchor is {kind,key} with offset [dx,dy,dz]");
      if (offset != nullptr) if (std::string why = mol_world::spot(*offset); !why.empty()) bad(t.line, name + ": " + why);
      for (const char* f : {"radius", "apart"}) if (const LJ* v = t.spawn.find(f); v != nullptr && (v->kind != LJ::Num || !std::isfinite(std::strtod(v->text.c_str(), nullptr)) || std::strtod(v->text.c_str(), nullptr) < 0 || std::strtod(v->text.c_str(), nullptr) > (std::string(f) == "radius" ? 1e9 : 1e12))) bad(t.line, name + ": invalid world " + f);
      continue;
    }
    const LJ* region = t.spawn.find("region");
    const LJ* anchor = t.spawn.find("anchor");
    const LJ* point = t.spawn.find("point");
    const LJ* player = t.spawn.find("player");
    if ((region != nullptr) + (anchor != nullptr) + (point != nullptr) + (player != nullptr) > 1) bad(t.line, name + "'s spawn is in a region, about an anchor, a point or a player's start: one of them");
    if (region != nullptr && (region->kind != LJ::Str || regions.count(region->text) == 0)) bad(t.line, name + "'s spawn region " + where(*region) + " isn't in \"regions\"");
    if (anchor != nullptr && (anchor->kind != LJ::Obj || anchor->find("kind") == nullptr || anchor->find("kind")->kind != LJ::Str || anchor->find("key") == nullptr)) bad(t.line, name + "'s spawn anchor is {\"kind\", \"key\"}: the thing it's placed about");
    if (point != nullptr && (point->kind != LJ::Arr || point->items.size() != 2 || point->items[0].kind != LJ::Num || point->items[1].kind != LJ::Num || !inside(*point))) bad(t.line, name + "'s spawn point is [x, y] inside the level");
    if (player != nullptr && player_ids.count(player->text) == 0) bad(t.line, name + "'s spawn player " + where(*player) + " isn't in \"players\"");
    if (const LJ* offset = t.spawn.find("offset"); offset != nullptr && (anchor == nullptr || offset->kind != LJ::Arr || offset->items.size() != 2 || offset->items[0].kind != LJ::Num || offset->items[1].kind != LJ::Num))
      bad(t.line, name + "'s spawn offset is [dx, dy] from its anchor");
    for (const char* n : {"radius", "apart"}) {
      const LJ* v = t.spawn.find(n);
      if (v != nullptr && (v->kind != LJ::Num || std::strtod(v->text.c_str(), nullptr) < 0)) bad(t.line, name + "'s spawn " + n + " is a number from 0");
    }
  }
  // A kind generator: rows of one of the game's kinds, drawn from the seed. scene_solve.hpp.
  auto check_kind_gen = [&](const LevelGen& g) {
    const std::string name = "generator " + g.id;
    if (g.at.kind != LJ::Null && !g.region.empty()) bad(g.line, name + " is placed \"at\" a point or over a \"region\", not both");
    if (g.at.kind != LJ::Null && g.at.items.size() == 2 && !inside(g.at)) bad(g.line, name + " at " + where(g.at) + " is outside the level");
    if (!g.region.empty() && regions.count(g.region) == 0) bad(g.line, name + "'s region " + g.region + " isn't in \"regions\"");
    if (Exact raw; !raw_of(g.seed.text, 0, raw) || raw < 0 || raw > 0xffffffffLL) bad(g.line, name + "'s seed is 0 to 4294967295", Code::MOL0803);
    if (Exact raw; g.count.kind != LJ::Num || !raw_of(g.count.text, 0, raw) || raw < 0 || raw > 10000) bad(g.line, name + " makes a \"count\" of rows, 0 to 10000", Code::MOL0803);
    if (Exact raw; g.key.kind != LJ::Null && (g.key.kind != LJ::Num || !raw_of(g.key.text, 0, raw))) bad(g.line, name + "'s \"key\" is the first row's, a whole number", Code::MOL0803);
    if (g.density.kind != LJ::Null) bad(g.line, name + " makes \"count\" rows of " + g.gen + ", so it has no density", Code::MOL0803);
    for (const LJ* v : {&g.radius, &g.apart}) {
      if (v->kind != LJ::Null && (v->kind != LJ::Num || std::strtod(v->text.c_str(), nullptr) < 0)) bad(g.line, name + "'s " + (v == &g.radius ? "radius" : "apart") + " is a number from 0", Code::MOL0803);
    }
    if (g.radius.kind != LJ::Null && g.at.kind == LJ::Null) bad(g.line, name + " has a radius, about its \"at\"", Code::MOL0803);
    if (game == nullptr || game->lowers_cut) return;
    std::vector<Decl*> found = kinds_named(*game, g.gen);
    if (found.size() != 1) {
      bad(g.line, found.empty() ? name + " makes " + g.gen + ", and the game has no kind " + g.gen + ": a generator's \"gen\" is MODULE:NAME from the catalog, or one of the game's kinds" : "two modules have a kind " + g.gen + ": a level names one", Code::MOL0802);
      return;
    }
    Decl& kind = *found[0];
    Decl* key = key_of(kind);
    auto [x, y] = at_fields(kind);
    if (key == nullptr || x == nullptr) {
      bad(g.line, name + ": " + g.gen + (key == nullptr ? " has no key, so its rows can't be told apart: give it `key id: u32`" : " has no `in x` and `in y` (or `in start_x` and `in start_y`) for its rows' spots"), Code::MOL0802);
      return;
    }
    const long long key0 = g.key.kind == LJ::Num ? std::strtoll(g.key.text.c_str(), nullptr, 10) : 1, count = g.count.kind == LJ::Num ? std::strtoll(g.count.text.c_str(), nullptr, 10) : 0;
    for (long long k : {key0, key0 + std::max(0LL, count - 1)}) {
      std::string why = fits(num(k), key->vtype, true);
      if (!why.empty()) bad(g.line, name + "'s keys run " + std::to_string(key0) + " to " + std::to_string(key0 + count - 1) + ", and " + std::to_string(k) + " doesn't fit " + key->name + ": " + why, Code::MOL0803);
    }
    const bool world = y == nullptr;
    if (world) {
      if (std::string why = mol_world::spot(g.at); !why.empty()) bad(g.line, name + ": " + why, Code::MOL0803);
      if (!g.region.empty()) bad(g.line, name + ": world generators use at [x,y,z], not a map region", Code::MOL0803);
      for (const auto& f : {std::pair<const char*, const LJ*>{"radius", &g.radius}, {"apart", &g.apart}}) if (f.second->kind != LJ::Null && (!std::isfinite(std::strtod(f.second->text.c_str(), nullptr)) || std::strtod(f.second->text.c_str(), nullptr) > (std::string(f.first) == "radius" ? 1e9 : 1e12))) bad(g.line, name + ": invalid world " + f.first, Code::MOL0803);
    } else if (g.at.kind != LJ::Null && g.at.items.size() != 2) bad(g.line, name + ": map generator at is [x,y]", Code::MOL0803);
    std::set<std::string> given{x->name}; if (y != nullptr) given.insert(y->name);
    auto field_fits = [&](const std::string& field, const LJ& value, const std::string& what) {
      Decl* in = member(kind, DK::In, field);
      if (in == nullptr || in == x || in == y) {
        bad(g.line, name + ": " + g.gen + (in == nullptr ? " has no `in " + field + "`" : "'s " + field + " is its row's spot, which the generator picks"), Code::MOL0803);
        return;
      }
      const LJ* range = value.kind == LJ::Obj ? value.find("range") : nullptr;
      if (range != nullptr) {
        Exact lo, hi;
        if (range->kind != LJ::Arr || range->items.size() != 2 || !raw_of(range->items[0].text, 0, lo) || !raw_of(range->items[1].text, 0, hi) || lo > hi) {
          bad(g.line, name + ": " + what + field + "'s range is [LO, HI], whole numbers with LO at most HI", Code::MOL0803);
          return;
        }
        for (const LJ& end : range->items) {
          std::string why = fits(end, in->vtype, true);
          if (!why.empty()) bad(g.line, name + ": " + what + field + "'s range end " + where(end) + " doesn't fit " + field + ": " + why, Code::MOL0803);
        }
        return;
      }
      std::string why = fits(value, in->vtype, true);
      if (!why.empty()) bad(g.line, name + ": " + what + field + " = " + where(value) + " doesn't fit " + field + ": " + why, Code::MOL0803);
    };
    for (const auto& [p, value] : g.params) given.insert(p), field_fits(p, value, "param ");
    for (DeclP& m : kind.members) {
      if (m->kind == DK::In && given.count(m->name) == 0) bad(g.line, name + " doesn't set `" + m->name + "` of " + g.gen + ": every in field is a param, a value or {\"range\": [LO, HI]}", Code::MOL0803);
    }
    if (g.locked.kind == LJ::Null) return;
    if (g.locked.kind != LJ::Arr) return bad(g.line, name + "'s \"locked\" is a list of {\"key\", \"at\", \"fields\"}", Code::MOL0803);
    for (const LJ& l : g.locked.items) {
      const LJ* k = l.find("key");
      const LJ* at = l.find("at");
      long long kv = k != nullptr && k->kind == LJ::Num ? std::strtoll(k->text.c_str(), nullptr, 10) : key0 - 1;
      if (l.kind != LJ::Obj || kv < key0 || kv >= key0 + count) bad(g.line, name + "'s locked row " + write_lj(l) + " has a \"key\" from " + std::to_string(key0) + " to " + std::to_string(key0 + count - 1), Code::MOL0803);
      else if (at == nullptr || (world ? !mol_world::spot(*at).empty() : at->kind != LJ::Arr || at->items.size() != 2 || !inside(*at))) bad(g.line, name + "'s locked row " + k->text + " has an \"at\" [x, y] inside the level", Code::MOL0803);
      if (const LJ* f = l.find("fields"); f != nullptr && f->kind == LJ::Obj)
        for (const auto& [field, value] : f->fields) field_fits(field, value, "locked row " + (k != nullptr ? k->text : std::string("?")) + "'s ");
    }
  };
  // Placed generators, and terrain's.
  auto check_gen = [&](const LevelGen& g, bool terrain) {
    std::string name = terrain ? "terrain" : "generator " + g.id;
    if (!terrain && !g.gen.empty() && g.gen.find(':') == std::string::npos) return check_kind_gen(g);
    if (!terrain && g.at.kind == LJ::Null && g.region.empty()) bad(g.line, name + " is placed \"at\" a point or over a \"region\"");
    if (g.at.kind != LJ::Null && !g.region.empty()) bad(g.line, name + " is placed \"at\" a point or over a \"region\", not both");
    if (g.at.kind != LJ::Null && !inside(g.at)) bad(g.line, name + " at " + where(g.at) + " is outside the level");
    if (!g.region.empty() && regions.count(g.region) == 0) bad(g.line, name + "'s region " + g.region + " isn't in \"regions\"");
    // A catalog generator locked keeps a scene seed; one a static bake fixed keeps the seed it drew from (gen_seed).
    const auto seed_fits = [](const LJ* s) {
      Exact raw;
      return s != nullptr && (s->kind == LJ::Null || (s->kind == LJ::Num && raw_of(s->text, 0, raw) && raw >= 0 && raw <= 0xffffffffLL));
    };
    if (g.locked.kind != LJ::Null && (g.locked.kind != LJ::Obj || g.locked.fields.size() != 1 || !seed_fits(g.locked.find("seed"))))
      bad(g.line, name + "'s \"locked\" is {\"seed\": S}, the scene seed it keeps (0 to 4294967295, or null for a level with none)", Code::MOL0803);
    if (g.from.kind != LJ::Null && (g.from.kind != LJ::Obj || g.from.fields.size() != 3 || !seed_fits(g.from.find("seed")) || !seed_fits(g.from.find("genSeed")) || g.from.find("genSeed")->kind == LJ::Null ||
                                    g.from.find("version") == nullptr || g.from.find("version")->text != "molten-gen@2"))
      bad(g.line, name + "'s \"from\" is {\"genSeed\", \"seed\", \"version\": \"molten-gen@2\"}, as a static bake writes it", Code::MOL0803);
    if (g.locked.kind != LJ::Null && g.from.kind != LJ::Null) bad(g.line, name + " is locked or baked, not both: a baked one keeps its seed already", Code::MOL0803);
    if (pal == nullptr || pal->catalog.empty() || g.gen.empty()) return;
    const GenInfo* info = gen_named(pal->gens, g.gen);
    if (info == nullptr) {
      bad(g.line, name + " is " + g.gen + ", and the catalog's palette has no generator by that name: `molten level palette` lists them", Code::MOL0806);
      return;
    }
    // The version it was saved with: the catalog's, or one generators.json keeps. That one builds as saved, and an upgrade waits.
    const std::vector<GenParam>* params = &info->params;
    if (g.version != info->version) {
      const GenKept* kept = nullptr;
      for (const GenKept& k : info->kept) {
        if (k.version == g.version) kept = &k;
      }
      if (kept == nullptr) {
        bad(g.line, name + " is " + g.gen + " version " + g.version + ", which neither the catalog (" + info->version + ") nor " + info->module + "'s generators.json \"kept\" has, so nothing can make it: `molten level upgrade` moves it to " + info->version, Code::MOL0807);
        return;
      }
      if (!kept->same_params) params = &kept->params;
      out.push_back({Code::MOL0807, g.line, name + " is " + g.gen + " version " + g.version + ", and " + info->version + " is out: it builds as saved, and `molten level upgrade --gen " + (terrain ? "terrain" : g.id) + "` moves it", true});
    }
    if (info->scatter && g.region.empty()) bad(g.line, name + ": " + g.gen + " scatters over a region, with a density", Code::MOL0803);
    if (info->scatter && g.density.kind == LJ::Null) bad(g.line, name + ": " + g.gen + " scatters, so it has a \"density\": how many per 32x32 cells", Code::MOL0803);
    if (!info->scatter && g.density.kind != LJ::Null) bad(g.line, name + ": " + g.gen + " doesn't scatter, so it has no density", Code::MOL0803);
    if (Exact raw; !raw_of(g.seed.text, 0, raw) || raw < 0 || raw > 0xffffffffLL) bad(g.line, name + "'s seed is 0 to 4294967295", Code::MOL0803);
    std::set<std::string> given;
    for (const auto& [p, value] : g.params) {
      const GenParam* param = nullptr;
      for (const GenParam& q : *params) {
        if (q.name == p) param = &q;
      }
      if (param == nullptr) {
        bad(g.line, name + ": " + g.gen + " takes no `" + p + "`", Code::MOL0803);
        continue;
      }
      given.insert(p);
      std::string why = param_fits(value, *param, pal->biomes);
      if (!why.empty()) bad(g.line, name + ": param " + p + " " + where(value) + " doesn't fit " + param->type + ": " + why, Code::MOL0803);
    }
    for (const GenParam& q : *params) {
      if (q.fallback.empty() && given.count(q.name) == 0) bad(g.line, name + " is missing param `" + q.name + "`: it has no default", Code::MOL0803);
    }
    // Over a region that sets its biome, it has to grow there.
    for (const LevelRegion& r : level.regions) {
      if (r.name != g.region || r.biome.kind == LJ::Null || info->biomes.empty()) continue;
      for (const LevelEntry& b : level.biomes) {
        if (b.id.text == r.biome.text && std::find(info->biomes.begin(), info->biomes.end(), b.name) == info->biomes.end())
          bad(g.line, name + ": " + g.gen + " doesn't fit biome " + b.name + ", which region " + r.name + " sets: it fits " + [&] {
            std::string l;
            for (const std::string& x : info->biomes) l += (l.empty() ? "" : ", ") + x;
            return l;
          }(), Code::MOL0803);
      }
    }
  };
  const auto catalog_gen = std::find_if(level.gens.begin(), level.gens.end(), [](const LevelGen& g) { return g.gen.find(':') != std::string::npos; });
  if (pal != nullptr && pal->catalog.empty() && (catalog_gen != level.gens.end() || !level.terrain.gen.empty()))
    bad(catalog_gen == level.gens.end() ? level.terrain.line : catalog_gen->line, "there's no catalog/catalog.json above the level, and KEEL_CATALOG isn't set, so its generators can't be checked", Code::MOL0806);
  std::set<std::string> gen_ids;
  for (const LevelGen& g : level.gens) {
    if (!lower_snake(g.id)) bad(g.line, "generator \"" + g.id + "\" is named in lower_snake");
    if (!gen_ids.insert(g.id).second) bad(g.line, "generator " + g.id + " is listed twice");
    check_gen(g, false);
  }
  if (level.has_terrain && !level.terrain.gen.empty()) check_gen(level.terrain, true);
  // Painted layers: each chunk's file is there, holds what its digest says, and isn't all fill.
  std::set<std::string> layers;
  for (const LevelLayer& l : level.layers) {
    if (!lower_snake(l.name)) bad(l.line, "layer \"" + l.name + "\" is named in lower_snake");
    if (!layers.insert(l.name).second) bad(l.line, "layer " + l.name + " is listed twice");
    if (l.name == "biome" && l.fill != 0 && biome_ids.count(std::to_string(l.fill)) == 0) bad(l.line, "the biome layer's fill " + std::to_string(l.fill) + " isn't in \"biomes\"");
    std::set<std::pair<int, int>> seen;
    for (const LevelChunk& c : l.chunks) {
      std::string at = "layer " + l.name + "'s chunk " + std::to_string(c.cx) + "," + std::to_string(c.cy);
      if (!seen.insert({c.cx, c.cy}).second) bad(c.line, at + " is listed twice");
      if (c.cx < 0 || c.cy < 0 || (long long)c.cx * kChunk >= width || (long long)c.cy * kChunk >= height) {
        bad(c.line, at + " is outside the level");
        continue;
      }
      std::string file = chunk_path(chunks.level_path, l.name, c.cx, c.cy), body;
      std::vector<int> cells;
      if (!chunks.read(file, body)) bad(c.line, at + " has no file at " + file);
      else if (digest_of(body) != c.digest) bad(c.line, at + "'s file doesn't match its digest: it changed outside `molten level edit`, or the digest is wrong");
      else if (!cells_of(body, cells)) bad(c.line, at + "'s file isn't 32 lines of 64 hex digits");
      else if (std::all_of(cells.begin(), cells.end(), [&](int v) { return v == l.fill; })) bad(c.line, at + " is all fill, so it's left out");
      else if (l.name == "biome") {
        std::set<int> wrong;
        for (int v : cells)
          if (v != 0 && biome_ids.count(std::to_string(v)) == 0) wrong.insert(v);
        if (!wrong.empty()) bad(c.line, at + " paints biome " + std::to_string(*wrong.begin()) + ", which isn't in \"biomes\"");
      }
    }
  }
  // The scene at the level's own seed: a thing nothing fits is MOL0809, never left out quietly.
  if (std::none_of(out.begin(), out.end(), [](const LevelProblem& p) { return !p.notice; }) && scene_of(level)) {
    LJ root;
    std::string why;
    std::vector<std::string> notes;
    if (parse_lj(text, root, why)) mol_scene::world_things(without_children(root), -1, walk_of(level, chunks), notes);
    // One problem a line: a generator's rows that don't fit are named together, with the first one's why.
    std::map<int, std::vector<std::string>> by_line;
    std::vector<int> lines;
    for (const std::string& note : notes) {
      const int line = scene_line(level, note);
      if (by_line[line].empty()) lines.push_back(line);
      by_line[line].push_back(note);
    }
    for (int line : lines) {
      const std::vector<std::string>& n = by_line[line];
      if (n.size() == 1) {
        bad(line, "nothing fits " + n[0], Code::MOL0809);
        continue;
      }
      auto head = [](const std::string& x) { return x.substr(0, x.find(':')); };
      bad(line, "nothing fits " + std::to_string(n.size()) + " rows, " + head(n[0]) + " to " + head(n.back()) + ": " + head(n[0]) + n[0].substr(n[0].find(':')), Code::MOL0809);
    }
  }
  if (!level.behaviours.empty() && game != nullptr && std::none_of(out.begin(), out.end(), [](const LevelProblem& p) { return !p.notice; })) {
    if (game->lowers_cut) bad(level.behaviours.front().line, "behaviour attachments require a full-table target; supply an explicit cut without attachments", Code::MOL1603);
    else {
      LJ root; std::string why; parse_lj(text, root, why);
      std::map<std::string, mol_xform::Xf> worlds;
      const auto owners = placed_worlds(text, level, chunks, worlds, why);
      const auto problems = validate_behaviours(*game, root, owners);
      out.insert(out.end(), problems.begin(), problems.end());
    }
  }
  if (keep != nullptr) *keep = std::move(level);
  return out;
}

// --- A cut's level. ---
//
// A class build that lowers a cut (lower_c: a cartridge, an early 3D console) holds only the kinds and states its sections
// bring whole, in tables sized at build time. It starts on the game's level all the same: the level is the game's one
// map, and a cut is the game for a machine, not another game. So the cut's level is the level's things, solved at build
// time at the level's own seed (the seed the full game plays it at), less the things of kinds the cut drops (it holds
// no table for them). A kind the cut replaces whole takes the thing by key, at, owner and same-named in fields. The cut's
// C++ and TS play that level, and its ROM places the same rows as fixed tables before `event begin`, so the stand-in a
// replay plays starts on the rows its ROM does. Shapes, catalog generators and terrain aren't rows: a cut has none.

// The kind a cut holds by this name: one its sections bring whole. Null when the cut drops it.
Decl* held_kind(const Project& p, const std::string& name) {
  for (const auto& m : p.modules) {
    for (const DeclP& d : m->decls) {
      if (d->kind == DK::Kind && d->whole && d->name == name) return d.get();
    }
  }
  return nullptr;
}

// `Station whole` in `target gbc`: what a message calls the cut's kind.
std::string cut_kind_name(const Project& p, const Decl& kind) {
  std::string section;
  for (const SectionPart& part : p.parts) {
    if (part.whole && part.path == kind.name) section = part.section;
  }
  return "`" + kind.name + " whole`" + (section.empty() ? std::string() : " in `target " + section + "`");
}

// A level thing onto the cut's kind: its key, at, owner and fields, each by the kind's own member. Each problem says
// what `who` (the cut's kind) is missing, and `name` is the thing's. With `out`, the values in the kind's member order.
std::vector<std::string> map_to_cut(const LJ& t, Decl& kind, const std::string& name, const std::string& who, std::vector<std::pair<Decl*, LJ>>* out) {
  std::vector<std::string> problems;
  std::map<const Decl*, LJ> given;
  auto give = [&](Decl* field, const LJ& v, const std::string& what) {
    if (!given.emplace(field, v).second) {
      problems.push_back(name + "'s " + what + " goes to `in " + field->name + "` of " + who + ", which \"at\" or \"owner\" sets already");
      return;
    }
    std::string why = fits(v, field->vtype, true);
    if (!why.empty()) problems.push_back(name + "'s " + what + " " + where(v) + " doesn't fit `" + field->name + "` of " + who + ": " + why);
  };
  Decl* key = key_of(kind);
  const LJ* k = t.find("key");
  if (key == nullptr) problems.push_back(who + " has no key, so " + name + " has nowhere to go: give it `key id: u8`");
  else if (k != nullptr) give(key, *k, "key");
  if (const LJ* at = t.find("at"); at != nullptr && at->kind != LJ::Null) {
    auto [x, y] = at_fields(kind);
    if (x == nullptr) problems.push_back(name + " has \"at\", and " + who + " has no `in x` and `in y` (or `in start_x` and `in start_y`) for it");
    else if (y == nullptr) give(x, *at, "at");
    else if (at->kind == LJ::Arr && at->items.size() == 2) give(x, at->items[0], "at x"), give(y, at->items[1], "at y");
    else problems.push_back(name + " has a world at [x,y,z] which " + who + " cannot project into map coordinates");
  }
  if (const LJ* owner = t.find("owner"); owner != nullptr && owner->kind != LJ::Null) {
    if (Decl* o = member(kind, DK::In, "owner")) give(o, *owner, "owner");
    else problems.push_back(name + " has an owner, and " + who + " has no `in owner` for it");
  }
  if (const LJ* fields = t.find("fields"))
    for (const auto& [field, value] : fields->fields) {
      Decl* in = member(kind, DK::In, field);
      if (in == nullptr) problems.push_back(name + "'s field " + field + " has nowhere to go: " + who + " has no `in " + field + "`");
      else give(in, value, "field " + field);
    }
  for (DeclP& m : kind.members) {
    if (m->kind == DK::In && given.count(m.get()) == 0) problems.push_back(who + " has `in " + m->name + "`, and the level doesn't set it for " + name);
  }
  if (out != nullptr && problems.empty()) {
    for (DeclP& m : kind.members) {
      if (m->kind == DK::Key || m->kind == DK::In) out->emplace_back(m.get(), given[m.get()]);
    }
  }
  return problems;
}

// How many rows of a kind the cut keeps, read as lower_c reads `keep`: the machine's line, then its class's section's,
// then the cut's own name. -1 when it says none (lower_c says so).
int cut_keep(const Project& p, const Decl& kind) {
  const std::string& machine = active_machine();
  const TargetProfile* t = machine.empty() ? nullptr : target_list().find(machine);
  const std::string section = t != nullptr ? class_section(t->cls) : "";
  for (const std::string& name : {machine, section, p.target}) {
    if (name.empty()) continue;
    for (const DeclP& m : kind.members) {
      if (m->kind != DK::Keep) continue;
      for (const KeepLimit& k : m->keeps) {
        if (k.target == name) return std::atoi(k.count.c_str());
      }
    }
  }
  return -1;
}

// The cut's level, for a build that lowers a cut: MOL0810 for each thing of a kind it holds that it can't take, and
// project.cut_level_text, what the cut plays. Called once the level itself is clean.
std::vector<LevelProblem> check_cut_level(Project& project, Chunks& chunks) {
  std::vector<LevelProblem> out;
  LJ root;
  std::string why;
  Level level;
  std::vector<LevelProblem> unread;
  if (!parse_lj(project.level_text, root, why) || !read_level(project.level_text, level, unread)) return out;
  std::vector<std::string> notes;
  // Transforms (EU1) are baked: a cut plays rows, each at its world spot with its kind's turn and scale fields set.
  std::vector<LJ> children;
  const LJ rootless = mol_xform::rooted(root, children);
  std::vector<LJ> things = scene_of(level) ? mol_scene::world_things(rootless, -1, walk_of(level, chunks), notes) : rootless.find("things") != nullptr ? rootless.find("things")->items : std::vector<LJ>{};
  things.insert(things.end(), children.begin(), children.end());
  std::map<std::string, mol_xform::Xf> worlds;
  if (!mol_world::place(things, worlds, &notes).empty()) return out;  // The level's own check says why.
  for (LJ& t : things) {
    if (!mol_xform::moved(t)) continue;
    const LJ* kind_of = t.find("kind");
    Decl* kind = held_kind(project, kind_of != nullptr ? kind_of->text : "");
    if (kind == nullptr) continue;
    const mol_xform::Xf w = worlds[mol_xform::name_of(t)];
    const bool parented = t.find("parent") != nullptr && t.find("parent")->kind != LJ::Null;
    auto spelled = [&](const std::string& field, int what) {
      Decl* m = member(*kind, DK::In, field);
      return spelled_take(w, what, m != nullptr ? value_kind(m->vtype) : -1);
    };
    std::vector<std::pair<std::string, LJ>> baked;
    LJ fields;
    fields.kind = LJ::Obj;
    for (const auto& [name, value] : t.fields) {
      if (name == "fields") fields = value;
      else if (name != "rot" && name != "scale" && name != "parent" && !(name == "at" && parented)) baked.emplace_back(name, value);
    }
    if (parented) {
      auto [x, y] = at_fields(*kind);
      LJ at, ax, ay;
      std::string why;
      parse_lj(spelled(x != nullptr ? x->name : "", 0), ax, why);
      parse_lj(spelled(y != nullptr ? y->name : "", 1), ay, why);
      at.kind = LJ::Arr, at.items = {ax, ay};
      baked.emplace_back("at", at);
    }
    for (const Takes& k : takes_of(*kind)) {
      if (k.what <= 1) continue;
      LJ v;
      std::string why;
      parse_lj(spelled(k.field, k.what), v, why);
      fields.fields.erase(std::remove_if(fields.fields.begin(), fields.fields.end(), [&](const auto& f) { return f.first == k.field; }), fields.fields.end());
      fields.fields.emplace_back(k.field, v);
      sort_fields(fields.fields);
    }
    if (!fields.fields.empty()) baked.emplace_back("fields", fields);
    t.fields = baked;
  }
  LJ kept;
  kept.kind = LJ::Arr;
  std::set<std::pair<int, std::string>> said;
  for (const LJ& t : things) {
    const LJ* kind_of = t.find("kind");
    const LJ* key = t.find("key");
    Decl* kind = held_kind(project, kind_of != nullptr ? kind_of->text : "");
    if (kind == nullptr) continue;
    const std::string head = kind->name + " " + (key != nullptr ? where(*key) : std::string("?"));
    const int line = scene_line(level, head);
    // A generator's rows say it once for them all.
    std::string name = head;
    for (const LevelGen& g : level.gens) {
      if (g.line == line) name = "generator " + g.id + "'s " + kind->name + " rows";
    }
    std::vector<std::string> problems = map_to_cut(t, *kind, name, cut_kind_name(project, *kind), nullptr);
    for (const std::string& p : problems) {
      if (said.insert({line, p}).second) out.push_back({Code::MOL0810, line, p});
    }
    if (!problems.empty()) continue;
    LJ row;
    row.kind = LJ::Obj;
    for (const char* f : {"kind", "key", "owner", "at", "fields"}) {
      if (const LJ* v = t.find(f); v != nullptr && v->kind != LJ::Null) row.fields.emplace_back(f, *v);
    }
    kept.items.push_back(std::move(row));
  }
  // A ROM's table is sized at build time, and the level's rows start in it before anything else.
  std::map<const Decl*, std::vector<int>> rows;
  for (const LJ& t : kept.items) {
    Decl* kind = held_kind(project, t.find("kind")->text);
    rows[kind].push_back(scene_line(level, kind->name + " " + where(*t.find("key"))));
  }
  for (const auto& [kind, lines] : rows) {
    const int keep = cut_keep(project, *kind);
    if (keep >= 0 && int(lines.size()) > keep)
      out.push_back({Code::MOL0810, lines[size_t(keep)], "the level places " + std::to_string(lines.size()) + " rows of " + kind->name + ", and " + cut_kind_name(project, *kind) + " keeps " + std::to_string(keep) + ": keep more, or place fewer"});
  }
  LJ cut;
  cut.kind = LJ::Obj;
  for (const char* f : {"schema", "size", "regions"}) {
    if (const LJ* v = root.find(f)) cut.fields.emplace_back(f, *v);
  }
  cut.fields.emplace_back("things", std::move(kept));
  project.cut_level_text = out.empty() ? write_lj(cut) : "";
  return out;
}

// --- The game behind a level. ---

struct Game {
  bool loaded = false;
  Project project;
  Palette pal;
  Items problems;  // The game's own, which a level edit neither adds nor fixes.
  std::string entry;
};

std::string entry_for(const Args& a, const std::string& level_path) {
  if (!a.opt("entry").empty()) return a.opt("entry");
  ProjectFile p = find_project_file(level_path);
  if (p.found && p.error.empty()) return p.entry;
  // Else the game beside it whose `level` line names it, the first by file name.
  std::error_code ec;
  const fs::path folder = fs::path(level_path).parent_path().empty() ? fs::path(".") : fs::path(level_path).parent_path();
  const std::string line = "level \"" + fs::path(level_path).filename().string() + "\"";
  std::vector<std::string> games;
  for (const auto& f : fs::directory_iterator(folder, ec)) {
    if (f.path().extension() != ".mol") continue;
    std::istringstream text(read_file(f.path().string()));
    for (std::string l; std::getline(text, l);) {
      if (l.rfind(line, 0) == 0) games.push_back(f.path().string());
    }
  }
  std::sort(games.begin(), games.end());
  return games.empty() ? "" : games[0];
}

bool load_game(const std::string& entry, const std::string& level, Game& g) {
  g.entry = entry;
  g.pal = level_palette(level.empty() ? entry : level);
  if (entry.empty()) return false;
  Diagnostics diags;
  g_level_skip = true;
  if (load_project({entry}, g.project, diags)) check_project(g.project, diags);
  g_level_skip = false;
  g.problems = all_errors(g.project, diags);
  g.loaded = true;
  return true;
}

// The problems; a notice is left out, or added to the run's notices when `announce`.
Items as_items(const std::vector<LevelProblem>& problems, const std::string& file, bool announce = false) {
  Items out;
  for (const LevelProblem& p : problems) {
    const Span at{0, std::max(1, p.line), 1, std::max(1, p.line), 1};
    if (!p.notice) out.push_back({Diagnostic{p.code, at, p.message}, file});
    else if (announce) add_notice(p.code, at, p.message, file);
  }
  return out;
}

}  // namespace

// --- Generators: the engine's catalog, and each module's generators.json. ---

namespace {

// keel/biome's ids: the keys of BIOMES in its biomes.ts, in order. The one biome table a level names.
std::vector<std::string> biome_ids(const std::string& file) {
  std::vector<std::string> out;
  bool ok = false;
  std::string text = read_file(file, &ok);
  size_t at = text.find("export const BIOMES");
  if (!ok || at == std::string::npos) return out;
  size_t end = text.find("\n};", at);
  std::string body = text.substr(at, end == std::string::npos ? std::string::npos : end - at);
  for (size_t i = body.find("\n  "); i != std::string::npos; i = body.find("\n  ", i + 1)) {
    size_t j = i + 3, k = j;
    while (k < body.size() && ((body[k] >= 'a' && body[k] <= 'z') || body[k] == '_' || (body[k] >= '0' && body[k] <= '9'))) k += 1;
    if (k > j && body.compare(k, 3, ": {") == 0) out.push_back(body.substr(j, k - j));
  }
  return out;
}

std::string find_catalog(const std::string& from) {
  std::error_code ec;
  fs::path dir = fs::absolute(from.empty() ? "." : from, ec);
  if (!fs::is_directory(dir, ec)) dir = dir.parent_path();
  for (; !dir.empty(); dir = dir.parent_path()) {
    if (fs::is_regular_file(dir / "catalog" / "catalog.json", ec)) return (dir / "catalog" / "catalog.json").string();
    if (dir == dir.parent_path()) break;
  }
  const char* env = std::getenv("KEEL_CATALOG");
  return env != nullptr ? env : "";
}

}  // namespace

Palette level_palette(const std::string& from) {
  Palette out;
  out.catalog = find_catalog(from);
  if (out.catalog.empty()) return out;
  LJ root;
  std::string why;
  if (!parse_lj(read_file(out.catalog), root, why) || root.kind != LJ::Obj) {
    out.problems.push_back(out.catalog + " isn't JSON: " + why);
    return out;
  }
  fs::path engine = fs::path(out.catalog).parent_path().parent_path();
  const LJ* modules = root.find("modules");
  if (modules == nullptr) return out;
  for (const LJ& m : modules->items) {
    const LJ* id = m.find("id");
    const LJ* version = m.find("version");
    const LJ* source = m.find("sourceRepository");
    const LJ* path = source != nullptr ? source->find("path") : nullptr;
    if (id == nullptr || version == nullptr || path == nullptr) continue;
    if (id->text == "keel/biome") out.biomes = biome_ids((engine / path->text / "src" / "biomes.ts").string());
    fs::path file = engine / path->text / "generators.json";
    bool ok = false;
    std::string text = read_file(file.string(), &ok);
    if (!ok) continue;  // A module with no generators.json isn't in the palette.
    LJ g;
    if (!parse_lj(text, g, why) || g.kind != LJ::Obj || g.find("schema") == nullptr || g.find("schema")->text != "keel-generators@1" || g.find("generators") == nullptr) {
      out.problems.push_back(file.string() + " isn't keel-generators@1" + (why.empty() ? "" : ": " + why));
      continue;
    }
    for (const LJ& e : g.find("generators")->items) {
      GenInfo info;
      info.module = id->text;
      info.version = version->text;
      info.manifest = file.string();
      auto text_of_field = [&](const char* name) { const LJ* f = e.find(name); return f != nullptr && f->kind == LJ::Str ? f->text : std::string(); };
      info.name = text_of_field("name");
      info.entry = text_of_field("entry");
      info.category = text_of_field("category");
      info.id = info.module + ":" + info.name;
      if (!text_of_field("version").empty()) info.version = text_of_field("version");  // A generator's own version, over its module's.
      if (const LJ* n = e.find("native")) info.native = n->yes;
      if (const LJ* sc = e.find("scatter")) info.scatter = sc->yes;
      if (const LJ* b = e.find("biomes"))
        for (const LJ& x : b->items) info.biomes.push_back(x.text);
      auto params_of = [](const LJ* ps, std::vector<GenParam>& to) {
        if (ps == nullptr) return;
        for (const LJ& q : ps->items) {
          GenParam gp;
          auto f = [&](const char* name) { const LJ* v = q.find(name); return v == nullptr || v->kind == LJ::Null ? std::string() : v->kind == LJ::Str ? v->text : write_lj(*v); };
          gp.name = f("name");
          gp.type = f("type");
          gp.low = f("low");
          gp.high = f("high");
          gp.fallback = f("default");
          if (const LJ* vs = q.find("values"))
            for (const LJ& x : vs->items) gp.values.push_back(x.text);
          to.push_back(std::move(gp));
        }
      };
      params_of(e.find("params"), info.params);
      if (const LJ* ks = e.find("kept"))
        for (const LJ& k : ks->items) {
          GenKept kept;
          if (const LJ* v = k.find("version")) kept.version = v->text;
          if (const LJ* en = k.find("entry")) kept.entry = en->text;
          kept.same_params = k.find("params") == nullptr;
          params_of(k.find("params"), kept.params);
          if (!kept.version.empty()) info.kept.push_back(std::move(kept));
        }
      std::string wrong;
      if (!lower_snake(info.name)) wrong = "its \"name\" is lower_snake";
      else if (info.entry.empty()) wrong = "it names its \"entry\", the export that makes it";
      else if (info.category != "ui" && std::find(std::begin(kCategories), std::end(kCategories), info.category) == std::end(kCategories)) wrong = "\"" + info.category + "\" isn't a category";
      for (const GenParam& gp : info.params) {
        static const char* const types[] = {"f64", "f32", "i32", "u32", "bool", "text", "biome", "enum"};
        if (wrong.empty() && std::find_if(std::begin(types), std::end(types), [&](const char* t) { return gp.type == t; }) == std::end(types)) wrong = "param " + gp.name + "'s type " + gp.type + " isn't one a level holds";
      }
      if (!wrong.empty()) {
        out.problems.push_back(file.string() + ": generator " + info.name + " is left out: " + wrong);
        continue;
      }
      (info.category == "ui" ? out.ui : out.gens).push_back(std::move(info));
    }
  }
  std::sort(out.gens.begin(), out.gens.end(), [](const GenInfo& a, const GenInfo& b) { return a.id < b.id; });
  std::sort(out.ui.begin(), out.ui.end(), [](const GenInfo& a, const GenInfo& b) { return a.id < b.id; });
  return out;
}

void check_game_level(Project& project, Diagnostics& diags) {
  for (const auto& m : project.modules) {
    for (const DeclP& d : m->decls) {
      if (d->kind != DK::LevelFile) continue;
      if (project.level_decl != nullptr) {
        diags.add(Code::MOL0801, d->span, "a game starts on one level, and it already has `level " + project.level_decl->label + "`");
        continue;
      }
      project.level_decl = d.get();
      std::string name = d->label.substr(1, d->label.size() - 2);
      fs::path at = fs::path(project.files[size_t(m->file)].path).parent_path() / name;
      if (!g_level_path.empty()) at = g_level_path, name = fs::path(g_level_path).filename().string(), g_level_taken = true;
      project.level_path = at.string();
      // Through the overlay, so `molten edit` checks a rename's new level with its new source before it writes either.
      const bool ok = read_source(project.level_path, project.level_text);
      if (!ok) {
        project.level_text.clear();
        diags.add(Code::MOL0801, d->span, "there's no level at " + project.level_path + ": `molten level edit` makes one from `{\"schema\": \"molten-level@1\", \"size\": [64, 64]}`");
        continue;
      }
      if (g_level_skip) continue;
      Chunks chunks{project.level_path, {}};
      Palette pal = level_palette(project.level_path);
      bool clean = true;
      for (const LevelProblem& p : level_problems(project.level_text, chunks, &project, &pal)) {
        if (p.notice) add_notice(p.code, d->span, name + ":" + std::to_string(p.line) + ": " + p.message, project.files[size_t(m->file)].path);
        else {
          Span at = d->span;
          if (p.code == Code::MOL1602 || p.code == Code::MOL1603) {
            at = Span{}; at.file = int(project.files.size()); at.line = at.end_line = p.line;
            project.files.push_back({project.level_path, project.level_text, false, false});
          }
          diags.add(p.code, at, name + ":" + std::to_string(p.line) + ": " + p.message);
          clean = false;
        }
      }
      if (clean && project.lowers_cut) {
        for (const LevelProblem& p : check_cut_level(project, chunks)) diags.add(p.code, d->span, name + ":" + std::to_string(p.line) + ": " + p.message);
      }
    }
  }
}

std::vector<LevelRow> cut_level_rows(const Project& project) {
  std::vector<LevelRow> out;
  LJ root;
  std::string why;
  if (!project.lowers_cut || !parse_lj(project.cut_level_text, root, why) || root.kind != LJ::Obj) return out;
  const LJ* things = root.find("things");
  if (things == nullptr) return out;
  for (const LJ& t : things->items) {
    LevelRow row;
    row.kind = held_kind(project, t.find("kind") != nullptr ? t.find("kind")->text : "");
    if (row.kind == nullptr || !map_to_cut(t, *row.kind, "", "", &row.values).empty()) continue;
    out.push_back(std::move(row));
  }
  return out;
}

// --- Edits. ---

namespace {

struct Edit {
  LJ op, inverse;
  std::string error;  // A bad op: MOL0805, or `code`.
  Code code = Code::MOL0805;
  std::vector<std::string> files;
};

const LJ* field(const LJ& op, const char* name) { return op.find(name); }
std::string text_field(const LJ& op, const char* name) {
  const LJ* f = op.find(name);
  return f != nullptr && f->kind == LJ::Str ? f->text : "";
}

std::vector<std::pair<std::string, LJ>> set_or_drop(std::vector<std::pair<std::string, LJ>> fields, const std::string& name, const LJ& value) {
  fields.erase(std::remove_if(fields.begin(), fields.end(), [&](const auto& f) { return f.first == name; }), fields.end());
  if (value.kind != LJ::Null) fields.emplace_back(name, value);
  sort_fields(fields);
  return fields;
}

LJ old_value(const std::vector<std::pair<std::string, LJ>>& fields, const std::string& name) {
  for (const auto& f : fields) {
    if (f.first == name) return f.second;
  }
  return LJ{};
}

// --- Transform edits (EU1): set-field on a thing's rot, scale or parent. ---

// A thing's rot, scale and parent set to `value` (null takes it away), in their one form. A parent set with keep "world"
// (the default, as a drag in a Hierarchy is) keeps where the thing is: its at, rot and scale are worked out again from
// its new parent, so it stays on the very spot, and its inverse is a put of the thing as it was. With keep "local" its at,
// rot and scale stay, and it moves with its new parent. Empty, or why not.
std::string xform_set(Level& level, Chunks& chunks, LevelThing& t, const std::string& f, const LJ& value, const std::string& keep, Edit& e) {
  using namespace mol_xform;
  auto numt = [](const std::string& spelled) {
    LJ v;
    v.kind = LJ::Num;
    v.text = spelled;
    return v;
  };
  auto canon = [&](LevelThing& into) {
    LJ wrap = thing_object(into);
    for (auto& field : wrap.fields) {
      if (field.first == f) field.second = value;
    }
    if (value.kind != LJ::Null && wrap.find(f) == nullptr) wrap.fields.emplace_back(f, value);
    if (value.kind == LJ::Null) wrap.fields.erase(std::remove_if(wrap.fields.begin(), wrap.fields.end(), [&](const auto& field) { return field.first == f; }), wrap.fields.end());
    LevelThing fresh;
    xform_fields(wrap, fresh);
    if (f == "rot") into.rot = fresh.rot;
    if (f == "scale") into.scale = fresh.scale;
    if (f == "parent") into.parent = fresh.parent;
  };
  if (f == "parent" && mol_world::point(t.at) && value.kind != LJ::Null) return "3D parenting is unsupported";
  const LJ old = f == "rot" ? t.rot : f == "scale" ? t.scale : t.parent;
  if (f != "parent" || keep == "local") {
    if (!keep.empty() && f != "parent") return "keep is for a parent: a rot or a scale is the thing's own";
    canon(t);
    std::vector<std::pair<std::string, LJ>> inv = {{"op", str("set-field")}, {"kind", str(t.kind)}, {"key", t.key}, {"field", str(f)}, {"value", old}};
    if (f == "parent") inv.emplace_back("keep", str("local"));
    e.inverse = obj(inv);
    return "";
  }
  if (!keep.empty() && keep != "world") return "keep is world (it stays where it is, the default) or local (its at, rot and scale stay, and it moves with its new parent)";
  // Where it is now, and where the new parent is, at the level's own seed.
  std::map<std::string, Xf> worlds;
  std::string why;
  placed_worlds(write_level(level), level, chunks, worlds, why);
  if (!why.empty()) return "the level's transforms don't work out as they are (" + why + "): set its parent with keep local";
  const std::string self = t.kind + " " + t.key.text;
  if (worlds.count(self) == 0) return self + " isn't made at the level's seed, so it has no spot to keep: set its parent with keep local";
  const Xf w = worlds[self];
  Xf p;  // No parent: the world is the thing's own.
  if (value.kind != LJ::Null) {
    const LJ* k = value.kind == LJ::Obj ? value.find("kind") : nullptr;
    const LJ* key = value.kind == LJ::Obj ? value.find("key") : nullptr;
    if (k == nullptr || key == nullptr) return "a parent is {\"kind\", \"key\"}: another thing the level places";
    const std::string name = k->text + " " + key->text;
    if (worlds.count(name) == 0) return name + " isn't placed (or isn't made at the level's seed), so there's no spot to keep it from: place it, or set the parent with keep local";
    p = worlds[name];
  }
  const LevelThing before_set = t;
  canon(t);
  Xf l = w;
  if (value.kind != LJ::Null) {
    // Back through the new parent: unturned by its yaw, then unscaled, each to the nearest step.
    i64 s = 0, c = kQ;
    sincos(-p.yaw, s, c);
    const i64 dx = w.x - p.x, dy = w.y - p.y;
    const i64 ux = rdiv(dx * c - dy * s, kQ), uy = rdiv(dx * s + dy * c, kQ);
    l.x = rdiv(ux * kSpot, p.sx), l.y = rdiv(uy * kSpot, p.sz);
    l.yaw = w.yaw - p.yaw;
    l.sx = rdiv(w.sx * kSpot, p.sx), l.sy = rdiv(w.sy * kSpot, p.sy), l.sz = rdiv(w.sz * kSpot, p.sz);
    // The nearest steps that land on the very spot and size, when there are some: a few steps either way.
    auto again = [&](const Xf& try_l) {
      Xf got;
      return compose(p, try_l, got).empty() ? got : Xf{kFar, kFar};
    };
    auto spot_off = [&](const Xf& got) { return mag(got.x - w.x) + mag(got.y - w.y); };
    Xf best = l;
    i64 off = spot_off(again(l));
    for (i64 ddx = -3; ddx <= 3 && off != 0; ddx += 1)
      for (i64 ddy = -3; ddy <= 3 && off != 0; ddy += 1) {
        Xf c2 = l;
        c2.x += ddx, c2.y += ddy;
        const i64 o = spot_off(again(c2));
        if (o < off) off = o, best = c2;
      }
    l = best;
    for (i64* axis : {&l.sx, &l.sy, &l.sz}) {
      const i64 at = *axis;
      i64 bestv = at, bestoff = -1;
      for (i64 d = -3; d <= 3; d += 1) {
        *axis = at + d;
        if (*axis < kLeastScale) continue;
        const Xf got = again(l);
        const i64 o = mag(got.sx - w.sx) + mag(got.sy - w.sy) + mag(got.sz - w.sz);
        if (bestoff < 0 || o < bestoff) bestoff = o, bestv = *axis;
      }
      *axis = bestv;
    }
  }
  // Written in the level's one form.
  t.at = arr({numt(text(l.x, kSpot)), numt(text(l.y, kSpot))});
  LJ wrap = obj({{"kind", str(t.kind)}, {"key", t.key},
                 {"rot", l.pitch == 0 && l.roll == 0 ? numt(text(l.yaw, kTurn)) : arr({numt(text(l.yaw, kTurn)), numt(text(l.pitch, kTurn)), numt(text(l.roll, kTurn))})},
                 {"scale", arr({numt(text(l.sx, kSpot)), numt(text(l.sy, kSpot)), numt(text(l.sz, kSpot))})}});
  LevelThing fresh;
  xform_fields(wrap, fresh);
  t.rot = fresh.rot, t.scale = fresh.scale;
  e.inverse = obj({{"op", str("put")}, {"thing", thing_object(before_set)}});
  return "";
}

// Applies one op to the level and the chunk overlay. Fills the inverse, or the error.
void apply(Level& level, Chunks& chunks, const LJ& op, const Palette* pal, Edit& e) {
  e.op = op;
  std::string name = text_field(op, "op");
  auto fail = [&](const std::string& why) { e.error = why; };
  const LJ* kind = field(op, "kind");
  const LJ* key = field(op, "key");
  std::string id = text_field(op, "id");
  auto find_thing = [&]() -> LevelThing* {
    for (LevelThing& t : level.things) {
      if (kind != nullptr && key != nullptr && t.kind == kind->text && same(t.key, *key)) return &t;
    }
    return nullptr;
  };
  auto find_gen = [&]() -> LevelGen* {
    for (LevelGen& g : level.gens) {
      if (g.id == id) return &g;
    }
    return nullptr;
  };
  bool on_gen = !id.empty();
  // A set-field with only a kind (and maybe a "how") is the object editor's table op on the source: `molten edit` takes it.
  if (name == "set-field" && !on_gen && key == nullptr && kind != nullptr)
    return fail("a level's set-field names a placed thing with \"kind\" and \"key\", or a generator with \"id\"; one with only a \"kind\" sets the kind's field in the source, the object editor's table op: send it with `molten edit`");
  if (!on_gen && (name == "place" || name == "move" || name == "delete" || name == "set-field") && (kind == nullptr || kind->kind != LJ::Str || key == nullptr))
    return fail(name + " names a placed thing by \"kind\" and \"key\", or a generator by \"id\"");
  auto address = [&]() -> std::vector<std::pair<std::string, LJ>> {
    if (on_gen) return {{"id", str(id)}};
    return {{"kind", *kind}, {"key", *key}};
  };
  auto known = [&](std::initializer_list<const char*> allowed) {
    for (const auto& f : op.fields) {
      bool ok = false;
      for (const char* a : allowed) ok = ok || f.first == a;
      if (!ok) {
        fail(name + " takes no \"" + f.first + "\"");
        return false;
      }
    }
    return true;
  };
  if (name == "place") {
    if (on_gen) {
      if (!known({"op", "id", "gen", "version", "seed", "params", "at", "region", "density", "count", "key", "radius", "apart", "locked"})) return;
      if (find_gen() != nullptr) return fail("generator " + id + " is placed already: move it, or set a field");
      LevelGen g;
      g.id = id;
      g.gen = text_field(op, "gen");
      g.version = text_field(op, "version");
      if (g.version.empty() && pal != nullptr)
        if (const GenInfo* info = gen_named(pal->gens, g.gen)) g.version = info->version;
      const bool of_kind = !g.gen.empty() && g.gen.find(':') == std::string::npos;
      if (!g.gen.empty() && g.version.empty() && !of_kind) e.code = Code::MOL0806;
      if (g.gen.empty() || (g.version.empty() && !of_kind)) return fail(g.gen.empty() ? "placing a generator takes \"gen\"" : g.gen + " isn't in the catalog's palette, so it takes a \"version\": `molten level palette` lists what is");
      g.seed = field(op, "seed") != nullptr ? *field(op, "seed") : num(0);
      if (const LJ* p = field(op, "params")) g.params = p->fields, sort_fields(g.params);
      if (const LJ* at = field(op, "at")) g.at = *at;
      g.region = text_field(op, "region");
      if (const LJ* d = field(op, "density")) g.density = *d;
      for (auto [n, to] : {std::pair<const char*, LJ*>{"count", &g.count}, {"key", &g.key}, {"radius", &g.radius}, {"apart", &g.apart}, {"locked", &g.locked}}) {
        if (const LJ* v = field(op, n)) *to = *v;
      }
      if (g.locked.kind == LJ::Arr && g.locked.items.empty()) g.locked = LJ{};
      e.op = gen_object(g, false);
      e.op.fields.insert(e.op.fields.begin(), {"op", str("place")});
      level.gens.push_back(std::move(g));
      std::stable_sort(level.gens.begin(), level.gens.end(), [](const LevelGen& a, const LevelGen& b) { return a.id < b.id; });
    } else {
      if (!known({"op", "kind", "key", "owner", "at", "rot", "scale", "parent", "fields", "locked", "spawn", "from"})) return;
      if (find_thing() != nullptr) return fail(kind->text + " " + write_lj(*key) + " is placed already: move it, or set a field");
      LevelThing t;
      t.kind = kind->text;
      t.key = *key;
      if (const LJ* o = field(op, "owner")) t.owner = *o;
      if (const LJ* at = field(op, "at")) t.at = *at;
      if (const LJ* f = field(op, "fields")) t.fields = f->fields, sort_fields(t.fields);
      if (const LJ* l = field(op, "locked"); l != nullptr && !(l->kind == LJ::Bool && !l->yes)) t.locked = *l;
      if (const LJ* sp = field(op, "spawn")) t.spawn = *sp, sort_fields(t.spawn.fields);
      if (const LJ* f = field(op, "from")) t.from = *f, sort_fields(t.from.fields);
      xform_fields(op, t);
      level.things.push_back(std::move(t));
      std::stable_sort(level.things.begin(), level.things.end(), [](const LevelThing& a, const LevelThing& b) { return a.kind != b.kind ? a.kind < b.kind : before(a.key, b.key); });
    }
    auto inv = address();
    inv.insert(inv.begin(), {"op", str("delete")});
    e.inverse = obj(inv);
    return;
  }
  if (name == "delete") {
    if (!known({"op", "kind", "key", "id"})) return;
    LJ whole;
    if (on_gen) {
      LevelGen* g = find_gen();
      if (g == nullptr) return fail("there's no generator " + id);
      whole = gen_object(*g, false);
      level.gens.erase(level.gens.begin() + (g - level.gens.data()));
    } else {
      LevelThing* t = find_thing();
      if (t == nullptr) return fail("there's no " + kind->text + " " + write_lj(*key) + " placed");
      whole = thing_object(*t);
      level.things.erase(level.things.begin() + (t - level.things.data()));
    }
    whole.fields.insert(whole.fields.begin(), {"op", str("place")});
    e.inverse = whole;
    return;
  }
  if (name == "move") {
    if (!known({"op", "kind", "key", "id", "at"})) return;
    const LJ* at = field(op, "at");
    if (at == nullptr) return fail("move takes \"at\": [x, y]");
    LJ* now = nullptr;
    if (on_gen) {
      LevelGen* g = find_gen();
      if (g == nullptr) return fail("there's no generator " + id);
      if (!g->region.empty()) return fail("generator " + id + " is over a region: resize the region, or set its \"region\"");
      now = &g->at;
    } else {
      LevelThing* t = find_thing();
      if (t == nullptr) return fail("there's no " + kind->text + " " + write_lj(*key) + " placed");
      now = &t->at;
    }
    if (now->kind == LJ::Null) return fail("it has no \"at\" to move: set-field at");
    auto inv = address();
    inv.insert(inv.begin(), {"op", str("move")});
    inv.emplace_back("at", *now);
    e.inverse = obj(inv);
    *now = *at;
    return;
  }
  if (name == "set-field") {
    if (field(op, "how") != nullptr) return fail("\"how\" is the table op's (add, mul or clamp on what a kind inherits, in the source, with `molten edit` and no \"key\"): a level's set-field sets a placed value");
    if (!known({"op", "kind", "key", "id", "field", "value", "keep"})) return;
    std::string f = text_field(op, "field");
    const LJ* value = field(op, "value");
    if (f.empty() || value == nullptr) return fail("set-field takes \"field\" and \"value\" (null takes it away)");
    LJ old;
    if (on_gen) {
      LevelGen* g = find_gen();
      if (g == nullptr) return fail("there's no generator " + id);
      if (f == "seed" || f == "version") {
        if (value->kind == LJ::Null) return fail("a generator always has its " + f);
        old = f == "seed" ? g->seed : str(g->version);
        if (f == "seed") g->seed = *value;
        else g->version = value->text;
      } else if (f == "density") {
        old = g->density, g->density = *value;
      } else if (f == "at") {
        old = g->at, g->at = *value;
      } else if (f == "region") {
        old = g->region.empty() ? LJ{} : str(g->region);
        g->region = value->kind == LJ::Null ? "" : value->text;
      } else if (f.rfind("params.", 0) == 0) {
        old = old_value(g->params, f.substr(7));
        g->params = set_or_drop(g->params, f.substr(7), *value);
      } else if (f == "count" || f == "key" || f == "radius" || f == "apart" || f == "locked") {
        LJ* slot = f == "count" ? &g->count : f == "key" ? &g->key : f == "radius" ? &g->radius : f == "apart" ? &g->apart : &g->locked;
        old = *slot, *slot = *value;
        if (g->locked.kind == LJ::Arr && g->locked.items.empty()) g->locked = LJ{};
      } else {
        return fail("a generator's fields are seed, version, density, at, region, count, key, radius, apart, locked and params.NAME");
      }
    } else {
      LevelThing* t = find_thing();
      if (t == nullptr) return fail("there's no " + kind->text + " " + write_lj(*key) + " placed");
      if (f == "owner") old = t->owner, t->owner = *value;
      else if (f == "at") old = t->at, t->at = *value;
      else if (f == "locked") old = t->locked, t->locked = value->kind == LJ::Bool && !value->yes ? LJ{} : *value;
      else if (f == "spawn") old = t->spawn, t->spawn = *value, sort_fields(t->spawn.fields);
      else if (f == "from") old = t->from, t->from = *value, sort_fields(t->from.fields);
      else if (f == "key" || f == "kind") return fail("a placed thing's " + f + " is what names it: delete it and place another");
      // fields.NAME is always the kind's field, so one named rot, scale or parent (or at, owner...) can be set too.
      else if (f.rfind("fields.", 0) == 0 && f.size() > 7) old = old_value(t->fields, f.substr(7)), t->fields = set_or_drop(t->fields, f.substr(7), *value);
      else if (f == "rot" || f == "scale" || f == "parent") {
        const std::string why = xform_set(level, chunks, *t, f, *value, text_field(op, "keep"), e);
        if (!why.empty()) return fail(why);
        return;
      }
      else old = old_value(t->fields, f), t->fields = set_or_drop(t->fields, f, *value);
    }
    auto inv = address();
    inv.insert(inv.begin(), {"op", str("set-field")});
    inv.emplace_back("field", str(f));
    inv.emplace_back("value", old);
    e.inverse = obj(inv);
    return;
  }
  if (name == "region") {
    if (!known({"op", "name", "rect", "polygon", "biome", "remove"})) return;
    std::string rname = text_field(op, "name");
    if (rname.empty()) return fail("region takes a \"name\"");
    auto it = std::find_if(level.regions.begin(), level.regions.end(), [&](const LevelRegion& r) { return r.name == rname; });
    LJ inv;
    if (it == level.regions.end()) inv = obj({{"op", str("region")}, {"name", str(rname)}, {"remove", boolean(true)}});
    else {
      inv = region_object(*it);
      inv.fields.insert(inv.fields.begin(), {"op", str("region")});
    }
    const LJ* remove = field(op, "remove");
    if (remove != nullptr && remove->yes) {
      if (it == level.regions.end()) return fail("there's no region " + rname);
      level.regions.erase(it);
    } else {
      LevelRegion r;
      r.name = rname;
      const LJ* rect = field(op, "rect");
      const LJ* poly = field(op, "polygon");
      if ((rect == nullptr) == (poly == nullptr)) return fail("region takes a \"rect\" [x0, y0, x1, y1] or a \"polygon\" [[x, y], ...], or \"remove\": true");
      r.polygon = poly != nullptr;
      r.points = (rect != nullptr ? rect : poly)->items;
      if (const LJ* b = field(op, "biome")) r.biome = *b;
      if (it != level.regions.end()) *it = std::move(r);
      else level.regions.push_back(std::move(r));
      std::stable_sort(level.regions.begin(), level.regions.end(), [](const LevelRegion& a, const LevelRegion& b) { return a.name < b.name; });
    }
    e.inverse = inv;
    return;
  }
  if (name == "layer") {
    if (!known({"op", "name", "fill", "remove"})) return;
    std::string lname = text_field(op, "name");
    if (lname.empty()) return fail("layer takes a \"name\"");
    auto it = std::find_if(level.layers.begin(), level.layers.end(), [&](const LevelLayer& l) { return l.name == lname; });
    const LJ* remove = field(op, "remove");
    if (remove != nullptr && remove->yes) {
      if (it == level.layers.end()) return fail("there's no layer " + lname);
      if (!it->chunks.empty()) return fail("layer " + lname + " has painted chunks: paint them back to its fill first");
      e.inverse = obj({{"op", str("layer")}, {"name", str(lname)}, {"fill", num(it->fill)}});
      level.layers.erase(it);
      return;
    }
    if (it != level.layers.end()) return fail("there's a layer " + lname + " already");
    const LJ* fill = field(op, "fill");
    LevelLayer l;
    l.name = lname;
    l.fill = fill != nullptr && is_whole(*fill) ? int(whole(*fill)) : 0;
    if (l.fill < 0 || l.fill > 255) return fail("a layer's fill is 0 to 255");
    level.layers.push_back(std::move(l));
    std::stable_sort(level.layers.begin(), level.layers.end(), [](const LevelLayer& a, const LevelLayer& b) { return a.name < b.name; });
    level.has_terrain = true;
    e.inverse = obj({{"op", str("layer")}, {"name", str(lname)}, {"remove", boolean(true)}});
    return;
  }
  if (name == "paint") {
    if (!known({"op", "layer", "cells"})) return;
    std::string lname = text_field(op, "layer");
    auto it = std::find_if(level.layers.begin(), level.layers.end(), [&](const LevelLayer& l) { return l.name == lname; });
    if (it == level.layers.end()) return fail("there's no layer " + lname + ": add it with {\"op\": \"layer\", \"name\": \"" + lname + "\"}");
    const LJ* cells = field(op, "cells");
    if (cells == nullptr || cells->kind != LJ::Arr || cells->items.empty()) return fail("paint takes \"cells\": [[x, y, value], ...]");
    long long w = whole(level.width), h = whole(level.height);
    std::map<std::pair<int, int>, std::vector<int>> touched;
    auto chunk = [&](int cx, int cy) -> std::vector<int>& {
      auto [slot, fresh] = touched.try_emplace({cx, cy});
      if (fresh) {
        slot->second.assign(kChunk * kChunk, it->fill);
        bool listed = std::any_of(it->chunks.begin(), it->chunks.end(), [&](const LevelChunk& c) { return c.cx == cx && c.cy == cy; });
        std::string body;
        std::vector<int> got;
        if (listed && chunks.read(chunk_path(chunks.level_path, lname, cx, cy), body) && cells_of(body, got)) slot->second = got;
      }
      return slot->second;
    };
    std::vector<LJ> undo;
    for (const LJ& c : cells->items) {
      if (c.kind != LJ::Arr || c.items.size() != 3 || !is_whole(c.items[0]) || !is_whole(c.items[1]) || !is_whole(c.items[2])) return fail("a painted cell is [x, y, value], whole numbers");
      long long x = whole(c.items[0]), y = whole(c.items[1]), v = whole(c.items[2]);
      if (x < 0 || y < 0 || x >= w || y >= h) return fail("cell " + write_lj(c) + " is outside the level");
      if (v < 0 || v > 255) return fail("cell " + write_lj(c) + ": a value is 0 to 255");
      std::vector<int>& cs = chunk(int(x / kChunk), int(y / kChunk));
      int& cell = cs[size_t((y % kChunk) * kChunk + x % kChunk)];
      undo.push_back(arr({c.items[0], c.items[1], num(cell)}));
      cell = int(v);
    }
    std::reverse(undo.begin(), undo.end());
    for (auto& [at, cs] : touched) {
      std::string file = chunk_path(chunks.level_path, lname, at.first, at.second);
      auto listed = std::find_if(it->chunks.begin(), it->chunks.end(), [&](const LevelChunk& c) { return c.cx == at.first && c.cy == at.second; });
      if (std::all_of(cs.begin(), cs.end(), [&](int v) { return v == it->fill; })) {
        if (listed != it->chunks.end()) it->chunks.erase(listed), chunks.overlay[file] = std::nullopt, e.files.push_back(file);
        continue;
      }
      std::string text = text_of(cs);
      chunks.overlay[file] = text;
      e.files.push_back(file);
      if (listed != it->chunks.end()) listed->digest = digest_of(text);
      else it->chunks.push_back({at.first, at.second, digest_of(text), 0});
    }
    std::stable_sort(it->chunks.begin(), it->chunks.end(), [](const LevelChunk& a, const LevelChunk& b) { return a.cy != b.cy ? a.cy < b.cy : a.cx < b.cx; });
    e.inverse = obj({{"op", str("paint")}, {"layer", str(lname)}, {"cells", arr(undo)}});
    return;
  }
  // Generator versions: `upgrade` moves each placed generator (or the one named, "terrain" for terrain's) to the catalog's
  // version, and `pin` sets versions by id. Each one's inverse is a `pin` of the versions before.
  auto gen_by_id = [&](const std::string& want) -> LevelGen* {
    if (want == "terrain") return level.has_terrain && !level.terrain.gen.empty() ? &level.terrain : nullptr;
    for (LevelGen& g : level.gens) {
      if (g.id == want) return &g;
    }
    return nullptr;
  };
  if (name == "upgrade" || name == "pin") {
    if (!known({"op", "id", "versions"})) return;
    std::vector<std::pair<std::string, LJ>> before;
    if (name == "upgrade") {
      if (field(op, "versions") != nullptr) return fail("upgrade takes an \"id\", or none for every generator");
      if (!id.empty() && gen_by_id(id) == nullptr) return fail("there's no generator " + id);
      std::vector<LevelGen*> all;
      if (!id.empty()) all.push_back(gen_by_id(id));
      else {
        if (level.has_terrain && !level.terrain.gen.empty()) all.push_back(&level.terrain);
        for (LevelGen& g : level.gens) all.push_back(&g);
      }
      for (LevelGen* g : all) {
        const GenInfo* info = pal != nullptr ? gen_named(pal->gens, g->gen) : nullptr;
        if (info == nullptr) {
          if (!id.empty()) return fail(g->gen + " isn't in the catalog's palette, so there's nothing to upgrade it to");
          continue;
        }
        if (g->version == info->version) continue;
        before.emplace_back(g == &level.terrain ? "terrain" : g->id, str(g->version));
        g->version = info->version;
      }
    } else {
      const LJ* versions = field(op, "versions");
      if (!id.empty() || versions == nullptr || versions->kind != LJ::Obj) return fail("pin takes \"versions\": {\"ID\": \"VERSION\", ...}");
      for (const auto& [gid, v] : versions->fields) {
        LevelGen* g = gen_by_id(gid);
        if (g == nullptr) return fail("there's no generator " + gid);
        if (v.kind != LJ::Str || v.text.empty()) return fail(gid + "'s version is a string");
        before.emplace_back(gid, str(g->version));
        g->version = v.text;
      }
    }
    std::sort(before.begin(), before.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    e.inverse = obj({{"op", str("pin")}, {"versions", obj(before)}});
    return;
  }
  // --- The scene's ops (EU): seed, lock, unlock, bake, put and batch. ---
  if (name == "seed") {
    if (!known({"op", "seed"})) return;
    const LJ* seed = field(op, "seed");
    if (seed == nullptr || (seed->kind != LJ::Null && (seed->kind != LJ::Num || seed->text.find_first_not_of("0123456789") != std::string::npos || seed->text.size() > 10 || std::strtoull(seed->text.c_str(), nullptr, 10) > 0xffffffffULL)))
      return fail("seed takes \"seed\": a whole number from 0 to 4294967295, or null for none");
    e.inverse = obj({{"op", str("seed")}, {"seed", level.seed}});
    level.seed = *seed;
    return;
  }
  if (name == "batch") {
    if (!known({"op", "ops"})) return;
    const LJ* ops = field(op, "ops");
    if (ops == nullptr || ops->kind != LJ::Arr) return fail("batch takes \"ops\": a list of ops, one undo step");
    std::vector<LJ> undo;
    for (const LJ& sub : ops->items) {
      Edit one;
      apply(level, chunks, sub, pal, one);
      if (!one.error.empty()) {
        e.code = one.code;
        return fail("op " + std::to_string(undo.size() + 1) + " of the batch: " + one.error);
      }
      undo.push_back(one.inverse);
      e.files.insert(e.files.end(), one.files.begin(), one.files.end());
    }
    std::reverse(undo.begin(), undo.end());
    e.inverse = obj({{"op", str("batch")}, {"ops", arr(undo)}});
    return;
  }
  // What the level makes now, at its own seed: each thing by "KIND KEY", and the notes for what nothing fits.
  auto solved = [&](std::map<std::string, LJ>& made, std::vector<std::string>& notes) {
    LJ root;
    std::string why;
    parse_lj(write_level(level), root, why);
    for (LJ& t : mol_scene::world_things(root, -1, walk_of(level, chunks), notes)) {
      const LJ* k = t.find("kind");
      const LJ* kk = t.find("key");
      if (k != nullptr && kk != nullptr) made[k->text + " " + kk->text] = t;
    }
  };
  auto made_or_fail = [&](const std::string& who, LJ& got) {
    std::map<std::string, LJ> made;
    std::vector<std::string> notes;
    solved(made, notes);
    auto it = made.find(who);
    if (it != made.end()) {
      got = it->second;
      return true;
    }
    for (const std::string& n : notes) {
      if (n.rfind(who + ":", 0) == 0) {
        e.code = Code::MOL0809;
        fail("nothing fits " + n);
        return false;
      }
    }
    fail(who + " isn't made by this level");
    return false;
  };
  auto kind_gen = [&]() -> LevelGen* {
    LevelGen* g = find_gen();
    if (g == nullptr) {
      fail("there's no generator " + id);
      return nullptr;
    }
    if (g->gen.empty() || g->gen.find(':') != std::string::npos) {
      fail("generator " + id + " is the catalog's " + g->gen + ": lock and bake work on a generator of the game's own kinds");
      return nullptr;
    }
    return g;
  };
  auto key_range = [](const LevelGen& g) {
    const long long k0 = g.key.kind == LJ::Num ? std::strtoll(g.key.text.c_str(), nullptr, 10) : 1;
    return std::pair<long long, long long>{k0, k0 + (g.count.kind == LJ::Num ? std::strtoll(g.count.text.c_str(), nullptr, 10) : 0)};
  };
  auto fields_of = [](const LJ& t) {
    const LJ* f = t.find("fields");
    std::vector<std::pair<std::string, LJ>> out = f != nullptr ? f->fields : std::vector<std::pair<std::string, LJ>>{};
    sort_fields(out);
    return obj(out);
  };
  auto thing_named = [&](const std::string& k, const LJ& key_value) -> LevelThing* {
    for (LevelThing& t : level.things) {
      if (t.kind == k && same(t.key, key_value)) return &t;
    }
    return nullptr;
  };
  auto sort_things = [&] { std::stable_sort(level.things.begin(), level.things.end(), [](const LevelThing& a, const LevelThing& b) { return a.kind != b.kind ? a.kind < b.kind : before(a.key, b.key); }); };
  auto as_place = [](LJ o) {
    o.fields.insert(o.fields.begin(), {"op", str("place")});
    return o;
  };
  // A catalog generator (gen has a colon), or terrain's by id "terrain": the whole of it, never a row.
  auto catalog_gen = [&]() -> LevelGen* {
    if (id == "terrain" && level.has_terrain && !level.terrain.gen.empty()) return &level.terrain;
    LevelGen* g = find_gen();
    return g != nullptr && g->gen.find(':') != std::string::npos ? g : nullptr;
  };
  if ((name == "lock" || name == "unlock") && on_gen && catalog_gen() != nullptr) {
    // Locked, it keeps drawing from scene seed S ("seed", else the level's own now), whatever seed the scene plays.
    const bool lock = name == "lock";
    if (!known(lock ? std::initializer_list<const char*>{"op", "id", "seed"} : std::initializer_list<const char*>{"op", "id"})) return;
    LevelGen* g = catalog_gen();
    if (key != nullptr) return fail("generator " + id + " is the catalog's " + g->gen + ": it's locked whole, with no \"key\"");
    if (!lock) {
      if (g->locked.kind == LJ::Null) return fail("generator " + id + " isn't locked");
      e.inverse = obj({{"op", str("lock")}, {"id", str(id)}, {"seed", *g->locked.find("seed")}});
      g->locked = LJ{};
      return;
    }
    if (g->locked.kind != LJ::Null) return fail("generator " + id + " is locked already");
    if (g->from.kind != LJ::Null) return fail("generator " + id + " is baked: it keeps its seed already");
    const LJ* given = field(op, "seed");
    const LJ seed = given != nullptr ? *given : level.seed;
    if (seed.kind != LJ::Null && (seed.kind != LJ::Num || seed.text.find_first_not_of("0123456789") != std::string::npos || seed.text.size() > 10 || std::strtoull(seed.text.c_str(), nullptr, 10) > 0xffffffffULL))
      return fail("lock's \"seed\" is the scene seed it keeps: a whole number from 0 to 4294967295, or null");
    g->locked = obj({{"seed", seed}});
    e.op = obj({{"op", str("lock")}, {"id", str(id)}, {"seed", seed}});
    e.inverse = obj({{"op", str("unlock")}, {"id", str(id)}});
    return;
  }
  if (name == "bake" && on_gen && catalog_gen() != nullptr) {
    // A static bake fixes the seed it draws from now: its "seed" becomes that one, and "from" says what it was. It's still
    // placed and made at run time, never turned into static geometry. Dynamic has nothing to add: an unbaked one draws per seed already.
    if (!known({"op", "mode", "id"})) return;
    LevelGen* g = catalog_gen();
    if (text_field(op, "mode") != "static") return fail("generator " + id + " is the catalog's " + g->gen + ": it bakes static (its seed fixed as it draws now); unbaked, it draws per seed already");
    if (g->from.kind != LJ::Null) return fail("generator " + id + " is baked already");
    const LJ scene = g->locked.kind == LJ::Obj ? *g->locked.find("seed") : level.seed;
    const uint32_t own = uint32_t(std::strtoull(g->seed.text.c_str(), nullptr, 10));
    const uint32_t drawn = scene.kind == LJ::Num ? mol_scene::mix(mol_scene::mix(uint32_t(std::strtoull(scene.text.c_str(), nullptr, 10)), mol_scene::fnv(id)), own) : mol_scene::mix(mol_scene::fnv(id), own);
    e.inverse = obj({{"op", str("put")}, {g == &level.terrain ? "terrain" : "gen", gen_object(*g, g == &level.terrain)}});
    g->from = obj({{"genSeed", g->seed}, {"seed", scene}, {"version", str("molten-gen@2")}});
    g->seed = num((long long)drawn);
    g->locked = LJ{};
    return;
  }
  if (name == "lock" || name == "unlock") {
    const bool lock = name == "lock";
    if (on_gen) {
      if (!known(lock ? std::initializer_list<const char*>{"op", "id", "key", "at", "fields"} : std::initializer_list<const char*>{"op", "id", "key"})) return;
      LevelGen* g = kind_gen();
      if (g == nullptr) return;
      if (key == nullptr || !is_whole(*key)) return fail(name + " names a row of generator " + id + " by \"key\"");
      auto [k0, k1] = key_range(*g);
      const long long k = whole(*key);
      if (k < k0 || k >= k1) return fail("generator " + id + " makes keys " + std::to_string(k0) + " to " + std::to_string(k1 - 1) + ", not " + key->text);
      std::vector<LJ> rows = g->locked.kind == LJ::Arr ? g->locked.items : std::vector<LJ>{};
      auto at_row = std::find_if(rows.begin(), rows.end(), [&](const LJ& r) { return r.find("key") != nullptr && r.find("key")->text == std::to_string(k); });
      if (!lock) {
        if (at_row == rows.end()) return fail(g->gen + " " + std::to_string(k) + " of generator " + id + " isn't locked");
        LJ back = *at_row;
        back.fields.insert(back.fields.begin(), {"id", str(id)});
        back.fields.insert(back.fields.begin(), {"op", str("lock")});
        rows.erase(at_row);
        g->locked = rows.empty() ? LJ{} : arr(rows);
        e.inverse = back;
        return;
      }
      if (at_row != rows.end()) return fail(g->gen + " " + std::to_string(k) + " of generator " + id + " is locked already");
      if (thing_named(g->gen, num(k)) != nullptr) return fail(g->gen + " " + std::to_string(k) + " is a placed thing, not generator " + id + "'s to lock: lock the thing");
      LJ at, fields;
      if (field(op, "at") != nullptr) {
        at = *field(op, "at");
        fields = field(op, "fields") != nullptr ? *field(op, "fields") : obj({});
        sort_fields(fields.fields);
      } else {
        LJ now;
        if (!made_or_fail(g->gen + " " + std::to_string(k), now)) return;
        at = *now.find("at");
        fields = fields_of(now);
      }
      rows.push_back(obj({{"key", num(k)}, {"at", at}, {"fields", fields}}));
      std::stable_sort(rows.begin(), rows.end(), [](const LJ& a, const LJ& b) { return whole(*a.find("key")) < whole(*b.find("key")); });
      g->locked = arr(rows);
      e.op = obj({{"op", str("lock")}, {"id", str(id)}, {"key", num(k)}, {"at", at}, {"fields", fields}});
      e.inverse = obj({{"op", str("unlock")}, {"id", str(id)}, {"key", num(k)}});
      return;
    }
    if (!known(lock ? std::initializer_list<const char*>{"op", "kind", "key", "at"} : std::initializer_list<const char*>{"op", "kind", "key"})) return;
    if (kind == nullptr || key == nullptr) return fail(name + " names a placed thing by \"kind\" and \"key\", or a generator's row by \"id\" and \"key\"");
    LevelThing* t = find_thing();
    if (t == nullptr) return fail("there's no " + kind->text + " " + write_lj(*key) + " placed");
    const std::string who = t->kind + " " + t->key.text;
    if (!lock) {
      if (t->locked.kind == LJ::Null) return fail(who + " isn't locked");
      LJ back = obj({{"op", str("lock")}, {"kind", *kind}, {"key", *key}});
      if (t->spawn.kind != LJ::Null) back.fields.emplace_back("at", t->at), t->at = LJ{};  // Spawned again from its rule.
      t->locked = LJ{};
      e.inverse = back;
      return;
    }
    if (t->locked.kind != LJ::Null) return fail(who + " is locked already");
    if (t->spawn.kind != LJ::Null) {
      if (field(op, "at") != nullptr) {
        t->at = *field(op, "at");
      } else {
        LJ now;
        if (!made_or_fail(who, now)) return;
        t->at = *now.find("at");
      }
      e.op = obj({{"op", str("lock")}, {"kind", *kind}, {"key", *key}, {"at", t->at}});
    } else if (field(op, "at") != nullptr) {
      return fail(who + " is placed where it is: lock it as it is, with no \"at\"");
    }
    t->locked = boolean(true);
    e.inverse = obj({{"op", str("unlock")}, {"kind", *kind}, {"key", *key}});
    return;
  }
  if (name == "put") {
    // A placed thing or a generator, whole, over the one with its name: what a bake's undo puts back.
    if (!known({"op", "thing", "gen", "terrain"})) return;
    if (const LJ* t = field(op, "terrain")) {
      // Terrain's generator, over the one there: its layers stay as they are.
      if (field(op, "thing") != nullptr || field(op, "gen") != nullptr || t->kind != LJ::Obj) return fail("put takes a whole \"thing\", \"gen\" or \"terrain\", as the level writes it");
      if (!level.has_terrain) return fail("the level has no terrain to put over");
      Level one;
      std::vector<LevelProblem> problems;
      LJ wrap = obj({{"schema", str("molten-level@1")}, {"size", arr({num(1), num(1)})}, {"terrain", *t}});
      if (!read_level(write_lj(wrap), one, problems)) return fail("put's terrain isn't one a level holds: " + (problems.empty() ? std::string("?") : problems[0].message));
      e.inverse = obj({{"op", str("put")}, {"terrain", gen_object(level.terrain, true)}});
      const int line = level.terrain.line;
      level.terrain = one.terrain;
      level.terrain.line = line;
      return;
    }
    const LJ* thing = field(op, "thing");
    const LJ* gen = field(op, "gen");
    if ((thing == nullptr) == (gen == nullptr) || (thing != nullptr ? thing : gen)->kind != LJ::Obj) return fail("put takes a whole \"thing\" or \"gen\", as the level writes it");
    Level one;
    std::vector<LevelProblem> problems;
    LJ wrap = obj({{"schema", str("molten-level@1")}, {"size", arr({num(1), num(1)})}, {thing != nullptr ? "things" : "gens", arr({*(thing != nullptr ? thing : gen)})}});
    if (!read_level(write_lj(wrap), one, problems)) return fail("put's " + std::string(thing != nullptr ? "thing" : "gen") + " isn't one a level holds: " + (problems.empty() ? std::string("?") : problems[0].message));
    if (thing != nullptr) {
      LevelThing& nt = one.things[0];
      LevelThing* t = thing_named(nt.kind, nt.key);
      if (t == nullptr) return fail("there's no " + nt.kind + " " + write_lj(nt.key) + " placed to put over");
      e.inverse = obj({{"op", str("put")}, {"thing", thing_object(*t)}});
      *t = nt;
    } else {
      LevelGen& ng = one.gens[0];
      auto it = std::find_if(level.gens.begin(), level.gens.end(), [&](const LevelGen& g) { return g.id == ng.id; });
      if (it == level.gens.end()) return fail("there's no generator " + ng.id + " to put over");
      e.inverse = obj({{"op", str("put")}, {"gen", gen_object(*it, false)}});
      *it = ng;
    }
    return;
  }
  if (name == "bake") {
    if (!known({"op", "mode", "id", "kind", "key", "spawn"})) return;
    const std::string mode = text_field(op, "mode");
    if (mode != "static" && mode != "dynamic") return fail("bake takes \"mode\": static (placed where it is now, with these values, on every seed) or dynamic (placed with these values, at a spot its spawn rule finds per seed)");
    const bool fixed = mode == "static";
    // The level's seed, or null: what a baked thing was made with, beside its generator and the solver's version.
    auto from = [&](const std::string& gen, const std::string& gid, const LJ& k) {
      std::vector<std::pair<std::string, LJ>> f;
      if (!gen.empty()) f.emplace_back("gen", str(gen));
      if (!gid.empty()) f.emplace_back("id", str(gid));
      if (k.kind != LJ::Null) f.emplace_back("key", k);
      f.emplace_back("seed", level.seed);
      f.emplace_back("version", str("molten-spawn@2"));
      return obj(f);
    };
    if (on_gen) {
      if (field(op, "kind") != nullptr || field(op, "spawn") != nullptr) return fail("bake names a generator by \"id\" (and one row's \"key\"), or a placed thing by \"kind\" and \"key\"");
      LevelGen* g = kind_gen();
      if (g == nullptr) return;
      auto [k0, k1] = key_range(*g);
      std::vector<long long> keys;
      if (key != nullptr) {
        if (!is_whole(*key) || whole(*key) < k0 || whole(*key) >= k1) return fail("generator " + id + " makes keys " + std::to_string(k0) + " to " + std::to_string(k1 - 1) + ", not " + write_lj(*key));
        if (thing_named(g->gen, *key) != nullptr) return fail(g->gen + " " + key->text + " is a placed thing already");
        keys.push_back(whole(*key));
      } else {
        for (long long k = k0; k < k1; k += 1) {
          if (thing_named(g->gen, num(k)) == nullptr) keys.push_back(k);
        }
      }
      // A dynamic row keeps the generator's place as its rule: its region, or its radius about its at, or the map.
      LJ rule = obj({});
      if (!g->region.empty()) rule.fields.emplace_back("region", str(g->region));
      else if (g->at.kind != LJ::Null) rule.fields.emplace_back("point", g->at), rule.fields.emplace_back("radius", g->radius.kind != LJ::Null ? g->radius : num(0));
      if (g->apart.kind != LJ::Null) rule.fields.emplace_back("apart", g->apart);
      sort_fields(rule.fields);
      std::vector<LJ> undo;
      std::vector<LevelThing> fresh;
      for (long long k : keys) {
        LJ now;
        if (!made_or_fail(g->gen + " " + std::to_string(k), now)) return;
        LevelThing t;
        t.kind = g->gen;
        t.key = num(k);
        if (fixed) t.at = *now.find("at");
        else t.spawn = rule;
        t.fields = fields_of(now).fields;
        t.from = from(g->gen, g->id, num(k));
        fresh.push_back(t);
        undo.push_back(obj({{"op", str("delete")}, {"kind", str(g->gen)}, {"key", num(k)}}));
      }
      if (key == nullptr) {
        undo.push_back(as_place(gen_object(*g, false)));
        level.gens.erase(level.gens.begin() + (g - level.gens.data()));
      }
      for (LevelThing& t : fresh) level.things.push_back(std::move(t));
      sort_things();
      e.inverse = undo.size() == 1 ? undo[0] : obj({{"op", str("batch")}, {"ops", arr(undo)}});
      return;
    }
    if (kind == nullptr || key == nullptr) return fail("bake names a generator by \"id\", or a placed thing by \"kind\" and \"key\"");
    LevelThing* t = find_thing();
    if (t == nullptr) return fail("there's no " + kind->text + " " + write_lj(*key) + " placed");
    const std::string who = t->kind + " " + t->key.text;
    const LJ before_bake = thing_object(*t);
    if (fixed) {
      if (field(op, "spawn") != nullptr) return fail("a static bake has no spawn rule: it stays where it is now");
      if (t->spawn.kind == LJ::Null) return fail(who + " is placed where it is already: a static bake fixes a spawned thing");
      LJ now;
      if (!made_or_fail(who, now)) return;
      t->at = *now.find("at");
      t->spawn = LJ{};
      t->locked = LJ{};
      t->from = from(t->from.find("gen") != nullptr ? t->from.find("gen")->text : "", t->from.find("id") != nullptr ? t->from.find("id")->text : "", t->key);
    } else {
      const LJ* rule = field(op, "spawn");
      if (rule == nullptr || rule->kind != LJ::Obj) return fail("a dynamic bake of a placed thing takes its \"spawn\" rule: {\"region\"}, {\"anchor\": {\"kind\", \"key\"}, \"radius\" or \"offset\"}, {\"point\", \"radius\"} or {\"player\", \"radius\"}, with \"apart\"");
      t->spawn = *rule;
      sort_fields(t->spawn.fields);
      t->at = LJ{};
      t->locked = LJ{};
      if (t->from.kind == LJ::Null) t->from = from("", "", LJ{});
    }
    e.inverse = obj({{"op", str("put")}, {"thing", before_bake}});
    return;
  }
  if (name == "set-spawn") {
    // A spawn rule, changed: a placed thing's own (a dynamic bake gave it one, or it was placed with one), or a kind
    // generator's, which its rows spawn by: its region, or its point ("at") and radius, or the whole map, and apart. The
    // inverse is the rule it had, so the level goes back byte for byte. The level is checked after, as every op's is: a rule
    // that gives the thing no spot (MOL0809) is refused.
    if (!known({"op", "kind", "key", "id", "spawn"})) return;
    const LJ* rule = field(op, "spawn");
    const char* forms = "{\"region\"}, {\"anchor\": {\"kind\", \"key\"}, \"radius\" or \"offset\"}, {\"point\", \"radius\"}, {\"player\", \"radius\"} or {} for the whole map, each with \"apart\"";
    if (rule == nullptr || rule->kind != LJ::Obj) return fail(std::string("set-spawn takes its \"spawn\" rule: ") + forms);
    for (const auto& f : rule->fields) {
      if (f.first != "region" && f.first != "anchor" && f.first != "radius" && f.first != "offset" && f.first != "point" && f.first != "player" && f.first != "apart")
        return fail("a spawn rule takes no \"" + f.first + "\": it's " + forms);
    }
    LJ now = *rule;
    sort_fields(now.fields);
    if (on_gen) {
      if (key != nullptr) return fail("generator " + id + "'s rows spawn by its rule: set-spawn the generator, with no \"key\", or bake the row dynamic to give it a rule of its own");
      if (LevelGen* c = catalog_gen()) return fail("generator " + id + " is the catalog's " + c->gen + ": it has no spawn rule, it's placed over its region or at its point: set-field region or at");
      LevelGen* g = kind_gen();
      if (g == nullptr) return;
      if (rule->find("anchor") != nullptr || rule->find("player") != nullptr || rule->find("offset") != nullptr)
        return fail("generator " + id + "'s rows spawn in a region, about a point with a radius, or over the whole map: an anchor or a player's start is a placed thing's rule");
      const LJ* region = rule->find("region");
      if (region != nullptr && region->kind != LJ::Str) return fail("a spawn rule's \"region\" is a region's name");
      // The rule it has now, from where it's placed: each field only when it's there, so the inverse puts back these bytes.
      std::vector<std::pair<std::string, LJ>> had;
      if (g->apart.kind != LJ::Null) had.emplace_back("apart", g->apart);
      if (g->at.kind != LJ::Null) had.emplace_back("point", g->at);
      if (g->radius.kind != LJ::Null) had.emplace_back("radius", g->radius);
      if (!g->region.empty()) had.emplace_back("region", str(g->region));
      const auto of = [&](const char* n) { const LJ* v = rule->find(n); return v != nullptr ? *v : LJ{}; };
      g->region = region != nullptr ? region->text : "";
      g->at = of("point"), g->radius = of("radius"), g->apart = of("apart");
      e.op = obj({{"op", str("set-spawn")}, {"id", str(id)}, {"spawn", now}});
      e.inverse = obj({{"op", str("set-spawn")}, {"id", str(id)}, {"spawn", obj(had)}});
      return;
    }
    if (kind == nullptr || key == nullptr) return fail("set-spawn names a placed thing by \"kind\" and \"key\", or a generator of the game's own kinds by \"id\"");
    LevelThing* t = find_thing();
    if (t == nullptr) return fail("there's no " + kind->text + " " + write_lj(*key) + " placed");
    if (t->spawn.kind == LJ::Null)
      return fail(t->kind + " " + t->key.text + " is placed at " + write_lj(t->at) + ", with no spawn rule: bake it dynamic to give it one (bake thing:" + t->kind + ":" + t->key.text + " dynamic RULE)");
    e.op = obj({{"op", str("set-spawn")}, {"kind", *kind}, {"key", *key}, {"spawn", now}});
    e.inverse = obj({{"op", str("set-spawn")}, {"kind", *kind}, {"key", *key}, {"spawn", t->spawn}});
    t->spawn = now;
    return;
  }
  fail("the ops are place, move, delete, set-field, region, layer, paint, upgrade, pin, seed, lock, unlock, bake, set-spawn, put and batch; \"" + name + "\" isn't one");
}

bool write_beside(const std::string& path, const std::string& text) {
  std::error_code ec;
  fs::path real(path);
  if (real.has_parent_path()) fs::create_directories(real.parent_path(), ec);
  fs::path temp = real.parent_path() / ("." + real.filename().string() + "." + std::to_string(getpid()) + ".tmp");
  {
    std::ofstream out(temp, std::ios::binary);
    out << text;
    out.close();
    if (!out) {
      fs::remove(temp, ec);
      return false;
    }
  }
  fs::rename(temp, real, ec);
  if (ec) fs::remove(temp, ec);
  return !ec;
}

std::string key_of(const std::pair<Diagnostic, std::string>& item) {
  return std::string(catalog_entry(item.first.code).name) + "\t" + item.first.message;
}

int edit_result(bool ok, bool changed, const std::string& level, const Edit& e, const Items& diagnostics, bool json) {
  if (json) {
    std::string out = std::string("{\"ok\":") + (ok ? "true" : "false") + ",\"changed\":" + (changed ? "true" : "false") + ",\"level\":" + json_string(level) +
                      ",\"op\":" + (e.op.kind == LJ::Null ? "null" : write_lj(e.op)) + ",\"inverse\":" + (ok ? write_lj(e.inverse) : "null") + ",\"files\":[";
    for (size_t i = 0; i < e.files.size() && ok; i += 1) out += (i > 0 ? "," : "") + json_string(e.files[i]);
    out += "],\"diagnostics\":[";
    for (size_t i = 0; i < diagnostics.size(); i += 1) out += (i > 0 ? ",\n" : "\n") + diagnostic_json(diagnostics[i].first, diagnostics[i].second, "error");
    std::fputs((out + "]}\n").c_str(), stdout);
  } else {
    for (const auto& item : diagnostics) print_diagnostic(item.first, item.second);
    if (ok) std::printf("%s: %s\n  undo: %s\n", level.c_str(), write_lj(e.op).c_str(), write_lj(e.inverse).c_str());
    else std::printf("%s is as it was\n", level.c_str());
  }
  return ok ? 0 : 1;
}


// The transform's short forms (EU1), each a set-field on a placed thing (ID is thing:KIND:KEY, or KIND:KEY):
//   rot ID YAW | rot ID YAW,PITCH,ROLL | rot ID none
//   scale ID S | scale ID X,UP,Y | scale ID none
//   parent ID PARENT [world|local] | parent ID none [world|local]   (PARENT an ID; world, the default, keeps its spot)
// Empty with `why` empty when `w` isn't one of them; empty with `why` set when it's one written wrong.
std::string xform_short_op(const std::vector<std::string>& w, std::string& why) {
  const std::string& verb = w[0];
  if (verb != "rot" && verb != "scale" && verb != "parent") return "";
  auto thing = [](const std::string& id) -> std::string {
    std::string t = id.rfind("thing:", 0) == 0 ? id.substr(6) : id;
    const size_t colon = t.find(':');
    if (colon == std::string::npos || colon == 0 || colon + 1 == t.size() || t.find(':', colon + 1) != std::string::npos) return "";
    const std::string key = t.substr(colon + 1);
    const bool number = key.find_first_not_of("-0123456789") == std::string::npos;
    return "\"kind\": " + json_string(t.substr(0, colon)) + ", \"key\": " + (number ? key : json_string(key));
  };
  const std::string form = verb == "rot" ? "rot ID YAW, rot ID YAW,PITCH,ROLL or rot ID none" : verb == "scale" ? "scale ID S, scale ID X,UP,Y or scale ID none" : "parent ID PARENT [world|local] or parent ID none [world|local]";
  const bool keep = verb == "parent" && w.size() == 4 && (w[3] == "world" || w[3] == "local");
  if (w.size() != 3 && !keep) {
    why = "it's " + form + ", with ID thing:KIND:KEY";
    return "";
  }
  const std::string target = thing(w[1]);
  if (target.empty()) {
    why = "\"" + w[1] + "\" isn't a placed thing's id: thing:KIND:KEY, as `molten assets` lists it";
    return "";
  }
  std::string value;
  if (w[2] == "none") {
    value = "null";
  } else if (verb == "parent") {
    value = thing(w[2]);
    if (value.empty()) {
      why = "\"" + w[2] + "\" isn't a parent: thing:KIND:KEY, or none";
      return "";
    }
    value = "{" + value + "}";
  } else {
    std::vector<std::string> parts(1);
    for (char c : w[2]) {
      if (c == ',') parts.emplace_back();
      else parts.back().push_back(c);
    }
    for (const std::string& part : parts) {
      if (part.empty() || part.find_first_not_of("-+0123456789.eE") != std::string::npos) {
        why = "\"" + w[2] + "\" isn't numbers: it's " + form;
        return "";
      }
    }
    if (parts.size() != 1 && parts.size() != 3) {
      why = "\"" + w[2] + "\" is one number or three: it's " + form;
      return "";
    }
    value = parts.size() == 1 ? parts[0] : "[" + parts[0] + ", " + parts[1] + ", " + parts[2] + "]";
  }
  return "{\"op\": \"set-field\", " + target + ", \"field\": \"" + verb + "\", \"value\": " + value + (keep ? ", \"keep\": \"" + w[3] + "\"" : std::string()) + "}";
}

// The short forms the editor calls, each the JSON op it stands for (EU):
//   lock ID | unlock ID | bake ID static | bake ID dynamic [RULE] | spawn ID RULE | seed N|none
// `spawn ID RULE` is set-spawn: a dynamic thing's rule, or a kind generator's (gen:ID).
// ID is gen:ID (every row), gen:ID:KEY (one row), or thing:KIND:KEY (KIND:KEY too). RULE is a spawn rule:
//   map | region:NAME | anchor:KIND:KEY@R | anchor:KIND:KEY+DX,DY | point:X,Y@R | player:ID@R, then ~D for apart.
// Empty with `why` set when it isn't one.
std::string short_op(const std::vector<std::string>& w, std::string& why) {
  auto value = [](const std::string& t) { return !t.empty() && t.find_first_not_of("-0123456789.") == std::string::npos ? t : json_string(t); };
  auto pieces = [](const std::string& t, char sep) {
    std::vector<std::string> out(1);
    for (char c : t) {
      if (c == sep) out.emplace_back();
      else out.back().push_back(c);
    }
    return out;
  };
  auto target = [&](const std::string& id) -> std::string {
    std::vector<std::string> p = pieces(id, ':');
    if (p[0] == "gen" && p.size() == 2) return "\"id\": " + json_string(p[1]);
    if (p[0] == "gen" && p.size() == 3) return "\"id\": " + json_string(p[1]) + ", \"key\": " + value(p[2]);
    if (p[0] == "thing" && p.size() == 3) return "\"kind\": " + json_string(p[1]) + ", \"key\": " + value(p[2]);
    if (p.size() == 2 && p[0] != "gen" && p[0] != "thing") return "\"kind\": " + json_string(p[0]) + ", \"key\": " + value(p[1]);
    why = "\"" + id + "\" isn't an id: gen:ID, gen:ID:KEY or thing:KIND:KEY, as `molten assets` lists them";
    return "";
  };
  auto rule = [&](std::string r) -> std::string {
    std::string apart;
    if (size_t t = r.find('~'); t != std::string::npos) apart = r.substr(t + 1), r = r.substr(0, t);
    std::string radius;
    if (size_t at = r.find('@'); at != std::string::npos) radius = r.substr(at + 1), r = r.substr(0, at);
    std::vector<std::string> p = pieces(r, ':');
    std::string out;
    auto pair = [&](const std::string& t) {
      std::vector<std::string> xy = pieces(t, ',');
      return xy.size() == 2 || xy.size() == 3 ? "[" + value(xy[0]) + ", " + value(xy[1]) + (xy.size() == 3 ? ", " + value(xy[2]) : "") + "]" : std::string();
    };
    if (p[0] == "map" && p.size() == 1) out = "";
    else if (p[0] == "region" && p.size() == 2) out = "\"region\": " + json_string(p[1]);
    else if (p[0] == "point" && p.size() == 2 && !pair(p[1]).empty()) out = "\"point\": " + pair(p[1]);
    else if (p[0] == "player" && p.size() == 2) out = "\"player\": " + value(p[1]);
    else if (p[0] == "anchor" && p.size() == 3) {
      std::string key = p[2], offset;
      if (size_t plus = key.find('+'); plus != std::string::npos) offset = pair(key.substr(plus + 1)), key = key.substr(0, plus);
      if (offset.empty() && p[2].find('+') != std::string::npos) {
        why = "an anchor's offset is +DX,DY";
        return "";
      }
      out = "\"anchor\": {\"kind\": " + json_string(p[1]) + ", \"key\": " + value(key) + "}" + (offset.empty() ? "" : ", \"offset\": " + offset);
    } else {
      why = "\"" + r + "\" isn't a spawn rule: map, region:NAME, anchor:KIND:KEY@R, anchor:KIND:KEY+DX,DY, point:X,Y@R or player:ID@R, with ~D for apart";
      return "";
    }
    if (!radius.empty()) out += std::string(out.empty() ? "" : ", ") + "\"radius\": " + value(radius);
    if (!apart.empty()) out += std::string(out.empty() ? "" : ", ") + "\"apart\": " + value(apart);
    return "{" + out + "}";
  };
  const std::string& verb = w[0];
  if (verb == "seed" && w.size() == 2) return "{\"op\": \"seed\", \"seed\": " + (w[1] == "none" ? std::string("null") : value(w[1])) + "}";
  if ((verb == "lock" || verb == "unlock") && w.size() == 2) {
    std::string t = target(w[1]);
    return t.empty() ? "" : "{\"op\": \"" + verb + "\", " + t + "}";
  }
  if (verb == "bake" && (w.size() == 3 || (w.size() == 4 && w[2] == "dynamic")) && (w[2] == "static" || w[2] == "dynamic")) {
    std::string t = target(w[1]);
    if (t.empty()) return "";
    std::string r = w.size() == 4 ? rule(w[3]) : "";
    if (w.size() == 4 && r.empty()) return "";
    return "{\"op\": \"" + verb + "\", \"mode\": \"" + w[2] + "\", " + t + (r.empty() ? "" : ", \"spawn\": " + r) + "}";
  }
  if (verb == "spawn" && w.size() == 3) {
    std::string t = target(w[1]);
    if (t.empty()) return "";
    std::string r = rule(w[2]);
    return r.empty() ? "" : "{\"op\": \"set-spawn\", " + t + ", \"spawn\": " + r + "}";
  }
  if (std::string op = xform_short_op(w, why); !op.empty() || !why.empty()) return op;
  why = "the short forms are lock ID, unlock ID, bake ID static, bake ID dynamic [RULE], spawn ID RULE, seed N|none, rot ID DEGREES, scale ID FACTOR and parent ID PARENT [world|local]";
  return "";
}

int run_level_edit(const Args& a) {
  if (a.plain.size() >= 4 && (a.plain[2] == "lock" || a.plain[2] == "unlock" || a.plain[2] == "bake" || a.plain[2] == "spawn" || a.plain[2] == "seed" || a.plain[2] == "rot" || a.plain[2] == "scale" || a.plain[2] == "parent")) {
    std::string why;
    std::string op = short_op(std::vector<std::string>(a.plain.begin() + 2, a.plain.end()), why);
    if (op.empty()) return tool_error(Code::MOL0805, a.plain[1], why, a.json);
    return level_edit(a, a.plain[1], op);
  }
  if (a.plain.size() != 3) return usage("level edit takes LEVEL and one op as JSON: molten level edit arena.level.json '{\"op\":\"place\",...}' [--entry E], or a short form: lock ID, unlock ID, bake ID static, bake ID dynamic [RULE], spawn ID RULE, seed N|none, rot ID DEGREES, scale ID FACTOR, parent ID PARENT|none [world|local]", a.json);
  return level_edit(a, a.plain[1], a.plain[2]);
}

// `level upgrade [LEVEL] [--gen ID]`: the upgrade op, on the level named or the game's own.
int run_level_upgrade(const Args& a) {
  if (a.plain.size() > 2) return usage("level upgrade takes at most one LEVEL [--gen ID] [--entry E]", a.json);
  std::string path = a.plain.size() == 2 ? a.plain[1] : "";
  if (path.empty()) {
    std::string entry = a.opt("entry");
    if (entry.empty()) {
      ProjectFile p = find_project_file(".");
      if (p.found && p.error.empty()) entry = p.entry;
    }
    if (entry.empty()) return usage("level upgrade takes a LEVEL, or --entry E (or molten.json's entry) whose `level` line names one", a.json);
    Game game;
    load_game(entry, entry, game);
    path = game.project.level_path;
    if (path.empty()) return tool_error(Code::MOL0805, entry, entry + " has no `level` line, so there's no level to upgrade", a.json);
  }
  const std::string gen = a.opt("gen");
  return level_edit(a, path, gen.empty() ? "{\"op\": \"upgrade\"}" : "{\"op\": \"upgrade\", \"id\": " + json_string(gen) + "}");
}

int run_level_check(const Args& a) {
  if (a.plain.size() != 2) return usage("level check takes one LEVEL [--entry E]", a.json);
  const std::string path = a.plain[1];
  bool there = false;
  std::string text = read_file(path, &there);
  if (!there) return tool_error(Code::MOL0801, path, "there's no level at " + path, a.json);
  Game game;
  load_game(entry_for(a, path), path, game);
  if (!game.problems.empty()) return report(game.problems, a.json, "error", false);
  Chunks chunks{path, {}};
  Items items = as_items(level_problems(text, chunks, game.loaded ? &game.project : nullptr, &game.pal), path, true);
  return report(items, a.json, "error", items.empty());
}

int run_level_palette(const Args& a) {
  std::string entry = a.opt("entry");
  if (entry.empty() && a.plain.size() == 2) entry = a.plain[1];
  if (entry.empty()) {
    ProjectFile p = find_project_file(".");
    if (p.found && p.error.empty()) entry = p.entry;
  }
  Game game;
  load_game(entry, entry.empty() ? "." : entry, game);
  if (!game.problems.empty()) return report(game.problems, a.json, "error", false);
  if (game.pal.catalog.empty()) return tool_error(Code::MOL0806, entry.empty() ? "." : entry, "no catalog/catalog.json above here, and KEEL_CATALOG isn't set: the palette comes from the engine's catalog", a.json);
  auto list = [](const std::vector<std::string>& xs) {
    std::string out;
    for (const std::string& x : xs) out += (out.empty() ? "" : ",") + json_string(x);
    return "[" + out + "]";
  };
  std::string gens_json, kinds_json;
  std::map<std::string, std::vector<std::string>> by_biome, by_category;
  for (const GenInfo& g : game.pal.gens) {
    std::string params;
    auto opt = [](const std::string& v) { return v.empty() ? std::string("null") : json_string(v); };
    for (const GenParam& p : g.params) {
      params += std::string(params.empty() ? "" : ",") + "{\"name\":" + json_string(p.name) + ",\"type\":" + json_string(p.type) + ",\"low\":" + opt(p.low) + ",\"high\":" + opt(p.high) + ",\"default\":" + opt(p.fallback) +
                (p.values.empty() ? "" : ",\"values\":" + list(p.values)) + "}";
    }
    // Grouped by biome: each it fits, or every biome when it names none.
    for (const std::string& b : g.biomes.empty() ? game.pal.biomes : g.biomes) by_biome[b].push_back(g.id);
    by_category[g.category].push_back(g.id);
    gens_json += std::string(gens_json.empty() ? "\n" : ",\n") + "{\"id\":" + json_string(g.id) + ",\"module\":" + json_string(g.module) + ",\"name\":" + json_string(g.name) + ",\"version\":" + json_string(g.version) +
                 ",\"entry\":" + json_string(g.entry) + ",\"category\":" + json_string(g.category) + ",\"scatter\":" + (g.scatter ? "true" : "false") + ",\"runs\":" + (g.native ? "\"native\"" : "\"browser only\"") +
                 ",\"biomes\":" + list(g.biomes) + ",\"params\":[" + params + "],\"kept\":" + list([&] {
                   std::vector<std::string> v;
                   for (const GenKept& k : g.kept) v.push_back(k.version);
                   return v;
                 }()) + ",\"manifest\":" + json_string(g.manifest) + "}";
  }
  for (const auto& m : game.project.modules) {
    for (const DeclP& d : m->decls) {
      if (d->kind != DK::Kind || key_of(*d) == nullptr) continue;
      auto [x, y] = at_fields(*d);
      std::string fields;
      for (const DeclP& f : d->members) {
        if (f->kind != DK::In || f.get() == x || f.get() == y || f->name == "owner") continue;
        fields += std::string(fields.empty() ? "" : ",") + "{\"name\":" + json_string(f->name) + ",\"type\":" + json_string(format_type(*f->type)) + "}";
      }
      kinds_json += std::string(kinds_json.empty() ? "\n" : ",\n") + "{\"kind\":" + json_string(d->name) + ",\"module\":" + json_string(m->name) + ",\"key\":" + json_string(key_of(*d)->name) +
                    ",\"at\":" + (x != nullptr ? "true" : "false") + ",\"owner\":" + (member(*d, DK::In, "owner") != nullptr ? "true" : "false") + ",\"fields\":[" + fields + "]}";
    }
  }
  // The built-in kind, unless the game has its own: an editor-placed shape, drawn from its packages/shapes node.
  const std::string builtins = kinds_named(game.project, "shape").empty() ? "{\"kind\":\"shape\",\"key\":\"a name or a number\",\"at\":true,\"fields\":[{\"name\":\"node\",\"type\":\"packages/shapes node\"}]}" : "";
  auto groups = [&](const std::map<std::string, std::vector<std::string>>& g) {
    std::string out;
    for (const auto& [name, ids] : g) out += (out.empty() ? "" : ",") + json_string(name) + ":" + list(ids);
    return "{" + out + "}";
  };
  std::vector<std::string> categories(std::begin(kCategories), std::end(kCategories));
  if (a.json) {
    std::printf("{\"schema\":\"molten-level-palette@1\",\"catalog\":%s,\"entry\":%s,\"biomes\":%s,\"categories\":%s,\"generators\":[%s],\"byBiome\":%s,\"byCategory\":%s,\"kinds\":[%s],\"builtins\":[%s],\"problems\":%s,\"diagnostics\":[]}\n",
                json_string(game.pal.catalog).c_str(), entry.empty() ? "null" : json_string(entry).c_str(), list(game.pal.biomes).c_str(), list(categories).c_str(), gens_json.c_str(), groups(by_biome).c_str(),
                groups(by_category).c_str(), kinds_json.c_str(), builtins.c_str(), list(game.pal.problems).c_str());
  } else {
    for (const GenInfo& g : game.pal.gens) std::printf("%-10s %s@%s%s%s\n", g.category.c_str(), g.id.c_str(), g.version.c_str(), g.scatter ? " scatter" : "", g.native ? "" : " (browser only)");
    for (const std::string& p : game.pal.problems) std::printf("left out: %s\n", p.c_str());
  }
  return 0;
}

}  // namespace

int level_edit(const Args& a, const std::string& path, std::string op_text) {
  if (op_text.size() > 1 && op_text[0] == '@') op_text = read_file(op_text.substr(1));
  if (op_text == "-") {
    std::stringstream in;
    in << std::cin.rdbuf();
    op_text = in.str();
  }
  Edit e;
  auto refuse = [&](Code code, const std::string& message) {
    Items items;
    items.push_back({Diagnostic{code, Span{0, 1, 1, 1, 1}, message}, path});
    return edit_result(false, false, path, e, items, a.json);
  };
  LJ op;
  std::string why;
  if (!parse_lj(op_text, op, why) || op.kind != LJ::Obj) return refuse(Code::MOL0805, "the op isn't a JSON object: " + why);
  bool there = false;
  std::string before = read_file(path, &there);
  if (!there) return refuse(Code::MOL0805, "there's no level at " + path + ": write {\"schema\": \"molten-level@1\", \"size\": [64, 64]} there first");
  const bool behaviour = is_behaviour_op(op);
  const bool restore = text_field(op, "op") == "_restore-behaviour-level";
  if (restore && (!mol_behaviour::keys(op, {"op", "expected", "text"}) || field(op, "expected") == nullptr || field(op, "expected")->kind != LJ::Str || field(op, "text") == nullptr || field(op, "text")->kind != LJ::Str || text_field(op, "expected") != sha256(before)))
    return refuse(Code::MOL1603, "stale or invalid behaviour inverse: expected the exact current level hash and prior text");
  Game game;
  load_game(entry_for(a, path), path, game);
  const Project* gp = game.loaded ? &game.project : nullptr;
  if (behaviour && (gp == nullptr || !game.problems.empty())) {
    if (!game.problems.empty()) return edit_result(false, false, path, e, game.problems, a.json);
    return refuse(Code::MOL1603, "behaviour edits require a checked game entry");
  }
  const Palette* gens = &game.pal;
  Chunks chunks{path, {}};
  Level level;
  std::vector<LevelProblem> had_problems = level_problems(before, chunks, gp, gens, &level);
  if (!read_level(before, level, had_problems)) {
    Items items = as_items(had_problems, path);
    return edit_result(false, false, path, e, items, a.json);
  }
  std::string next;
  if (behaviour) {
    e.op = op;
    if (restore) {
      next = text_field(op, "text");
      Level restored; std::vector<LevelProblem> problems;
      if (!read_level(next, restored, problems)) return edit_result(false, false, path, e, as_items(problems, path), a.json);
      Level current_rest = level, restored_rest = restored;
      current_rest.behaviours.clear(); current_rest.behaviours_present = false;
      restored_rest.behaviours.clear(); restored_rest.behaviours_present = false;
      if (write_level(current_rest) != write_level(restored_rest)) return refuse(Code::MOL1603, "a behaviour inverse cannot change unrelated level content");
    } else {
      const std::string canonical_before = write_level(level);
      if (std::string why = apply_behaviour_op(*gp, level, e.op); !why.empty()) return refuse(Code::MOL1603, why);
      next = write_level(level);
      if (next == canonical_before) next = before;
    }
    e.inverse = obj({{"op", str("_restore-behaviour-level")}, {"expected", str(sha256(next))}, {"text", str(before)}});
  } else {
    apply(level, chunks, op, gens, e);
    if (!e.error.empty()) return refuse(e.code, e.error);
    next = write_level(level);
  }
  // Checked as it would be written: a problem the level didn't have refuses it, and nothing is written.
  std::set<std::string> had;
  for (const auto& item : as_items(had_problems, path)) had.insert(key_of(item));
  Items fresh;
  for (const auto& item : as_items(level_problems(next, chunks, gp, gens), path)) {
    if (behaviour || had.count(key_of(item)) == 0) fresh.push_back(item);
  }
  if (!fresh.empty()) return edit_result(false, false, path, e, fresh, a.json);
  if (behaviour) {
    game.project.level_text = next;
    Diagnostics lower;
    check_behaviour_lowering(game.project, lower);
    const Items errors = all_errors(game.project, lower);
    if (!errors.empty()) return edit_result(false, false, path, e, errors, a.json);
  }
  // Chunks first, then the level that names them, each beside its old self and renamed over it.
  for (const auto& [file, text] : chunks.overlay) {
    std::error_code ec;
    if (text) {
      if (!write_beside(file, *text)) return refuse(Code::MOL0603, "couldn't write " + file);
    } else {
      fs::remove(file, ec);
      for (fs::path dir = fs::path(file).parent_path(); fs::is_directory(dir, ec) && fs::is_empty(dir, ec) && dir.filename().string() != ""; dir = dir.parent_path()) {
        fs::remove(dir, ec);
        if (dir.filename().string().size() > 7 && dir.filename().string().rfind(".chunks") == dir.filename().string().size() - 7) break;
      }
    }
  }
  bool changed = next != before;
  if (changed && !write_beside(path, next)) return refuse(Code::MOL0603, "couldn't write " + path + ", so it's as it was");
  e.files.insert(e.files.begin(), path);
  return edit_result(true, changed, path, e, {}, a.json);
}

// --- The run layer. ---

namespace {

struct KindPlaces {
  std::string key, x, y, owner;
  std::vector<std::pair<std::string, int>> fixed;
};

KindPlaces places_of(const Decl& kind) {
  KindPlaces k;
  Decl& d = const_cast<Decl&>(kind);
  if (Decl* key = key_of(d)) k.key = key->name;
  auto [x, y] = at_fields(d);
  if (x != nullptr) { k.x = x->name; if (y != nullptr) k.y = y->name; }
  if (member(d, DK::In, "owner") != nullptr) k.owner = "owner";
  for (const DeclP& m : kind.members) {
    if ((m->kind == DK::In || m->kind == DK::Key) && m->vtype != nullptr && m->vtype->kind == TK::Int && m->vtype->frac > 0) k.fixed.emplace_back(m->name, m->vtype->frac);
  }
  return k;
}

}  // namespace

std::string level_kind_cpp(const Decl& kind) {
  if (kind.behaviour) return "";
  KindPlaces k = places_of(kind);
  if (k.key.empty()) return "";
  auto c = [](const std::string& s) { return s.empty() ? std::string("nullptr") : json_string(s); };
  std::string fixed;
  for (const auto& [name, frac] : k.fixed) fixed += (fixed.empty() ? "" : ", ") + std::string("{") + json_string(name) + ", " + std::to_string(frac) + "}";
  return "{" + json_string(kind.name) + ", {" + c(k.key) + ", " + c(k.x) + ", " + c(k.y) + ", " + c(k.owner) + ", {" + fixed + "}}},";
}

namespace {

// The walk layer as a line both a build and a live level compute: its fill, then each chunk's at and digest.
std::string walk_sig(const LJ& level) {
  const LJ* terrain = level.find("terrain");
  const LJ* layers = terrain != nullptr ? terrain->find("layers") : nullptr;
  if (layers == nullptr) return "";
  for (const LJ& l : layers->items) {
    if (l.find("name") == nullptr || l.find("name")->text != "walk") continue;
    std::string sig = (l.find("fill") != nullptr ? l.find("fill")->text : std::string("0")) + ";";
    if (const LJ* cs = l.find("chunks"))
      for (const LJ& c : cs->items) {
        const LJ* at = c.find("at");
        const LJ* d = c.find("digest");
        if (at != nullptr && at->items.size() == 2 && d != nullptr) sig += at->items[0].text + "," + at->items[1].text + "," + d->text + ";";
      }
    return sig;
  }
  return "";
}

bool shapes_in(const LJ& level) {
  if (const LJ* things = level.find("things"))
    for (const LJ& t : things->items) {
      if (t.find("kind") != nullptr && t.find("kind")->text == "shape") return true;
    }
  return false;
}

// A catalog generator a level places (a gen whose "gen" has a colon), or terrain's.
bool gens_in(const LJ& level) {
  if (const LJ* gens = level.find("gens"))
    for (const LJ& g : gens->items) {
      const LJ* gen = g.find("gen");
      if (gen != nullptr && gen->kind == LJ::Str && gen->text.find(':') != std::string::npos) return true;
    }
  const LJ* terrain = level.find("terrain");
  return terrain != nullptr && terrain->find("gen") != nullptr;
}

// The catalog's generators as a build knows them, from what the level pins, so the build doesn't move when the catalog
// does (an old pin builds byte for byte): each (gen, version) the level places, with the entry that makes it (a kept
// version's own) and whether that has a C++ port; and each generator the level doesn't place as "*", today's entry, so
// one placed live is drawn without a rebuild. A version the level pins that nothing makes is left out: check refuses it.
std::string gen_table_cpp(const std::string& path, const LJ& level) {
  const Palette pal = level_palette(path.empty() ? std::string(".") : path);
  std::vector<std::pair<std::string, std::string>> pins;
  auto pin = [&](const LJ& g) {
    const LJ* gen = g.find("gen");
    const LJ* version = g.find("version");
    if (gen == nullptr || gen->kind != LJ::Str || version == nullptr || version->kind != LJ::Str) return;
    const std::pair<std::string, std::string> p{gen->text, version->text};
    if (std::find(pins.begin(), pins.end(), p) == pins.end()) pins.push_back(p);
  };
  if (const LJ* terrain = level.find("terrain"); terrain != nullptr && terrain->kind == LJ::Obj) pin(*terrain);
  if (const LJ* gens = level.find("gens"))
    for (const LJ& g : gens->items) pin(g);
  std::string rows;
  auto row = [&](const GenInfo& g, const std::string& version, const std::string& entry) {
    rows += "      {" + json_string(g.id) + ", " + json_string(version) + ", " + json_string(entry) + ", " + (g.native ? "true" : "false") + "},\n";
  };
  for (const GenInfo& g : pal.gens) {
    bool placed = false;
    for (const auto& [gen, version] : pins) {
      if (gen != g.id) continue;
      placed = true;
      if (version == g.version) {
        row(g, version, g.entry);
        continue;
      }
      for (const GenKept& k : g.kept)
        if (k.version == version) row(g, version, k.entry.empty() ? g.entry : k.entry);
    }
    if (!placed) row(g, "*", g.entry);
  }
  return rows;
}

}  // namespace

bool scene_level(const std::string& text) {
  LJ root;
  std::string why;
  if (!parse_lj(text, root, why) || root.kind != LJ::Obj) return false;
  if (root.find("seed") != nullptr) return true;
  if (const LJ* gens = root.find("gens"))
    for (const LJ& g : gens->items) {
      const LJ* gen = g.find("gen");
      if (gen != nullptr && gen->kind == LJ::Str && !gen->text.empty() && gen->text.find(':') == std::string::npos) return true;
    }
  if (const LJ* things = root.find("things"))
    for (const LJ& t : things->items) {
      if (t.find("spawn") != nullptr) return true;
    }
  return false;
}

bool play_shapes(const Project& project) { return project.level_decl != nullptr && !project.level_text.empty() && kinds_named(project, "shape").empty(); }

bool shapes_level(const std::string& text) {
  LJ root;
  std::string why;
  return parse_lj(text, root, why) && root.kind == LJ::Obj && shapes_in(root);
}

bool gens_level(const std::string& text) {
  LJ root;
  std::string why;
  return parse_lj(text, root, why) && root.kind == LJ::Obj && gens_in(root);
}

bool play_gens(const Project& project) { return project.level_decl != nullptr && !project.level_text.empty() && kinds_named(project, "gen").empty(); }

const char* const kWorldGensCpp = R"CPP(// The level's catalog generators (keel/biome:relief, keel/flora:scatter, keel/terrain:bridges, ...): placed, never baked.
// level_start fills them, each with the seed it draws from; each frame hands each one to the app, which runs the
// generator's C++ port at that seed (keel/platform/level_gens.hpp) and draws what it makes. Nothing a step reads is here,
// so the game and its digest are the same with them or without. No app hook: nothing is drawn, and nothing changes.
#define MOLTEN_LEVEL_GENS 1
struct LevelGen {
  std::string id, gen, version;
  // What makes it: its generators.json entry (a kept version's own), or "" when the app picks by gen. `why` says when it
  // has no C++ port (browser only): the app draws a stand-in box.
  std::string entry, why;
  uint32_t seed = 0;            // What it draws from: the scene seed mixed with its id and its own seed, or kept by a lock or a bake.
  std::string params;           // Its params, as JSON.
  std::string place;            // region, at or map.
  std::vector<double> area;     // A rect's x0, y0, x1, y1; a polygon's x, y pairs; a point's x, y. Map cells, x and y.
  bool polygon = false;
  double density = -1;          // A scatter's, per 32x32 cells; -1 for none.
  std::string origin;           // generator, locked or baked.
};
inline std::vector<LevelGen>& level_gens() {
  static std::vector<LevelGen> gens;
  return gens;
}
// The app's: `on(row)` before each piece it draws of the gen at `row`, which a play build's views gate answers (a class
// view, a pick, sel and cam frame leave pieces out so). A piece `on` refuses isn't drawn.
inline void (*level_draw_gen)(const LevelGen& gen, size_t row, bool (*on)(size_t row)) = nullptr;

)CPP";

// The runtime's part for a level's catalog generators: what makes each, the seed it draws from, and where it goes.
const char* const kLevelGensCpp = R"CPP(// The catalog's generators this build knows: each version it can make, the entry that makes it (a kept version's own),
// whether it has a C++ port, and the catalog's version now. Written from catalog/catalog.json when the game was built.
struct LevelGenMade {
  const char* gen;
  const char* version;
  const char* entry;
  bool native;
};
inline const std::vector<LevelGenMade>& level_gen_table() {
  static const std::vector<LevelGenMade> table = {
@TABLE@  };
  return table;
}
// scene_solve.hpp's mix and fnv: a catalog generator draws from mix(mix(scene seed, fnv(id)), its own seed), as a kind
// generator does; a level with no scene seed, mix(fnv(id), its own seed).
inline uint32_t level_gen_fmix(uint32_t h) {
  h ^= h >> 16;
  h *= 0x85ebca6bu;
  h ^= h >> 13;
  h *= 0xc2b2ae35u;
  h ^= h >> 16;
  return h;
}
inline uint32_t level_gen_mix(uint32_t a, uint32_t b) { return level_gen_fmix(a ^ (b + 0x9e3779b9u + (a << 6) + (a >> 2))); }
inline uint32_t level_gen_fnv(const std::string& s) {
  uint32_t h = 2166136261u;
  for (unsigned char c : s) {
    h ^= c;
    h *= 16777619u;
  }
  return h;
}
// The level's catalog generators, terrain's first: each with what makes it, the seed it draws from now (`given` is the
// editor's `seed N`, or -1 for the level's own) and where it goes. Empty when it took them, else why not.
inline std::string level_gens_of(const mol::Json& level, long long given, std::vector<molten_world::LevelGen>& out) {
  const mol::Json& own = level.at("seed");
  const bool seeded = given >= 0 || own.kind == mol::Json::Num;
  const uint32_t base = given >= 0 ? uint32_t(given) : own.kind == mol::Json::Num ? uint32_t(std::strtoull(own.text.c_str(), nullptr, 10)) : 0u;
  const mol::Json& size = level.at("size");
  const bool sized = size.items.size() == 2;
  const auto one = [&](const mol::Json& g, const std::string& id) -> std::string {
    molten_world::LevelGen x;
    x.id = id, x.gen = g.at("gen").text, x.version = g.at("version").text;
    const std::string name = id == "terrain" ? std::string("terrain") : "generator " + id;
    const uint32_t mine = uint32_t(std::strtoull(g.at("seed").text.c_str(), nullptr, 10));
    const mol::Json& locked = g.at("locked");
    if (g.at("from").kind == mol::Json::Obj) {
      x.seed = mine, x.origin = "baked";
    } else if (locked.kind == mol::Json::Obj) {
      const mol::Json& s = locked.at("seed");
      x.seed = s.kind == mol::Json::Num ? level_gen_mix(level_gen_mix(uint32_t(std::strtoull(s.text.c_str(), nullptr, 10)), level_gen_fnv(id)), mine) : level_gen_mix(level_gen_fnv(id), mine);
      x.origin = "locked";
    } else {
      x.seed = seeded ? level_gen_mix(level_gen_mix(base, level_gen_fnv(id)), mine) : level_gen_mix(level_gen_fnv(id), mine);
      x.origin = "generator";
    }
    x.params = g.has("params") ? level_json_text(g.at("params")) : std::string("{}");
    if (g.has("region")) {
      const std::string r = g.at("region").text;
      bool found = false;
      for (const mol::Json& reg : level.at("regions").items) {
        if (reg.at("name").text != r) continue;
        found = true, x.place = "region", x.polygon = reg.has("polygon");
        for (const mol::Json& p : reg.at(x.polygon ? "polygon" : "rect").items) {
          if (p.kind == mol::Json::Arr) {
            for (const mol::Json& q : p.items) x.area.push_back(q.number());
          } else {
            x.area.push_back(p.number());
          }
        }
      }
      if (!found) return name + "'s region " + r + " isn't in the level";
    } else if (g.at("at").items.size() == 2) {
      x.place = "at", x.area = {g.at("at").items[0].number(), g.at("at").items[1].number()};
    } else {
      x.place = "map", x.area = {0, 0, sized ? size.items[0].number() : 0.0, sized ? size.items[1].number() : 0.0};
    }
    x.density = g.has("density") ? g.at("density").number() : -1;
    // What makes this version: the row of the version the level pinned when the build was made (the catalog's, or one
    // generators.json keeps, MOL0807 as a notice), or "*" for a generator it didn't place, today's entry. Another version
    // of a pinned one isn't what this build was checked for: a live level with it is refused, MOL0807, until a rebuild.
    const LevelGenMade* made = nullptr;
    std::string versions;
    bool known = false;
    for (const LevelGenMade& m : level_gen_table()) {
      if (m.gen != x.gen) continue;
      known = true;
      if (m.version == x.version || std::string(m.version) == "*") made = &m;
      versions += std::string(versions.empty() ? "" : ", ") + m.version;
    }
    if (made != nullptr) {
      x.entry = made->entry;
      if (!made->native) x.why = x.gen + " has no C++ port: it runs in the browser only";
    } else if (known) {
      return name + " is " + x.gen + " version " + x.version + ", and this build makes it only at " + versions + ", the version its level pinned when it was built (MOL0807): `molten level check` says whether anything makes " + x.version + ", and a rebuild takes it";
    } else if (!level_gen_table().empty()) {
      return name + " is " + x.gen + ", and the catalog this build was made with has no generator by that name (MOL0806)";
    }
    out.push_back(std::move(x));
    return "";
  };
  const mol::Json& terrain = level.at("terrain");
  if (terrain.kind == mol::Json::Obj && terrain.has("gen")) {
    if (std::string why = one(terrain, "terrain"); !why.empty()) return why;
  }
  for (const mol::Json& g : level.at("gens").items) {
    if (g.at("gen").text.find(':') == std::string::npos) continue;
    if (std::string why = one(g, g.at("id").text); !why.empty()) return why;
  }
  return "";
}

)CPP";

const char* const kWorldShapesCpp = R"CPP(// The level's shapes: things of kind "shape", each a packages/shapes node (a ShapeNode or an OpNode, as JSON) at its
// level spot, x and y of the map on x and z. level_start fills them; each frame hands each one to the app, which meshes
// it (keel::shapes::mesh_of, or @keel-engine/shapes' meshOf) and draws it. No app hook: nothing is drawn, and nothing changes.
#define MOLTEN_LEVEL_SHAPES 1
struct LevelShape {
  std::string key;
  mol::Vec3 at;
  std::string node;
};
inline std::vector<LevelShape>& level_shapes() {
  static std::vector<LevelShape> shapes;
  return shapes;
}
inline void (*level_draw_shape)(const std::string& key, const mol::Vec3& at, const std::string& node) = nullptr;

)CPP";

std::string level_kind_takes_cpp(const Decl& kind) {
  std::vector<Takes> takes = takes_of(const_cast<Decl&>(kind));
  if (takes.empty() || key_of(const_cast<Decl&>(kind)) == nullptr) return "";
  std::string list;
  for (const Takes& t : takes) list += (list.empty() ? "" : ", ") + std::string("{") + json_string(t.field) + ", " + std::to_string(t.what) + ", " + std::to_string(t.kind) + "}";
  return "{" + json_string(kind.name) + ", {" + list + "}},";
}

namespace {
void replace_all(std::string& text, const std::string& from, const std::string& to) {
  for (size_t at = text.find(from); at != std::string::npos; at = text.find(from, at + to.size())) text.replace(at, from.size(), to);
}
std::string world_ts(const char* source, bool typed) {
  std::string text = source;
  replace_all(text, "$T", typed ? ": any" : "");
  replace_all(text, "$S", typed ? ": string" : "");
  if (!typed) replace_all(text, " as any", "");
  return text;
}
}

bool world_level(const Project& project) {
  for (const auto& module : project.modules) for (const DeclP& kind : module->decls)
    if (kind->kind == DK::Kind && world_kind(*kind)) return true;
  return false;
}

bool xform_level(const std::string& text) {
  LJ root;
  std::string why;
  if (!parse_lj(text, root, why)) return false;
  if (const LJ* things = root.find("things"))
    for (const LJ& t : things->items) {
      if (mol_xform::moved(t)) return true;
    }
  return false;
}

const char* const kWorldTurnsCpp = R"CPP(// The shapes' turns and scales (EU1), one a shape in level_shapes()' order: yaw, pitch and roll in degrees, and the scale
// along x, up and the map's y. An app that turns its shapes sets level_draw_shape_turned, and draw_shapes hands it each
// shape with its turn in place of level_draw_shape.
#define MOLTEN_SHAPE_TURNS 1
struct LevelTurn {
  double yaw = 0, pitch = 0, roll = 0;
  double sx = 1, sy = 1, sz = 1;
};
inline std::vector<LevelTurn>& level_shape_turns() {
  static std::vector<LevelTurn> turns;
  return turns;
}
inline void (*level_draw_shape_turned)(const std::string& key, const mol::Vec3& at, const LevelTurn& turn, const std::string& node) = nullptr;

)CPP";

static std::string level_runtime_cpp_plain(const std::string& text, const std::vector<std::string>& kinds, const std::vector<BuiltRegion>& regions, const std::string& path, bool shapes_on, bool gens_on, bool xform_on,
                              const std::vector<std::string>& takes) {
  bool world = false;
  for (const std::string& k : kinds) world = world || k.find(", \"at\", nullptr,") != std::string::npos;
  std::string delim = "MOLLEVEL";
  while (text.find(")" + delim + "\"") != std::string::npos) delim += "_";
  std::string out = "// The level the game starts on, molten-level@1: what the build was made with, or what the editor sent since.\n";
  out += "inline std::string& level_text() {\n  static std::string text = R\"" + delim + "(" + text + ")" + delim + "\";\n  return text;\n}\n\n";
  out += "// A kind a level places: where its key, `at` and owner go, and its fixed-point fields with their fraction bits.\n";
  out += "struct LevelKind {\n  const char* key;\n  const char* x;\n  const char* y;\n  const char* owner;\n  std::vector<std::pair<const char*, int>> fixed;\n};\n\n";
  out += "inline const LevelKind* level_kind(const std::string& kind) {\n  static const std::map<std::string, LevelKind> kinds = {\n";
  for (const std::string& k : kinds) out += "    " + k + "\n";
  out += "  };\n  auto it = kinds.find(kind);\n  return it == kinds.end() ? nullptr : &it->second;\n}\n\n";
  out += "inline bool do_spawn(World& w, const std::string& name, const mol::Json& j);\n\n";
  std::string check;
  if (!regions.empty()) {
    check = "  // The regions this build's triggers test, as built: a level whose regions differ takes a rebuild.\n  static const std::vector<std::pair<std::string, std::vector<double>>> built = {\n";
    for (const BuiltRegion& r : regions) {
      std::string ns;
      for (const std::string& n : r.numbers) ns += (ns.empty() ? "" : ", ") + n;
      check += "    {\"" + std::string(r.polygon ? "polygon " : "rect ") + r.name + "\", {" + ns + "}},\n";
    }
    check += "  };\n  const mol::Json& regions = level.at(\"regions\");\n  bool same = regions.items.size() == built.size();\n";
    check += "  for (size_t i = 0; same && i < built.size(); i += 1) {\n    const mol::Json& r = regions.items[i];\n    const bool polygon = r.has(\"polygon\");\n";
    check += "    std::vector<double> ns;\n    for (const mol::Json& p : r.at(polygon ? \"polygon\" : \"rect\").items) {\n      if (p.kind == mol::Json::Arr) {\n        for (const mol::Json& q : p.items) ns.push_back(q.number());\n      } else {\n        ns.push_back(p.number());\n      }\n    }\n";
    check += "    same = built[i].first == std::string(polygon ? \"polygon \" : \"rect \") + r.at(\"name\").text && built[i].second == ns;\n  }\n";
    check += "  if (!same) return \"its regions aren't the ones this build's region events test: a region change takes a rebuild\";\n";
  }
  out += R"CPP(// Spawns each placed thing, in the level's order. With no world it only reads the level. Empty when it took it, else why not.
inline std::string level_start(World* w, const std::string& text) {
  mol::JsonReader reader(text);
  mol::Json level = reader.value();
  if (reader.bad || level.at("schema").text != "molten-level@1") return "it isn't a molten-level@1 file";
  auto provenance = [](const mol::Json& row, const char* expected, const char* retired) -> std::string {
    if (!row.has("from")) return "";
    const mol::Json& from = row.at("from");
    const mol::Json& version = from.at("version");
    if (from.kind != mol::Json::Obj || version.kind != mol::Json::Str || version.text != expected)
      return std::string("unsupported bake provenance (retired ") + retired + "); recreate and re-Bake from source (expected " + expected + ")";
    return "";
  };
  for (const auto& row : level.at("things").items) if (auto why = provenance(row, "molten-spawn@2", "molten-spawn@1"); !why.empty()) return why;
  for (const auto& row : level.at("gens").items) if (auto why = provenance(row, "molten-gen@2", "molten-gen@1"); !why.empty()) return why;
  if (auto why = provenance(level.at("terrain"), "molten-gen@2", "molten-gen@1"); !why.empty()) return why;
)CPP" + check + R"CPP(  std::vector<std::pair<std::string, mol::Json>> spawns;
  for (const mol::Json& t : level.at("things").items) {
    const std::string kind = t.at("kind").text, name = kind + " " + t.at("key").text;
    const LevelKind* k = level_kind(kind);
    if (k == nullptr) return "this build has no kind " + kind + " with a key to place";
    mol::Json v;
    v.kind = mol::Json::Obj;
    v.fields.emplace_back(k->key, t.at("key"));
    if (const mol::Json& at = t.at("at"); at.kind != mol::Json::Null) {
      if (k->x == nullptr || at.items.size() != 2) return name + "'s at doesn't fit " + kind;
      v.fields.emplace_back(k->x, at.items[0]);
      v.fields.emplace_back(k->y, at.items[1]);
    }
    if (t.has("owner")) {
      if (k->owner == nullptr) return name + " has an owner, and " + kind + " has no in owner";
      v.fields.emplace_back(k->owner, t.at("owner"));
    }
    for (const auto& f : t.at("fields").fields) v.fields.push_back(f);
    for (auto& f : v.fields) {
      for (const auto& [field, frac] : k->fixed) {
        if (f.first == field && f.second.kind == mol::Json::Num) f.second.text = std::to_string((long long)std::llround(f.second.number() * double(1LL << frac)));
      }
    }
    spawns.emplace_back(kind, std::move(v));
  }
  if (w != nullptr) {
    for (const auto& [kind, v] : spawns) do_spawn(*w, kind, v);
  }
  return "";
}

)CPP";
  // The scene and the shapes change level_start only for a level that has them, so every other build is as it was.
  LJ root;
  std::string why;
  parse_lj(text, root, why);
  const bool scene = scene_level(text), shapes = shapes_on || shapes_in(root), gens = gens_on || gens_in(root), xform = world || xform_on || xform_level(text);
  if (world) {
    const std::string old = "      if (k->x == nullptr || at.items.size() != 2) return name + \"'s at doesn't fit \" + kind;\n      v.fields.emplace_back(k->x, at.items[0]);\n      v.fields.emplace_back(k->y, at.items[1]);";
    replace_all(out, old, "      if (k->x != nullptr && k->y == nullptr) {\n        if (at.items.size() != 3) return name + \"'s at needs [x,y,z]\";\n        v.fields.emplace_back(k->x, at);\n      } else {\n" + old + "\n      }");
  }
  if (!scene && !shapes && !gens && !xform) return out;
  auto swap = [&](const std::string& from, const std::string& to) {
    const size_t at = out.find(from);
    if (at != std::string::npos) out.replace(at, from.size(), to);
  };
  std::string prelude;
  if (scene) {
    Level level;
    std::vector<LevelProblem> problems;
    read_level(text, level, problems);
    Chunks chunks{path, {}};
    const mol_scene::Walk walk = walk_of(level, chunks);
    std::string cells;
    for (const auto& [at, body] : walk.chunks) cells += "    w.chunks[" + std::to_string(at) + "] = " + json_string(body) + ";\n";
    prelude += "// The scene: scene_solve.hpp, as the compiler runs it. Do not edit.\n" + std::string(kSceneSolveCpp) + "\n\n";
    prelude += "// The seed the editor's `seed N` set, or -1 for the level's own; and what nothing fit, at the last start.\n";
    prelude += "inline long long& level_seed_given() {\n  static long long seed = -1;\n  return seed;\n}\ninline std::vector<std::string>& level_notes() {\n  static std::vector<std::string> notes;\n  return notes;\n}\n";
    prelude += "// The walk layer as built: a live level whose walk layer differs takes a rebuild.\ninline const mol_scene::Walk& level_walk() {\n  static const mol_scene::Walk walk = [] {\n    mol_scene::Walk w;\n    w.fill = " + std::to_string(walk.fill) + ";\n" + cells + "    return w;\n  }();\n  return walk;\n}\n";
    prelude += "inline std::string level_walk_sig(const mol::Json& level) {\n  for (const mol::Json& l : level.at(\"terrain\").at(\"layers\").items) {\n    if (l.at(\"name\").text != \"walk\") continue;\n    std::string sig = (l.has(\"fill\") ? l.at(\"fill\").text : std::string(\"0\")) + \";\";\n    for (const mol::Json& c : l.at(\"chunks\").items) {\n      if (c.at(\"at\").items.size() == 2) sig += c.at(\"at\").items[0].text + \",\" + c.at(\"at\").items[1].text + \",\" + c.at(\"digest\").text + \";\";\n    }\n    return sig;\n  }\n  return \"\";\n}\n\n";
    swap("  std::vector<std::pair<std::string, mol::Json>> spawns;\n", "  if (level_walk_sig(level) != " + json_string(walk_sig(root)) + ") return \"its walk layer isn't the one this build was made with: a walk change takes a rebuild\";\n  std::vector<std::pair<std::string, mol::Json>> spawns;\n");
  }
  if (shapes || gens) {
    prelude += "// A shape's node or a generator's params as JSON text, for the app.\ninline std::string level_json_text(const mol::Json& j) {\n  std::string out;\n  switch (j.kind) {\n    case mol::Json::Null: return \"null\";\n    case mol::Json::Bool: return j.yes ? \"true\" : \"false\";\n    case mol::Json::Num: return j.text;\n    case mol::Json::Str:\n      out = \"\\\"\";\n      for (char c : j.text) out += c == '\"' || c == '\\\\' ? std::string(\"\\\\\") + c : std::string(1, c);\n      return out + \"\\\"\";\n    case mol::Json::Arr:\n      for (const mol::Json& i : j.items) out += (out.empty() ? \"\" : \",\") + level_json_text(i);\n      return \"[\" + out + \"]\";\n    case mol::Json::Obj:\n      for (const auto& [k, v] : j.fields) out += (out.empty() ? \"\" : \",\") + level_json_text(mol::Json{mol::Json::Str, false, k, {}, {}}) + \":\" + level_json_text(v);\n      return \"{\" + out + \"}\";\n  }\n  return out;\n}\n\n";
  }
  if (gens) {
    // The seed `seed N` sets: the scene's own, or one of its own for a level with no scene.
    if (!scene) prelude += "// The seed the editor's `seed N` set, or -1 for the level's own: the catalog's generators draw from it.\ninline long long& level_seed_given() {\n  static long long seed = -1;\n  return seed;\n}\n";
    std::string table = kLevelGensCpp;
    table.replace(table.find("@TABLE@"), 7, gen_table_cpp(path, root));
    prelude += table;
    swap("  std::vector<std::pair<std::string, mol::Json>> spawns;\n", "  std::vector<molten_world::LevelGen> gens;\n  if (std::string why = level_gens_of(level, level_seed_given(), gens); !why.empty()) return why;\n  std::vector<std::pair<std::string, mol::Json>> spawns;\n");
  }
  if (xform) {
    std::string table;
    for (const std::string& t : takes) table += "    " + t + "\n";
    prelude += "// Transforms (EU1): level_xform.hpp, as the compiler runs it. Do not edit.\n" + std::string(kLevelXformCpp) + "\n\n";
    if (world) prelude += std::string(kWorldXformCpp) + "\n\n";
    prelude += "// What a kind takes of a placed thing's world transform: the field, what it takes and how it's written (level_xform.hpp).\n";
    prelude += "struct LevelTake {\n  const char* field;\n  int what;\n  int kind;\n};\n";
    prelude += "inline const std::vector<LevelTake>* level_takes(const std::string& kind) {\n  static const std::map<std::string, std::vector<LevelTake>> kinds = {\n" + table + "  };\n  auto it = kinds.find(kind);\n  return it == kinds.end() ? nullptr : &it->second;\n}\n";
    prelude += "// The world transform each thing spawned with at the last start, by \"KIND KEY\": `objects` reads it.\n";
    prelude += "inline std::map<std::string, mol_xform::Xf>& level_worlds() {\n  static std::map<std::string, mol_xform::Xf> worlds;\n  return worlds;\n}\n";
    prelude += "// A thing with a rot, a scale or a parent: its kind's fields take its world transform, written as each holds it.\n";
    prelude += "inline void level_take(mol::Json& v, const std::string& kind, const mol::Json& t, const mol_xform::Xf& w) {\n  const std::vector<LevelTake>* takes = level_takes(kind);\n  if (takes == nullptr) return;\n"
               "  for (const LevelTake& k : *takes) {\n    if (k.what <= 1 && !t.has(\"parent\")) continue;\n    const std::string spelled = mol_xform::take(w, k.what, k.kind);\n    mol::JsonReader reader(spelled);\n    const mol::Json value = reader.value();\n    bool put = false;\n"
               "    for (auto& f : v.fields) {\n      if (f.first == k.field) f.second = value, put = true;\n    }\n    if (!put) v.fields.emplace_back(k.field, value);\n  }\n}\n\n";
    swap("    spawns.emplace_back(kind, std::move(v));\n", "    if (mol_xform::moved(t)) level_take(v, kind, t, worlds[name]);\n    spawns.emplace_back(kind, std::move(v));\n");
  }
  swap("// Spawns each placed thing, in the level's order.", prelude + "// Spawns each placed thing, in the level's order.");
  std::string loop = scene ? "  std::vector<std::string> notes;\n" : "";
  if (xform) {
    // A parented thing takes no part in the scene: it's placed after its parent, at its parent's world transform.
    loop += "  std::vector<mol::Json> children;\n  const mol::Json rooted = mol_xform::rooted(level, children);\n";
    loop += std::string("  std::vector<mol::Json> things = ") + (scene ? "mol_scene::scene_things(rooted, level_seed_given(), level_walk(), notes)" : "rooted.at(\"things\").items") + ";\n";
    loop += "  things.insert(things.end(), children.begin(), children.end());\n  std::map<std::string, mol_xform::Xf> worlds;\n";
    loop += std::string("  if (std::string why = mol_xform::place(things, worlds, ") + (scene ? "&notes" : "nullptr") + "); !why.empty()) return why;\n";
  } else {
    loop += scene ? "  const std::vector<mol::Json> things = mol_scene::scene_things(level, level_seed_given(), level_walk(), notes);\n" : "  const std::vector<mol::Json>& things = level.at(\"things\").items;\n";
  }
  if (shapes) loop += "  std::vector<molten_world::LevelShape> shapes;\n";
  if (shapes && xform) loop += "  std::vector<molten_world::LevelTurn> turns;\n";
  loop += "  for (const mol::Json& t : things) {\n    const std::string kind = t.at(\"kind\").text, name = kind + \" \" + t.at(\"key\").text;\n";
  if (shapes && !xform) loop += "    if (kind == \"shape\") {\n      const mol::Json& at = t.at(\"at\");\n      const bool two = at.items.size() == 2;\n      shapes.push_back({t.at(\"key\").text, mol::Vec3{two ? at.items[0].number() : 0.0, 0.0, two ? at.items[1].number() : 0.0}, level_json_text(t.at(\"fields\").at(\"node\"))});\n      continue;\n    }\n";
  // With transforms, a parented shape stands at its world spot, and each is drawn with its world turn and scale.
  if (shapes && xform)
    loop += "    if (kind == \"shape\") {\n      const mol::Json& at = t.at(\"at\");\n      const bool two = at.items.size() == 2;\n      const mol_xform::Xf& xw = worlds[name];\n"
            "      auto real = [](mol_xform::i64 u, mol_xform::i64 unit) { return std::strtod(mol_xform::text(u, unit).c_str(), nullptr); };\n"
            "      const bool parented = t.has(\"parent\");\n"
            "      shapes.push_back({t.at(\"key\").text, mol::Vec3{parented ? real(xw.x, mol_xform::kSpot) : two ? at.items[0].number() : 0.0, 0.0, parented ? real(xw.y, mol_xform::kSpot) : two ? at.items[1].number() : 0.0}, level_json_text(t.at(\"fields\").at(\"node\"))});\n"
            "      turns.push_back({real(xw.yaw, mol_xform::kTurn), real(xw.pitch, mol_xform::kTurn), real(xw.roll, mol_xform::kTurn), real(xw.sx, mol_xform::kSpot), real(xw.sy, mol_xform::kSpot), real(xw.sz, mol_xform::kSpot)});\n      continue;\n    }\n";
  swap("  for (const mol::Json& t : level.at(\"things\").items) {\n    const std::string kind = t.at(\"kind\").text, name = kind + \" \" + t.at(\"key\").text;\n", loop);
  swap("  if (w != nullptr) {\n    for (const auto& [kind, v] : spawns) do_spawn(*w, kind, v);\n  }\n", std::string("  if (w != nullptr) {\n") + (scene ? "    level_notes() = notes;\n" : "") + (shapes ? "    molten_world::level_shapes() = shapes;\n" : "") + (shapes && xform ? "    molten_world::level_shape_turns() = turns;\n" : "") + (xform ? "    level_worlds() = worlds;\n" : "") + (gens ? "    molten_world::level_gens() = gens;\n" : "") + "    for (const auto& [kind, v] : spawns) do_spawn(*w, kind, v);\n  }\n");
  if (world) {
    const std::string validate = R"CPP(
inline std::string level_world_record(const mol::Json& t) {
  const std::string kind = t.at("kind").text;
  const LevelKind* k = level_kind(kind);
  if (k == nullptr) return "";
  bool quat = false, scalar = false, sized = false;
  if (const auto* takes = level_takes(kind)) for (const LevelTake& t : *takes) {
    quat = quat || t.what == 11; scalar = scalar || t.what == 5; sized = sized || t.what == 5 || t.what == 10;
  }
  return mol_world::record(t, k->x != nullptr && k->y == nullptr, quat, scalar, sized);
}
inline std::string level_world_check(const mol::Json& level) {
  for (const auto& t : level.at("things").items) if (std::string why = level_world_record(t); !why.empty()) return t.at("kind").text + " " + t.at("key").text + ": " + why;
  for (const auto& g : level.at("gens").items) {
    if (g.at("gen").text.find(':') != std::string::npos) continue;
    mol::Json t; t.kind = mol::Json::Obj;
    mol::Json params = g.at("params");
    for (auto& f : params.fields) if (f.first == "scale" && f.second.at("range").items.size() == 2) { const mol::Json value = f.second.at("range").items[0]; f.second = value; }
    t.fields = {{"kind", g.at("gen")}, {"at", g.at("at")}, {"fields", params}};
    if (std::string why = level_world_record(t); !why.empty()) return g.at("id").text + ": " + why;
    const LevelKind* k = level_kind(g.at("gen").text);
    if (k != nullptr && k->x != nullptr && k->y == nullptr) {
      for (const char* field : {"radius", "apart"}) { const auto& v = g.at(field); if (v.kind == mol::Json::Null) continue; const double n = v.number(); if (v.kind != mol::Json::Num || !std::isfinite(n) || n < 0 || n > (std::string(field) == "radius" ? 1e9 : 1e12)) return "invalid world radius or apart"; }
      for (const auto& l : g.at("locked").items) { t.fields = {{"kind", g.at("gen")}, {"at", l.at("at")}, {"fields", l.at("fields")}}; if (std::string why = level_world_record(t); !why.empty()) return why; }
    }
  }
  return "";
}
)CPP";
    replace_all(out, "// Spawns each placed thing, in the level's order.", validate + "\n// Spawns each placed thing, in the level's order.");
    replace_all(out, "  std::vector<mol::Json> children;", "  if (std::string why = level_world_check(level); !why.empty()) return why;\n  std::vector<mol::Json> children;");
    replace_all(out, "    const LevelKind* k = level_kind(kind);\n    if (k == nullptr)", "    if (std::string why = level_world_record(t); !why.empty()) return name + \": \" + why;\n    const LevelKind* k = level_kind(kind);\n    if (k == nullptr)");
    replace_all(out, "std::vector<J> scene_things(", "std::vector<J> scene_map_things(");
    if (scene) {
      std::string helper = kWorldSceneCpp;
      replace_all(helper, "out=scene_things(", "out=scene_map_things(");
      replace_all(helper, "std::vector<J> world_things(", "std::vector<J> scene_things(");
      replace_all(out, "// Spawns each placed thing, in the level's order.", helper + "\n\n// Spawns each placed thing, in the level's order.");
    }
    if (scene) replace_all(out, "  things.insert(things.end(), children.begin(), children.end());", "  if (!notes.empty()) return notes.front();\n  things.insert(things.end(), children.begin(), children.end());");
    replace_all(out, "mol_xform::place(things, worlds,", "mol_world::place(things, worlds,");
    replace_all(out, "mol_xform::take(w, k.what, k.kind)", "mol_world::take(w, k.what, k.kind)");
    replace_all(out, "    if (k.what <= 1 && !t.has(\"parent\")) continue;", "    if (k.what <= 1 && !t.has(\"parent\")) continue;\n    if (mol_world::point(t.at(\"at\")) && !(k.what == 11 ? t.has(\"rot\") : k.what >= 5 && k.what <= 10 ? t.has(\"scale\") : false)) continue;");
  }
  return out;
}

const char* const kSceneLinkCpp = R"CPP(
// The scene seed (EU): `seed N` on the editor link. The level's own seed, or -1; and a new one, which the next fresh start
// plays from tick 0, every generator of the level drawing from it. It answers with "; nothing fits KIND KEY: why" for each.
#define MOLTEN_SCENE_SEED 1
extern "C" long long keel_level_seed() {
  mol::JsonReader reader(molten_game::level_text());
  const mol::Json level = reader.value();
  return level.at("seed").kind == mol::Json::Num ? level.at("seed").whole() : -1;
}
extern "C" const char* keel_seed(long long seed) {
  static std::string line;
  molten_game::level_seed_given() = seed;
  mol::JsonReader reader(molten_game::level_text());
  const mol::Json level = reader.value();
  std::vector<std::string> notes;
  molten_game::mol_scene::scene_things(level, seed, molten_game::level_walk(), notes);
  line.clear();
  for (const std::string& n : notes) line += "; nothing fits " + n;
  return line.c_str();
}
)CPP";

const char* const kGenSeedLinkCpp = R"CPP(
// The scene seed for a level whose only generators are the catalog's: `seed N` on the editor link. The next fresh start
// plays from tick 0 with each of them drawing from N (level_gens_of); it places no things, so nothing fails to fit.
#define MOLTEN_SCENE_SEED 1
extern "C" long long keel_level_seed() {
  mol::JsonReader reader(molten_game::level_text());
  const mol::Json level = reader.value();
  return level.at("seed").kind == mol::Json::Num ? level.at("seed").whole() : -1;
}
extern "C" const char* keel_seed(long long seed) {
  molten_game::level_seed_given() = seed;
  return "";
}
)CPP";

std::string level_runtime_cpp(const std::string& text, const std::vector<std::string>& kinds, const std::vector<BuiltRegion>& regions, const std::string& path, bool shapes, bool gens, bool xform,
                              const std::vector<std::string>& takes, const std::string& behaviours) {
  return behaviour_level_cpp(level_runtime_cpp_plain(text, kinds, regions, path, shapes, gens, xform, takes), behaviours);
}

static std::string level_runtime_ts_plain(const Project& project, const std::vector<std::string>& kinds, bool typed, bool shapes_on, bool xform_on) {
  const std::string any = typed ? ": any" : "";
  bool world = false;
  std::string table;
  for (const std::string& name : kinds) {
    for (Decl* d : kinds_named(project, name)) {
      if (d->behaviour) continue;
      KindPlaces k = places_of(*d);
      if (k.key.empty()) continue;
      world = world || (k.x == "at" && k.y.empty());
      auto q = [](const std::string& s) { return s.empty() ? std::string("null") : json_string(s); };
      std::string fixed;
      for (const auto& [f, frac] : k.fixed) fixed += (fixed.empty() ? "" : ", ") + std::string("[") + json_string(f) + ", " + std::to_string(frac) + "]";
      table += "  " + json_string(name) + ": { key: " + q(k.key) + ", x: " + q(k.x) + ", y: " + q(k.y) + ", owner: " + q(k.owner) + ", fixed: [" + fixed + "] },\n";
      break;
    }
  }
  std::string out = "// The level the game starts on, molten-level@1: what the build was made with, or what the editor sent since.\n";
  out += "let level_text$" + any + " = " + json_string(played_level(project)) + "\n\n";
  out += "// A kind a level places: where its key, `at` and owner go, and its fixed-point fields with their fraction bits.\n";
  out += "const level_kinds$" + any + " = {\n" + table + "}\n\n";
  out += "// Spawns each placed thing, in the level's order. With no world it only reads the level. Empty when it took it, else why not.\n";
  std::string check;
  if (!project.built_regions.empty()) {
    std::string built;
    for (const BuiltRegion& r : project.built_regions) {
      std::string ns;
      for (const std::string& n : r.numbers) ns += (ns.empty() ? "" : ", ") + n;
      built += std::string(built.empty() ? "" : ", ") + "[" + json_string(std::string(r.polygon ? "polygon " : "rect ") + r.name) + ", [" + ns + "]]";
    }
    check = "  // The regions this build's triggers test, as built: a level whose regions differ takes a rebuild.\n  const built = [" + built + "]\n";
    check += "  const regions = level.regions ?? []\n  let same = regions.length === built.length\n";
    check += "  for (let i = 0; same && i < built.length; i += 1) {\n    const r = regions[i]\n    const polygon = r.polygon !== undefined && r.polygon !== null\n";
    check += "    const ns = (polygon ? r.polygon : r.rect ?? []).flat()\n    same = built[i][0] === (polygon ? 'polygon ' : 'rect ') + r.name && ns.length === built[i][1].length && ns.every((n" + any + ", j" + any + ") => n === built[i][1][j])\n  }\n";
    check += "  if (!same) return \"its regions aren't the ones this build's region events test: a region change takes a rebuild\"\n";
  }
  out += "export function level_start(w" + any + ", text" + any + ")" + (typed ? ": string" : "") + " {\n";
  out += R"TS(  let level
  try { level = JSON.parse(text) } catch { return "it isn't a molten-level@1 file" }
  if (level === null || typeof level !== 'object' || level.schema !== 'molten-level@1') return "it isn't a molten-level@1 file"
  for (const [rows, expected, retired] of [[level.things ?? [], 'molten-spawn@2', 'molten-spawn@1'], [level.gens ?? [], 'molten-gen@2', 'molten-gen@1'], [[level.terrain ?? {}], 'molten-gen@2', 'molten-gen@1']]) {
    for (const row of rows) if (Object.hasOwn(row, 'from') && (row.from === null || typeof row.from !== 'object' || Array.isArray(row.from) || row.from.version !== expected)) return 'unsupported bake provenance (retired ' + retired + '); recreate and re-Bake from source (expected ' + expected + ')'
  }
)TS" + check + R"TS(  const spawns = []
  for (const t of level.things ?? []) {
    const name = t.kind + ' ' + String(t.key)
    const k = Object.hasOwn(level_kinds$, t.kind) ? level_kinds$[t.kind] : undefined
    if (k === undefined) return 'this build has no kind ' + t.kind + ' with a key to place'
    const v = { [k.key]: t.key }
    if (t.at !== undefined && t.at !== null) {
      if (k.x === null || t.at.length !== 2) return name + "'s at doesn't fit " + t.kind
      v[k.x] = t.at[0]
      v[k.y] = t.at[1]
    }
    if (t.owner !== undefined && t.owner !== null) {
      if (k.owner === null) return name + ' has an owner, and ' + t.kind + ' has no in owner'
      v[k.owner] = t.owner
    }
    Object.assign(v, t.fields ?? {})
    for (const [f, frac] of k.fixed) if (typeof v[f] === 'number') v[f] = Math.round(v[f] * 2 ** frac)
    spawns.push([t.kind, v])
  }
  if (w !== null) for (const [kind, v] of spawns) do_spawn(w, kind, v)
  return ''
}

// The editor's `level FILE` on a play build: read now, and played from tick 0 at the next fresh start.
)TS";
  out += "export function level_set(text" + any + ")" + (typed ? ": string" : "") + " {\n  const why = level_start(null, text)\n  if (why === '') level_text$ = text\n  return why\n}\n\n";
  // The scene and the shapes, only for a level that has them: every other build is as it was.
  LJ root;
  std::string why;
  parse_lj(played_level(project), root, why);
  const bool scene = scene_level(played_level(project)), shapes = shapes_on || shapes_in(root), xform = world || xform_on || xform_level(played_level(project));
  if (world) {
    const std::string old = "      if (k.x === null || t.at.length !== 2) return name + \"'s at doesn't fit \" + t.kind\n      v[k.x] = t.at[0]\n      v[k.y] = t.at[1]";
    replace_all(out, old, "      if (k.x !== null && k.y === null) {\n        if (!Array.isArray(t.at) || t.at.length !== 3) return name + \"'s at needs [x,y,z]\"\n        v[k.x] = t.at\n      } else {\n" + old + "\n      }");
  }
  if (!scene && !shapes && !xform) return out;
  auto swap = [&](const std::string& from, const std::string& to) {
    const size_t at = out.find(from);
    if (at != std::string::npos) out.replace(at, from.size(), to);
  };
  std::string prelude, tail;
  if (scene) {
    Level level;
    std::vector<LevelProblem> problems;
    read_level(played_level(project), level, problems);
    Chunks chunks{project.level_path, {}};
    const mol_scene::Walk walk = walk_of(level, chunks);
    std::string cells;
    for (const auto& [at, body] : walk.chunks) cells += (cells.empty() ? "" : ", ") + json_string(std::to_string(at)) + ": " + json_string(body);
    prelude += "// The scene: scene_solve.hpp's TS twin. Do not edit.\n" + scene_solve_ts(typed);
    prelude += "// The seed the editor's `seed N` set, or -1 for the level's own; what nothing fit at the last start; the walk layer as built.\n";
    prelude += "let level_seed_given$" + any + " = -1\nlet level_notes$" + any + " = []\nconst level_walk$" + any + " = { fill: " + std::to_string(walk.fill) + ", chunks: {" + cells + "} }\n";
    prelude += "function level_walk_sig$(level" + any + ")" + (typed ? ": string" : "") + " {\n  for (const l of level.terrain?.layers ?? []) {\n    if (l.name !== 'walk') continue\n    let sig = String(l.fill ?? 0) + ';'\n    for (const c of l.chunks ?? []) if (Array.isArray(c.at) && c.at.length === 2) sig += String(c.at[0]) + ',' + String(c.at[1]) + ',' + c.digest + ';'\n    return sig\n  }\n  return ''\n}\n\n";
    swap("  const spawns = []\n", "  if (level_walk_sig$(level) !== " + json_string(walk_sig(root)) + ") return \"its walk layer isn't the one this build was made with: a walk change takes a rebuild\"\n  const spawns = []\n");
    tail += "// `seed N` from the editor: the next fresh start plays from it. It answers with \"; nothing fits KIND KEY: why\" for each.\n";
    tail += "export function level_seed_set(seed" + any + ")" + (typed ? ": string" : "") + " {\n  level_seed_given$ = seed\n  const notes" + (typed ? ": string[]" : "") + " = []\n  scene_things$(JSON.parse(level_text$), seed, level_walk$, notes)\n  return notes.map((n" + any + ") => '; nothing fits ' + n).join('')\n}\n\n";
    tail += std::string("export function level_seed()") + (typed ? ": number" : "") + " {\n  const s = JSON.parse(level_text$).seed\n  return typeof s === 'number' ? s : -1\n}\n\n";
  }
  if (shapes) {
    prelude += "// The level's shapes: packages/shapes nodes at their level spots, which draw hands to host.draw_shape.\nlet level_shapes$" + any + " = []\n";
    tail += std::string("export function level_shapes()") + any + " { return level_shapes$ }\n\n";
    tail += std::string("// The level's size, [width, height]: a host's camera over it.\nexport function level_size()") + any + " {\n  const s = JSON.parse(level_text$).size\n  return Array.isArray(s) && s.length === 2 ? s : [16, 16]\n}\n\n";
  }
  if (xform) {
    std::string takes;
    for (const std::string& name : kinds) {
      for (Decl* d : kinds_named(project, name)) {
        std::vector<Takes> t = takes_of(*d);
        if (t.empty() || key_of(*d) == nullptr) break;
        std::string list;
        for (const Takes& k : t) list += (list.empty() ? "" : ", ") + std::string("[") + json_string(k.field) + ", " + std::to_string(k.what) + ", " + std::to_string(k.kind) + "]";
        takes += "  " + json_string(name) + ": [" + list + "],\n";
        break;
      }
    }
    prelude += "// Transforms (EU1): level_xform.hpp's TS twin. Do not edit.\n" + level_xform_ts(typed);
    if (world) prelude += world_ts(kWorldXformTs, typed);
    prelude += "// What a kind takes of a placed thing's world transform: [field, what, how it's written] (level_xform.hpp).\nconst level_takes$" + any + " = {\n" + takes + "}\n";
    prelude += "// The world transform each thing spawned with at the last start, by \"KIND KEY\".\nlet level_worlds$" + any + " = new Map()\n";
    prelude += "// A thing with a rot, a scale or a parent: its kind's fields take its world transform, written as each holds it.\n";
    prelude += "function level_take$(v" + any + ", kind" + any + ", t" + any + ", w" + any + ")" + (typed ? ": void" : "") + " {\n  const takes = Object.hasOwn(level_takes$, kind) ? level_takes$[kind] : undefined\n  if (takes === undefined) return\n"
               "  for (const [field, what, k] of takes) {\n    if (what <= 1 && !xf_has$(t.parent)) continue\n    v[field] = JSON.parse(xf_take$(w, what, k))\n  }\n}\n\n";
    swap("    spawns.push([t.kind, v])\n", "    if (xf_moved$(t)) level_take$(v, t.kind, t, worlds.get(name))\n    spawns.push([t.kind, v])\n");
    tail += std::string("// The world transform each thing spawned with at the last start: {x, y} in ten-thousandths, {yaw, pitch, roll} in\n// thousandths of a degree and {sx, sy, sz} in ten-thousandths, BigInts, by \"KIND KEY\".\nexport function level_worlds()") + any + " { return level_worlds$ }\n\n";
  }
  swap("// Spawns each placed thing, in the level's order.", prelude + "// Spawns each placed thing, in the level's order.");
  std::string loop = scene ? "  const notes" + any + " = []\n" : "";
  if (xform) {
    // A parented thing takes no part in the scene: it's placed after its parent, at its parent's world transform.
    loop += "  const children" + any + " = []\n  const rooted = xf_rooted$(level, children)\n";
    loop += std::string("  const solved = ") + (scene ? "scene_things$(rooted, level_seed_given$, level_walk$, notes)" : "rooted.things ?? []") + "\n";
    loop += "  const worlds = new Map()\n  const [why, things] = xf_place$([...solved, ...children], worlds, " + std::string(scene ? "notes" : "null") + ")\n  if (why !== '') return why\n";
  } else {
    loop += scene ? "  const things = scene_things$(level, level_seed_given$, level_walk$, notes)\n" : "  const things = level.things ?? []\n";
  }
  if (shapes) loop += "  const shapes" + any + " = []\n";
  loop += "  for (const t of things) {\n    const name = t.kind + ' ' + String(t.key)\n";
  if (shapes && !xform) loop += "    if (t.kind === 'shape') {\n      const two = Array.isArray(t.at) && t.at.length === 2\n      shapes.push({ key: String(t.key), at: { x: two ? t.at[0] : 0, y: 0, z: two ? t.at[1] : 0 }, node: t.fields?.node ?? null })\n      continue\n    }\n";
  // With transforms, a parented shape stands at its world spot, and each carries its world turn and scale.
  if (shapes && xform)
    loop += "    if (t.kind === 'shape') {\n      const two = Array.isArray(t.at) && t.at.length === 2\n      const xw = worlds.get(name)\n      const real = (u" + any + ", unit" + any + ") => Number(xf_text$(u, unit))\n      const parented = xf_has$(t.parent)\n"
            "      const turn = { yaw: real(xw.yaw, xf_turn$), pitch: real(xw.pitch, xf_turn$), roll: real(xw.roll, xf_turn$), sx: real(xw.sx, xf_spot$), sy: real(xw.sy, xf_spot$), sz: real(xw.sz, xf_spot$) }\n"
            "      shapes.push({ key: String(t.key), at: { x: parented ? real(xw.x, xf_spot$) : two ? t.at[0] : 0, y: 0, z: parented ? real(xw.y, xf_spot$) : two ? t.at[1] : 0 }, node: t.fields?.node ?? null, turn })\n      continue\n    }\n";
  swap("  for (const t of level.things ?? []) {\n    const name = t.kind + ' ' + String(t.key)\n", loop);
  swap("  if (w !== null) for (const [kind, v] of spawns) do_spawn(w, kind, v)\n", std::string("  if (w !== null) {\n") + (scene ? "    level_notes$ = notes\n" : "") + (shapes ? "    level_shapes$ = shapes\n" : "") + (xform ? "    level_worlds$ = worlds\n" : "") + "    for (const [kind, v] of spawns) do_spawn(w, kind, v)\n  }\n");
  if (world) {
    const char* validate = R"TS(
function level_world_record$(t$T)$S {
  const k=level_kinds$[t.kind];if(k===undefined)return ''
  const takes=level_takes$[t.kind]??[]
  return world_record$(t,k.x!==null&&k.y===null,takes.some((t$T)=>t[1]===11),takes.some((t$T)=>t[1]===5),takes.some((t$T)=>t[1]===5||t[1]===10))
}
function level_world_check$(level$T)$S {
  for(const t of level.things??[]){const why=level_world_record$(t);if(why!=='')return t.kind+' '+String(t.key)+': '+why}
  for(const g of level.gens??[]) {
    if(typeof g.gen!=='string'||g.gen.includes(':'))continue
    const params={...g.params}
    if(Array.isArray(params.scale?.range)&&params.scale.range.length===2)params.scale=params.scale.range[0]
    const t={kind:g.gen,at:g.at,fields:params},why=level_world_record$(t);if(why!=='')return g.id+': '+why
    const k=level_kinds$[g.gen]
    if(k!==undefined&&k.x!==null&&k.y===null){
      for(const field of ['radius','apart']){const v=g[field];if(xf_has$(v)&&(typeof v!=='number'||!Number.isFinite(v)||v<0||v>(field==='radius'?1e9:1e12)))return 'invalid world radius or apart'}
      for(const l of g.locked??[]){const why=level_world_record$({kind:g.gen,at:l.at,fields:l.fields});if(why!=='')return why}
    }
  }
  return ''
}
)TS";
    replace_all(out, "// Spawns each placed thing, in the level's order.", world_ts(validate, typed) + "\n// Spawns each placed thing, in the level's order.");
    replace_all(out, "  const children", "  const worldWhy = level_world_check$(level)\n  if (worldWhy !== '') return worldWhy\n  const children");
    replace_all(out, "    const k = Object.hasOwn(level_kinds$, t.kind)", "    const why = level_world_record$(t)\n    if (why !== '') return name + ': ' + why\n    const k = Object.hasOwn(level_kinds$, t.kind)");
    replace_all(out, "function scene_things$(", "function scene_map_things$(");
    if (scene) {
      std::string helper = world_ts(kWorldSceneTs, typed);
      replace_all(helper, "function world_things$(", "function scene_things$(");
      replace_all(out, "// Spawns each placed thing, in the level's order.", helper + "\n// Spawns each placed thing, in the level's order.");
    }
    if (scene) replace_all(out, "  const worlds = new Map()", "  if (notes.length) return notes[0]\n  const worlds = new Map()");
    replace_all(out, "xf_place$([...solved, ...children]", "world_place$([...solved, ...children]");
    replace_all(out, "xf_take$(w, what, k)", "world_take$(w, what, k)");
    replace_all(out, "    if (what <= 1 && !xf_has$(t.parent)) continue", "    if (what <= 1 && !xf_has$(t.parent)) continue\n    if (world_point$(t.at) && !(what === 11 ? xf_has$(t.rot) : what >= 5 && what <= 10 ? xf_has$(t.scale) : false)) continue");
  }
  return out + tail;
}

std::string level_runtime_ts(const Project& project, const std::vector<std::string>& kinds, bool typed, bool shapes, bool xform) {
  return behaviour_level_ts(level_runtime_ts_plain(project, kinds, typed, shapes, xform), project, typed);
}

const char* const kLevelLinkCpp = R"CPP(// molten_level_link.hpp: a play build's level, open to the editor. Written by molten build --play. Do not edit.
#pragma once
#include <fstream>
#include <map>
#include <sstream>
#include <string>

// The file each level the editor sent came from, by its text, for `objects`: keel_level_file names the next one's.
inline std::map<std::string, std::string>& keel_level_files() {
  static std::map<std::string, std::string> files;
  return files;
}
inline std::string& keel_level_next() {
  static std::string file;
  return file;
}
extern "C" void keel_level_file(const char* path) { keel_level_next() = path; }

// `level FILE` on the editor link: the level is read now, and played from tick 0 at the next fresh start, as a `v` is.
// 1 when it's taken, 0 when it's refused; `said` is the line the host prints.
extern "C" int keel_level(const char* text, const char** said) {
  static std::string line;
  const std::string why = molten_game::level_start(nullptr, text);
  if (why.empty()) {
    molten_game::level_text() = text;
    keel_level_files()[text] = keel_level_next().empty() ? std::string("the editor's") : keel_level_next();
    line = "Took the level: it plays from tick 0 at the next g";
  } else {
    line = "Refused the level: " + why;
  }
  keel_level_next().clear();
  *said = line.c_str();
  return why.empty() ? 1 : 0;
}
)CPP";

std::string level_link_places_cpp(const std::string& built) {
  std::string q = "\"";
  for (char c : built) q += c == '"' || c == '\\' ? std::string("\\") + c : std::string(1, c);
  q += "\"";
  return "\n// The level the build was made with, as its `level` line names it from the entry's folder.\n"
         "inline const char* const kLevelBuiltFile = " + q + ";\n"
         "// The file a level's text came from: the one `level FILE` or `P NAME` read, else the build's own.\n"
         "inline std::string keel_level_file_of(const std::string& text) {\n"
         "  auto it = keel_level_files().find(text);\n"
         "  return it == keel_level_files().end() ? std::string(kLevelBuiltFile) : it->second;\n"
         "}\n"
         "// `P NAME` for a level place: NAME.level.json in the entry's `folder` (the host knows it: the build itself doesn't, so\n"
         "// it's the same bytes wherever the game is), taken as `level FILE` takes it. 1 when it's taken (`said` is its file), 0\n"
         "// when it's refused (`said` is why), -1 when there's no such level (NAME is another place's, or no folder is known).\n"
         "extern \"C\" int keel_level_place(const char* folder, const char* name, const char** said) {\n"
         "  static std::string line;\n"
         "  const std::string n = name;\n"
         "  if (*folder == 0 || n.empty() || n == \".\" || n == \"..\" || n.find_first_of(\"/\\\\\") != std::string::npos) return -1;\n"
         "  const std::string file = std::string(folder) + \"/\" + n + \".level.json\";\n"
         "  std::ifstream in(file, std::ios::binary);\n"
         "  if (!in) return -1;\n"
         "  std::stringstream text;\n"
         "  text << in.rdbuf();\n"
         "  keel_level_file(file.c_str());\n"
         "  const char* took = \"\";\n"
         "  const int ok = keel_level(text.str().c_str(), &took);\n"
         "  const std::string refused = \"Refused the level: \";\n"
         "  line = ok != 0 ? file : std::string(took).rfind(refused, 0) == 0 ? std::string(took).substr(refused.size()) : std::string(took);\n"
         "  *said = line.c_str();\n"
         "  return ok != 0 ? 1 : 0;\n"
         "}\n";
}

int run_level(const Args& a) {
  std::string sub = a.plain.empty() ? "" : a.plain[0];
  if (!a.bad.empty()) return usage("unknown option " + a.bad, a.json);
  if (sub == "check") return run_level_check(a);
  if (sub == "edit") return run_level_edit(a);
  if (sub == "palette") return run_level_palette(a);
  if (sub == "upgrade") return run_level_upgrade(a);
  return usage("level takes check, edit, upgrade or palette: molten level check LEVEL [--entry E]", a.json);
}

}  // namespace molten
