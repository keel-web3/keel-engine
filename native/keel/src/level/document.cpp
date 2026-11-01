// packages/level/src/document.ts and schema.ts.
#include <algorithm>
#include <numbers>
#include <stdexcept>

#include "keel/codec.hpp"
#include "keel/dmath.hpp"
#include "keel/level.hpp"
#include "keel/world.hpp"
#include "level_private.hpp"

namespace keel::level {

using namespace terrain;

namespace {
Value strings_json(const std::vector<std::string>& v) {
  json::Array out;
  for (const std::string& s : v) out.emplace_back(s);
  return Value(std::move(out));
}
std::vector<std::string> strings_of(const Value& v) {
  std::vector<std::string> out;
  for (const Value& s : v.as_array()) out.push_back(s.as_string());
  return out;
}
Value v3_json(const V3& v) { return Value(json::Array{v[0], v[1], v[2]}); }
V3 v3_of(const Value& v) { return {v[std::size_t{0}].as_number(), v[1].as_number(), v[2].as_number()}; }
Value tile_json(const Tile& t) { return Value(json::Array{t[0], t[1]}); }
}  // namespace
Tile tile_value(const Value& v) { return {static_cast<int>(v[std::size_t{0}].as_number()), static_cast<int>(v[1].as_number())}; }
namespace {
Tile tile_of(const Value& v) { return tile_value(v); }
Value rect_json(const Rect& r) { return Value(json::Array{r[0], r[1], r[2], r[3]}); }
Rect rect_of(const Value& v) { return {static_cast<int>(v[std::size_t{0}].as_number()), static_cast<int>(v[1].as_number()), static_cast<int>(v[2].as_number()), static_cast<int>(v[3].as_number())}; }
Value tiles_json(const std::vector<Tile>& p) {
  json::Array out;
  for (const Tile& t : p) out.push_back(tile_json(t));
  return Value(std::move(out));
}
std::vector<Tile> tiles_of(const Value& v) {
  std::vector<Tile> out;
  for (const Value& t : v.as_array()) out.push_back(tile_of(t));
  return out;
}
template <class T>
Value numbers(const std::vector<T>& v) {
  json::Array out;
  out.reserve(v.size());
  for (const T x : v) out.emplace_back(static_cast<double>(x));
  return Value(std::move(out));
}
template <class T>
Value list_json(const std::vector<T>& v) {
  json::Array out;
  for (const T& x : v) out.push_back(to_json(x));
  return Value(std::move(out));
}
template <class T>
std::vector<T> list_of(const Value& v, T (*read)(const Value&)) {
  std::vector<T> out;
  for (const Value& x : v.as_array()) out.push_back(read(x));
  return out;
}
TerrainSpec terrain_spec(const std::string& id, int width, int depth, double tile_size, double step_height, int chunk) {
  TerrainSpec s;
  s.width = width;
  s.depth = depth;
  s.tile_size = tile_size;
  s.step_height = step_height;
  s.chunk = chunk;
  s.id = id;
  return s;
}
bool is_style(const world::MaybeValue& v) {
  return v && v->is_string() && std::find(STYLES.begin(), STYLES.end(), v->as_string()) != STYLES.end();
}
std::string style_or_pixel(const world::MaybeValue& v) { return is_style(v) ? v->as_string() : "pixel"; }
}  // namespace

ScatterRule scatter_rule(const Value& j) {
  ScatterRule r;
  r.json = j;
  r.pack = j["pack"].as_string();
  r.object = j["object"].as_string();
  r.on = strings_of(j["on"]);
  r.weight = j["weight"].as_number();
  r.spacing = j["spacing"].as_number();
  r.scale = {j["scale"][std::size_t{0}].as_number(), j["scale"][1].as_number()};
  if (const Value* x = j.find("clump"); x && !x->is_null()) r.clump = x->as_number();
  if (const Value* x = j.find("water"); x && !x->is_null()) r.water = x->as_number();
  return r;
}

Value to_json(const Thing& t) {
  return Value(json::Object{{"id", t.id}, {"layer", t.layer}, {"pack", t.pack}, {"object", t.object}, {"pins", t.pins}, {"look", t.look}, {"tier", t.tier}, {"pos", v3_json(t.pos)}, {"yaw", t.yaw}, {"scale", t.scale},
                            {"tags", strings_json(t.tags)}, {"footprint", t.footprint ? rect_json(*t.footprint) : Value(nullptr)}});
}
Thing thing_of(const Value& v) {
  Thing t;
  t.id = v["id"].as_string();
  t.layer = v["layer"].as_string();
  t.pack = v["pack"].as_string();
  t.object = v["object"].as_string();
  t.pins = v["pins"];
  t.look = v["look"];
  t.tier = v["tier"].as_string();
  t.pos = v3_of(v["pos"]);
  t.yaw = v["yaw"].as_number();
  t.scale = v["scale"].as_number();
  t.tags = strings_of(v["tags"]);
  if (!v["footprint"].is_null()) t.footprint = rect_of(v["footprint"]);
  return t;
}
Value to_json(const ScatterRegion& r) {
  json::Array rules;
  for (const ScatterRule& x : r.rules) rules.push_back(x.json);
  return Value(json::Object{{"id", r.id}, {"rect", rect_json(r.rect)}, {"rules", Value(std::move(rules))}, {"density", r.density}, {"clear", r.clear}});
}
ScatterRegion scatter_of(const Value& v) {
  ScatterRegion r;
  r.id = v["id"].as_string();
  r.rect = rect_of(v["rect"]);
  for (const Value& x : v["rules"].as_array()) r.rules.push_back(scatter_rule(x));
  r.density = v["density"].as_number();
  r.clear = v["clear"].as_number();
  return r;
}
Value to_json(const Road& r) { return Value(json::Object{{"id", r.id}, {"kind", r.kind}, {"path", tiles_json(r.path)}}); }
Road road_of(const Value& v) { return {v["id"].as_string(), v["kind"].as_string(), tiles_of(v["path"])}; }
Value to_json(const WaterFeature& w) {
  return Value(json::Object{{"id", w.id}, {"kind", w.kind}, {"level", w.level}, {"at", w.at ? tile_json(*w.at) : Value(nullptr)}, {"path", w.path ? tiles_json(*w.path) : Value(nullptr)}});
}
WaterFeature water_of(const Value& v) {
  WaterFeature w{v["id"].as_string(), v["kind"].as_string(), v["level"].as_number(), std::nullopt, std::nullopt};
  if (!v["at"].is_null()) w.at = tile_of(v["at"]);
  if (!v["path"].is_null()) w.path = tiles_of(v["path"]);
  return w;
}
Value to_json(const Spawn& s) { return Value(json::Object{{"id", s.id}, {"player", s.player}, {"team", s.team}, {"at", tile_json(s.at)}, {"natural", s.natural ? tile_json(*s.natural) : Value(nullptr)}}); }
Spawn spawn_of(const Value& v) {
  Spawn s{v["id"].as_string(), v["player"].as_number(), v["team"].as_number(), tile_of(v["at"]), std::nullopt};
  if (!v["natural"].is_null()) s.natural = tile_of(v["natural"]);
  return s;
}
Value to_json(const Marker& m) { return Value(json::Object{{"id", m.id}, {"kind", m.kind}, {"pos", v3_json(m.pos)}, {"tags", strings_json(m.tags)}, {"data", m.data}}); }
Marker marker_of(const Value& v) { return {v["id"].as_string(), v["kind"].as_string(), v3_of(v["pos"]), strings_of(v["tags"]), v["data"]}; }
Value to_json(const Region& r) { return Value(json::Object{{"id", r.id}, {"kind", r.kind}, {"rect", rect_json(r.rect)}, {"tags", strings_json(r.tags)}, {"script", r.script ? Value(*r.script) : Value(nullptr)}}); }
Region region_of(const Value& v) {
  Region r{v["id"].as_string(), v["kind"].as_string(), rect_of(v["rect"]), strings_of(v["tags"]), std::nullopt};
  if (!v["script"].is_null()) r.script = v["script"].as_string();
  return r;
}
Value to_json(const Resource& r) { return Value(json::Object{{"id", r.id}, {"kind", r.kind}, {"at", tile_json(r.at)}, {"amount", r.amount}, {"owner", r.owner ? Value(*r.owner) : Value(nullptr)}}); }
Resource resource_of(const Value& v) {
  Resource r{v["id"].as_string(), v["kind"].as_string(), tile_of(v["at"]), v["amount"].as_number(), std::nullopt};
  if (!v["owner"].is_null()) r.owner = v["owner"].as_number();
  return r;
}

Value change_json(const LevelChange& c) {
  json::Array chunks;
  for (const int n : c.chunks) chunks.emplace_back(n);
  return Value(json::Object{{"kind", c.kind}, {"chunks", Value(std::move(chunks))}, {"ids", strings_json(c.ids)}, {"op", c.op}, {"index", c.index}});
}

Level::Level(const LevelSpec& spec)
    : Level(spec.id, spec.name.value_or(spec.id), spec.seed, terrain_spec(spec.id, spec.width, spec.depth, spec.tile_size, spec.step_height, spec.chunk), spec.settings ? spec.settings : std::make_shared<Settings>()) {}
Level::Level(std::string id_, std::string name_, std::string seed_, const TerrainSpec& spec, std::shared_ptr<Settings> settings_)
    : id(std::move(id_)), name(std::move(name_)), seed(std::move(seed_)), terrain(spec), settings(std::move(settings_)), history_(std::make_unique<History>()) {}
Level::~Level() = default;

void Level::changed(const LevelChange& change) {
  version_ += 1;
  const auto list = listeners_;
  for (const auto& l : list) l.second(change);
}
std::uint64_t Level::on_change(std::function<void(const LevelChange&)> fn) {
  listeners_.emplace_back(++next_listener_, std::move(fn));
  return next_listener_;
}
void Level::off_change(std::uint64_t id_) {
  listeners_.erase(std::remove_if(listeners_.begin(), listeners_.end(), [&](const auto& l) { return l.first == id_; }), listeners_.end());
}
Thing* Level::thing(std::string_view id_) {
  for (Thing& t : things)
    if (t.id == id_) return &t;
  return nullptr;
}
void Level::put(Thing t) {
  if (Thing* have = thing(t.id)) *have = std::move(t);
  else things.push_back(std::move(t));
}
bool Level::erase(std::string_view id_) {
  const auto it = std::find_if(things.begin(), things.end(), [&](const Thing& t) { return t.id == id_; });
  if (it == things.end()) return false;
  things.erase(it);
  return true;
}
world::Thing Level::settings_thing(const Thing& t) const {
  const auto [i, j] = terrain.tile_at(t.pos[0], t.pos[2]);
  std::vector<std::string> tags{t.layer, "pack:" + t.pack, "object:" + t.object};
  for (const Region& r : regions)
    if (i >= r.rect[0] && j >= r.rect[1] && i < r.rect[2] && j < r.rect[3]) tags.push_back("region:" + r.id);
  tags.insert(tags.end(), t.tags.begin(), t.tags.end());
  return world::Thing(t.id, tags);
}
std::string Level::style_of() const { return style_or_pixel(settings->get("style")); }
std::string Level::style_of(const Thing& t) const { return style_or_pixel(settings->get("style", settings_thing(t))); }
std::string Level::style_of(const Region& r) const {
  std::vector<std::string> tags{"region:" + r.id};
  tags.insert(tags.end(), r.tags.begin(), r.tags.end());
  return style_or_pixel(settings->get("style", world::Thing(r.id, tags)));
}
ContentRef Level::ref_of(const Thing& t) const { return {t.pack, t.object, t.pins, t.look, style_of(t), seed + ":" + t.id}; }

std::vector<std::uint8_t> Level::blocked() const {
  const Terrain& t = terrain;
  std::vector<std::uint8_t> b(t.flags.size(), 0);
  for (std::size_t k = 0; k < b.size(); ++k)
    if (t.flags[k] & kBlocked) b[k] = 1;
  const auto mark = [&](const Rect& r) {
    for (int j = std::max(0, r[1]); j < std::min(t.depth, r[3]); ++j)
      for (int i = std::max(0, r[0]); i < std::min(t.width, r[2]); ++i) b[static_cast<std::size_t>(j * t.width + i)] = 1;
  };
  for (const Thing& x : things)
    if (x.footprint) mark(*x.footprint);
  for (const Region& r : regions)
    if (r.kind == "nowalk") mark(r.rect);
  return b;
}
PathGrid Level::path_grid(MoveClass move_class, PathOptions options) const {
  options.move_class = move_class;
  const std::vector<std::uint8_t> b = blocked();
  options.blocked = b;
  return build_path_grid(terrain, options);
}

Value Level::to_document() const {
  const Terrain& t = terrain;
  std::vector<const Thing*> sorted;
  for (const Thing& x : things) sorted.push_back(&x);
  std::sort(sorted.begin(), sorted.end(), [](const Thing* a, const Thing* b) { return json::js_less(a->id, b->id); });
  json::Array list;
  for (const Thing* x : sorted) list.push_back(to_json(*x));
  json::Array types;
  for (const TerrainType& x : t.types->list()) types.emplace_back(x.name);
  return Value(json::Object{{"format", std::string(LEVEL_FORMAT)}, {"version", LEVEL_VERSION}, {"id", id}, {"name", name}, {"seed", seed},
    {"terrain", Value(json::Object{{"width", t.width}, {"depth", t.depth}, {"tileSize", t.tile_size}, {"stepHeight", t.step_height}, {"chunk", t.chunk}, {"types", Value(std::move(types))},
                                   {"height", numbers(t.height)}, {"type", numbers(t.type)}, {"flags", numbers(t.flags)}, {"dir", numbers(t.dir)}, {"water", numbers(t.water)}, {"deck", numbers(t.deck)}})},
    {"settings", settings->to_json()}, {"things", Value(std::move(list))}, {"scatter", list_json(scatter)}, {"roads", list_json(roads)}, {"water", list_json(water)}, {"spawns", list_json(spawns)},
    {"markers", list_json(markers)}, {"regions", list_json(regions)}, {"resources", list_json(resources)}, {"meta", meta}});
}

std::unique_ptr<Level> Level::of(const Value& doc) {
  if (const Value& f = doc["format"]; !f.is_string() || f.as_string() != LEVEL_FORMAT) throw std::invalid_argument("Not a level: format \"" + (f.is_string() ? f.as_string() : std::string("undefined")) + "\".");
  if (doc["version"].as_number() != LEVEL_VERSION) throw std::out_of_range("Level version " + json::number_text(doc["version"].as_number()) + ": this reads " + std::to_string(LEVEL_VERSION) + ".");
  const Value& r = doc["terrain"];
  TerrainSpec spec = terrain_spec(doc["id"].as_string(), static_cast<int>(r["width"].as_number()), static_cast<int>(r["depth"].as_number()), r["tileSize"].as_number(), r["stepHeight"].as_number(), static_cast<int>(r["chunk"].as_number()));
  auto settings = std::make_shared<Settings>();
  std::unique_ptr<Level> L(new Level(doc["id"].as_string(), doc["name"].as_string(), doc["seed"].as_string(), spec, settings));
  Terrain& terrain = L->terrain;
  std::vector<int> map;
  for (const Value& n : r["types"].as_array()) map.push_back(terrain.types->id(n.as_string()));
  const auto n = static_cast<std::size_t>(spec.width) * static_cast<std::size_t>(spec.depth);
  for (const char* name : {"height", "type", "flags", "dir", "water", "deck"})
    if (r[name].as_array().size() != n) throw std::out_of_range(std::string("Level terrain: ") + name + " has " + std::to_string(r[name].as_array().size()) + " tiles, not " + std::to_string(n) + ".");
  for (std::size_t k = 0; k < n; ++k) {
    terrain.height[k] = static_cast<std::int16_t>(r["height"][k].as_number());
    terrain.type[k] = static_cast<std::uint8_t>(map[static_cast<std::size_t>(r["type"][k].as_number())]);
    terrain.flags[k] = static_cast<std::uint8_t>(r["flags"][k].as_number());
    terrain.dir[k] = static_cast<std::uint8_t>(r["dir"][k].as_number());
    terrain.water[k] = static_cast<std::int16_t>(r["water"][k].as_number());
    terrain.deck[k] = static_cast<std::int16_t>(r["deck"][k].as_number());
  }
  settings->load(doc["settings"]);
  for (const Value& t : doc["things"].as_array()) L->put(thing_of(t));
  L->scatter = list_of(doc["scatter"], scatter_of);
  L->roads = list_of(doc["roads"], road_of);
  L->water = list_of(doc["water"], water_of);
  L->spawns = list_of(doc["spawns"], spawn_of);
  L->markers = list_of(doc["markers"], marker_of);
  L->regions = list_of(doc["regions"], region_of);
  L->resources = list_of(doc["resources"], resource_of);
  L->meta = doc["meta"];
  return L;
}

// ---- schema.ts

schema::Type level_schema() {
  using namespace schema;
  const auto names = [](std::initializer_list<const char*> list) {
    json::Array a;
    for (const char* s : list) a.emplace_back(s);
    return a;
  };
  const Type tile = tuple({uint_(13), uint_(13)});
  const Type rect = tuple({int_(14), int_(14), int_(14), int_(14)});
  const Type metres = fixed(0, 1024, 0.0001, OffGrid::exact);
  const Type coord = fixed(-8192, 8192, 0.001);
  const Type vec3 = tuple({coord, coord, coord});
  const Type terrain = struct_({{"width", uint_(13)}, {"depth", uint_(13)}, {"tileSize", metres}, {"stepHeight", metres}, {"chunk", uint_(9)}, {"types", array(ref("types"))}, {"height", runs(int_(16))}, {"type", runs(uint_(8))},
                                {"flags", runs(uint_(8))}, {"dir", runs(uint_(2))}, {"water", runs(int_(16))}, {"deck", runs(int_(16))}});
  const Type thing = struct_({{"id", ref("ids")}, {"layer", enum_of(names({"objects", "buildings", "bridges", "props"}), 0, false, true)}, {"pack", ref("packs")}, {"object", ref("objects")}, {"pins", map(ref("pins"), dyn())}, {"look", nullable(dyn())},
                              {"tier", enum_of(names({"main", "foreground", "background", "ground"}))}, {"pos", vec3}, {"yaw", with_default(fixed(-std::numbers::pi, std::numbers::pi, std::numbers::pi / 32768), 0)}, {"scale", with_default(fixed(0, 64, 1.0 / 1024, OffGrid::exact), 1)},
                              {"tags", with_default(array(ref("tags")), Value(json::Array{}))}, {"footprint", nullable(rect)}}, true);
  const Type rule = struct_({{"pack", ref("packs")}, {"object", ref("objects")}, {"pins", optional(map(ref("pins"), dyn()))}, {"on", array(ref("types"))}, {"weight", num()}, {"spacing", num()}, {"scale", tuple({num(), num()})},
                             {"clump", optional(num())}, {"water", optional(num())}, {"tags", optional(array(ref("tags")))}}, true);
  return named("keel/level", struct_({{"format", enum_of(names({"keel-level"}))}, {"version", uint_(8)}, {"id", ref("ids")}, {"name", string()}, {"seed", string(0, true)}, {"terrain", terrain}, {"settings", world::settings_schema()}, {"things", array(thing)},
    {"scatter", array(struct_({{"id", ref("ids")}, {"rect", rect}, {"rules", array(rule)}, {"density", num()}, {"clear", uint_(4)}}, true))},
    {"roads", array(struct_({{"id", ref("ids")}, {"kind", enum_of(names({"road", "path"}))}, {"path", array(tile)}}))},
    {"water", array(struct_({{"id", ref("ids")}, {"kind", enum_of(names({"sea", "lake", "river"}))}, {"level", int_(16)}, {"at", nullable(tile)}, {"path", nullable(array(tile))}}))},
    {"spawns", array(struct_({{"id", ref("ids")}, {"player", uint_(6)}, {"team", uint_(6)}, {"at", tile}, {"natural", nullable(tile)}}))},
    {"markers", array(struct_({{"id", ref("ids")}, {"kind", ref("kinds")}, {"pos", vec3}, {"tags", array(ref("tags"))}, {"data", nullable(dyn())}}))},
    {"regions", array(struct_({{"id", ref("ids")}, {"kind", enum_of(names({"trigger", "area", "nobuild", "nowalk"}), 0, false, true)}, {"rect", rect}, {"tags", array(ref("tags"))}, {"script", nullable(string())}}))},
    {"resources", array(struct_({{"id", ref("ids")}, {"kind", enum_of(names({"mass", "crystal", "flux", "fertile", "wreck"}))}, {"at", tile}, {"amount", num()}, {"owner", nullable(uint_(6))}}))},
    {"meta", map(ref("meta"), dyn())}}, true), 1, "A level: terrain (runs per tile array), placed things by content reference, foliage regions, roads, water, spawns, markers, regions, resources, and the settings (with locks) that made it.");
}

std::vector<std::uint8_t> encode_level(const Value& doc, codec::HeaderMode header) { return codec::encode(level_schema(), doc, header); }
Value decode_level(std::span<const std::uint8_t> bytes) { return codec::decode(level_schema(), bytes); }

}  // namespace keel::level
