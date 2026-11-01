// The ops behind packages/terrain: vectors/tools/terrain-ops.ts, op for op. Terrains go through save and load where they're made.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "keel/js_number.hpp"
#include "keel/json.hpp"
#include "keel/sha256.hpp"
#include "keel/noise.hpp"
#include "keel/terrain.hpp"
#include "keel/terrain_autotile.hpp"
#include "keel/terrain_cliffs.hpp"
#include "keel/terrain_colliders.hpp"
#include "keel/terrain_ground.hpp"
#include "keel/terrain_palette.hpp"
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

const std::vector<GroundPaletteOptions>& palettes() {
  static const std::vector<GroundPaletteOptions> list = [] {
    std::vector<GroundPaletteOptions> o(4);
    o[1].ramp_length = 6;
    o[1].biome = {12, 0.9, 1.05};
    o[2].water_hue = 190;
    o[2].water_chroma = 0.06;
    o[3].materials = Materials{{"reed", {{0.3, 0.7}, 0.1, 100}}, {"wood", {{0.2, 0.6}, 0.05, 40}}};
    return o;
  }();
  return list;
}
const std::vector<SurfaceBiome>& biomes3() {
  static const std::vector<SurfaceBiome> list = [] {
    std::vector<SurfaceBiome> b(3);
    b[0].name = "meadow";
    b[1].name = "savanna";
    b[1].tint = Tint{-14, 0.8, 1.03};
    PartColour dry;
    dry.C = 0.09;
    dry.h = 95;
    b[1].colours = std::vector<std::pair<std::string, PartColour>>{{"grass", dry}};
    b[1].decals = std::vector<std::pair<DecalKind, double>>{{DecalKind::flowers, 0}, {DecalKind::tufts, 1.4}};
    b[1].petals = std::vector<double>{30, 70};
    b[2].name = "bog";
    b[2].tint = Tint{std::nullopt, std::nullopt, 0.85};
    b[2].decals = std::vector<std::pair<DecalKind, double>>{{DecalKind::pebbles, 0.2}};
    return b;
  }();
  return list;
}
std::vector<SurfaceBiome> plain_biome() {
  SurfaceBiome b;
  b.name = "plain";
  return {b};
}
std::vector<GroundExtra> house() {
  std::vector<GroundExtra> e(3);
  e[0].c = {9, 3, 8};
  e[0].h = {2, 1.5, 3};
  e[0].yaw = 0.3;
  e[0].mat = "plaster";
  e[1].c = {9, 5.2, 8};
  e[1].h = {2.2, 0.7, 3.2};
  e[1].yaw = 0.3;
  e[1].wedge = true;
  e[1].lo = 0.2;
  e[1].mat = "roof";
  e[2].c = {14, 1, 5};
  e[2].h = {1, 1, 1};
  e[2].wedge = true;
  e[2].mat = "stone";
  return e;
}
std::vector<std::uint8_t> biome_of(const Terrain& t, const MapSpec& m) {
  std::vector<std::uint8_t> b(t.height.size());
  for (std::size_t k = 0; k < b.size(); k += 1) b[k] = static_cast<std::uint8_t>(std::floor(vnoise2(static_cast<double>(static_cast<int>(k) % t.width) * 0.07, std::floor(static_cast<double>(k) / t.width) * 0.07, m.seed + 9) * 3));
  return b;
}
std::vector<std::uint8_t> light_of(const Terrain& t, const MapSpec& m) {
  std::vector<std::uint8_t> b(t.height.size());
  for (std::size_t k = 0; k < b.size(); k += 1) b[k] = static_cast<std::uint8_t>(std::floor(vnoise2(static_cast<double>(static_cast<int>(k) % t.width) * 0.2, std::floor(static_cast<double>(k) / t.width) * 0.2, m.seed + 10) * 255));
  return b;
}
std::vector<GroundSurface> surfaces_of(const Terrain& t, const MapSpec& m) {
  std::vector<GroundSurface> o(4);
  o[0].biomes = biomes3();
  o[0].biome = biome_of(t, m);
  o[1].biomes = biomes3();
  o[1].biome = o[0].biome;
  o[1].light = light_of(t, m);
  o[1].blend = {0.4, 0.12, 2, 0.3, 0.2, 0.6, 3};
  o[1].macro = {40, 0.25, 0.4};
  o[1].ao = 0.4;
  o[1].ao_reach = 0.35;
  o[1].height_shade = 0.03;
  o[1].decals = true;
  o[1].variants = 3;
  o[2].biomes = plain_biome();
  o[2].decals = false;
  o[2].variants = 1;
  o[2].ao = 0;
  o[3].blend.warp = 0;
  o[3].blend.rim = 0;
  o[3].blend.dither = 0;
  for (GroundSurface& x : o) x = ground_surface(std::move(x));
  return o;
}
std::vector<std::string> palette_row(const GroundPalette& p) {
  std::vector<double> flat;
  for (const RGB& c : p.colours) flat.insert(flat.end(), c.begin(), c.end());
  std::string ramps, cycles;
  for (const auto& [name, r] : p.ramps) ramps += (ramps.empty() ? "" : ";") + name + ":" + std::to_string(r[0]) + "," + std::to_string(r[1]);
  for (const CycleRange& c : p.cycles) cycles += (cycles.empty() ? "" : ";") + c.name + "," + std::to_string(c.base) + "," + std::to_string(c.length) + "," + js::number_text(c.speed);
  return {sha(flat), sha_text(ramps), s(cycles), s(p.key)};
}
void append(Tokens& out, const std::vector<std::string>& row) { out.insert(out.end(), row.begin(), row.end()); }

Tokens palette_op(const Tokens& in) {
  const MapSpec m = parse_map(in.at(0));
  Terrain t = world(m);
  Tokens out;
  const TerrainTable& types = *t.types;
  const std::vector<SurfaceBiome>& B = biomes3();
  for (const GroundPaletteOptions& o : palettes()) append(out, palette_row(ground_palette(types, o)));
  for (const GroundPaletteOptions& o : palettes())
    for (const char* name : {"spring", "summer", "autumn", "winter"}) {
      SurfacePaletteOptions so;
      static_cast<GroundPaletteOptions&>(so) = o;
      so.season = season(name);
      append(out, palette_row(surface_palette(types, B, so)));
      out.push_back(s(surface_layout_key(types, B, o)));
    }
  GroundPaletteOptions six;
  six.ramp_length = 6;
  append(out, palette_row(season_palette(types, std::span<const SurfaceBiome>(B).first(2), season("winter"), six)));
  out.push_back(s(hash_text("k\xc3\xa9" "el \xf0\x9f\x8c\xb3 ground")));
  SurfacePaletteOptions so;
  if (shared_surface_palette(t.types, B, so) != shared_surface_palette(t.types, B, so)) throw std::runtime_error("one palette for one set of arguments");
  for (const GroundSurface& x : surfaces_of(t, m)) {
    out.push_back(s(x.key));
    out.push_back(s(surface_key(x)));
    out.push_back(u(hash_biome(t, x.biome, 3, 2, 30, 20, x.light)));
    out.push_back(u(hash_biome(t, x.biome, -4, -4, 900, 900)));
  }
  std::vector<double> rows;
  const std::vector<double> weights{3, 1, 0.5};
  for (const int seed : {0, 7, -41, 2147483000})
    for (const int n : {1, 2, 3, 4, 5})
      for (int j = -3; j < 12; j += 1)
        for (int i = -3; i < 12; i += 1) {
          rows.push_back(tile_variant(i, j, seed, n));
          rows.push_back(tile_variant(i, j, seed, n, &weights));
        }
  out.push_back(sha(rows));
  return out;
}

std::vector<std::uint8_t> atlas(int w, int h, bool wide) {
  std::vector<std::uint8_t> rgba(static_cast<std::size_t>(w * h * 4));
  for (int y = 0; y < h; y += 1)
    for (int x = 0; x < w; x += 1) {
      const auto o = static_cast<std::size_t>(y * w + x) * 4;
      rgba[o] = static_cast<std::uint8_t>(std::floor(hash2(x, y, 5) * (wide ? 32 : 6)) * (wide ? 8 : 40));
      rgba[o + 1] = static_cast<std::uint8_t>(std::floor(hash2(x, y, 6) * (wide ? 32 : 5)) * (wide ? 8 : 50));
      rgba[o + 2] = 30;
      rgba[o + 3] = hash2(x, y, 7) < 0.1 ? 0 : 255;
    }
  return rgba;
}
TilesetLayout layout_of(const std::string& name) { return name == "blob47" ? TilesetLayout::blob47 : name == "wang16" ? TilesetLayout::wang16 : TilesetLayout::rpgmaker_a2; }
std::shared_ptr<const Tileset> make_tileset(const std::string& name, bool wide) {
  TilesetRules rules;
  rules.id = "t" + name;
  rules.layout = layout_of(name);
  rules.tile = 8;
  TilesetMaterial a, b;
  a.type = "grass";
  a.variants = 2;
  b.type = "dirt";
  b.at = {0, 6};
  b.over = "grass";
  rules.materials = {a, b};
  const auto rgba = atlas(256, 128, wide);
  return std::make_shared<const Tileset>(import_tileset({256, 128, rgba}, rules));
}
Tokens tileset_op(const Tokens& in) {
  Tokens out;
  std::vector<double> rows;
  for (int k = 0; k < 256; k += 1) rows.push_back(wang_index(k));
  for (int k = 0; k < 64; k += 1) {
    const auto q = a2_quarter(k & 3, (k & 4) != 0, (k & 8) != 0, (k & 16) != 0);
    rows.push_back(q[0]);
    rows.push_back(q[1]);
  }
  out.push_back(sha(rows));
  const std::string kind = s_of(in.at(0));
  const auto base = ground_palette(TerrainTable(default_terrain_types()));
  for (const bool wide : {false, true}) {
    const auto x = make_tileset(kind, wide);
    std::vector<double> flat;
    for (const RGB& c : x->colours) flat.insert(flat.end(), c.begin(), c.end());
    std::string names;
    for (const std::string& n : x->materials) names += (names.empty() ? "" : ",") + n;
    out.push_back(u(static_cast<unsigned long long>(x->colours.size())));
    out.push_back(sha(flat));
    out.push_back(s(x->ramp));
    out.push_back(s(names));
    append(out, palette_row(tileset_palette(base, *x)));
    std::vector<double> list;
    for (const std::string& type : x->materials)
      for (int mask = 0; mask < 256; mask += 5)
        for (const int v : {0, 1, -3}) {
          const auto tile = x->tile_for(type, mask, v);
          if (tile.empty()) list.push_back(-1);
          list.insert(list.end(), tile.begin(), tile.end());
        }
    out.push_back(sha(list));
    out.push_back(u(x->tile_for("nope", 0).empty() ? 1 : 0));
  }
  return out;
}

Tokens shader_op(const Tokens& in) {
  const MapSpec m = parse_map(in.at(0));
  Terrain t = world(m);
  Draw r = drawer(static_cast<std::uint32_t>(u(in.at(1))));
  std::vector<double> out;
  const auto top = [&](int i, int j) {
    const auto c = corner_levels(t, i, j);
    return std::max({c[0], c[1], c[2], c[3]});
  };
  const auto one = plain_biome();
  const std::array<GroundPalette, 4> pals{surface_palette(*t.types, biomes3()), surface_palette(*t.types, biomes3()), surface_palette(*t.types, one), surface_palette(*t.types, {})};
  const auto list = surfaces_of(t, m);
  for (std::size_t n = 0; n < list.size(); n += 1) {
    const std::array<int, 2> origin = n % 2 ? std::array<int, 2>{3, 2} : std::array<int, 2>{0, 0};
    SurfaceShaderInput si;
    si.terrain = &t;
    si.surface = &list[n];
    si.palette = &pals[n];
    si.origin = origin;
    si.seed = m.seed;
    si.k = 6;
    si.top_of = top;
    si.texture = [](TextureKind tex, double x, double z, double y) { return static_cast<int>(tex) * 0.01 + std::fmod(x * 0.1 + z * 0.2 + y * 0.3, 0.2); };
    SurfaceShader sh(std::move(si));
    SurfaceTexel o;
    for (unsigned long long q = 0; q < u(in.at(2)); q += 1) {
      const int i = draw_int(r, t.width), j = draw_int(r, t.depth), kk = t.index(i, j);
      const double x = (i + origin[0] + r()) * t.tile_size, z = (j + origin[1] + r()) * t.tile_size, y = r() * 8, gx = std::floor(r() * 4000) - 2000, gy = std::floor(r() * 4000) - 2000, light = r();
      sh.top(kk, x, y, z, gx, gy, light, o);
      const Ramp side = sh.side(kk, t.type[static_cast<std::size_t>(kk)], x, z, gx, gy);
      const MaterialAt at = sh.material_at(x, z, gx, gy);
      for (const double v : {static_cast<double>(o.base), static_cast<double>(o.len), o.tv, o.exact ? 1.0 : 0.0, static_cast<double>(o.material), static_cast<double>(o.biome), static_cast<double>(side[0]), static_cast<double>(side[1]), sh.light_at(x, z), static_cast<double>(at.type), static_cast<double>(at.biome)}) out.push_back(v);
    }
    const MaterialAt off = sh.material_at(-500, -500, 1, 1);
    out.push_back(off.type);
    out.push_back(off.biome);
  }
  return {sha(out)};
}

struct Config {
  GroundStyle style;
  const GroundSurface* surface = nullptr;
  const GroundPalette* palette = nullptr;
  GroundView view;
  std::vector<GroundExtra> extras;
  std::array<int, 2> origin{0, 0};
  std::optional<std::array<int, 4>> rect;
};
struct Configs {
  std::vector<GroundSurface> S;
  GroundPalette plain, full, one, none, tiled;
  std::vector<Config> list;
  Configs(const Terrain& t, const MapSpec& m) : S(surfaces_of(t, m)), plain(ground_palette(*t.types)), full(surface_palette(*t.types, biomes3())), one(surface_palette(*t.types, plain_biome())), none(surface_palette(*t.types, {})) {
    const auto ts = make_tileset("blob47", false);
    tiled = tileset_palette(plain, *ts);
    GroundStyle pixel, s2, voxel3, voxel, s8, custom;
    s2.screen = 2;
    s2.dither = 0.5;
    s2.outline = 1;
    s2.gap = 0.3;
    s2.decks = false;
    voxel3.name = GroundStyleName::voxel;
    voxel3.voxels = 3;
    voxel.name = GroundStyleName::voxel;
    s8.screen = 8;
    custom.name = GroundStyleName::custom;
    custom.id = "paint";
    custom.paint = [](const TexelInfo& x) -> std::optional<PaintAnswer> {
      if (x.kind == TexelKind::top && x.tile % 3 == 0) return PaintAnswer{"glass", (x.tile % 7) / 7.0};
      if (x.kind == TexelKind::extra) return PaintAnswer{"stone", 0.5};
      return std::nullopt;
    };
    list = {
        {pixel, nullptr, &plain, {0.6, 0.7, 6}, {}, {0, 0}, std::nullopt},
        {pixel, &S[0], &full, {-0.4, 0.6, 8}, house(), {0, 0}, std::nullopt},
        {voxel3, &S[1], &full, {0, 0.9, 4}, {}, {0, 0}, std::nullopt},
        {s2, &S[2], &one, {1.2, 0.5, 5}, {}, {0, 0}, std::nullopt},
        {voxel, nullptr, &plain, {2.2, 0.65, 5}, house(), {0, 0}, std::nullopt},
        {s8, nullptr, &plain, {0.6, 0.7, 3}, {}, {0, 0}, std::nullopt},
        {custom, nullptr, &plain, {0.1, 0.8, 4}, house(), {0, 0}, std::nullopt},
        {tileset_style(ts, t), nullptr, &tiled, {0.3, 0.7, 8}, {}, {0, 0}, std::nullopt},
        {pixel, &S[3], &none, {0.6, 0.7, 6}, {}, {5, 7}, std::array<int, 4>{2, 3, 10, 9}},
    };
  }
};
ChunkBakeInput input_of(const Terrain& t, const AutoTiles& a, const Config& g, int c, int seed) {
  ChunkBakeInput in;
  in.terrain = &t;
  in.auto_tiles = &a;
  in.chunk = c;
  in.view = g.view;
  in.palette = g.palette;
  in.style = &g.style;
  in.extras = g.extras;
  in.seed = seed;
  in.surface = g.surface;
  in.origin = g.origin;
  in.rect = g.rect;
  return in;
}
std::vector<std::string> layer_row(const GroundLayer& L) {
  return {u(static_cast<unsigned long long>(L.w)), u(static_cast<unsigned long long>(L.h)), d(L.gx0), d(L.gy0), d(L.depth_ref), d(L.depth_step), sha(L.data()), u(static_cast<unsigned long long>(L.stats.faces)), u(static_cast<unsigned long long>(L.stats.texels)), u(static_cast<unsigned long long>(L.stats.covered))};
}
std::vector<double> axes_row(const GroundView& v, const Terrain& t, int c) {
  const ViewAxes a = view_axes(v);
  std::vector<double> o;
  for (const V3* p : {&a.right, &a.up, &a.forward}) o.insert(o.end(), p->begin(), p->end());
  for (const double x : {a.k, a.sy, a.cy, a.sp, a.cp}) o.push_back(x);
  const V3 p{3.5, 2.25, -7};
  const auto g = global_pixel(a, p);
  o.insert(o.end(), g.begin(), g.end());
  o.push_back(ground_depth(a, 3.5, -7));
  const V3 s0 = sprite_position(a, p), s1 = sprite_position(a, p, 1.5);
  o.insert(o.end(), s0.begin(), s0.end());
  o.insert(o.end(), s1.begin(), s1.end());
  for (const double x : {footprint_toward(a, 2, 3), footprint_toward(a, 2, 3, 0.7), depth_ref_of(t, c, a), depth_step_of(t)}) o.push_back(x);
  return o;
}
Tokens ground_op(const Tokens& in) {
  const MapSpec m = parse_map(in.at(0));
  Terrain t = world(m);
  AutoOptions ao;
  ao.seed = m.seed;
  const AutoTiles a = auto_tile(t, ao);
  const int c = static_cast<int>(u(in.at(1)));
  Configs configs(t, m);
  Tokens out;
  for (const Config& g : configs.list) {
    const GroundLayer L = load_layer(save_layer(bake_chunk(input_of(t, a, g, c, m.seed))));
    ComposeOptions co;
    co.width = 300;
    co.height = 200;
    co.gx = std::floor(L.gx0) + 10;
    co.gy = std::floor(L.gy0) + 6;
    co.time = 1.7;
    co.clear = {9, 8, 7};
    const GroundLayer* one = &L;
    const Composed P = compose_ground(std::span<const GroundLayer* const>(&one, 1), *g.palette, co);
    out.push_back(s(ground_style_key(g.style)));
    out.push_back(sha(axes_row(g.view, t, c)));
    append(out, layer_row(L));
    out.push_back(sha(P.rgba));
    out.push_back(sha(P.depth));
    out.push_back(sha(P.index));
  }
  return out;
}
// One part at a time, in steps, then put together: the same bytes as the whole, or this fails against the TypeScript's whole.
Tokens ground_parts_op(const Tokens& in) {
  const MapSpec m = parse_map(in.at(0));
  Terrain t = world(m);
  AutoOptions ao;
  ao.seed = m.seed;
  const AutoTiles a = auto_tile(t, ao);
  Configs configs(t, m);
  Config g = configs.list[1];
  g.view.pixels_per_metre = 5;
  ChunkBakeInput base = input_of(t, a, g, static_cast<int>(u(in.at(1))), m.seed);
  base.key = "parts";
  ChunkBakeJob job(base);
  double progress = 0;
  while (!job.step(7)) {
    if (job.progress() <= progress) throw std::runtime_error("a step moved nothing");
    progress = job.progress();
  }
  const GroundLayer whole = job.result();
  if (shared_ground_layer(base) != shared_ground_layer(base)) throw std::runtime_error("one layer for one key");
  auto put = whole.data();
  std::fill(put.begin(), put.end(), std::uint8_t{0});
  std::vector<std::uint8_t> kinds(9, 0);
  for (const std::uint32_t id : whole.parts.ids) {
    ChunkBakeInput one = base;
    one.only = id;
    const GroundLayer L = bake_chunk(one);
    if (L.w != whole.w || L.h != whole.h || L.parts.ids.size() != 1 || L.parts.ids[0] != id) throw std::runtime_error("a part alone is not that part: " + whole.parts.path(id));
    for (std::size_t o = 0; o < put.size(); o += 1) put[o] |= L.data()[o];
    kinds[static_cast<std::size_t>(kind_of_part(id))] = 1;
  }
  if (!kinds[static_cast<std::size_t>(PartKind::top)]) throw std::runtime_error("no tops");
  std::vector<std::string> row = layer_row(whole);
  row[6] = sha(put);
  Tokens out{u(job.done() ? 1 : 0), d(job.progress())};
  append(out, row);
  return out;
}

Tokens baker_op(const Tokens& in) {
  const MapSpec m = parse_map(in.at(0));
  Terrain t = world(m);
  auto surface = std::make_shared<const GroundSurface>(surfaces_of(t, m)[0]);
  auto palette = std::make_shared<const GroundPalette>(surface_palette(*t.types, biomes3()));
  const double ts = t.tile_size;
  GroundStyle style;
  Tokens out;
  const auto extras = [](int c) { return c == 0 ? house() : std::vector<GroundExtra>{}; };
  GroundBakerOptions o;
  o.terrain = &t;
  o.palette = palette;
  o.style = style;
  o.surface = surface;
  o.seed = m.seed;
  o.floor = 2;
  o.keep_scales = 1;
  o.extras = extras;
  o.extras_key = [extras](int c) { const auto e = extras(c); return extras_hash(e); };
  GroundBaker baker(std::move(o));
  const auto view = [&](double k) {
    PlanView v;
    v.yaw = 0.5;
    v.pitch = 0.7;
    v.pixels_per_metre = k;
    v.center = {t.width * ts / 2, 0, t.depth * ts / 2};
    v.width = 200;
    v.height = 150;
    return v;
  };
  const auto row = [&] {
    const BakerStats st = baker.stats();
    std::string keys;
    std::vector<double> bytes;
    bool first = true;
    for (const LayerToDraw& l : baker.layers()) {
      keys += (first ? "" : ";") + l.key + "!" + std::to_string(l.chunk) + "!" + js::number_text(l.k) + "!" + std::to_string(l.layer->w);
      first = false;
      bytes.insert(bytes.end(), l.layer->data().begin(), l.layer->data().end());
    }
    for (const std::string& x : {u(static_cast<unsigned long long>(st.baked)), u(static_cast<unsigned long long>(st.queued)), u(static_cast<unsigned long long>(st.layers)), d(st.bytes), u(baker.ready() ? 1 : 0), u(baker.covered() ? 1 : 0), sha_text(keys), sha(bytes)}) out.push_back(x);
  };
  out.push_back(u(static_cast<unsigned long long>(baker.bake_floor(view(2)))));
  row();
  out.push_back(s(joined(baker.plan(view(3)))));
  row();
  out.push_back(u(static_cast<unsigned long long>(baker.bake_units(1 << 28))));
  row();
  baker.plan(view(4));
  row();
  baker.bake(1e9);
  row();
  t.set_type(t.width / 2, t.depth / 2, "rock");
  t.set_height(t.width / 2 + 1, t.depth / 2, 11);
  baker.plan(view(4));
  row();
  while (baker.bake_units(5) || baker.queue().size()) {
  }
  baker.bake(1e9);
  baker.plan(view(6));
  row();
  baker.bake(1e9);
  row();
  const PlanView v = view(3);
  const int c = baker.plan(v)[0];
  const std::string S = surface_chunk_key(t, c, surface.get());
  const GroundJob j = ground_job(t, c, v, style, palette->key, "e", S);
  const ViewAxes a = view_axes(v);
  const auto rect = ground_rect_for(v, -2, 9);
  ChunkBakeInput bi;
  bi.terrain = &t;
  bi.auto_tiles = &baker.auto_tiles();
  bi.chunk = c;
  bi.view = v;
  bi.palette = palette.get();
  bi.style = &style;
  bi.seed = m.seed;
  bi.surface = surface.get();
  const GroundLayer L = bake_chunk(bi);
  const auto sp = sprite_of_layer("k", L);
  const GroundLayer back = layer_of_sprite(t, sp, c, v);
  const auto ex = house();
  for (const std::string& x : {s(ground_key(t, c, v, style, palette->key)), s(ground_key(t, c, v, style, palette->key, "e", S)), s(S), s(surface_chunk_key(t, c, nullptr)), s(j.key), s(j.design), u(static_cast<unsigned long long>(j.w)), u(static_cast<unsigned long long>(j.h)), u(j.hash), s(j.style), s(extras_hash(ex)), s(extras_hash({}))}) out.push_back(x);
  std::vector<double> nums(rect.begin(), rect.end());
  for (const double x : {tier_priority(BakeTier::main, 5), tier_priority(BakeTier::foreground, 2e9), tier_priority(BakeTier::background, -2e9), ground_priority(14, 0), ground_priority(14, 2), a.sy, sp->ax, sp->ay, back.gx0, back.gy0, back.depth_ref, back.depth_step}) nums.push_back(x);
  out.push_back(sha(nums));
  const auto near_row = [](const std::vector<ChunkNear>& list) {
    std::vector<double> r;
    for (const ChunkNear& x : list) {
      r.push_back(x.chunk);
      r.push_back(x.dist);
      r.push_back(x.ring);
    }
    return sha(r);
  };
  out.push_back(near_row(chunks_in(t, rect, 1)));
  out.push_back(near_row(chunks_in(t, {0, 0, 30, 40}, 0, std::array<double, 2>{3, 4})));
  return out;
}

Tokens gpu_op(const Tokens& in) {
  const MapSpec m = parse_map(in.at(0));
  Terrain t = world(m);
  AutoOptions ao;
  ao.seed = m.seed;
  const AutoTiles a = auto_tile(t, ao);
  const auto S = surfaces_of(t, m);
  const int c = static_cast<int>(u(in.at(1)));
  Tokens out;
  struct Row {
    const GroundSurface* surface;
    bool extras;
    int seed;
    bool decks;
    std::array<int, 2> origin;
    std::optional<std::array<int, 4>> rect;
  };
  for (const Row& g : {Row{nullptr, false, 0, true, {0, 0}, std::nullopt}, Row{&S[0], true, m.seed, true, {0, 0}, std::nullopt}, Row{&S[1], false, m.seed, false, {0, 0}, std::nullopt}, Row{&S[2], true, 3, true, {5, 7}, std::array<int, 4>{2, 3, 10, 9}}, Row{&S[3], false, -8, true, {32, 16}, std::nullopt}}) {
    GpuChunkInput x;
    x.terrain = &t;
    x.auto_tiles = &a;
    x.chunk = c;
    x.rect = g.rect;
    x.origin = g.origin;
    x.surface = g.surface;
    if (g.extras) x.extras = house();
    x.decks = g.decks;
    x.seed = g.seed;
    const GpuChunkData D = load_gpu_chunk(save_gpu_chunk(gpu_chunk_data(x)));
    const GpuTileData T = gpu_tile_data(x);
    // Every part alone, in the whole's order: what is hashed below is the put-together mesh, not the whole.
    std::vector<float> vertices;
    std::vector<std::uint32_t> info;
    for (std::size_t n = 0; n < D.part.size();) {
      const std::uint32_t id = D.part[n];
      const GpuChunkData one = gpu_part_mesh(x, id);
      vertices.insert(vertices.end(), one.vertices.begin(), one.vertices.end());
      info.insert(info.end(), one.info.begin(), one.info.end());
      for (const std::string& name : one.materials)
        if (std::find(D.materials.begin(), D.materials.end(), name) == D.materials.end()) throw std::runtime_error("a material the whole hasn't: " + name);
      n += static_cast<std::size_t>(one.count);
    }
    GpuChunkInput moved = x;
    moved.origin = {g.origin[0] + 64, g.origin[1] + 32};
    moved.extras.clear();
    x.extras.clear();
    if (gpu_chunk_data(moved).part != gpu_chunk_data(x).part) throw std::runtime_error("a part's id moved with the origin");
    std::vector<double> nums{static_cast<double>(D.tiles.tw), static_cast<double>(D.tiles.th), static_cast<double>(D.tiles.dw), static_cast<double>(D.tiles.dd), static_cast<double>(D.tiles.i0), static_cast<double>(D.tiles.j0), static_cast<double>(D.tiles.hash), static_cast<double>(T.hash), static_cast<double>(D.count)};
    nums.insert(nums.end(), D.anchor.begin(), D.anchor.end());
    nums.insert(nums.end(), D.size.begin(), D.size.end());
    nums.insert(nums.end(), D.origin.begin(), D.origin.end());
    nums.insert(nums.end(), D.rect.begin(), D.rect.end());
    nums.insert(nums.end(), D.bounds.begin(), D.bounds.end());
    std::string names, paths;
    for (const std::string& n : D.materials) names += (names.empty() ? "" : ",") + n;
    for (std::size_t n = 0; n < D.part.size(); n += 1) {
      if (kind_of_part(D.part[n]) > PartKind::fall) continue;
      paths += (paths.empty() ? "" : "\n") + D.parts.path(D.part[n]);
    }
    for (const std::string& v : {sha(vertices), sha(info), sha(D.tiles.texels), sha(nums), s(names), sha_text(paths)}) out.push_back(v);
  }
  GpuChunkInput bare;
  bare.terrain = &t;
  bare.chunk = c;
  out.push_back(sha(gpu_tile_data(bare).texels));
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
  table["terrain.palette"] = palette_op;
  table["terrain.tileset"] = tileset_op;
  table["terrain.shader"] = shader_op;
  table["terrain.ground"] = ground_op;
  table["terrain.ground_parts"] = ground_parts_op;
  table["terrain.baker"] = baker_op;
  table["terrain.gpu"] = gpu_op;
  table["terrain.flow"] = flow_op;
  table["terrain.sectors"] = sectors_op;
}

}  // namespace keel::vectors
