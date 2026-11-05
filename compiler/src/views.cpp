// A play build's class views: molten_view.hpp, molten_view_link.hpp and views.json. See views.hpp.
#include "views.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>

#include "diag.hpp"
#include "format.hpp"
#include "json.hpp"
#include "json_read.hpp"
#include "level.hpp"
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

// Where a value a kind or state starts with comes from, as the editor's Scene says: `source` (a literal or a const in the
// source), `tunable` (a const `v` changes), or `runtime` (worked out from other values, or set by the spawn that made the
// row). In a game with a level, what the level sets of a row says so at run time instead (kLevelOrigins): `level`,
// `generator`, `locked` or `baked`.
struct Origin {
  std::string origin, detail;  // detail: more JSON fields, each starting ", "
};

void reads(const Expr& e, bool& other, std::vector<const Decl*>& consts) {
  if (e.kind == EK::Name || e.kind == EK::Self) {
    if (e.ref == Ref::Const && e.decl != nullptr) consts.push_back(e.decl);
    else if (e.ref != Ref::Builtin && e.ref != Ref::Enum && e.ref != Ref::Cast && e.ref != Ref::Recipe) other = true;
  }
  if (e.kind == EK::Field && !e.kids.empty() && e.kids[0]->ref == Ref::Enum) return;
  if (e.kind == EK::Call && !e.kids.empty() && (e.kids[0]->ref == Ref::Fn || e.kids[0]->ref == Ref::Stub || e.kids[0]->ref == Ref::Method)) other = true;
  for (const ExprP& k : e.kids) if (k) reads(*k, other, consts);
  for (const ExprP& k : e.parts) if (k) reads(*k, other, consts);
}

Origin origin_of(const Decl& m, const ViewLines& views, const Project& project, const std::string& entry) {
  const std::string at = ", \"file\": " + json_string(file_from(project, m, entry)) + ", \"line\": " + std::to_string(m.span.line);
  if (m.kind == DK::Key || m.kind == DK::In) return {"runtime", ", \"why\": \"set by the spawn that made it\"" + at};
  if (m.value == nullptr) return {"runtime", at};
  bool other = false;
  std::vector<const Decl*> consts;
  reads(*m.value, other, consts);
  if (other) return {"runtime", ", \"from\": " + json_string(format_expr(*m.value)) + at};
  std::string keys;
  for (const Decl* c : consts) {
    auto it = views.tunable.find(c);
    if (it != views.tunable.end()) keys += std::string(keys.empty() ? "" : ", ") + json_string(it->second);
  }
  if (!keys.empty()) return {"tunable", ", \"keys\": [" + keys + "], \"from\": " + json_string(format_expr(*m.value)) + at};
  return {"source", ", \"from\": " + json_string(format_expr(*m.value)) + at};
}

// A game with a level (M15): which values of which rows the level set, by object id, for `objects`. The level is the one
// the world last started from (level_started), so a `level FILE` taken waits for the next fresh start as the world does,
// and the seed is the one it plays now (`seed N` starts again at once; `L` sets the state's). @THINGS@ is the level's
// things: scene_things for a level that uses the scene, else its own list.
const char* const kLevelOrigins = R"(
// Where the level sets a row (M15): origin level (a placed thing), generator (a kind generator's row), locked (a locked
// thing or row) or baked (a thing a bake made, with its `from`). `detail` is the origin's fields, each after ", ", and
// `columns` the columns it sets, each with where in the level ("set"). Ids are the Scene's: `Kind#key`.
#define MOLTEN_LEVEL_ORIGINS 1
namespace mol_scene {

struct LevelOrigin {
  std::string origin, detail;
  std::vector<std::pair<std::string, std::string>> columns;
  // A placed thing's transform (EU1), as `objects` says it: {"rot", "scale", "parent", "world"}, each of the first three
  // {value, set}; and its level at, rot, scale and parent as the level spells them ("null" for none).
  std::string transform, at = "null", rot = "null", scale = "null", parent = "null";
};

inline std::string level_json(const mol::Json& j) {
  std::string out;
  switch (j.kind) {
    case mol::Json::Null: return "null";
    case mol::Json::Bool: return j.yes ? "true" : "false";
    case mol::Json::Num: return j.text;
    case mol::Json::Str: return mol::text_json(j.text);
    case mol::Json::Arr:
      for (const mol::Json& i : j.items) out += (out.empty() ? "" : ", ") + level_json(i);
      return "[" + out + "]";
    case mol::Json::Obj:
      for (const auto& [k, v] : j.fields) out += (out.empty() ? "" : ", ") + mol::text_json(k) + ": " + level_json(v);
      return "{" + out + "}";
  }
  return out;
}

inline const std::map<std::string, LevelOrigin>& level_origins() {
  static std::map<std::string, LevelOrigin> out;
  static std::string was;
  static long long seed_was = -2;
  const std::string& text = molten_game::level_started().empty() ? molten_game::level_text() : molten_game::level_started();
  const long long seed = @SEED@;
  if (seed == seed_was && text == was) return out;
  was = text, seed_was = seed;
  out.clear();
  mol::JsonReader reader(text);
  const mol::Json level = reader.value();
  if (reader.bad) return out;
  const std::string file = mol::text_json(keel_level_file_of(text));
  const mol::Json& own = level.at("seed");
  const std::string scene_seed = seed >= 0 ? std::to_string(seed) : own.kind == mol::Json::Num ? own.text : std::string("null");
@THINGS@
  for (const mol::Json& t : things) {
    const mol::Json& kj = t.at("kind");
    const mol::Json& key = t.at("key");
    const std::string kind = kj.text;
    const mol::Json* placed = nullptr;
    for (const mol::Json& p : level.at("things").items) {
      if (p.at("kind").text == kind && p.at("key").text == key.text) placed = &p;
    }
    LevelOrigin o;
    o.detail = ", \"level\": " + file + ", \"kind\": " + mol::text_json(kind) + ", \"key\": " + level_json(key);
    std::string fields_at = "fields.";
    std::vector<std::pair<std::string, const mol::Json*>> params;
    if (placed != nullptr) {
      const mol::Json& from = placed->at("from");
      o.origin = placed->at("locked").yes ? "locked" : from.kind == mol::Json::Obj ? "baked" : "level";
      if (from.kind == mol::Json::Obj) o.detail += ", \"from\": " + level_json(from);
      if (placed->has("spawn")) o.detail += ", \"spawn\": " + level_json(placed->at("spawn")) + ", \"seed\": " + scene_seed;
    } else {
      const mol::Json* gen = nullptr;
      for (const mol::Json& g : level.at("gens").items) {
        const mol::Json& count = g.at("count");
        const long long k0 = g.has("key") ? g.at("key").whole() : 1, k = key.whole();
        if (g.at("gen").text == kind && k >= k0 && k < k0 + (count.kind == mol::Json::Num ? count.whole() : 0)) gen = &g;
      }
      if (gen == nullptr) continue;
      bool locked = false;
      for (const mol::Json& l : gen->at("locked").items) locked = locked || l.at("key").text == key.text;
      o.origin = locked ? "locked" : "generator";
      const mol::Json& version = gen->at("version");
      o.detail += ", \"gen\": " + mol::text_json(gen->at("id").text) + ", \"version\": " + (version.kind == mol::Json::Str ? mol::text_json(version.text) : std::string("\"molten-spawn@1\"")) +
                  ", \"seed\": " + scene_seed + ", \"genSeed\": " + level_json(gen->at("seed"));
      if (!locked) {
        // The rule its rows spawn by (set-spawn changes it): the generator's region, or point and radius, and apart.
        std::string rule;
        for (const auto& [name, field] : {std::pair<const char*, const char*>{"apart", "apart"}, {"point", "at"}, {"radius", "radius"}, {"region", "region"}}) {
          const mol::Json& v = gen->at(field);
          if (v.kind != mol::Json::Null) rule += (rule.empty() ? "" : ", ") + mol::text_json(name) + ": " + level_json(v);
        }
        o.detail += ", \"spawn\": {" + rule + "}";
        fields_at = "params.";
        for (const auto& [name, value] : gen->at("params").fields) params.emplace_back(name, &value);
      }
    }
    const molten_game::LevelKind* lk = molten_game::level_kind(kind);
    if (lk != nullptr) {
      o.columns.emplace_back(lk->key, ", \"set\": \"key\"");
      if (t.at("at").items.size() == 2 && lk->x != nullptr) o.columns.emplace_back(lk->x, ", \"set\": \"at[0]\""), o.columns.emplace_back(lk->y, ", \"set\": \"at[1]\"");
      else if (t.has("parent") && lk->x != nullptr) o.columns.emplace_back(lk->x, ", \"set\": \"parent\""), o.columns.emplace_back(lk->y, ", \"set\": \"parent\"");
      if (t.has("owner") && lk->owner != nullptr) o.columns.emplace_back(lk->owner, ", \"set\": \"owner\"");
    }
    if (placed != nullptr) {
      // Its transform (EU1): what the level sets, where, and the world transform it spawned with.
      const mol::Json& rot = placed->at("rot");
      const mol::Json& scale = placed->at("scale");
      const mol::Json& parent = placed->at("parent");
      o.at = level_json(placed->at("at")), o.rot = level_json(rot), o.scale = level_json(scale);
      o.parent = parent.kind == mol::Json::Obj ? mol::text_json(parent.at("kind").text + "#" + parent.at("key").text) : std::string("null");
      std::string world = "null";
      const auto& worlds = molten_game::level_worlds();
      if (auto w = worlds.find(kind + " " + key.text); w != worlds.end()) {
        namespace xf = molten_game::mol_xform;
        const xf::Xf& x = w->second;
        auto spot = [](xf::i64 u) { return xf::text(u, xf::kSpot); };
        auto turn = [](xf::i64 u) { return xf::text(u, xf::kTurn); };
        world = "{\"at\": [" + spot(x.x) + ", " + spot(x.y) + "], \"rot\": [" + turn(x.yaw) + ", " + turn(x.pitch) + ", " + turn(x.roll) + "], \"scale\": [" + spot(x.sx) + ", " + spot(x.sy) + ", " + spot(x.sz) + "]}";
      }
      o.transform = "{\"rot\": {\"value\": " + o.rot + ", \"set\": \"rot\"}, \"scale\": {\"value\": " + o.scale + ", \"set\": \"scale\"}, \"parent\": {\"value\": " + o.parent + ", \"set\": \"parent\"}, \"world\": " + world + "}";
      // The kind's fields its transform gives: from its own rot or scale, else from its parent's.
      if (molten_game::mol_xform::moved(*placed))
        if (const auto* takes = molten_game::level_takes(kind))
          for (const molten_game::LevelTake& k : *takes) {
            if (k.what <= 1) continue;
            const bool turn = k.what <= 4 || k.what == 9;
            const mol::Json& own = turn ? rot : scale;
            std::string set = own.kind == mol::Json::Null ? "parent" : turn ? "rot" : "scale";
            if (own.kind == mol::Json::Arr && k.what != 9 && k.what != 10) set += "[" + std::to_string(turn ? k.what - 2 : k.what == 5 ? 0 : k.what - 6) + "]";
            o.columns.emplace_back(k.field, ", \"set\": " + mol::text_json(set));
          }
    }
    for (const auto& [name, value] : t.at("fields").fields) {
      std::string extra = ", \"set\": " + mol::text_json(fields_at + name);
      for (const auto& [p, v] : params) {
        if (p == name && v->kind == mol::Json::Obj && v->has("range")) extra += ", \"range\": " + level_json(v->at("range"));
      }
      o.columns.emplace_back(name, extra);
    }
    out[kind + "#" + key.text] = std::move(o);
  }
  return out;
}

// What the level set of this object, or nullptr: the shapes (kind "shape") are here too, by `shape#KEY`.
inline const LevelOrigin* level_origin(const std::string& id) {
  const auto& all = level_origins();
  auto it = all.find(id);
  return it == all.end() ? nullptr : &it->second;
}

}  // namespace mol_scene
)";

// The Scene's runtime, after the tables views.cpp writes: objects, finding one, and its id for a pick.
const char* const kSceneRuntime = R"(
namespace mol_scene {

inline int kind_of(const char* table) {
  for (int k = 0; k < kKindCount; k += 1) {
    if (std::strcmp(kKinds[k].table, table) == 0) return k;
  }
  return -1;
}

// Every row's columns as JSON, by table: molten_game::tables walks them as a snapshot does.
struct Grab {
  int want = -1;
  const char* only = nullptr;  // One column (a kind's key, to find a row by its id), or all of them.
  struct Table {
    int kind;
    size_t count;
    std::vector<std::pair<std::string, std::vector<std::string>>> columns;
  };
  std::vector<Table> tables;
  bool on = false;
  void table(const char* name, const char*, size_t count) {
    const int k = kind_of(name);
    on = k >= 0 && (want < 0 || want == k);
    if (on) tables.push_back({k, count, {}});
  }
  template <class C> void column(const char* name, const C& c) {
    if (!on) return;
    std::string shown = name;
    if (!shown.empty() && shown.back() == '_') shown.pop_back();
    if (only != nullptr && shown != only) return;
    std::vector<std::string> values;
    for (size_t r = 0; r < tables.back().count; r += 1) {
      std::string v;
      typename C::value_type x = c[r];
      mol::to_json(v, x);
      values.push_back(std::move(v));
    }
    tables.back().columns.emplace_back(shown, std::move(values));
  }
  const std::string* value(const Table& t, const char* column, size_t r) const {
    for (const auto& [name, values] : t.columns) {
      if (name == column && r < values.size()) return &values[r];
    }
    return nullptr;
  }
};

inline std::string bare(const std::string& v) { return v.size() >= 2 && v.front() == '"' ? v.substr(1, v.size() - 2) : v; }

inline std::string id_of(const Grab& g, const Grab::Table& t, size_t r) {
  const Kind& k = kKinds[t.kind];
  if (std::strcmp(k.what, "state") == 0) return k.table;
  const std::string* key = *k.key != 0 ? g.value(t, k.key, r) : nullptr;
  return key != nullptr ? std::string(k.table) + "#" + bare(*key) : std::string(k.table) + "@" + std::to_string(r);
}

inline std::string object_json(const Grab& g, const Grab::Table& t, size_t r) {
  const Kind& k = kKinds[t.kind];
  const std::string id = id_of(g, t, r);
  std::string name = id;
  if (const std::string* n = g.value(t, "name", r); n != nullptr && !n->empty() && n->front() == '"') name = bare(*n);
  std::string parent = "null";
  if (*k.parent != 0) {
    if (const std::string* p = g.value(t, k.parent, r); p != nullptr && *p != "null") parent = mol::text_json(std::string(k.parent_table) + "#" + bare(*p));
  }
  std::string pos, rot, scale;
  pose(t.kind, r, pos, rot, scale);
  const auto first = [&](std::initializer_list<const char*> names) {
    for (const char* n : names) {
      if (const std::string* v = g.value(t, n, r)) return *v;
    }
    return std::string();
  };
  if (pos.empty()) pos = first({"at", "pos", "position", "place"});
  if (pos.empty()) {
    const std::string *x = g.value(t, "x", r), *y = g.value(t, "y", r), *z = g.value(t, "z", r);
    if (x != nullptr && y != nullptr) pos = "[" + *x + "," + *y + "," + (z != nullptr ? *z : std::string("0")) + "]";
  }
  if (rot.empty()) rot = first({"turn", "rot", "rotation", "attitude", "angle"});
  if (scale.empty()) scale = first({"scale", "size"});
  std::string values;
  for (const auto& [column, all] : t.columns) {
    std::string origin = "\"runtime\"", detail;
    for (int c = k.first; c < k.first + k.count; c += 1) {
      if (column == kColumns[c].name) origin = std::string("\"") + kColumns[c].origin + "\"", detail = kColumns[c].detail;
    }
    values += std::string(values.empty() ? "" : ", ") + mol::text_json(column) + ": {\"value\": " + all[r] + ", \"origin\": " + origin + detail + "}";
  }
  return "{\"id\": " + mol::text_json(id) + ", \"name\": " + mol::text_json(name) + ", \"kind\": " + mol::text_json(k.table) + ", \"what\": \"" + k.what + "\", \"row\": " + std::to_string(r) +
         ", \"parent\": " + parent + ", \"pos\": " + (pos.empty() ? "null" : pos) + ", \"rot\": " + (rot.empty() ? "null" : rot) + ", \"scale\": " + (scale.empty() ? "null" : scale) + ", \"values\": {" + values + "}}";
}

inline Grab grab(int want = -1, const char* only = nullptr) {
  Grab g;
  g.want = want, g.only = only;
  if (molten_game::the_game != nullptr) molten_game::tables(molten_game::the_game->w, g);
  return g;
}

inline std::string part_id(const std::string& owner, const std::string& art, const mol::Part& part) {
  return owner + "/part/" + art + "/" + part.path;
}
inline std::string part_json(const std::string& owner, const ScenePart& part) {
  const mol::Part& p = part.part;
  std::string tags;
  for (const auto& tag : p.tags) tags += (tags.empty() ? "" : ", ") + mol::text_json(tag);
  return "{\"id\": " + mol::text_json(part_id(owner, part.art, p)) + ", \"name\": " + mol::text_json(p.path) +
         ", \"kind\": \"part\", \"what\": \"part\", \"parent\": " + mol::text_json(owner) +
         ", \"asset\": " + mol::text_json("part:" + part.recipe + "." + p.base) +
         ", \"recipe\": " + mol::text_json("recipe:" + part.recipe) + ", \"art\": " + mol::text_json(part.art) +
         ", \"path\": " + mol::text_json(p.path) + ", \"index\": " + std::to_string(p.index) +
         ", \"number\": " + std::to_string(p.number) + ", \"partParent\": " + std::to_string(p.parent) +
         ", \"partParentPath\": " + mol::text_json(p.parent_path) + ", \"tags\": [" + tags + "], \"destroyed\": null}";
}

}  // namespace mol_scene

// Every object, as the editor's Hierarchy lists them: kinds' rows and states, in table order.
extern "C" const char* keel_objects() {
  static std::string out;
  const mol_scene::Grab g = mol_scene::grab();
  std::string list;
  size_t n = 0;
  for (const auto& t : g.tables) {
    for (size_t r = 0; r < t.count; r += 1, n += 1) {
      list += std::string(list.empty() ? "" : ", ") + mol_scene::object_json(g, t, r);
      const std::string owner = mol_scene::id_of(g, t, r);
      for (const auto& p : mol_scene::parts(t.kind, r)) list += ", " + mol_scene::part_json(owner, p), n += 1;
    }
  }
#ifdef MOLTEN_SHAPE_KIND
  for (size_t r = 0; r < molten_world::level_shapes().size(); r += 1, n += 1) list += std::string(list.empty() ? "" : ", ") + mol_scene::shape_json(r);
#endif
#ifdef MOLTEN_GEN_KIND
  for (size_t r = 0; r < molten_world::level_gens().size(); r += 1, n += 1) list += std::string(list.empty() ? "" : ", ") + mol_scene::gen_json(r);
#endif
  out = "{\"tick\": " + std::to_string(molten_game::the_game != nullptr ? molten_game::the_game->w.tick : 0) + ", \"count\": " + std::to_string(n) + ", \"objects\": [" + list + "]}";
  return out.c_str();
}
namespace mol_scene {
// The kind and row with this id at this tick, and with `said` its JSON (or why there's none). An id starts with its kind's
// table (Ship#4, Shot@2, a state's own name, a part's OWNER/part/ART/PATH), so only that table is read out; without
// `said`, only its key column.
inline int find_object(const char* id, int* kind, long long* row, const char** said) {
  static std::string out;
  const std::string text = id;
  const int k = kind_of(text.substr(0, text.find_first_of("#@/")).c_str());
  const Grab g = grab(k >= 0 ? k : -1, said == nullptr && k >= 0 ? kKinds[k].key : nullptr);
  for (const auto& t : g.tables) {
    for (size_t r = 0; r < t.count; r += 1) {
      if (id_of(g, t, r) != id) continue;
      *kind = t.kind, *row = (long long)r;
      if (said != nullptr) out = object_json(g, t, r), *said = out.c_str();
      return 1;
    }
  }
  // A part's id is its owner's, then /part/ART/PATH: the same table.
  for (const auto& t : g.tables) {
    for (size_t r = 0; r < t.count; r += 1) {
      const std::string owner = id_of(g, t, r);
      for (const auto& p : parts(t.kind, r)) {
        if (part_id(owner, p.art, p.part) != id) continue;
        *kind = t.kind, *row = (long long)r;
        if (said != nullptr) out = part_json(owner, p), *said = out.c_str();
        return 1;
      }
    }
  }
#ifdef MOLTEN_SHAPE_KIND
  for (size_t r = 0; r < molten_world::level_shapes().size(); r += 1) {
    if (shape_id(r) != id) continue;
    *kind = MOLTEN_SHAPE_KIND, *row = (long long)r;
    if (said != nullptr) out = shape_json(r), *said = out.c_str();
    return 1;
  }
#endif
#ifdef MOLTEN_GEN_KIND
  for (size_t r = 0; r < molten_world::level_gens().size(); r += 1) {
    if (gen_id(r) != id) continue;
    *kind = MOLTEN_GEN_KIND, *row = (long long)r;
    if (said != nullptr) out = gen_json(r), *said = out.c_str();
    return 1;
  }
#endif
  if (said != nullptr) out = std::string("no object ") + id + " is in the game at this tick: `objects` lists them", *said = out.c_str();
  return 0;
}
}  // namespace mol_scene
extern "C" int keel_object_find(const char* id, int* kind, long long* row, const char** said) { return mol_scene::find_object(id, kind, row, said); }
// Only the kind and row, not the JSON: `sel` finds its object again each tick a game plays, for the ring.
extern "C" int keel_object_row(const char* id, int* kind, long long* row) { return mol_scene::find_object(id, kind, row, nullptr); }
// Draws leave out every line of this kind's row until it's called again with -1: the selection's outline is what changes.
extern "C" void keel_view_hide(int kind, long long row) { mol_view::hide_kind = kind, mol_view::hide_row = size_t(row < 0 ? 0 : row), mol_view::hide_others = false; }
// Draws leave out every line but this kind's row's draws until it's called again with -1: `cam frame` gathers its triangles
// so, and `sel` draws it alone. A kind below -1 leaves out every line: the scene with no object in it.
extern "C" void keel_view_only(int kind, long long row) { mol_view::hide_kind = kind, mol_view::hide_row = size_t(row < 0 ? 0 : row), mol_view::hide_others = kind != -1; }
)";

// World objects report the inputs the game actually received, after fallback/override resolution. Only world-input
// play builds carry this reader. Grab already serializes the real typed columns through the snapshot API.
const char* const kWorldObjectTransform = R"CPP(
inline mol::Json world_column(const Grab& g, const Grab::Table& t, size_t r, const char* field) {
  const std::string* value = g.value(t, field, r);
  if (value == nullptr) return {};
  mol::JsonReader reader(*value);
  return reader.value();
}

inline mol::Json world_number(double value) {
  mol::Json out;
  out.kind = mol::Json::Num;
  out.text = mol::real_text(value == 0 ? 0.0 : value);
  return out;
}

// YXZ extraction in the engine's +y-up, +z-front frame (lit/euler.cpp's YXZ matrix convention). The quaternion remains
// authoritative; normalize only this display calculation. atan2 with cos(pitch) also retains precision near the poles.
inline mol::Json world_degrees(const mol::Json& turn) {
  if (turn.kind != mol::Json::Obj) return {};
  for (const char* field : {"x", "y", "z", "w"})
    if (turn.at(field).kind != mol::Json::Num || !std::isfinite(turn.at(field).number())) return {};
  double x = turn.at("x").number(), y = turn.at("y").number(), z = turn.at("z").number(), w = turn.at("w").number();
  const double largest = std::max({std::abs(x), std::abs(y), std::abs(z), std::abs(w)});
  if (largest == 0) return {};  // A zero quaternion has no orientation.
  x /= largest, y /= largest, z /= largest, w /= largest;
  const double norm = std::sqrt((x*x + y*y) + (z*z + w*w));
  x /= norm, y /= norm, z /= norm, w /= norm;
  const double m11 = 1 - 2*(y*y + z*z), m13 = 2*(x*z + y*w);
  const double m21 = 2*(x*y + z*w), m22 = 1 - 2*(x*x + z*z);
  const double m23 = 2*(y*z - x*w), m31 = 2*(x*z - y*w), m33 = 1 - 2*(x*x + y*y);
  const double cp = mol::dhypot(m13, m33);
  const double pitch = mol::datan2(-m23, cp);
  const double yaw = cp > 1e-12 ? mol::datan2(m13, m33) : mol::datan2(-m31, m11);
  const double roll = cp > 1e-12 ? mol::datan2(m21, m22) : 0.0;
  constexpr double degrees = 180.0 / 3.14159265358979323846;
  mol::Json out;
  out.kind = mol::Json::Arr;
  out.items = {world_number(yaw*degrees), world_number(pitch*degrees), world_number(roll*degrees)};
  return out;
}

inline std::string world_transform(const Grab& g, const Grab::Table& t, size_t r, const LevelOrigin* level) {
  const auto* kind = molten_game::level_kind(kKinds[t.kind].table);
  if (kind == nullptr || kind->x == nullptr || kind->y != nullptr) return level != nullptr ? level->transform : std::string();
  mol::Json turn, scale;
  std::string shape = "unsupported";
  if (const auto* takes = molten_game::level_takes(kKinds[t.kind].table))
    for (const auto& take : *takes) {
      if (take.what == 11) turn = world_column(g, t, r, take.field);
      if (take.what == 5) {
        shape = "scalar";
        const mol::Json value = world_column(g, t, r, take.field);
        if (value.kind != mol::Json::Num && value.kind != mol::Json::Str) continue;
        const double scalar = std::ldexp(value.number(), take.kind > 0 ? -take.kind : 0);
        if (!std::isfinite(scalar)) continue;
        scale.kind = mol::Json::Arr;
        scale.items = {world_number(scalar), world_number(scalar), world_number(scalar)};
      }
      if (take.what == 10) {
        shape = "vector";
        scale = world_column(g, t, r, take.field);
      }
    }
  mol::Json world;
  world.kind = mol::Json::Obj;
  world.fields = {{"at", world_column(g, t, r, kind->x)}, {"turn", turn}, {"rot", world_degrees(turn)}, {"scale", scale}};
  mol::Json out;
  if (level != nullptr && !level->transform.empty()) {
    mol::JsonReader reader(level->transform);
    out = reader.value();
  } else {
    // Generated and runtime-spawned rows have no editable top-level transform until placed/Baked.
    out.kind = mol::Json::Obj;
    for (const char* field : {"rot", "scale", "parent"}) {
      mol::Json value;
      value.kind = mol::Json::Obj;
      value.fields = {{"value", mol::Json{}}, {"set", mol::Json{}}};
      out.fields.emplace_back(field, value);
    }
  }
  const auto put = [&](const std::string& name, const mol::Json& value) {
    for (auto& field : out.fields) if (field.first == name) { field.second = value; return; }
    out.fields.emplace_back(name, value);
  };
  mol::Json input;
  input.kind = mol::Json::Str, input.text = shape;
  put("world", world);
  put("scaleInput", input);
  return level_json(out);
}

)CPP";

// The Scene's runtime, and for a game with a level, what the level set of each row: every other build's is as it was.
// A level's shapes (`shapes`, which reads level_origin) go after the origins and before the runtime that lists them.
std::string scene_runtime(const Project& project, const std::string& shapes) {
  if (project.level_decl == nullptr || project.level_text.empty()) return shapes + kSceneRuntime;
  const bool scene = scene_level(project.level_text);
  std::string origins = kLevelOrigins, runtime = kSceneRuntime;
  const auto swap = [](std::string& in, const std::string& from, const std::string& to) {
    const size_t at = in.find(from);
    if (at != std::string::npos) in.replace(at, from.size(), to);
  };
  // Each placed thing says its transform (EU1).
  swap(runtime, "\", \\\"values\\\": {\" + values + \"}}\";\n", "\", \\\"values\\\": {\" + values + \"}\" + (level != nullptr && !level->transform.empty() ? \", \\\"transform\\\": \" + level->transform : std::string()) + \"}\";\n");
  swap(origins, "@SEED@", scene ? "molten_game::level_seed_given()" : "-1");
  swap(origins, "@THINGS@\n", scene ? "  std::vector<std::string> notes;\n  const std::vector<mol::Json> things = molten_game::mol_scene::scene_things(level, seed, molten_game::level_walk(), notes);\n"
                                     : "  const std::vector<mol::Json>& things = level.at(\"things\").items;\n");
  swap(runtime, "  std::string values;\n", "  const LevelOrigin* level = level_origin(id);\n  std::string values;\n");
  swap(runtime, "      if (column == kColumns[c].name) origin = std::string(\"\\\"\") + kColumns[c].origin + \"\\\"\", detail = kColumns[c].detail;\n    }\n",
       "      if (column == kColumns[c].name) origin = std::string(\"\\\"\") + kColumns[c].origin + \"\\\"\", detail = kColumns[c].detail;\n    }\n"
       "    for (const auto& [name, set] : level != nullptr ? level->columns : std::vector<std::pair<std::string, std::string>>{}) {\n"
       "      if (column == name) origin = \"\\\"\" + level->origin + \"\\\"\", detail = level->detail + set;\n    }\n");
  if (world_level(project)) {
    swap(runtime, "inline std::string object_json(", std::string(kWorldObjectTransform) + "inline std::string object_json(");
    swap(runtime, "  const LevelOrigin* level = level_origin(id);\n", "  const LevelOrigin* level = level_origin(id);\n  const std::string transform = world_transform(g, t, r, level);\n");
    swap(runtime, R"CPP(level != nullptr && !level->transform.empty() ? ", \"transform\": " + level->transform : std::string())CPP",
                  R"CPP(!transform.empty() ? ", \"transform\": " + transform : std::string())CPP");
    swap(origins, R"CPP(      if (t.at("at").items.size() == 2 && lk->x != nullptr))CPP",
         R"CPP(      if (t.at("at").items.size() == 3 && lk->x != nullptr && lk->y == nullptr) o.columns.emplace_back(lk->x, ", \"set\": \"at\"");
      else if (t.at("at").items.size() == 2 && lk->x != nullptr))CPP");
    swap(origins, R"CPP(world = "{\"at\": [" + spot(x.x) + ", " + spot(x.y) + "], \"rot\": [")CPP",
         R"CPP(world = "{\"at\": " + (t.at("at").items.size() == 3 ? level_json(t.at("at")) : "[" + spot(x.x) + ", " + spot(x.y) + "]") + ", \"rot\": [")CPP");
    swap(origins, "            if (k.what <= 1) continue;", R"CPP(            if (k.what <= 1) continue;
            if (t.at("at").items.size() == 3 && !(k.what == 11 ? rot.kind != mol::Json::Null : k.what >= 5 && k.what <= 10 ? scale.kind != mol::Json::Null : false)) continue;)CPP");
    swap(origins, "const bool turn = k.what <= 4 || k.what == 9;", "const bool turn = k.what <= 4 || k.what == 9 || k.what == 11;");
    swap(origins, "if (own.kind == mol::Json::Arr && k.what != 9 && k.what != 10)", "if (own.kind == mol::Json::Arr && k.what != 9 && k.what != 10 && k.what != 11)");
  }
  return origins + shapes + runtime;
}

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
             ", \"dropped\": [" + dropped + "], \"shared\": [" + shared + "], \"differs\": [" + differs + "]" +
             // M16: what it draws of each camera, for a game with any: its scroll or its view, the kind or the nearest.
             (p < grid.pipelines.size() && !grid.pipelines[p].cameras.empty() ? ", \"cameras\": " + grid.pipelines[p].cameras : std::string()) + "}";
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

  // The Scene's kinds and states, with what each column starts from, and which kind each line draws.
  std::map<std::string, const ViewKind*> key_types;  // A kind's key type, for the kind an owner or parent field names.
  for (const ViewKind& k : views.kinds) {
    for (const DeclP& m : k.decl->members) {
      if (m->kind == DK::Key && m->vtype != nullptr) key_types.emplace(m->vtype->name, &k);
    }
  }
  std::string kinds_table, columns_table, poses, part_cases, line_kinds, line_draws;
  int columns = 0;
  for (size_t i = 0; i < views.kinds.size(); i += 1) {
    const ViewKind& k = views.kinds[i];
    std::string key, parent, parent_table;
    const int first = columns;
    for (const DeclP& m : k.decl->members) {
      if (m->kind != DK::Key && m->kind != DK::In && m->kind != DK::Var) continue;
      if (m->kind == DK::Key && key.empty()) key = m->name;
      if ((m->name == "parent" || m->name == "owner") && parent.empty() && m->vtype != nullptr) {
        const Type* t = m->vtype->kind == TK::Optional && m->vtype->elem != nullptr ? m->vtype->elem : m->vtype;
        if (auto it = key_types.find(t->name); it != key_types.end()) parent = m->name, parent_table = it->second->name;
      }
      const Origin o = origin_of(*m, views, project, entry);
      columns_table += "    {" + cpp_string(m->name) + ", " + cpp_string(o.origin) + ", " + cpp_string(o.detail) + "},\n";
      columns += 1;
    }
    kinds_table += "    {" + cpp_string(k.name) + ", " + cpp_string(k.what) + ", " + cpp_string(key) + ", " + cpp_string(parent) + ", " + cpp_string(parent_table) + ", " + std::to_string(first) + ", " +
                   std::to_string(columns - first) + "},\n";
    if (!k.pose.empty()) poses += "    case " + std::to_string(i) + ": " + k.pose + ";\n      return true;\n";
    if (k.what == "kind") {
      std::string body;
      for (const DeclP& art : k.decl->members) {
        if (art->kind != DK::Art || !art->value || !art->value->type || art->value->type->kind != TK::Recipe || !art->value->type->decl) continue;
        const Decl* recipe = art->value->type->decl;
        bool has_parts = false;
        for (const DeclP& p : recipe->members) has_parts = has_parts || p->kind == DK::Part;
        if (!has_parts) continue;
        const Module* home = nullptr;
        for (const auto& module : project.modules) for (const auto& d : module->decls) if (d.get() == recipe) home = module.get();
        if (!home) continue;
        std::string ns = home->name, table = k.module->name;
        for (size_t at = 0; (at = ns.find('.', at)) != std::string::npos; at += 2) ns.replace(at, 1, "::");
        std::replace(table.begin(), table.end(), '.', '_');
        body += "      for (auto& p : " + ns + "::" + recipe->name + "_recipe::rows(w." + table + "_" + k.name + "s." + view_cpp_member(art->name) + "[r])) out.push_back({" + cpp_string(art->name) + ", " + cpp_string(recipe->name) + ", std::move(p)});\n";
      }
      if (!body.empty()) part_cases += "    case " + std::to_string(i) + ": {\n" + body + "      break;\n    }\n";
    }
  }
  // The editor's shapes (a level's things of the built-in kind "shape"): a row each, in the level's order, by key.
  int shape_kind = -1;
  for (size_t k = 0; k < views.kinds.size(); k += 1) {
    if (views.kinds[k].name == "shape" && views.kinds[k].decl == project.level_decl) shape_kind = int(k);
  }
  std::string shapes;
  if (shape_kind >= 0) {
    std::error_code ec;
    fs::path rel = fs::absolute(project.level_path, ec).lexically_relative(fs::absolute(fs::path(entry), ec).parent_path());
    const std::string file = json_string(rel.empty() ? project.level_path : rel.generic_string());
    // Each value's origin is level_origin's for `shape#KEY` (level, locked or baked, with the level file and where it's
    // set); a shape the started level doesn't hold yet (a `level FILE` waiting for the next start) says level and the file.
    shapes = "\n// The level's shapes, as the Scene lists them: `shape#KEY`, at the level's spot, every value from the level.\n"
             "#define MOLTEN_SHAPE_KIND " + std::to_string(shape_kind) + "\n"
             "namespace mol_scene {\n"
             "inline std::string shape_id(size_t r) { return \"shape#\" + molten_world::level_shapes()[r].key; }\n"
             "inline std::string shape_value(const std::string& id, const std::string& value, const char* set) {\n"
             "#ifdef MOLTEN_LEVEL_ORIGINS\n"
             "  if (const LevelOrigin* o = level_origin(id)) return \"{\\\"value\\\": \" + value + \", \\\"origin\\\": \" + mol::text_json(o->origin) + o->detail + \", \\\"set\\\": \\\"\" + set + \"\\\"}\";\n"
             "#endif\n"
             "  return \"{\\\"value\\\": \" + value + \", \\\"origin\\\": \\\"level\\\", \\\"level\\\": \" + std::string(" + cpp_string(file) + ") + \", \\\"set\\\": \\\"\" + set + \"\\\"}\";\n"
             "}\n"
             "// Where the app puts a spot on the level: App::level_to_world, which the host hands over with keel_level_to_world.\n"
             "// Until it does, (x, 0, y), where the level's things stand when nothing moves them.\n"
             "inline void (*level_to_world)(void* app, double x, double y, double out[3]) = nullptr;\n"
             "inline void* level_world_app = nullptr;\n"
             "inline mol::Vec3 level_world(double x, double y) {\n"
             "  double out[3] = {x, 0.0, y};\n"
             "  if (level_to_world != nullptr) level_to_world(level_world_app, x, y, out);\n"
             "  return mol::Vec3{out[0], out[1], out[2]};\n"
             "}\n"
             "inline std::string shape_json(size_t r) {\n"
             "  const molten_world::LevelShape& s = molten_world::level_shapes()[r];\n"
             "  const bool number = !s.key.empty() && s.key.find_first_not_of(\"-0123456789.\") == std::string::npos;\n"
             "  const std::string id = shape_id(r), key = number ? s.key : mol::text_json(s.key);\n"
             "  std::string pos, at = \"[\" + mol::real_text(s.at.x) + \",\" + mol::real_text(s.at.z) + \"]\";\n"
             "  mol::to_json(pos, level_world(s.at.x, s.at.z));\n"
             "  // Its transform (EU1): the level's rot, scale and parent, its at as the level gives it (a parented shape's is from its\n"
             "  // parent; it stands at its world spot), and the world turn and scale it's drawn with.\n"
             "  std::string parent = \"null\", rot = \"null\", scale = \"null\", more, transform;\n"
             "#ifdef MOLTEN_SHAPE_TURNS\n"
             "  if (r < molten_world::level_shape_turns().size()) {\n"
             "    const molten_world::LevelTurn& t = molten_world::level_shape_turns()[r];\n"
             "    rot = \"[\" + mol::real_text(t.yaw) + \",\" + mol::real_text(t.pitch) + \",\" + mol::real_text(t.roll) + \"]\";\n"
             "    scale = \"[\" + mol::real_text(t.sx) + \",\" + mol::real_text(t.sy) + \",\" + mol::real_text(t.sz) + \"]\";\n"
             "  }\n"
             "#endif\n"
             "#ifdef MOLTEN_LEVEL_ORIGINS\n"
             "  if (const LevelOrigin* o = level_origin(id)) {\n"
             "    parent = o->parent, transform = \", \\\"transform\\\": \" + o->transform;\n"
             "    if (o->at != \"null\") at = o->at;\n"
             "    if (o->rot != \"null\") more += \", \\\"rot\\\": \" + shape_value(id, o->rot, \"rot\");\n"
             "    if (o->scale != \"null\") more += \", \\\"scale\\\": \" + shape_value(id, o->scale, \"scale\");\n"
             "    if (o->parent != \"null\") more += \", \\\"parent\\\": \" + shape_value(id, o->parent, \"parent\");\n"
             "  }\n"
             "#endif\n"
             "  return \"{\\\"id\\\": \" + mol::text_json(id) + \", \\\"name\\\": \" + mol::text_json(s.key) + \", \\\"kind\\\": \\\"shape\\\", \\\"what\\\": \\\"kind\\\", \\\"row\\\": \" + std::to_string(r) +\n"
             "         \", \\\"parent\\\": \" + parent + \", \\\"pos\\\": \" + pos + \", \\\"rot\\\": \" + rot + \", \\\"scale\\\": \" + scale + \", \\\"values\\\": {\\\"key\\\": \" + shape_value(id, key, \"key\") +\n"
             "         \", \\\"at\\\": \" + shape_value(id, at, \"at\") + \", \\\"node\\\": \" + shape_value(id, s.node, \"fields.node\") + more + \"}\" + transform + \"}\";\n"
             "}\n"
             "}  // namespace mol_scene\n"
             "extern \"C\" void keel_level_to_world(void (*to)(void* app, double x, double y, double out[3]), void* app) {\n"
             "  mol_scene::level_to_world = to;\n"
             "  mol_scene::level_world_app = app;\n"
             "}\n";
  }
  // The catalog's generators a level places (keel/biome:relief, keel/flora:scatter, ...): a row each, terrain's first, by id.
  int gen_kind = -1, gen_line = -1;
  for (size_t k = 0; k < views.kinds.size(); k += 1) {
    if (views.kinds[k].name == "gen" && views.kinds[k].decl == project.level_decl) gen_kind = int(k);
  }
  for (size_t i = 0; i < n; i += 1) {
    if (views.lines[i].table == "gen" && views.lines[i].decl == project.level_decl) gen_line = int(i);
  }
  std::string gens;
  if (gen_kind >= 0) {
    // Each value says origin generator (or locked, or baked): the level file, where in it (`in`), the catalog generator and
    // its version, the scene seed it draws from now (`seed N`'s, the level's, or a lock's), its own seed, the seed it draws,
    // and where the level sets the value. The level is the one the world started from, as level_origins reads it. Terrain
    // isn't one of the level's "gens": a level holds it as its own top-level "terrain" object (one a level, with no id of its
    // own, and its "layers" beside it), so its origin is `terrain` and `in` says "terrain"; `id` stays "terrain", the id
    // `molten level edit` and its ops take for it. A pick of a generator's piece says the same origin, file and `in`.
    gens = "\n// The level's catalog generators, as the Scene lists them: `gen:ID`, at the middle of where it goes.\n"
           "#define MOLTEN_GEN_KIND " + std::to_string(gen_kind) + "\n"
           R"(namespace mol_scene {
inline std::string gen_id(size_t r) { return "gen:" + molten_world::level_gens()[r].id; }
// Terrain's origin is its own: the level's "terrain" object, not an entry of "gens". A lock or a bake still says so first.
inline std::string gen_origin(const molten_world::LevelGen& g) { return g.id == "terrain" && g.origin == "generator" ? std::string("terrain") : g.origin; }
// What a pick of a generator's piece adds: its origin, the level file, and where in it.
inline std::string gen_where(size_t r) {
  if (r >= molten_world::level_gens().size()) return "";
  const molten_world::LevelGen& g = molten_world::level_gens()[r];
  const std::string& text = molten_game::level_started().empty() ? molten_game::level_text() : molten_game::level_started();
  return ", \"origin\": " + mol::text_json(gen_origin(g)) + ", \"level\": " + mol::text_json(keel_level_file_of(text)) + ", \"in\": " + mol::text_json(g.id == "terrain" ? "terrain" : "gens");
}
inline std::string gen_json(size_t r) {
  const molten_world::LevelGen& g = molten_world::level_gens()[r];
  const std::string& text = molten_game::level_started().empty() ? molten_game::level_text() : molten_game::level_started();
  mol::JsonReader reader(text);
  const mol::Json level = reader.value();
  const mol::Json* placed = &level.at("terrain");
  for (const mol::Json& p : level.at("gens").items) {
    if (g.id != "terrain" && p.at("id").text == g.id) placed = &p;
  }
  const mol::Json& own = level.at("seed");
  const long long given = molten_game::level_seed_given();
  std::string scene = given >= 0 ? std::to_string(given) : own.kind == mol::Json::Num ? own.text : std::string("null");
  if (placed->at("locked").kind == mol::Json::Obj) scene = level_json(placed->at("locked").at("seed"));
  if (placed->at("from").kind == mol::Json::Obj) scene = level_json(placed->at("from").at("seed"));
  std::string detail = ", \"level\": " + mol::text_json(keel_level_file_of(text)) + ", \"in\": " + mol::text_json(g.id == "terrain" ? "terrain" : "gens") + ", \"gen\": " + mol::text_json(g.gen) + ", \"id\": " + mol::text_json(g.id) + ", \"version\": " + mol::text_json(g.version) +
                       ", \"seed\": " + scene + ", \"genSeed\": " + (placed->at("from").kind == mol::Json::Obj ? level_json(placed->at("from").at("genSeed")) : level_json(placed->at("seed"))) +
                       ", \"drawn\": " + std::to_string(g.seed);
  if (placed->at("from").kind == mol::Json::Obj) detail += ", \"from\": " + level_json(placed->at("from"));
  const auto value = [&](const std::string& v, const std::string& set) { return "{\"value\": " + v + ", \"origin\": " + mol::text_json(gen_origin(g)) + detail + ", \"set\": " + mol::text_json(set) + "}"; };
  std::string values = "\"gen\": " + value(mol::text_json(g.gen), "gen") + ", \"version\": " + value(mol::text_json(g.version), "version") + ", \"seed\": " + value(level_json(placed->at("seed")), "seed");
  if (g.place == "region") values += ", \"region\": " + value(level_json(placed->at("region")), "region");
  if (g.place == "at") values += ", \"at\": " + value(level_json(placed->at("at")), "at");
  if (g.density >= 0) values += ", \"density\": " + value(level_json(placed->at("density")), "density");
  for (const auto& [name, v] : placed->at("params").fields) values += ", " + mol::text_json("params." + name) + ": " + value(level_json(v), "params." + name);
  double lo[2] = {0, 0}, hi[2] = {0, 0};
  for (size_t i = 0; i + 1 < g.area.size(); i += 2) {
    for (int k = 0; k < 2; k += 1) lo[k] = i == 0 ? g.area[i + k] : std::min(lo[k], g.area[i + k]), hi[k] = i == 0 ? g.area[i + k] : std::max(hi[k], g.area[i + k]);
  }
  const std::string pos = "[" + mol::real_text((lo[0] + hi[0]) / 2) + ",0," + mol::real_text((lo[1] + hi[1]) / 2) + "]";
  return "{\"id\": " + mol::text_json(gen_id(r)) + ", \"name\": " + mol::text_json(g.id) + ", \"kind\": \"gen\", \"what\": \"generator\", \"row\": " + std::to_string(r) +
         ", \"parent\": null, \"pos\": " + pos + ", \"rot\": null, \"scale\": null, \"values\": {" + values + "}}";
}
}  // namespace mol_scene
)";
  }
  for (size_t i = 0; i < n; i += 1) {
    int at = -1;
    for (size_t k = 0; k < views.kinds.size(); k += 1) {
      if (views.kinds[k].name == views.lines[i].table) at = int(k);
    }
    line_kinds += std::to_string(at) + ", ";
    line_draws += views.lines[i].what == "draw" ? "1, " : "0, ";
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
           "// The kind each line draws (an index of the Scene's kinds), and the one row `sel` leaves out to find its outline.\n"
           "inline const int line_kind[kLines > 0 ? kLines : 1] = {" + line_kinds + "};\n"
           "inline int hide_kind = -1;\n"
           "inline size_t hide_row = 0;\n"
           "// Or only that row's draw lines (no show or screen: what they put up isn't in the world), for `cam frame` to gather\n"
           "// one object's triangles and `sel` to draw it alone; a hide_kind below -1 leaves out every line.\n"
           "inline bool hide_others = false;\n"
           "inline const uint8_t line_draws[kLines > 0 ? kLines : 1] = {" + line_draws + "};\n"
           "struct Call {\n  int line;\n  size_t row;\n};\n"
           "inline std::vector<Call> called;\n\n"
           "inline bool on(int line, size_t row) {\n"
           "  const bool one = line_kind[line] == hide_kind && row == hide_row;\n"
           "  if (dropped[line] != 0 || (hide_others ? !(one && line_draws[line] != 0) : hide_kind >= 0 && one)) return false;\n"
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
         "#pragma once\n#include <cstring>\n#include <initializer_list>\n#include <string>\n#include <utility>\n#include <vector>\n\n#include \"molten_view.hpp\"\n\n"
         "// A pick's object id (the Scene's, as `objects` and `sel` name it), after the Scene's tables below.\n"
         "inline std::string keel_view_object(int line, size_t row);\n\nnamespace mol_view {\n\n"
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
         "  out = std::string(mol_view::kThings[c.line]) + \", \\\"row\\\": \" + std::to_string(c.row) + keel_view_object(c.line, c.row);\n"
         + (gen_line >= 0 ? "  // A generator's piece: its instance, the how-manyth of that generator's pieces this draw made (a plant, a span).\n"
                            "  if (c.line == " + std::to_string(gen_line) + ") {\n    long long nth = 0;\n    for (long long i = 0; i < call; i += 1) nth += mol_view::called[size_t(i)].line == c.line && mol_view::called[size_t(i)].row == c.row;\n"
                            "    out += \", \\\"instance\\\": \" + std::to_string(nth);\n  }\n" : std::string()) +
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

  link += "\n// The editor's Scene: each kind and state the Hierarchy lists, what each column starts from, and where a row is drawn.\n"
          "namespace mol_scene {\nstruct Column {\n  const char* name;\n  const char* origin;\n  const char* detail;\n};\n"
          "struct Kind {\n  const char* table;\n  const char* what;\n  const char* key;\n  const char* parent;\n  const char* parent_table;\n  int first, count;\n};\n"
          "inline const Column kColumns[] = {\n" + columns_table + "    {\"\", \"\", \"\"}};\n"
          "inline const Kind kKinds[] = {\n" + kinds_table + "    {\"\", \"\", \"\", \"\", \"\", 0, 0}};\n"
          "inline constexpr int kKindCount = " + std::to_string(views.kinds.size()) + ";\n"
          "struct Sink {\n  std::string &at, &turn, &size;\n"
          "  template <class T> void pos(const T& v) { mol::to_json(at, v); }\n"
          "  template <class T> void rot(const T& v) { mol::to_json(turn, v); }\n"
          "  template <class T> void scale(const T& v) { mol::to_json(size, v); }\n};\n"
          "inline bool pose(int kind, size_t r, std::string& pos, std::string& rot, std::string& scale) {\n"
          "  if (molten_game::the_game == nullptr) return false;\n"
          "  molten_world::World& w = molten_game::the_game->w;\n  Sink sink{pos, rot, scale};\n  (void)w, (void)r, (void)sink;\n"
          "  switch (kind) {\n" + poses + "    default:\n      return false;\n  }\n}\n"
          "struct ScenePart { std::string art, recipe; mol::Part part; };\n"
          "inline std::vector<ScenePart> parts(int kind, size_t r) {\n"
          "  std::vector<ScenePart> out;\n  if (!molten_game::the_game) return out;\n"
          "  const auto& w = molten_game::the_game->w;\n  (void)w; (void)r;\n"
          "  switch (kind) {\n" + part_cases + "    default: break;\n  }\n  return out;\n}\n}  // namespace mol_scene\n" + scene_runtime(project, shapes + gens) +
          "inline std::string keel_view_object(int line, size_t row) {\n"
          "  const int k = mol_view::line_kind[line];\n"
          "  if (k < 0) return \"\";\n" +
          std::string(shape_kind >= 0 ? "  if (k == MOLTEN_SHAPE_KIND) return row < molten_world::level_shapes().size() ? \", \\\"object\\\": \" + mol::text_json(mol_scene::shape_id(row)) : std::string();\n" : "") +
          std::string(gen_kind >= 0 ? "  if (k == MOLTEN_GEN_KIND) return row < molten_world::level_gens().size() ? \", \\\"object\\\": \" + mol::text_json(mol_scene::gen_id(row)) + mol_scene::gen_where(row) : std::string();\n" : "") +
          "  const mol_scene::Grab g = mol_scene::grab(k);\n"
          "  if (g.tables.empty() || row >= g.tables[0].count) return \"\";\n"
          "  return \", \\\"object\\\": \" + mol::text_json(mol_scene::id_of(g, g.tables[0], row));\n"
          "}\n";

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
  // Levels: each molten-level@1 file beside the entry. In a play build of a game with a `level` line, `P NAME` takes it as
  // `level /abs/NAME.level.json` does and goes to its tick 0 (keel_level_place). The one the line names is the game's own.
  // A name another place has is reached by its `level` line instead; a game with no `level` line takes no level.
  std::set<std::string> taken = {"start"};
  for (const std::string& p : places) {
    JsonValue v;
    if (parse_json(p, v)) taken.insert(v.str("name"));
  }
  const bool takes = files.count("molten_level_link.hpp") != 0;
  std::string own;
  if (takes) {
    // The build's own level, as molten_level_link.hpp names it (level_link_places_cpp).
    const std::string& text = files["molten_level_link.hpp"];
    const std::string mark = "inline const char* const kLevelBuiltFile = \"";
    const size_t at = text.find(mark);
    if (at != std::string::npos) own = text.substr(at + mark.size(), text.find("\";\n", at + mark.size()) - at - mark.size());
  }
  for (const fs::path& f : files_in(here, ".level.json")) {
    JsonValue lv;
    if (!parse_json(read_file(f.string()), lv) || lv.str("schema") != "molten-level@1") continue;
    const std::string file = f.filename().string(), name = file.substr(0, file.size() - 11), line = "level " + fs::absolute(f).string();
    std::string link = takes && taken.count(name) == 0 ? json_string("P " + name) : takes ? json_string(line) : std::string("null");
    std::string why = !takes ? ",\"why\":\"this game has no `level` line, so its play build takes no level: add `level \\\"" + file + "\\\"` to the entry\"" : "";
    if (takes && taken.count(name) != 0) why = ",\"why\":\"another place is called " + name + ", so `P` goes there: this line loads the level\"";
    places.push_back("{\"name\":" + json_string(name) + ",\"kind\":\"level\",\"file\":" + json_string(rel_to(f, here)) + ",\"own\":" + (rel_to(f, here) == own ? "true" : "false") +
                     ",\"link\":" + link + ",\"level\":" + json_string(line) + why + "}");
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
