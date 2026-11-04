// keel::platform::make_gen: what a level's catalog generator makes, as triangles, on the CPU. A build hands the app each
// generator a level places ({gen, version, seed, params} and where it goes: molten_world::LevelGen, as GenPlace here), and
// this runs the generator's own C++ port at that seed:
//
//   keel/biome:relief     (reliefHeight)  biome::relief_height of the biome's relief over its place, a ground mesh a `cell`
//                                         apart, and the biome's water as a sheet when it has some. Pieces: ground, water.
//   keel/flora:scatter    (scatter)       flora::scatter over its place, thinned to `density` per 32x32 cells, each spot a
//                                         flora::shared_plant of `plant` (the one copy every field draws), placed by
//                                         flora::plant_instance on the ground the level's reliefs make there, dry ground only
//                                         (a spot under the water is skipped). A piece a plant.
//   keel/terrain:bridges  (bridgeSpans)   terrain::bridge_spans over a keel::terrain grid of the ground and water under its
//                                         place, then the best spans kept apart (one, nearest, when it's placed `at` a
//                                         point); the seed breaks ties. A piece a span, its deck and rails.
//
// Anything else (a pack that runs in the browser only, or a kept entry this code doesn't hold) is a stand-in box over its
// place, and `why` says so. Positions are the map's: x is the level's x, z its y, y up. Nothing here reads or changes the
// game: a generator is drawn, never played.
//
// Header only: whoever includes it links keel_biome, keel_flora, keel_terrain and keel_codec (and what they need).
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <exception>
#include <memory>
#include <string>
#include <vector>

#include "keel/biome.hpp"
#include "keel/flora.hpp"
#include "keel/json.hpp"
#include "keel/lit_core.hpp"
#include "keel/terrain.hpp"
#include "keel/terrain_water.hpp"

namespace keel::platform {

/** One placed catalog generator, as a build hands it over (molten_world::LevelGen's fields). */
struct GenPlace {
  std::string id, gen, version;
  std::string entry, why;  // What makes this version ("" picks by gen); why it has no C++ port, when it hasn't.
  std::uint32_t seed = 0;  // What it draws from.
  std::string params = "{}", place = "map";
  std::vector<double> area;  // A rect's x0, y0, x1, y1; a polygon's x, y pairs; a point's x, y.
  bool polygon = false;
  double density = -1;
  std::string origin;
};

/** What a piece is drawn as: one look each. */
enum class GenLook { ground, water, plant, bridge, box };

struct GenMesh {
  std::vector<float> positions, normals;
  std::vector<std::uint32_t> indices;
};
/** One thing drawn: a mesh at a matrix (column-major), and a cheaper one the pass may draw instead when it's far. */
struct GenPiece {
  int mesh = -1, lod = -1;
  double lod_error = 0;
  std::array<float, 16> matrix{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  GenLook look = GenLook::ground;
};
struct GenMade {
  std::vector<GenMesh> meshes;
  std::vector<GenPiece> pieces;
  std::string why;  // Why it's a stand-in box, or why it made nothing; "" when its port made it.
};

namespace gen_detail {

inline double param(const json::Value& p, const char* name, double fallback) {
  const json::Value* v = p.find(name);
  return v != nullptr && v->is_number() ? v->as_number() : fallback;
}
inline std::string text_param(const json::Value& p, const char* name, const std::string& fallback) {
  const json::Value* v = p.find(name);
  return v != nullptr && v->is_string() ? v->as_string() : fallback;
}

/** The box round a place: x0, z0, x1, z1. A point's is `half` about it. */
inline std::array<double, 4> bounds(const GenPlace& g, double half) {
  if (g.place == "at" && g.area.size() >= 2) return {g.area[0] - half, g.area[1] - half, g.area[0] + half, g.area[1] + half};
  std::array<double, 4> b{INFINITY, INFINITY, -INFINITY, -INFINITY};
  for (std::size_t i = 0; i + 1 < g.area.size(); i += 2) {
    b[0] = std::min(b[0], g.area[i]), b[1] = std::min(b[1], g.area[i + 1]);
    b[2] = std::max(b[2], g.area[i]), b[3] = std::max(b[3], g.area[i + 1]);
  }
  if (b[0] > b[2]) return {0, 0, 0, 0};
  return b;
}
/** Inside a place: a rect or a point's box by its bounds, a polygon by crossing parity, as region triggers test it. */
inline bool inside(const GenPlace& g, double x, double z, double half) {
  if (g.polygon) {
    bool in = false;
    const std::size_t n = g.area.size() / 2;
    for (std::size_t i = 0, j = n - 1; i < n; j = i++) {
      const double xi = g.area[i * 2], zi = g.area[i * 2 + 1], xj = g.area[j * 2], zj = g.area[j * 2 + 1];
      if ((zi > z) != (zj > z) && x < (xj - xi) * (z - zi) / (zj - zi) + xi) in = !in;
    }
    return in;
  }
  const std::array<double, 4> b = bounds(g, half);
  return x >= b[0] && x < b[2] && z >= b[1] && z < b[3];
}

inline bool is(const GenPlace& g, const char* entry, const char* gen) { return g.entry.empty() ? g.gen == gen : g.entry == entry; }
inline bool relief(const GenPlace& g) { return is(g, "reliefHeight", "keel/biome:relief"); }
// A relief at a point covers this far about it.
inline constexpr double kReliefHalf = 8;

/** The biome a relief grows: its `biome` param, when keel/biome has it. */
inline const biome::BiomeSpec* biome_of(const GenPlace& g) {
  try {
    const std::string id = text_param(json::parse(g.params), "biome", "");
    const auto& ids = biome::biome_ids();
    if (std::find(ids.begin(), ids.end(), id) == ids.end()) return nullptr;
    return &biome::biome_spec(id);
  } catch (const std::exception&) {
    return nullptr;
  }
}

/** The ground the level's reliefs make: the last one listed over a spot wins (gens after terrain's), else 0. */
struct Ground {
  struct One {
    const GenPlace* place;
    const biome::BiomeSpec* spec;
  };
  std::vector<One> reliefs;
  explicit Ground(const std::vector<GenPlace>& all) {
    for (const GenPlace& g : all) {
      if (!relief(g)) continue;
      if (const biome::BiomeSpec* s = biome_of(g)) reliefs.push_back({&g, s});
    }
  }
  const One* at(double x, double z) const {
    const One* found = nullptr;
    for (const One& r : reliefs) {
      if (inside(*r.place, x, z, kReliefHalf)) found = &r;
    }
    return found;
  }
  double height(double x, double z) const {
    const One* r = at(x, z);
    return r == nullptr ? 0 : biome::relief_height(r->spec->relief, x, z, r->place->seed);
  }
  /** The water's top there, or nothing. */
  bool water(double x, double z, double& level) const {
    const One* r = at(x, z);
    if (r == nullptr || !r->spec->water) return false;
    level = r->spec->water->level;
    return true;
  }
  /** What the ground under a box is made from, for a cache key. */
  std::string key() const {
    std::string k;
    for (const One& r : reliefs) k += r.place->id + "@" + std::to_string(r.place->seed) + r.place->params + ";";
    return k;
  }
};

inline void quad_normals(GenMesh& m) {
  m.normals.assign(m.positions.size(), 0.0f);
  for (std::size_t t = 0; t + 2 < m.indices.size(); t += 3) {
    const std::uint32_t a = m.indices[t], b = m.indices[t + 1], c = m.indices[t + 2];
    const float* p = m.positions.data();
    const float u[3] = {p[b * 3] - p[a * 3], p[b * 3 + 1] - p[a * 3 + 1], p[b * 3 + 2] - p[a * 3 + 2]};
    const float v[3] = {p[c * 3] - p[a * 3], p[c * 3 + 1] - p[a * 3 + 1], p[c * 3 + 2] - p[a * 3 + 2]};
    const float n[3] = {u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]};
    for (std::uint32_t i : {a, b, c})
      for (int k = 0; k < 3; k += 1) m.normals[i * 3 + k] += n[k];
  }
  for (std::size_t i = 0; i + 2 < m.normals.size(); i += 3) {
    float l = std::sqrt(m.normals[i] * m.normals[i] + m.normals[i + 1] * m.normals[i + 1] + m.normals[i + 2] * m.normals[i + 2]);
    if (l <= 0) l = 1, m.normals[i + 1] = 1;
    for (int k = 0; k < 3; k += 1) m.normals[i + k] /= l;
  }
}

/** A box from lo to hi, its faces' own vertices. */
inline void add_box(GenMesh& m, const std::array<double, 3>& lo, const std::array<double, 3>& hi) {
  static const int faces[6][4] = {{0, 2, 6, 4}, {1, 5, 7, 3}, {0, 4, 5, 1}, {2, 3, 7, 6}, {0, 1, 3, 2}, {4, 6, 7, 5}};
  for (const auto& f : faces) {
    const std::uint32_t base = std::uint32_t(m.positions.size() / 3);
    for (int c : f) {
      m.positions.push_back(float(c & 4 ? hi[0] : lo[0]));
      m.positions.push_back(float(c & 2 ? hi[1] : lo[1]));
      m.positions.push_back(float(c & 1 ? hi[2] : lo[2]));
    }
    for (std::uint32_t i : {0u, 1u, 2u, 0u, 2u, 3u}) m.indices.push_back(base + i);
  }
}

inline GenMesh mesh_of(const lit::Geometry& geometry) {
  GenMesh out;
  const lit::AttributePtr position = geometry.getAttribute("position"), index = geometry.getIndex();
  if (!position) return out;
  const int n = int(position->count);
  out.positions.reserve(std::size_t(n) * 3);
  for (int i = 0; i < n; i += 1) {
    out.positions.push_back(float(position->getX(i)));
    out.positions.push_back(float(position->getY(i)));
    out.positions.push_back(float(position->getZ(i)));
  }
  if (index) {
    for (int i = 0; i < int(index->count); i += 1) out.indices.push_back(std::uint32_t(index->getX(i)));
  } else {
    for (int i = 0; i < n; i += 1) out.indices.push_back(std::uint32_t(i));
  }
  quad_normals(out);
  return out;
}

inline GenMade stand_in(const GenPlace& g, const std::string& why) {
  GenMade out;
  out.why = why;
  const std::array<double, 4> b = bounds(g, 1);
  GenMesh m;
  add_box(m, {b[0], 0, b[1]}, {b[2], 1, b[3]});
  quad_normals(m);
  out.meshes.push_back(std::move(m));
  GenPiece p;
  p.mesh = 0, p.look = GenLook::box;
  out.pieces.push_back(p);
  return out;
}

// keel/biome:relief: the biome's relief over the place, `cell` apart; then its water, flat, over the same box.
inline GenMade make_relief(const GenPlace& g, const json::Value& params) {
  GenMade out;
  const biome::BiomeSpec* spec = biome_of(g);
  if (spec == nullptr) return stand_in(g, g.id + "'s biome " + text_param(params, "biome", "?") + " isn't one of keel/biome's");
  const double cell = std::clamp(param(params, "cell", 0.5), 0.125, 4.0);
  const std::array<double, 4> b = bounds(g, kReliefHalf);
  const int nx = std::max(1, int(std::ceil((b[2] - b[0]) / cell))), nz = std::max(1, int(std::ceil((b[3] - b[1]) / cell)));
  if (double(nx) * nz > 4e6) return stand_in(g, g.id + " would be more than 4 million cells: a coarser `cell`");
  GenMesh m;
  m.positions.reserve(std::size_t(nx + 1) * (nz + 1) * 3);
  for (int j = 0; j <= nz; j += 1) {
    for (int i = 0; i <= nx; i += 1) {
      const double x = std::min(b[2], b[0] + i * cell), z = std::min(b[3], b[1] + j * cell);
      m.positions.push_back(float(x));
      m.positions.push_back(float(biome::relief_height(spec->relief, x, z, g.seed)));
      m.positions.push_back(float(z));
    }
  }
  for (int j = 0; j < nz; j += 1) {
    for (int i = 0; i < nx; i += 1) {
      if (g.polygon && !inside(g, b[0] + (i + 0.5) * cell, b[1] + (j + 0.5) * cell, 0)) continue;
      const std::uint32_t a = std::uint32_t(j * (nx + 1) + i), c = a + std::uint32_t(nx + 1);
      for (std::uint32_t k : {a, c, a + 1, a + 1, c, c + 1}) m.indices.push_back(k);
    }
  }
  quad_normals(m);
  out.meshes.push_back(std::move(m));
  GenPiece ground;
  ground.mesh = 0, ground.look = GenLook::ground;
  out.pieces.push_back(ground);
  if (spec->water) {
    GenMesh w;
    const float y = float(spec->water->level);
    for (const auto& [x, z] : {std::pair{b[0], b[1]}, std::pair{b[2], b[1]}, std::pair{b[0], b[3]}, std::pair{b[2], b[3]}}) {
      w.positions.insert(w.positions.end(), {float(x), y, float(z)});
    }
    w.indices = {0, 2, 1, 1, 2, 3};
    quad_normals(w);
    out.meshes.push_back(std::move(w));
    GenPiece water;
    water.mesh = 1, water.look = GenLook::water;
    out.pieces.push_back(water);
  }
  return out;
}

// keel/flora:scatter: the plant's own shape (shared), a plant a spot, on the ground there.
inline GenMade make_scatter(const GenPlace& g, const json::Value& params, const Ground& ground) {
  GenMade out;
  const std::string kind = text_param(params, "plant", "");
  const flora::PlantDef* def = flora::find_plant(kind);
  if (def == nullptr) return stand_in(g, g.id + "'s plant " + kind + " isn't one of keel/flora's");
  const double spacing = std::clamp(param(params, "spacing", 1), 0.1, 64.0), jitter = std::clamp(param(params, "jitter", 0.9), 0.0, 1.0);
  const double detail = std::clamp(param(params, "detail", 1), 0.0, 4.0);
  // `density` is how many per 32x32 cells: the share of the grid's candidates that grow.
  const double share = g.density < 0 ? 1 : std::min(1.0, g.density * spacing * spacing / 1024);
  const std::array<double, 4> b = bounds(g, 4);
  flora::ScatterSpec spec;
  spec.bounds = {b[0], b[1], b[2], b[3]};
  spec.spacing = spacing, spec.jitter = jitter, spec.seed = g.seed;
  spec.density = [share](double, double) { return share; };
  spec.limit = 20000;
  std::vector<flora::ScatterPoint> points;
  try {
    points = flora::scatter(spec);
  } catch (const std::exception& e) {
    return stand_in(g, g.id + " doesn't scatter: " + e.what());
  }
  // Its size where a biome grows it (the first rule that names it), else about a metre.
  flora::Bounds size{0.7, 1.3, 0, 0};
  for (const std::string& id : biome::biome_ids()) {
    bool found = false;
    for (const biome::PlantRule& r : biome::biome_spec(id).plants) {
      if (r.kind == kind && !found) size[0] = r.size[0], size[1] = r.size[1], found = true;
    }
    if (found) break;
  }
  // Two variants, three details, as a PlantField builds them (plant_field.cpp's seed and kLevelDetail): the pass draws the
  // coarse one when the fine one's error would be under a pixel, so a far forest costs little.
  constexpr int kVariants = 2;
  constexpr double kNear = 1.8, kFar = 0.22;
  int meshes[kVariants][2];
  for (int v = 0; v < kVariants; v += 1) {
    for (int l = 0; l < 2; l += 1) {
      const double seed = double(std::uint32_t(std::fmod(2654435761.0 + double(kind.size()) * 7919 + v * 104729 + (l == 0 ? 0 : 2) * 17, 4294967296.0)));
      const std::shared_ptr<const flora::PlantShape> shape = flora::shared_plant(kind, seed, detail * (l == 0 ? kNear : kFar));
      meshes[v][l] = int(out.meshes.size());
      out.meshes.push_back(mesh_of(*shape->geometry));
    }
  }
  for (const flora::ScatterPoint& p : points) {
    if (!inside(g, p.x, p.z, 4)) continue;
    // A plant grows on dry ground: where the reliefs' water is over the ground, none does.
    double water = 0;
    if (ground.water(p.x, p.z, water) && water > ground.height(p.x, p.z)) continue;
    flora::PlantPlacement at;
    at.x = p.x, at.z = p.z, at.y = ground.height(p.x, p.z);
    at.kind = kind, at.variant = std::floor(p.roll * kVariants);
    at.size = size[0] + (size[1] - size[0]) * p.roll2, at.yaw = p.roll * 6.283185307179586;
    const flora::PlantInstance made = flora::plant_instance(at, *def, 1);
    GenPiece piece;
    const int v = std::min(kVariants - 1, int(at.variant));
    piece.mesh = meshes[v][0], piece.lod = meshes[v][1], piece.lod_error = 0.04;
    piece.matrix = made.matrix;
    piece.look = GenLook::plant;
    out.pieces.push_back(piece);
  }
  return out;
}

// keel/terrain:bridges: a terrain grid of the ground under its place (a tile a map cell, a step a quarter), with the
// reliefs' water, and terrain::bridge_spans over it.
inline GenMade make_bridges(const GenPlace& g, const json::Value& params, const Ground& ground) {
  GenMade out;
  terrain::SpanOptions o;
  o.max_span = int(std::clamp(param(params, "max_span", 8), 1.0, 64.0));
  o.min_span = int(std::clamp(param(params, "min_span", 1), 1.0, 64.0));
  const json::Value* only = params.find("preferred_only");
  o.preferred_only = only != nullptr && only->is_bool() && only->as_bool();
  const bool point = g.place == "at";
  const std::array<double, 4> b = bounds(g, o.max_span + 2.0);
  const double x0 = std::floor(b[0]), z0 = std::floor(b[1]);
  terrain::TerrainSpec ts;
  ts.width = std::max(1, int(std::ceil(b[2] - x0))), ts.depth = std::max(1, int(std::ceil(b[3] - z0)));
  ts.tile_size = 1, ts.step_height = 0.25, ts.chunk = 32;
  if (double(ts.width) * ts.depth > 1e6) return stand_in(g, g.id + " is over more than a million cells");
  terrain::Terrain t(ts);
  for (int j = 0; j < t.depth; j += 1) {
    for (int i = 0; i < t.width; i += 1) {
      const double x = x0 + i + 0.5, z = z0 + j + 0.5;
      const int h = int(std::lround(ground.height(x, z) / ts.step_height));
      t.set_height(i, j, h);
      double level = 0;
      if (ground.water(x, z, level)) {
        const int w = int(std::lround(level / ts.step_height));
        if (w > h) t.set_water(i, j, w);
      }
      if (!point && !inside(g, x, z, 0)) t.set_flag(i, j, terrain::kBlocked);
    }
  }
  std::vector<terrain::BridgeSpan> spans = terrain::bridge_spans(t, o);
  // The seed breaks ties: spans of one score take a seeded order, so a re-roll can pick another crossing.
  const auto roll = [&](const terrain::BridgeSpan& s) {
    std::uint32_t h = g.seed ^ (std::uint32_t(s.from[0]) * 73856093u) ^ (std::uint32_t(s.from[1]) * 19349663u) ^ (std::uint32_t(s.axis) * 83492791u);
    h = (h ^ (h >> 16)) * 0x85ebca6bu;
    return (h ^ (h >> 13)) * 0xc2b2ae35u;
  };
  const double px = point ? g.area[0] - x0 : 0, pz = point ? g.area[1] - z0 : 0;
  const auto mid = [](const terrain::BridgeSpan& s) { return std::array<double, 2>{(s.from[0] + s.to[0]) / 2.0 + 0.5, (s.from[1] + s.to[1]) / 2.0 + 0.5}; };
  std::stable_sort(spans.begin(), spans.end(), [&](const terrain::BridgeSpan& a, const terrain::BridgeSpan& c) {
    if (a.score != c.score) return a.score > c.score;
    if (point) {
      const auto ma = mid(a), mc = mid(c);
      const double da = std::hypot(ma[0] - px, ma[1] - pz), dc = std::hypot(mc[0] - px, mc[1] - pz);
      if (da != dc) return da < dc;
    }
    return roll(a) < roll(c);
  });
  // Kept apart: a crossing a span, the next at least a span and a half from it. At a point, the one.
  std::vector<terrain::BridgeSpan> kept;
  const double apart = std::max(4.0, o.max_span * 1.5);
  for (const terrain::BridgeSpan& s : spans) {
    if (point && !kept.empty()) break;
    if (point && std::hypot(mid(s)[0] - px, mid(s)[1] - pz) > o.max_span + 2.0) continue;
    bool near = false;
    for (const terrain::BridgeSpan& k : kept) near = near || std::hypot(mid(s)[0] - mid(k)[0], mid(s)[1] - mid(k)[1]) < apart;
    if (!near) kept.push_back(s);
  }
  for (const terrain::BridgeSpan& s : kept) {
    const terrain::BridgePlacement at = terrain::bridge_placement(t, s, 0.5, 1);
    // A deck and two rails along x, turned by yaw, at the deck's level over the map.
    GenMesh m;
    const double half = at.length / 2, w = at.width / 2;
    add_box(m, {-half, -0.15, -w}, {half, 0, w});
    add_box(m, {-half, 0, -w}, {half, 0.35, -w + 0.08});
    add_box(m, {-half, 0, w - 0.08}, {half, 0.35, w});
    quad_normals(m);
    GenPiece p;
    p.mesh = int(out.meshes.size()), p.look = GenLook::bridge;
    // yaw 0 runs along z (axis 0): a turn of a quarter puts the deck's x there.
    const double yaw = s.axis == 0 ? M_PI / 2 : 0, c = std::cos(yaw), sn = std::sin(yaw);
    p.matrix = {float(c), 0, float(-sn), 0, 0, 1, 0, 0, float(sn), 0, float(c), 0, float(x0 + at.pos[0]), float(at.pos[1] + 0.05), float(z0 + at.pos[2]), 1};
    out.meshes.push_back(std::move(m));
    out.pieces.push_back(p);
  }
  if (kept.empty()) out.why = g.id + " found no span to bridge: no water or gap " + std::to_string(o.min_span) + " to " + std::to_string(o.max_span) + " cells across under it";
  return out;
}

}  // namespace gen_detail

/** The ground the level's reliefs make at a spot, from every generator the level places: what plants and bridges stand on. */
inline double gen_ground(const std::vector<GenPlace>& all, double x, double z) { return gen_detail::Ground(all).height(x, z); }

/** What makes a generator's cache key: everything it reads, the ground under it included. */
inline std::string gen_key(const GenPlace& g, const std::vector<GenPlace>& all) {
  std::string k = g.gen + "|" + g.version + "|" + g.entry + "|" + std::to_string(g.seed) + "|" + g.params + "|" + g.place + "|" + std::to_string(g.density) + "|";
  for (double v : g.area) k += std::to_string(v) + ",";
  if (!gen_detail::relief(g)) k += "|" + gen_detail::Ground(all).key();
  return k;
}

/** Runs the generator's port at its seed. `all` is every generator the level places: the ground comes from its reliefs. */
inline GenMade make_gen(const GenPlace& g, const std::vector<GenPlace>& all) {
  using namespace gen_detail;
  if (!g.why.empty()) return stand_in(g, g.id + ": " + g.why);
  json::Value params;
  try {
    params = json::parse(g.params);
  } catch (const std::exception& e) {
    return stand_in(g, g.id + "'s params aren't JSON: " + e.what());
  }
  try {
    if (relief(g)) return make_relief(g, params);
    if (is(g, "scatter", "keel/flora:scatter")) return make_scatter(g, params, Ground(all));
    if (is(g, "bridgeSpans", "keel/terrain:bridges")) return make_bridges(g, params, Ground(all));
  } catch (const std::exception& e) {
    return stand_in(g, g.id + " couldn't be made: " + e.what());
  }
  return stand_in(g, g.id + " is " + g.gen + " " + g.version + (g.entry.empty() ? std::string() : ", made by " + g.entry) + ", which this app's code doesn't hold");
}

}  // namespace keel::platform
