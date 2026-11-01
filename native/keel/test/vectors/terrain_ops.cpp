// The ops behind packages/terrain: vectors/tools/terrain-ops.ts, op for op. Terrains go through save and load where they're made.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "keel/json.hpp"
#include "keel/sha256.hpp"
#include "keel/noise.hpp"
#include "keel/terrain.hpp"
#include "keel/terrain_autotile.hpp"
#include "keel/terrain_cliffs.hpp"
#include "keel/terrain_colliders.hpp"
#include "keel/terrain_path.hpp"
#include "keel/terrain_water.hpp"
#include "vectors/maths_draw.hpp"
#include "vectors/vectors.hpp"

namespace keel::vectors {
namespace {

using json::Value;
using namespace keel::terrain;

template <class T>
std::string sha(const std::vector<T>& a) {
  return s(sha256_hex(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(a.data()), a.size() * sizeof(T))));
}
std::string sha_text(const std::string& a) { return s(sha256_hex(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(a.data()), a.size()))); }
int draw_int(Draw& r, int n) { return static_cast<int>(std::floor(r() * n)); }
template <class T>
std::string joined(const T& list) {
  std::string out;
  bool first = true;
  for (const auto& x : list) {
    if (!first) out += ',';
    first = false;
    out += std::to_string(x);
  }
  return out;
}
void add_tiles(Tokens& out, const Terrain& t) {
  for (const std::string& x : {sha(t.height), sha(t.type), sha(t.flags), sha(t.dir), sha(t.water), sha(t.deck), sha(t.chunk_version)}) out.push_back(x);
}
TerrainSpec spec_of(const Value& o) {
  TerrainSpec spec;
  spec.width = static_cast<int>(o["width"].as_number());
  spec.depth = static_cast<int>(o["depth"].as_number());
  if (const Value* v = o.find("tileSize")) spec.tile_size = v->as_number();
  if (const Value* v = o.find("stepHeight")) spec.step_height = v->as_number();
  if (const Value* v = o.find("chunk")) spec.chunk = static_cast<int>(v->as_number());
  if (const Value* v = o.find("fill")) spec.fill = v->as_string();
  if (const Value* v = o.find("level")) spec.level = static_cast<int>(v->as_number());
  if (const Value* v = o.find("id")) spec.id = v->as_string();
  return spec;
}
struct MapSpec {
  int width = 0, depth = 0, chunk = 0, seed = 0;
  double tile_size = 0, step_height = 0;
};
MapSpec parse_map(const std::string& token) {
  const Value o = json::parse(s_of(token));
  MapSpec m;
  m.width = static_cast<int>(o["width"].as_number());
  m.depth = static_cast<int>(o["depth"].as_number());
  m.chunk = static_cast<int>(o["chunk"].as_number());
  m.seed = static_cast<int>(o["seed"].as_number());
  if (const Value* v = o.find("tileSize")) m.tile_size = v->as_number();
  if (const Value* v = o.find("stepHeight")) m.step_height = v->as_number();
  return m;
}
Terrain hills(const MapSpec& m) {
  TerrainSpec spec;
  spec.width = m.width;
  spec.depth = m.depth;
  spec.chunk = m.chunk;
  spec.id = "m" + std::to_string(m.seed);
  if (m.tile_size) spec.tile_size = m.tile_size;
  if (m.step_height) spec.step_height = m.step_height;
  Terrain t(spec);
  for (int j = 0; j < t.depth; j += 1)
    for (int i = 0; i < t.width; i += 1) {
      t.set_height(i, j, static_cast<int>(std::floor(vnoise2(i * 0.13, j * 0.13, m.seed) * 7)));
      t.set_type(i, j, static_cast<int>(std::floor(vnoise2(i * 0.09 + 9, j * 0.09, m.seed + 1) * 20)));
    }
  return t;
}
void sprinkle(Terrain& t, const MapSpec& m) {
  for (const RampSite& r : ramp_sites(t))
    if (hash2(r.i, r.j, m.seed + 2) < 0.35) lay_ramp(t, r.i, r.j, r.dir, 1 + (r.i & 1) * 2);
  for (std::size_t k = 0; k < t.height.size(); k += 1)
    if (hash2(static_cast<double>(k), 0, m.seed + 3) < 0.02) t.set_flag(static_cast<int>(k) % t.width, static_cast<int>(k) / t.width, kBlocked);
}
std::size_t lowest(const Terrain& t) {
  std::size_t low = 0;
  for (std::size_t k = 1; k < t.height.size(); k += 1)
    if (t.height[k] < t.height[low]) low = k;
  return low;
}
void soak(Terrain& t, const MapSpec& m) {
  const std::size_t low = lowest(t);
  FloodOptions flood;
  flood.max = static_cast<double>(t.height.size()) / 3;
  flood_water(t, static_cast<int>(low) % t.width, static_cast<int>(low) / t.width, t.height[low] + 2, flood);
  TileList path;
  for (int n = 0; n < t.depth; n += 1) path.emplace_back(static_cast<int>(std::floor(t.width / 3.0 + vnoise2(n * 0.2, 0, m.seed + 4) * 8)), t.depth - 1 - n);
  RiverOptions river;
  river.width = 2 + (m.seed & 1);
  river.depth = 2;
  carve_river(t, path, river);
}
void span(Terrain& t) {
  int n = 0;
  SpanOptions options;
  options.max_span = 7;
  for (const BridgeSpan& b : bridge_spans(t, options)) {
    if (n >= 4) break;
    bool taken = false;
    for (const auto& [i, j] : span_tiles(b)) taken = taken || t.is_bridge(i, j);
    if (taken) continue;
    apply_bridge(t, b);
    n += 1;
  }
}
Terrain world(const MapSpec& m) {
  Terrain t = hills(m);
  sprinkle(t, m);
  soak(t, m);
  span(t);
  return load_terrain(save_terrain(t));
}
const char* boolean(bool b) { return b ? "true" : "false"; }

Tokens grid_op(const Tokens& in) {
  Terrain t = Terrain(spec_of(json::parse(s_of(in.at(0)))));
  Draw r = drawer(static_cast<std::uint32_t>(u(in.at(1))));
  const auto count = static_cast<int>(u(in.at(2)));
  std::vector<std::string> log;
  const int off = t.on_change([&](const TerrainChange& c) { log.push_back(joined(c.chunks) + ":" + joined(c.rect)); });
  for (int n = 0; n < count; n += 1) {
    const int a = draw_int(r, 11), i = draw_int(r, t.width), j = draw_int(r, t.depth), v = draw_int(r, 9) - 3;
    if (a == 0) t.set_height(i, j, v);
    else if (a == 1) t.set_type(i, j, v + 3);
    else if (a == 2) t.set_type(i, j, std::string_view(default_terrain_types()[static_cast<std::size_t>(v + 3)].name));
    else if (a == 3) t.set_flag(i, j, 1 << (v + 3) % 5, (i & 1) == 0);
    else if (a == 4) t.set_ramp(i, j, v < 0 ? std::nullopt : std::optional<int>(v % 4));
    else if (a == 5) t.set_water(i, j, v < 0 ? std::nullopt : std::optional<int>(v));
    else if (a == 6) t.set_deck(i, j, v < 0 ? std::nullopt : std::optional<int>(v), j & 1);
    else if (a == 7) {
      t.batch([&] {
        t.set_height(i, j, v + 1);
        t.batch([&] {
          if (t.inside(i + 1, j)) t.set_height(i + 1, j, v + 2);
        });
        if (t.inside(i, j + 1)) t.set_type(i, j + 1, 1);
      });
    } else if (a == 8) log.push_back(joined(t.take_dirty()));
    else if (a == 9) {
      TilePatch p = t.read(i, j, std::min(4, t.width - i), std::min(3, t.depth - j));
      p.height[0] = static_cast<std::int16_t>(v);
      p.water.back() = static_cast<std::int16_t>(v);
      t.write(p);
      log.push_back("v" + std::to_string(t.version()));
    } else {
      Terrain c = t.clone();
      c.set_height(i, j, v + 40);
      const auto near = neighbour(t, i, j, n & 3);
      log.push_back(std::to_string(c.version()) + "|" + std::to_string(t.version()) + "|" + (near ? joined(*near) : "x"));
    }
  }
  t.off_change(off);
  t.set_height(0, 0, 77);
  std::vector<double> out;
  for (int n = 0; n < count; n += 1) {
    const auto v = take<2>(r);
    const double x = (v[0] * 1.2 - 0.1) * t.width * t.tile_size, z = (v[1] * 1.2 - 0.1) * t.depth * t.tile_size;
    const SurfaceAt q = t.surface_at(x, z);
    const auto [i, j] = t.tile_at(x, z);
    const auto c = t.centre(i, j);
    const auto rect = t.chunk_rect(t.chunk_of(i, j));
    for (const double a : {t.height_at(x, z), double(q.i), double(q.j), q.ground, q.water.value_or(-1e9), q.deck.value_or(-1e9), double(q.type), c[0], c[1], c[2], double(t.water_depth(i, j)), t.is_ramp(i, j) ? 1.0 : 0.0, t.is_bridge(i, j) ? 1.0 : 0.0,
                           double(t.chunk_of(i, j)), double(rect[0]), double(rect[1]), double(rect[2]), double(rect[3])}) out.push_back(a);
  }
  const Terrain saved = load_terrain(save_terrain(t));
  std::string all;
  for (std::size_t n = 0; n < log.size(); n += 1) all += (n ? ";" : "") + log[n];
  Tokens result{sha_text(all)};
  add_tiles(result, saved);
  result.push_back(sha(out));
  result.push_back(u(hash_tiles(saved, 0, 0, saved.width, saved.depth)));
  result.push_back(u(hash_tiles(saved, -2, 3, 9, 9)));
  result.push_back(u(saved.version()));
  result.push_back(s(joined(t.take_dirty())));
  result.push_back(u(kRiver));
  std::string names;
  for (const TerrainType& x : default_terrain_table()->list()) names += (x.id ? ";" : "") + x.name + "|" + std::to_string(x.id) + "|" + boolean(x.buildable) + "|" + x.face + "|" + d(x.glow) + "|" + boolean(x.cycle) + "|" + std::string(name_of(x.texture));
  result.push_back(s(names));
  return result;
}

void face_row(std::vector<double>& o, const CliffFace& f) {
  for (const int x : {f.i, f.j, f.dir, f.low[0], f.low[1], f.high[0], f.high[1], f.drop}) o.push_back(x);
}
template <class T>
std::vector<double> faces_of(const T& list) {
  std::vector<double> o;
  for (const CliffFace& f : list) face_row(o, f);
  return o;
}
template <class T>
std::vector<double> sites_of(const T& list) {
  std::vector<double> o;
  for (const RampSite& x : list)
    for (const int v : {x.i, x.j, x.dir, x.from}) o.push_back(v);
  return o;
}

Tokens cliffs_op(const Tokens& in) {
  const MapSpec m = parse_map(in.at(0));
  Terrain t = hills(m);
  Draw r = drawer(static_cast<std::uint32_t>(u(in.at(1))));
  const auto rows = sites_of(ramp_sites(t));
  sprinkle(t, m);
  std::vector<double> out;
  for (unsigned long long n = 0; n < u(in.at(2)); n += 1) {
    const int i = draw_int(r, t.width), j = draw_int(r, t.depth), a = draw_int(r, 4);
    const auto f = draw_int(r, 2) == 0 ? cliff_face(t, i, j, a) : cliff_face(t, i, j, a, -9);
    for (const int x : corner_levels(t, i, j)) out.push_back(x);
    for (const int x : edge_levels(t, i, j, a)) out.push_back(x);
    out.push_back(meets(t, i, j, a) ? 1 : 0);
    out.push_back(can_ramp(t, i, j, a) ? 1 : 0);
    if (f) face_row(out, *f);
    else out.push_back(-1);
  }
  Tokens result{sha(rows), sha(out), sha(faces_of(cliff_faces(t))), sha(faces_of(cliff_faces(t, {3, 2, 20, 17}))), sha(sites_of(ramp_sites(t, {1, 1, 9, 12})))};
  add_tiles(result, t);
  return result;
}

void add_auto(Tokens& out, const AutoTiles& a) {
  for (const auto& x : a.masks) out.push_back(sha(x));
  for (const auto& x : a.applies) out.push_back(sha(x));
  out.push_back(sha(a.overlay));
  out.push_back(sha(a.variant));
}
Tokens autotile_op(const Tokens& in) {
  const MapSpec m = parse_map(in.at(0));
  Terrain t = world(m);
  Draw r = drawer(static_cast<std::uint32_t>(u(in.at(1))));
  AutoOptions base;
  base.seed = m.seed;
  AutoTiles a = load_auto(save_auto(auto_tile(t, base)));
  std::vector<double> out;
  const auto rules = autotile_rules();
  for (unsigned long long n = 0; n < u(in.at(2)); n += 1) {
    const int i = draw_int(r, t.width), j = draw_int(r, t.depth), which = draw_int(r, static_cast<int>(rules.size()));
    const AutoAt q = n & 1 ? a.at(i, j, which) : a.at(i, j, std::string_view(rules[static_cast<std::size_t>(which)].name));
    for (const int x : {q.mask, q.index, q.variant, q.applies ? 1 : 0}) out.push_back(x);
  }
  Tokens result;
  add_auto(result, a);
  result.push_back(sha(out));
  using Rule = AutoRule;
  const std::vector<Rule> custom_rules = {
      {"a", AutoShape::blob47, TileClass::any, Relation::same, {}, {}, false},
      {"b", AutoShape::blob47, TileClass::shallow, Relation::deep, {}, {}, true},
      {"c", AutoShape::cardinal16, TileClass::water, Relation::higher, {}, {}, false},
      {"d", AutoShape::blob47, TileClass::list, Relation::list, {"grass", "dirt", "nope"}, {"rock", "road", "nope"}, false},
      {"e", AutoShape::cardinal16, TileClass::any, Relation::land, {}, {}, true},
      {"f", AutoShape::blob47, TileClass::land, Relation::overlay, {}, {}, false},
  };
  AutoOptions other;
  other.rules = custom_rules;
  other.rect = std::array<int, 4>{4, 3, 40, 30};
  other.seed = 5;
  add_auto(result, auto_tile(t, other));
  result.push_back(u(static_cast<unsigned long long>(a.rule("shore"))));
  result.push_back(u(static_cast<unsigned long long>(a.rule("nope") + 1)));
  t.set_type(5, 5, std::string_view("road"));
  t.set_height(6, 5, 9);
  AutoOptions part = base;
  part.rect = std::array<int, 4>{3, 3, 9, 8};
  auto_tile_into(t, a, part);
  add_auto(result, a);
  std::vector<double> row;
  for (int x = 0; x < 256; x += 1)
    for (const int v : {reduce_blob(x), blob_index(x), cardinal_index(x)}) row.push_back(v);
  result.push_back(sha(row));
  result.push_back(s(joined(blob47())));
  return result;
}

std::string tile_rows(const std::optional<TileList>& x) {
  if (!x) return s("null");
  std::vector<double> o;
  for (const auto& [a, b] : *x) {
    o.push_back(a);
    o.push_back(b);
  }
  return sha(o);
}
std::vector<double> body_rows(const Terrain& t) {
  std::vector<double> o;
  for (const WaterBody& b : water_bodies(t))
    for (const int v : {b.level, b.tiles, b.rect[0], b.rect[1], b.rect[2], b.rect[3], b.deep, b.at[0], b.at[1]}) o.push_back(v);
  return o;
}
Tokens water_op(const Tokens& in) {
  const MapSpec m = parse_map(in.at(0));
  Terrain t = hills(m);
  Tokens out;
  const std::size_t low = lowest(t);
  const int i = static_cast<int>(low) % t.width, j = static_cast<int>(low) / t.width, lv = t.height[low];
  FloodOptions few, closed;
  few.max = 3;
  closed.edges = false;
  out.push_back(tile_rows(flood_water(t, i, j, lv + 3, few)));
  out.push_back(tile_rows(flood_water(t, i, j, lv + 9, closed)));
  out.push_back(tile_rows(flood_water(t, i, j, lv)));
  out.push_back(tile_rows(flood_water(t, -1, 0, 5)));
  out.push_back(tile_rows(flood_water(t, i, j, lv + 2)));
  soak(t, m);
  const TileList bend{{1, 1}, {2, 1}, {3, 2}, {4, 2}, {5, 3}};
  RiverOptions river;
  river.width = 3;
  river.depth = 1;
  const auto levels = carve_river(t, bend, river);
  std::vector<std::uint8_t> classes(t.type.size());
  for (std::size_t k = 0; k < classes.size(); k += 1) classes[k] = static_cast<std::uint8_t>(water_class(t, static_cast<int>(k) % t.width, static_cast<int>(k) / t.width));
  out.push_back(s(joined(levels)));
  out.push_back(sha(body_rows(t)));
  out.push_back(sha(classes));
  add_tiles(out, t);
  out.push_back(u(t.version()));
  out.push_back(u(static_cast<unsigned long long>(drain(t, lv + 2))));
  out.push_back(sha(body_rows(t)));
  out.push_back(u(static_cast<unsigned long long>(drain(t))));
  out.push_back(sha(t.water));
  return out;
}

std::vector<double> span_rows(const std::vector<BridgeSpan>& list) {
  std::vector<double> o;
  for (const BridgeSpan& b : list)
    for (const double v : {double(b.from[0]), double(b.from[1]), double(b.to[0]), double(b.to[1]), double(b.axis), double(b.length), double(b.level), b.over_water ? 1.0 : 0.0, double(b.deep), b.joins ? 1.0 : 0.0, b.score}) o.push_back(v);
  return o;
}
Tokens bridges_op(const Tokens& in) {
  const MapSpec m = parse_map(in.at(0));
  Terrain t = hills(m);
  sprinkle(t, m);
  soak(t, m);
  std::vector<std::int32_t> label(static_cast<std::size_t>(t.width * t.depth));
  for (std::size_t k = 0; k < label.size(); k += 1) label[k] = (static_cast<int>(k) % t.width) / 9;
  const auto prefer = [](int i, int j) { return hash2(i, j, 11) < 0.5; };
  const auto a = bridge_spans(t);
  SpanOptions second;
  second.max_span = 4;
  second.min_span = 2;
  second.prefer = prefer;
  second.regions = label;
  SpanOptions third;
  third.prefer = prefer;
  third.preferred_only = true;
  Tokens out{sha(span_rows(a)), sha(span_rows(bridge_spans(t, second))), sha(span_rows(bridge_spans(t, third)))};
  for (std::size_t n = 0; n < std::min<std::size_t>(a.size(), u(in.at(1))); n += 1) {
    const BridgePlacement p = bridge_placement(t, a[n]), q = bridge_placement(t, a[n], 1.25, 2);
    std::vector<double> row;
    for (const double v : {p.pos[0], p.pos[1], p.pos[2], p.yaw, p.length, p.width, double(p.level), q.pos[0], q.pos[1], q.pos[2], q.yaw, q.length, q.width}) row.push_back(v);
    for (const auto& [i, j] : span_tiles(a[n])) {
      row.push_back(i);
      row.push_back(j);
    }
    out.push_back(sha(row));
  }
  if (!a.empty()) {
    apply_bridge(t, a[0]);
    add_tiles(out, t);
    remove_bridge(t, a[0]);
    add_tiles(out, t);
  }
  return out;
}

void solid_rows(std::vector<double>& o, const std::vector<Collider>& list) {
  for (const Collider& c : list)
    for (const double v : {c.solid.c[0], c.solid.c[1], c.solid.c[2], c.solid.h[0], c.solid.h[1], c.solid.h[2], c.solid.yaw, c.solid.lo, double(c.mat)}) o.push_back(v);
}
std::vector<double> chunk_rows(const std::vector<ChunkColliders>& list) {
  std::vector<double> o;
  for (const ChunkColliders& c : list) {
    o.push_back(c.chunk);
    o.push_back(c.version);
    solid_rows(o, c.boxes);
    o.push_back(-7);
    solid_rows(o, c.wedges);
    o.push_back(-8);
  }
  return o;
}
Tokens colliders_op(const Tokens& in) {
  Terrain t = world(parse_map(in.at(0)));
  Draw r = drawer(static_cast<std::uint32_t>(u(in.at(1))));
  const TerrainColliders a = terrain_colliders(t);
  ColliderOptions no_decks, thick;
  no_decks.decks = false;
  no_decks.floor = -4;
  thick.deck_thickness = 0.6;
  std::vector<ChunkColliders> saved;
  for (const ChunkColliders& c : a.chunks) saved.push_back(load_colliders(save_colliders(c)));
  Tokens out{sha(chunk_rows(saved)), sha(chunk_rows(terrain_colliders(t, no_decks).chunks)), sha(chunk_rows(terrain_colliders(t, thick).chunks)), u(a.boxes.size()), u(a.wedges.size())};
  std::map<int, ChunkColliders> cache;
  std::vector<double> near;
  for (unsigned long long n = 0; n < u(in.at(2)); n += 1) {
    const auto v = take<3>(r);
    const double x = v[0] * t.width * t.tile_size, z = v[1] * t.depth * t.tile_size, rad = v[2] * 30;
    const NearColliders q = colliders_near(t, x, z, rad, &cache);
    near.push_back(x);
    near.push_back(z);
    solid_rows(near, q.boxes);
    near.push_back(-7);
    solid_rows(near, q.wedges);
    if (n == 3) t.set_height(2, 2, 40);
  }
  out.push_back(sha(near));
  out.push_back(u(cache.size()));
  out.push_back(sha(std::vector<double>(kRampYaw.begin(), kRampYaw.end())));
  out.push_back(sha(chunk_rows({chunk_colliders(t, 0)})));
  return out;
}

Tokens path_op(const Tokens& in) {
  Terrain t = world(parse_map(in.at(0)));
  Tokens out;
  std::vector<std::uint8_t> blocked(static_cast<std::size_t>(t.width * t.depth));
  for (std::size_t k = 0; k < blocked.size(); k += 1) blocked[k] = hash2(static_cast<double>(k), 1, 4) < 0.03 ? 1 : 0;
  for (const MoveClass move : {MoveClass::ground, MoveClass::large, MoveClass::hover, MoveClass::amphibious}) {
    PathOptions a, b, c;
    a.move_class = b.move_class = c.move_class = move;
    b.blocked = blocked;
    b.ford = 2.5;
    b.bridge = 3;
    c.blocked_at = [](int i, int j) { return (i ^ j) % 11 == 0; };
    c.costs = {{"grass", 1.4}, {"rock", 0}, {"sand", 300}};
    for (const PathOptions* o : {&a, &b, &c}) {
      const PathGrid g = load_path_grid(save_path_grid(build_path_grid(t, *o)));
      const Regions q = regions(g);
      for (const std::string& x : {sha(g.cost), sha(g.links), sha(g.level), u(g.version), sha(q.label), u(static_cast<unsigned long long>(q.count)), s(joined(q.sizes)), sha(clearance(g))}) out.push_back(x);
      unsigned long long n = 0;
      for (int j = -1; j <= t.depth; j += 7)
        for (int i = -1; i <= t.width; i += 5) n += (g.passable(i, j) ? 1 : 0) + (g.linked(i, j, (i + j + 16) & 7) ? 2 : 0);
      out.push_back(u(n));
    }
  }
  return out;
}

Tokens flow_op(const Tokens& in) {
  Terrain t = world(parse_map(in.at(0)));
  Draw r = drawer(static_cast<std::uint32_t>(u(in.at(1))));
  const PathGrid g = build_path_grid(t);
  Tokens out;
  std::vector<double> steers;
  std::vector<std::uint8_t> within(g.cost.size());
  for (std::size_t k = 0; k < within.size(); k += 1) within[k] = static_cast<int>(k) % t.width < t.width - 9 ? 1 : 0;
  FlowField into;
  bool have = false;
  for (int n = 0; n < 6; n += 1) {
    const int a = draw_int(r, t.width), b = draw_int(r, t.depth), c = draw_int(r, t.width), e = draw_int(r, t.depth);
    const std::vector<int> goals = n % 2 ? std::vector<int>{b * t.width + a, e * t.width + c, -4, static_cast<int>(g.cost.size()) + 1, b * t.width + a} : std::vector<int>{b * t.width + a, e * t.width + c};
    FlowOptions o;
    if (have) o.into = &into;
    if (n % 3 == 1) o.within = within;
    if (n % 3 == 2) o.max_dist = 200;
    FlowField f = load_flow(save_flow(flow_field(g, goals, o)));
    out.push_back(sha(f.dist));
    out.push_back(sha(f.dir));
    out.push_back(s(joined(f.goals)));
    out.push_back(u(static_cast<unsigned long long>(f.reached)));
    std::vector<double> row;
    for (const auto& p : follow_field(f, c, e)) row.insert(row.end(), p.begin(), p.end());
    row.push_back(-1);
    for (const auto& p : follow_field(f, a, b, 3)) row.insert(row.end(), p.begin(), p.end());
    out.push_back(sha(row));
    for (unsigned long long q = 0; q < u(in.at(2)); q += 1) {
      const auto v = take<2>(r);
      const auto st = steer(f, (v[0] * 1.2 - 0.1) * t.width * t.tile_size, (v[1] * 1.2 - 0.1) * t.depth * t.tile_size, t.tile_size);
      steers.push_back(st[0]);
      steers.push_back(st[1]);
    }
    into = std::move(f);
    have = true;
  }
  FlowCache cache(2);
  std::vector<std::string> log;
  for (const int key : {1, 2, 1, 3, 2, 3, 3, 4}) {
    const auto f = cache.get("k" + std::to_string(key), [&](FlowField* spare) {
      FlowOptions o;
      o.into = spare;
      const int goal = key * 7;
      return flow_field(g, std::span<const int>(&goal, 1), o);
    });
    for (const int x : {f->reached, cache.has("k1") ? 1 : 0, cache.size(), cache.hits(), cache.misses()}) log.push_back(std::to_string(x));
  }
  cache.clear();
  std::string text;
  for (std::size_t n = 0; n < log.size(); n += 1) text += (n ? "," : "") + log[n];
  out.push_back(sha(steers));
  out.push_back(s(text));
  out.push_back(u(static_cast<unsigned long long>(cache.size())));
  out.push_back(u(kGoal));
  out.push_back(u(kUnreached));
  return out;
}

void sector_nodes(Tokens& out, const SectorGraph& h) {
  std::vector<double> nodes, edges;
  for (const SectorNode& n : h.nodes()) {
    nodes.push_back(n.k);
    nodes.push_back(n.sector);
  }
  for (const auto& e : h.edges()) {
    for (const auto& [to, c] : e) {
      edges.push_back(to);
      edges.push_back(c);
    }
    edges.push_back(-1);
  }
  out.push_back(u(static_cast<unsigned long long>(h.sectors_x())));
  out.push_back(u(static_cast<unsigned long long>(h.sectors_z())));
  out.push_back(sha(nodes));
  out.push_back(sha(edges));
  out.push_back(u(static_cast<unsigned long long>(h.stats().nodes)));
  out.push_back(u(static_cast<unsigned long long>(h.stats().edges)));
}
Tokens sectors_op(const Tokens& in) {
  Terrain t = world(parse_map(in.at(0)));
  Draw r = drawer(static_cast<std::uint32_t>(u(in.at(1))));
  Tokens out;
  struct Row {
    int size, spacing;
    MoveClass move;
  };
  for (const Row& row : {Row{16, 5, MoveClass::ground}, Row{8, 3, MoveClass::hover}, Row{32, 7, MoveClass::large}}) {
    PathOptions po;
    po.move_class = row.move;
    auto g = std::make_shared<const PathGrid>(build_path_grid(t, po));
    SectorGraph h(g, row.size, row.spacing);
    sector_nodes(out, h);
    std::vector<double> log, rects;
    for (unsigned long long n = 0; n < u(in.at(2)); n += 1) {
      const int a = draw_int(r, t.width), b = draw_int(r, t.depth), c = draw_int(r, t.width), e = draw_int(r, t.depth);
      const auto q = h.route({a, b}, {c, e});
      log.push_back(q ? q->cost : -1);
      if (q) {
        for (const int x : q->sectors) log.push_back(x);
        log.push_back(-2);
        for (const int x : q->nodes) log.push_back(x);
        log.push_back(-3);
      }
      if (q && n % 9 == 0) {
        const auto wide = h.corridor(*q, 1);
        FlowOptions o;
        o.within = wide;
        const int goal = e * t.width + c;
        const FlowField f = flow_field(*g, std::span<const int>(&goal, 1), o);
        out.push_back(sha(h.corridor(*q, static_cast<int>(n % 2))));
        out.push_back(sha(f.dist));
      }
      rects.push_back(h.sector_of(a, b));
      for (const int x : h.sector_rect(h.sector_of(c, e))) rects.push_back(x);
    }
    out.push_back(sha(log));
    out.push_back(sha(rects));
    auto cost = g->cost;
    std::fill(cost.begin(), cost.begin() + 30, std::uint8_t{1});
    h.refresh(std::make_shared<const PathGrid>(path_grid_of(g->width, g->depth, cost, g->links, row.move, g->level)));
    sector_nodes(out, h);
    const auto last = h.route({0, 0}, {t.width - 1, t.depth - 1});
    std::vector<double> ends{-5};
    if (last) ends.assign(last->nodes.begin(), last->nodes.end());
    out.push_back(sha(ends));
  }
  return out;
}

}  // namespace

void add_terrain_ops(Table& table) {
  table["terrain.grid"] = grid_op;
  table["terrain.cliffs"] = cliffs_op;
  table["terrain.autotile"] = autotile_op;
  table["terrain.water"] = water_op;
  table["terrain.bridges"] = bridges_op;
  table["terrain.colliders"] = colliders_op;
  table["terrain.path"] = path_op;
  table["terrain.flow"] = flow_op;
  table["terrain.sectors"] = sectors_op;
}

}  // namespace keel::vectors
