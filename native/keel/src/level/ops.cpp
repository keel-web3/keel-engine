// packages/level/src/ops.ts: an edit op list as plain JSON, each op a small change event, undoable; a run atomic.
#include <algorithm>
#include <cmath>
#include <set>
#include <stdexcept>

#include "keel/dmath.hpp"
#include "keel/js_math.hpp"
#include "keel/level.hpp"
#include "keel/terrain_cliffs.hpp"
#include "keel/terrain_water.hpp"
#include "keel/world_settings.hpp"
#include "level_private.hpp"

namespace keel::level {

using namespace terrain;
using world::MaybeValue;
using world::WriteResult;

namespace {

constexpr double kPi = 3.141592653589793;
using Bounds = std::array<double, 4>;
std::string num_text(double v) { return json::number_text(v); }
bool is_int(const Value& v) { return v.is_number() && std::isfinite(v.as_number()) && std::trunc(v.as_number()) == v.as_number(); }
bool is_tile(const Value& v) { return v.is_array() && v.as_array().size() == 2 && is_int(v[std::size_t{0}]) && is_int(v[1]); }
bool is_rect(const Value& v) {
  if (!v.is_array() || v.as_array().size() != 4) return false;
  for (const Value& x : v.as_array())
    if (!is_int(x)) return false;
  return v[2].as_number() > v[std::size_t{0}].as_number() && v[3].as_number() > v[1].as_number();
}
bool is_pos(const Value& v) {
  if (!v.is_array() || v.as_array().size() != 3) return false;
  for (const Value& x : v.as_array())
    if (!x.is_number() || !std::isfinite(x.as_number())) return false;
  return true;
}
std::optional<std::string> check_field(const Value& t, const Value& v) {
  if (t.is_array()) {
    std::string list;
    bool found = false;
    for (const Value& x : t.as_array()) {
      list += (list.empty() ? "" : ", ") + x.as_string();
      if (v.is_string() && v.as_string() == x.as_string()) found = true;
    }
    if (found) return std::nullopt;
    return "one of " + list;
  }
  const std::string& type = t.as_string();
  const auto say = [](bool ok, const char* why) { return ok ? std::nullopt : std::optional<std::string>(why); };
  if (type == "tile") return say(is_tile(v), "[i, j] whole numbers");
  if (type == "rect") return say(is_rect(v), "[i0, j0, i1, j1] whole numbers, i1 > i0, j1 > j0");
  if (type == "int") return say(is_int(v), "a whole number");
  if (type == "num") return say(v.is_number() && std::isfinite(v.as_number()), "a number");
  if (type == "pos") return say(is_pos(v), "[x, y, z] numbers");
  if (type == "string" || type == "id") return say(v.is_string() && !v.as_string().empty(), "a string");
  if (type == "bool") return say(v.is_bool(), "true or false");
  if (type == "tiles") {
    bool ok = v.is_array() && !v.as_array().empty();
    if (ok)
      for (const Value& x : v.as_array()) ok = ok && is_tile(x);
    return say(ok, "[[i, j], ...]");
  }
  if (type == "strings") {
    bool ok = v.is_array();
    if (ok)
      for (const Value& x : v.as_array()) ok = ok && x.is_string();
    return say(ok, "strings");
  }
  if (type == "object") return say(v.is_object(), "an object");
  return std::nullopt;
}
// String(op)
std::string text_of(const Value* v) {
  if (!v) return "undefined";
  if (v->is_string()) return v->as_string();
  if (v->is_null()) return "null";
  if (v->is_bool()) return v->as_bool() ? "true" : "false";
  if (v->is_number()) return num_text(v->as_number());
  if (v->is_object()) return "[object Object]";
  std::string out;
  bool first = true;
  for (const Value& x : v->as_array()) {
    if (!first) out += ",";
    first = false;
    if (!x.is_null()) out += text_of(&x);
  }
  return out;
}
const Value* field(const Value& op, std::string_view key) {
  const Value* v = op.is_object() ? op.find(key) : nullptr;
  return v && !v->is_null() ? v : nullptr;
}
int int_of(const Value& v) { return static_cast<int>(v.as_number()); }
Rect rect_value(const Value& v) { return {int_of(v[std::size_t{0}]), int_of(v[1]), int_of(v[2]), int_of(v[3])}; }
std::vector<Tile> path_of(const Value& v) {
  std::vector<Tile> out;
  for (const Value& t : v.as_array()) out.push_back(tile_value(t));
  return out;
}
std::vector<std::string> strings_or_none(const Value& op, std::string_view key) {
  std::vector<std::string> out;
  if (const Value* v = field(op, key))
    for (const Value& s : v->as_array()) out.push_back(s.as_string());
  return out;
}
LevelOpResult fail(double index, std::string op, std::string message) {
  LevelOpResult r;
  r.error = {index, std::move(op), std::nullopt, std::move(message)};
  return r;
}

enum Lists : unsigned { kScatter = 1, kRoads = 2, kWaterList = 4, kSpawns = 8, kMarkers = 16, kRegions = 32, kResources = 64, kAll = 127 };

OpSnapshot take_snapshot(const Level& level, const std::optional<Bounds>& rect, const std::vector<std::string>& ids, unsigned lists, bool settings) {
  const Terrain& t = level.terrain;
  OpSnapshot s;
  if (rect) {
    const int i0 = static_cast<int>(js::max(0, (*rect)[0])), j0 = static_cast<int>(js::max(0, (*rect)[1])), i1 = static_cast<int>(js::min(t.width, (*rect)[2])), j1 = static_cast<int>(js::min(t.depth, (*rect)[3]));
    if (i1 > i0 && j1 > j0) s.terrain = t.read(i0, j0, i1 - i0, j1 - j0);
  }
  for (const std::string& id : ids) {
    const auto it = std::find_if(level.things.begin(), level.things.end(), [&](const Thing& x) { return x.id == id; });
    s.things.emplace_back(id, it == level.things.end() ? std::nullopt : std::optional<Thing>(*it));
  }
  if (lists & kScatter) s.scatter = level.scatter;
  if (lists & kRoads) s.roads = level.roads;
  if (lists & kWaterList) s.water = level.water;
  if (lists & kSpawns) s.spawns = level.spawns;
  if (lists & kMarkers) s.markers = level.markers;
  if (lists & kRegions) s.regions = level.regions;
  if (lists & kResources) s.resources = level.resources;
  if (settings) s.settings = level.settings->to_json();
  return s;
}
void restore(Level& level, const OpSnapshot& s) {
  if (s.terrain) level.terrain.write(*s.terrain);
  for (const auto& [id, th] : s.things) {
    if (th) level.put(*th);
    else level.erase(id);
  }
  if (s.scatter) level.scatter = *s.scatter;
  if (s.roads) level.roads = *s.roads;
  if (s.water) level.water = *s.water;
  if (s.spawns) level.spawns = *s.spawns;
  if (s.markers) level.markers = *s.markers;
  if (s.regions) level.regions = *s.regions;
  if (s.resources) level.resources = *s.resources;
  if (s.settings) level.settings->load(*s.settings);
}
// The state after an op, for redo: the same parts its snapshot took.
OpSnapshot snapshot_like(const Level& level, const OpSnapshot& s) {
  std::optional<Bounds> rect;
  if (s.terrain) rect = Bounds{static_cast<double>(s.terrain->i0), static_cast<double>(s.terrain->j0), static_cast<double>(s.terrain->i0 + s.terrain->w), static_cast<double>(s.terrain->j0 + s.terrain->d)};
  std::vector<std::string> ids;
  for (const auto& kv : s.things) ids.push_back(kv.first);
  unsigned lists = 0;
  if (s.scatter) lists |= kScatter;
  if (s.roads) lists |= kRoads;
  if (s.water) lists |= kWaterList;
  if (s.spawns) lists |= kSpawns;
  if (s.markers) lists |= kMarkers;
  if (s.regions) lists |= kRegions;
  if (s.resources) lists |= kResources;
  return take_snapshot(level, rect, ids, lists, s.settings.has_value());
}

std::vector<int> chunks_of(const Terrain& t, const std::optional<Bounds>& rect) {
  if (!rect) return {};
  const Bounds& r = *rect;
  std::set<int> out;
  const double cs = t.chunk;
  const double cj1 = js::min(t.chunks_z - 1, std::floor((r[3] + 1) / cs)), ci1 = js::min(t.chunks_x - 1, std::floor((r[2] + 1) / cs));
  for (double cj = js::max(0, std::floor((r[1] - 2) / cs)); cj <= cj1; cj += 1)
    for (double ci = js::max(0, std::floor((r[0] - 2) / cs)); ci <= ci1; ci += 1) out.insert(static_cast<int>(cj * t.chunks_x + ci));
  return {out.begin(), out.end()};
}
Bounds as_bounds(const Rect& r) { return {static_cast<double>(r[0]), static_cast<double>(r[1]), static_cast<double>(r[2]), static_cast<double>(r[3])}; }
std::vector<int> chunks_of_thing(const Level& level, const Thing& th) {
  const auto [i, j] = level.terrain.tile_at(th.pos[0], th.pos[2]);
  return chunks_of(level.terrain, as_bounds(th.footprint.value_or(Rect{i - 3, j - 3, i + 4, j + 4})));
}
Bounds bounds_of(const std::vector<Tile>& tiles) {
  int i0 = tiles[0][0], j0 = tiles[0][1], i1 = i0, j1 = j0;
  for (const Tile& p : tiles) {
    i0 = std::min(i0, p[0]);
    j0 = std::min(j0, p[1]);
    i1 = std::max(i1, p[0]);
    j1 = std::max(j1, p[1]);
  }
  return {static_cast<double>(i0), static_cast<double>(j0), i1 + 1.0, j1 + 1.0};
}
// A bridge removed: its deck tiles along its axis, both ways from a tile on it.
void clear_deck(Level& level, int i, int j) {
  Terrain& t = level.terrain;
  const int axis = t.dir[static_cast<std::size_t>(t.index(i, j))];
  const int dx = axis == 1 ? 1 : 0, dz = axis == 0 ? 1 : 0;
  t.batch([&] {
    for (const int s : {-1, 1})
      for (int n = s == 1 ? 0 : 1;; ++n) {
        const int a = i + dx * n * s, b = j + dz * n * s;
        if (!t.inside(a, b) || !(t.flags[static_cast<std::size_t>(t.index(a, b))] & kBridge)) break;
        t.set_deck(a, b, std::nullopt);
      }
  });
}
void all_tiles(Terrain& t, double i0, double j0, double i1, double j1, const std::function<void(int, int)>& fn) {
  t.batch([&] {
    const int j_end = static_cast<int>(js::min(t.depth, j1)), i_end = static_cast<int>(js::min(t.width, i1));
    for (int j = static_cast<int>(js::max(0, j0)); j < j_end; ++j)
      for (int i = static_cast<int>(js::max(0, i0)); i < i_end; ++i) fn(i, j);
  });
}
std::string tile_text(const Tile& t) { return std::to_string(t[0]) + "," + std::to_string(t[1]); }
template <class T, class F>
void drop(std::vector<T>& list, F same) {
  list.erase(std::remove_if(list.begin(), list.end(), same), list.end());
}
Value required_or(const Value& op, std::string_view key) { const Value* v = op.find(key); return v ? *v : Value(nullptr); }

LevelChange run_op(Level& level, const Value& op, const std::vector<std::string>& ids) {
  Terrain& t = level.terrain;
  const std::string name = op["op"].as_string();
  if (name == "height") {
    const Rect r = rect_value(op["rect"]);
    const Value* set = field(op, "set");
    const Value* add = field(op, "add");
    if (!set && !add) throw std::runtime_error("height needs set or add");
    all_tiles(t, r[0], r[1], r[2], r[3], [&](int i, int j) { t.set_height(i, j, set ? int_of(*set) : t.height[static_cast<std::size_t>(t.index(i, j))] + int_of(*add)); });
    return {"terrain", chunks_of(t, as_bounds(r)), {}, "", 0};
  }
  if (name == "paint") {
    const std::string type = op["type"].as_string();
    t.types->id(type);
    if (const Value* rv = field(op, "rect")) {
      const Rect r = rect_value(*rv);
      all_tiles(t, r[0], r[1], r[2], r[3], [&](int i, int j) { t.set_type(i, j, type); });
      return {"terrain", chunks_of(t, as_bounds(r)), {}, "", 0};
    }
    const Tile a = tile_value(op["at"]);
    const Value* rv = field(op, "radius");
    const double rad = rv ? rv->as_number() : 1;
    const double c = std::ceil(rad);
    all_tiles(t, a[0] - c, a[1] - c, a[0] + c + 1, a[1] + c + 1, [&](int i, int j) {
      if (dhypot(i - a[0], j - a[1]) <= rad) t.set_type(i, j, type);
    });
    return {"terrain", chunks_of(t, Bounds{a[0] - rad, a[1] - rad, a[0] + rad + 1, a[1] + rad + 1}), {}, "", 0};
  }
  if (name == "ramp") {
    const Tile a = tile_value(op["at"]);
    const int d = int_of(op["dir"]);
    const Value* wv = field(op, "width");
    const int w = wv ? int_of(*wv) : 1;
    if (!can_ramp(t, a[0], a[1], d)) throw std::runtime_error("no ramp fits at " + tile_text(a) + " rising " + std::to_string(d) + " (the tile toward it must be one step up, the one behind level)");
    std::vector<std::string> made;
    for (const auto& p : lay_ramp(t, a[0], a[1], d, w)) made.push_back("tile:" + std::to_string(p.first) + "," + std::to_string(p.second));
    return {"terrain", chunks_of(t, Bounds{a[0] - 1.0 * w, a[1] - 1.0 * w, a[0] + w + 1.0, a[1] + w + 1.0}), made, "", 0};
  }
  if (name == "unramp") {
    const Tile a = tile_value(op["at"]);
    t.set_ramp(a[0], a[1], std::nullopt);
    return {"terrain", chunks_of(t, Bounds{a[0] * 1.0, a[1] * 1.0, a[0] + 1.0, a[1] + 1.0}), {}, "", 0};
  }
  if (name == "water") {
    const Tile a = tile_value(op["at"]);
    const int lv = int_of(op["level"]);
    FloodOptions fo;
    const Value* mv = field(op, "max");
    fo.max = mv ? mv->as_number() : 4096;
    const auto filled = flood_water(t, a[0], a[1], lv, fo);
    if (!filled) throw std::runtime_error("the basin leaks past its limit (raise max, or build a rim)");
    if (filled->empty()) throw std::runtime_error("the tile is at or above that level");
    const std::string id = "lake-" + std::to_string(level.water.size());
    level.water.push_back({id, "lake", static_cast<double>(lv), a, std::nullopt});
    std::vector<Tile> tiles;
    for (const auto& f : *filled) tiles.push_back({f.first, f.second});
    return {"water", chunks_of(t, bounds_of(tiles)), {id}, "", 0};
  }
  if (name == "drain") {
    const Rect r = rect_value(op["rect"]);
    all_tiles(t, r[0], r[1], r[2], r[3], [&](int i, int j) { t.set_water(i, j, std::nullopt); });
    return {"water", chunks_of(t, as_bounds(r)), {}, "", 0};
  }
  if (name == "road") {
    const std::vector<Tile> path = path_of(op["path"]);
    const Value* kv = field(op, "kind");
    const std::string kind = kv ? kv->as_string() : "road";
    for (const Tile& p : path)
      if (!t.inside(p[0], p[1])) throw std::runtime_error("tile " + tile_text(p) + " is off the map");
    t.batch([&] {
      for (const Tile& p : path)
        if (t.water_depth(p[0], p[1]) == 0 && !t.is_bridge(p[0], p[1])) t.set_type(p[0], p[1], kind);
    });
    const Value* iv = field(op, "id");
    const std::string id = iv ? iv->as_string() : "road-" + std::to_string(level.roads.size());
    drop(level.roads, [&](const Road& r) { return r.id == id; });
    level.roads.push_back({id, kind, path});
    return {"roads", chunks_of(t, bounds_of(path)), {id}, "", 0};
  }
  if (name == "bridge") {
    const Tile from = tile_value(op["from"]), to = tile_value(op["to"]);
    const bool from_low = from[0] < to[0] || from[1] < to[1];
    const Tile lo = from_low ? from : to, hi = from_low ? to : from;
    const Regions reg = regions(level.path_grid());
    SpanOptions so;
    so.max_span = std::max(std::abs(to[0] - from[0]), std::abs(to[1] - from[1]));
    so.regions = reg.label;
    const std::vector<BridgeSpan> spans = bridge_spans(t, so);
    const auto s = std::find_if(spans.begin(), spans.end(), [&](const BridgeSpan& x) { return x.from == lo && x.to == hi; });
    if (s == spans.end()) throw std::runtime_error("no bridge fits from " + tile_text(from) + " to " + tile_text(to) + " (straight, both banks flat at one level, nothing higher between)");
    apply_bridge(t, *s);
    const std::string id = ids[0];
    const double ts = t.tile_size;
    Thing th;
    th.id = id;
    th.layer = "bridges";
    th.pack = "packs/buildings";
    th.object = "bridge";
    th.pins = Value(json::Object{{"length", (s->length + 1) * ts}, {"width", ts}});
    th.tier = "ground";
    th.pos = {((s->from[0] + s->to[0]) / 2.0 + 0.5) * ts, s->level * t.step_height, ((s->from[1] + s->to[1]) / 2.0 + 0.5) * ts};
    th.yaw = s->axis == 0 ? 0 : kPi / 2;
    th.tags = {"bridge"};
    level.put(std::move(th));
    return {"things", chunks_of(t, Bounds{std::min(from[0], to[0]) * 1.0, std::min(from[1], to[1]) * 1.0, std::max(from[0], to[0]) + 1.0, std::max(from[1], to[1]) + 1.0}), {id}, "", 0};
  }
  if (name == "place") {
    const std::string id = ids[0];
    if (level.thing(id)) throw std::runtime_error("a thing called " + id + " is already placed (move it, or remove it first)");
    Thing th;
    th.id = id;
    const Value* v;
    th.layer = (v = field(op, "layer")) ? v->as_string() : "objects";
    th.pack = op["pack"].as_string();
    th.object = op["object"].as_string();
    if ((v = field(op, "pins"))) th.pins = *v;
    if ((v = field(op, "look"))) th.look = *v;
    th.tier = (v = field(op, "tier")) ? v->as_string() : "foreground";
    th.pos = {op["pos"][std::size_t{0}].as_number(), op["pos"][1].as_number(), op["pos"][2].as_number()};
    if ((v = field(op, "yaw"))) th.yaw = v->as_number();
    if ((v = field(op, "scale"))) th.scale = v->as_number();
    th.tags = strings_or_none(op, "tags");
    if ((v = field(op, "footprint"))) th.footprint = rect_value(*v);
    std::vector<int> chunks;
    if (th.tier == "ground") chunks = chunks_of_thing(level, th);
    level.put(std::move(th));
    return {"things", chunks, {id}, "", 0};
  }
  if (name == "move") {
    const std::string id = op["id"].as_string();
    Thing* th = level.thing(id);
    if (!th) throw std::runtime_error("no thing " + id);
    Thing next = *th;
    const Value* v;
    if ((v = field(op, "pos"))) next.pos = {(*v)[std::size_t{0}].as_number(), (*v)[1].as_number(), (*v)[2].as_number()};
    if ((v = field(op, "yaw"))) next.yaw = v->as_number();
    if ((v = field(op, "scale"))) next.scale = v->as_number();
    std::vector<int> chunks;
    if (th->tier == "ground") {
      std::set<int> both;
      for (const int c : chunks_of_thing(level, *th)) both.insert(c);
      for (const int c : chunks_of_thing(level, next)) both.insert(c);
      chunks.assign(both.begin(), both.end());
    }
    *th = std::move(next);
    return {"things", chunks, {id}, "", 0};
  }
  if (name == "remove") {
    const std::string id = op["id"].as_string();
    if (const Thing* found = level.thing(id)) {
      const Thing th = *found;
      level.erase(id);
      if (th.layer == "bridges") {
        const auto [i, j] = t.tile_at(th.pos[0], th.pos[2]);
        if (t.is_bridge(i, j)) clear_deck(level, i, j);
      }
      return {"things", th.tier == "ground" ? chunks_of_thing(level, th) : std::vector<int>{}, {id}, "", 0};
    }
    const auto gone = [&](auto& list, const char* kind) -> std::optional<LevelChange> {
      if (std::none_of(list.begin(), list.end(), [&](const auto& x) { return x.id == id; })) return std::nullopt;
      drop(list, [&](const auto& x) { return x.id == id; });
      return LevelChange{kind, {}, {id}, "", 0};
    };
    if (auto c = gone(level.scatter, "scatter")) return *c;
    if (auto c = gone(level.roads, "roads")) return *c;
    if (auto c = gone(level.water, "water")) return *c;
    if (auto c = gone(level.spawns, "spawns")) return *c;
    if (auto c = gone(level.markers, "markers")) return *c;
    if (auto c = gone(level.regions, "regions")) return *c;
    if (auto c = gone(level.resources, "resources")) return *c;
    throw std::runtime_error("nothing called " + id);
  }
  if (name == "scatter") {
    const Value& rules = op["rules"];
    bool ok = rules.is_array();
    if (ok)
      for (const Value& r : rules.as_array()) {
        const Value* pack = r.is_object() ? r.find("pack") : nullptr;
        const Value* object = r.is_object() ? r.find("object") : nullptr;
        const Value* on = r.is_object() ? r.find("on") : nullptr;
        const Value* spacing = r.is_object() ? r.find("spacing") : nullptr;
        ok = ok && pack && pack->is_string() && object && object->is_string() && on && on->is_array() && spacing && spacing->is_number() && spacing->as_number() > 0;
      }
    if (!ok) throw std::runtime_error("rules: [{ pack, object, on: [types], weight, spacing > 0, scale: [a, b] }]");
    ScatterRegion region;
    region.id = op["id"].as_string();
    region.rect = rect_value(op["rect"]);
    for (const Value& r : rules.as_array()) region.rules.push_back(scatter_rule(r));
    const Value* v;
    region.density = (v = field(op, "density")) ? v->as_number() : 1;
    region.clear = (v = field(op, "clear")) ? v->as_number() : 1;
    drop(level.scatter, [&](const ScatterRegion& r) { return r.id == region.id; });
    const std::string id = region.id;
    level.scatter.push_back(std::move(region));
    return {"scatter", {}, {id}, "", 0};
  }
  if (name == "spawn") {
    const double player = op["player"].as_number();
    Spawn s;
    s.id = "spawn-" + num_text(player);
    s.player = player;
    const Value* v;
    s.team = (v = field(op, "team")) ? v->as_number() : player;
    s.at = tile_value(op["at"]);
    if ((v = field(op, "natural"))) s.natural = tile_value(*v);
    drop(level.spawns, [&](const Spawn& x) { return x.player == player; });
    const std::string id = s.id;
    level.spawns.push_back(std::move(s));
    std::stable_sort(level.spawns.begin(), level.spawns.end(), [](const Spawn& a, const Spawn& b) { return a.player < b.player; });
    return {"spawns", {}, {id}, "", 0};
  }
  if (name == "resource") {
    Resource r;
    const Value* v;
    r.id = (v = field(op, "id")) ? v->as_string() : "resource-" + std::to_string(level.resources.size());
    r.kind = op["kind"].as_string();
    r.at = tile_value(op["at"]);
    r.amount = (v = field(op, "amount")) ? v->as_number() : 1500;
    if ((v = field(op, "owner"))) r.owner = v->as_number();
    drop(level.resources, [&](const Resource& x) { return x.id == r.id; });
    const std::string id = r.id;
    level.resources.push_back(std::move(r));
    return {"resources", {}, {id}, "", 0};
  }
  if (name == "marker") {
    Marker m;
    m.id = op["id"].as_string();
    m.kind = op["kind"].as_string();
    m.pos = {op["pos"][std::size_t{0}].as_number(), op["pos"][1].as_number(), op["pos"][2].as_number()};
    m.tags = strings_or_none(op, "tags");
    if (const Value* v = field(op, "data")) m.data = *v;
    drop(level.markers, [&](const Marker& x) { return x.id == m.id; });
    const std::string id = m.id;
    level.markers.push_back(std::move(m));
    return {"markers", {}, {id}, "", 0};
  }
  if (name == "region") {
    Region r;
    r.id = op["id"].as_string();
    r.kind = op["kind"].as_string();
    r.rect = rect_value(op["rect"]);
    r.tags = strings_or_none(op, "tags");
    if (const Value* v = field(op, "script")) r.script = v->as_string();
    drop(level.regions, [&](const Region& x) { return x.id == r.id; });
    const std::string id = r.id;
    level.regions.push_back(std::move(r));
    return {"regions", {}, {id}, "", 0};
  }
  // set, lock, unlock, style
  const bool style = name == "style";
  const Value* sv = field(op, "scope");
  const std::string scope = style && !sv ? "scene" : sv->as_string();
  const std::string key = style ? "style" : op["key"].as_string();
  const Value* value = op.find("value");
  const auto maybe = [&]() -> MaybeValue { return value ? MaybeValue(*value) : std::nullopt; };
  WriteResult w;
  if (name == "set") w = level.settings->set(scope, key, value ? *value : Value(nullptr));
  else if (name == "lock") w = level.settings->lock(scope, key, maybe());
  else if (name == "unlock") w = level.settings->unlock(scope, key);
  else if (const Value* lock = op.find("lock"); lock && lock->is_bool() && lock->as_bool()) w = level.settings->lock(scope, key, op["style"]);
  else w = level.settings->set(scope, key, op["style"]);
  if (!w.ok) throw std::runtime_error("refused: " + key + " is locked at " + w.locked_at);
  // (A style can change every ground-baked thing's layer: name them.)
  std::set<int> touched;
  if (key == "style")
    for (const Thing& x : level.things)
      if (x.tier == "ground")
        for (const int c : chunks_of_thing(level, x)) touched.insert(c);
  return {"settings", {touched.begin(), touched.end()}, {scope + "/" + key}, "", 0};
}

}  // namespace

History& history_of(Level& level) { return *level.history_; }

Value error_json(const LevelOpError& e) {
  json::Object o{{"index", e.index}, {"op", e.op}};
  if (e.field) o.emplace_back("field", *e.field);
  o.emplace_back("message", e.message);
  return Value(std::move(o));
}

Validated validate_level_ops(const Value& ops) {
  Validated out;
  if (!ops.is_array()) return {false, {{-1, "", std::nullopt, "ops must be an array"}}};
  const Value& table = level_ops();
  double index = 0;
  for (const Value& o : ops.as_array()) {
    const Value* op = o.is_object() ? o.find("op") : nullptr;
    const Value* spec = op && op->is_string() ? table.find(op->as_string()) : nullptr;
    if (!spec) {
      std::string names;
      for (const auto& kv : table.as_object()) names += (names.empty() ? "" : ", ") + kv.first;
      out.errors.push_back({index, text_of(op), std::nullopt, "unknown op (ops: " + names + ")"});
      index += 1;
      continue;
    }
    const std::string& name = op->as_string();
    const Value& fields = (*spec)["fields"];
    for (const auto& [f, def] : fields.as_object()) {
      const Value* v = o.find(f);
      if (!v) {
        const Value* required = def.find("required");
        if (required && required->as_bool()) out.errors.push_back({index, name, f, f + " is required: " + def["doc"].as_string()});
        continue;
      }
      if (auto why = check_field(def["type"], *v)) out.errors.push_back({index, name, f, f + " must be " + *why});
    }
    for (const auto& kv : o.as_object())
      if (kv.first != "op" && !fields.find(kv.first)) out.errors.push_back({index, name, kv.first, kv.first + " isn't a field of " + name});
    index += 1;
  }
  out.ok = out.errors.empty();
  return out;
}

LevelOpResult apply_level_op(Level& level, const Value& op, std::optional<double> index_in) {
  History& h = history_of(level);
  const double index = index_in.value_or(static_cast<double>(h.done.size()));
  const Validated v = validate_level_ops(Value(json::Array{op}));
  if (!v.ok) {
    LevelOpResult r;
    r.error = v.errors[0];
    r.error.index = index;
    return r;
  }
  Terrain& t = level.terrain;
  const std::string name = op["op"].as_string();
  if (name == "undo" || name == "redo") {
    const Value* sv = field(op, "steps");
    const double steps = sv ? sv->as_number() : 1;
    const bool undo = name == "undo";
    std::vector<OpEntry>& from = undo ? h.done : h.undone;
    std::vector<OpEntry>& to = undo ? h.undone : h.done;
    if (static_cast<double>(from.size()) < steps) return fail(index, name, "nothing to " + name);
    std::set<int> chunks;
    std::vector<std::string> ids;
    for (double s = 0; s < steps; s += 1) {
      OpEntry e = std::move(from.back());
      from.pop_back();
      if (undo) {
        if (!e.after) e.after = snapshot_like(level, e.before);
        restore(level, e.before);
      } else restore(level, *e.after);
      chunks.insert(e.event.chunks.begin(), e.event.chunks.end());
      for (const std::string& id : e.event.ids)
        if (std::find(ids.begin(), ids.end(), id) == ids.end()) ids.push_back(id);
      to.push_back(std::move(e));
    }
    LevelOpResult r;
    r.ok = true;
    r.event = {"all", {chunks.begin(), chunks.end()}, std::move(ids), name, index};
    level.changed(r.event);
    return r;
  }
  // What an op touches (for its undo snapshot).
  std::optional<Bounds> rect;
  std::vector<std::string> ids;
  unsigned lists = 0;
  bool settings = false;
  if (name == "height" || name == "drain") rect = as_bounds(rect_value(op["rect"]));
  else if (name == "paint") {
    const Value* r = field(op, "rect");
    const Value* a = field(op, "at");
    const Value* rv = field(op, "radius");
    const double rad = std::ceil(rv ? rv->as_number() : 1);
    if (!r && !a) return fail(index, name, "paint needs rect or at");
    if (r) rect = as_bounds(rect_value(*r));
    else {
      const Tile p = tile_value(*a);
      rect = Bounds{p[0] - rad, p[1] - rad, p[0] + rad + 1, p[1] + rad + 1};
    }
  } else if (name == "ramp") {
    const Tile a = tile_value(op["at"]);
    const Value* wv = field(op, "width");
    const double w = wv ? wv->as_number() : 1;
    rect = Bounds{a[0] - w, a[1] - w, a[0] + w + 1, a[1] + w + 1};
  } else if (name == "unramp") {
    const Tile a = tile_value(op["at"]);
    rect = Bounds{a[0] * 1.0, a[1] * 1.0, a[0] + 1.0, a[1] + 1.0};
  } else if (name == "water") {
    rect = Bounds{0, 0, static_cast<double>(t.width), static_cast<double>(t.depth)};
    lists |= kWaterList;
  } else if (name == "road") {
    rect = bounds_of(path_of(op["path"]));
    lists |= kRoads;
  } else if (name == "bridge") {
    rect = bounds_of({tile_value(op["from"]), tile_value(op["to"])});
    const Value* iv = field(op, "id");
    ids.push_back(iv ? iv->as_string() : "bridge-" + std::to_string(level.things.size()));
  } else if (name == "place" || name == "move" || name == "remove") {
    const Value* iv = field(op, "id");
    ids.push_back(iv ? iv->as_string() : text_of(op.find("object")) + "-" + std::to_string(level.things.size()));
    lists |= kAll;
  } else if (name == "scatter") lists |= kScatter;
  else if (name == "spawn") lists |= kSpawns;
  else if (name == "resource") lists |= kResources;
  else if (name == "marker") lists |= kMarkers;
  else if (name == "region") lists |= kRegions;
  else if (name == "set" || name == "lock" || name == "unlock" || name == "style") settings = true;
  OpSnapshot before = take_snapshot(level, rect, ids, lists, settings);
  LevelChange event;
  try {
    event = run_op(level, op, ids);
  } catch (const std::exception& e) {
    restore(level, before);
    return fail(index, name, e.what());
  }
  h.done.push_back({std::move(before), std::nullopt, event});
  h.undone.clear();
  LevelOpResult r;
  r.ok = true;
  r.event = std::move(event);
  r.event.op = name;
  r.event.index = index;
  level.changed(r.event);
  return r;
}

void stream_level_ops(Level& level, const Value& ops, const std::function<void(const LevelOpResult&)>& each) {
  for (const Value& op : ops.as_array()) each(apply_level_op(level, op));
}

LevelRunResult run_level_ops(Level& level, const Value& ops, bool atomic) {
  const Validated v = validate_level_ops(ops);
  if (!v.ok) return {false, v.errors, {}};
  LevelRunResult out;
  double applied = 0, n = 0;
  for (const Value& op : ops.as_array()) {
    LevelOpResult r = apply_level_op(level, op, n);
    n += 1;
    if (r.ok) {
      out.events.push_back(std::move(r.event));
      const std::string& name = op["op"].as_string();
      if (name != "undo" && name != "redo") applied += 1;
      continue;
    }
    out.errors.push_back(r.error);
    if (atomic) {
      if (applied != 0) apply_level_op(level, Value(json::Object{{"op", "undo"}, {"steps", applied}}));
      return {false, std::move(out.errors), {}};
    }
  }
  out.ok = out.errors.empty();
  return out;
}

std::string level_op_reference() {
  std::string out;
  bool first = true;
  for (const auto& [name, s] : level_ops().as_object()) {
    if (!first) out += "\n";
    first = false;
    out += name + ": " + s["doc"].as_string() + "\n  ";
    bool next = false;
    for (const auto& [f, x] : s["fields"].as_object()) {
      if (next) out += "\n  ";
      next = true;
      const Value* required = x.find("required");
      out += f + (required && required->as_bool() ? "" : "?") + " (";
      const Value& type = x["type"];
      if (type.is_array()) {
        std::string list;
        for (const Value& t : type.as_array()) list += (list.empty() ? "" : "|") + t.as_string();
        out += list;
      } else out += type.as_string();
      out += "): " + x["doc"].as_string();
    }
    out += "\n  e.g. " + world::stringify(s["example"]);
  }
  return out;
}

}  // namespace keel::level
