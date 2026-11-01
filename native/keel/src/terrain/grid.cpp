// packages/terrain/src/types.ts and grid.ts.
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>

#include "keel/js_math.hpp"
#include "keel/plain.hpp"
#include "keel/terrain.hpp"

namespace keel::terrain {
namespace {

int floor_div(int a, int b) { return static_cast<int>(std::floor(static_cast<double>(a) / b)); }
int ceil_div(int a, int b) { return static_cast<int>(std::ceil(static_cast<double>(a) / b)); }
// How far a tile's change reaches: the ground's edges, shores and outlines read two tiles round.
constexpr int kReach = 2;

int whole(int v, const char* what) {
  if (v < -32767 || v > 32767) throw std::range_error(std::string(what) + " is a whole number of steps (got " + std::to_string(v) + ").");
  return v;
}

const std::vector<TerrainTypeSpec>& specs() {
  using T = TextureKind;
  static const std::vector<TerrainTypeSpec> list = {
      {"grass", 30, 2, true, {{0.3, 0.78}, 0.13, 132}, "dirt", T::grass},
      {"dirt", 20, 2, true, {{0.28, 0.7}, 0.07, 62}, "rock", T::dirt},
      {"sand", 15, 3, true, {{0.5, 0.92}, 0.08, 88}, "sandstone", T::sand},
      {"rock", 40, 3, false, {{0.26, 0.74}, 0.02, 250}, "rock", T::rock},
      {"snow", 50, 3, true, {{0.62, 0.98}, 0.03, 235}, "ice", T::snow},
      {"crystal", 45, 3, false, {{0.32, 0.9}, 0.16, 300}, "rock", T::crystal, 0.12},
      {"lava", 60, 0, false, {{0.32, 0.9}, 0.2, 38}, "ash", T::lava, 0.35, true},
      {"ash", 25, 2, true, {{0.2, 0.55}, 0.015, 30}, "rock", T::ash},
      {"mud", 18, 4, false, {{0.22, 0.52}, 0.05, 55}, "dirt", T::mud},
      {"road", 70, 1, false, {{0.36, 0.78}, 0.025, 70}, "rock", T::cobble},
      {"path", 65, 1, false, {{0.36, 0.76}, 0.06, 64}, "dirt", T::path},
      {"ice", 48, 3, false, {{0.55, 0.95}, 0.06, 215}, "ice", T::ice},
      {"sandstone", 35, 3, false, {{0.35, 0.8}, 0.07, 70}, "sandstone", T::rock},
      {"flagstone", 62, 1, true, {{0.26, 0.7}, 0.025, 250}, "brick", T::flagstone},
      {"gravel", 22, 2, true, {{0.3, 0.74}, 0.02, 60}, "rock", T::gravel},
      {"moss", 32, 2, true, {{0.24, 0.66}, 0.1, 138}, "rock", T::moss},
      {"clay", 16, 2, true, {{0.38, 0.8}, 0.075, 52}, "sandstone", T::clay},
      {"litter", 26, 2, true, {{0.24, 0.62}, 0.08, 70}, "dirt", T::litter},
      {"brick", 55, 0, false, {{0.16, 0.56}, 0.03, 265}, "brick", T::brick},
      {"creep", 75, 2, false, {{0.18, 0.62}, 0.13, 320}, "ash", T::creep, 0.04},
  };
  return list;
}

}  // namespace

std::string_view name_of(TextureKind kind) {
  static constexpr std::array<std::string_view, 20> names{"grass", "dirt", "sand", "rock", "snow", "crystal", "lava", "ash", "mud", "cobble", "path", "ice", "plain", "flagstone", "gravel", "moss", "clay", "litter", "brick", "creep"};
  return names[static_cast<std::size_t>(kind)];
}

TerrainTable::TerrainTable(std::span<const TerrainTypeSpec> list) {
  if (list.size() > 255) throw std::range_error("At most 255 terrain types.");
  int id = 0;
  for (const TerrainTypeSpec& s : list) {
    TerrainType t;
    static_cast<TerrainTypeSpec&>(t) = s;
    t.id = id;
    if (!by_name_.emplace(s.name, id).second) throw std::range_error("Terrain type names must be unique.");
    list_.push_back(std::move(t));
    id += 1;
  }
  for (const TerrainType& t : list_)
    if (!has(t.face)) throw std::range_error("Terrain type " + t.name + ": its face \"" + t.face + "\" is not a type.");
}
int TerrainTable::id(std::string_view name) const {
  const auto it = by_name_.find(name);
  if (it == by_name_.end()) {
    std::string names;
    for (const TerrainType& t : list_) names += (names.empty() ? "" : ", ") + t.name;
    throw std::range_error("No terrain type \"" + std::string(name) + "\" (" + names + ").");
  }
  return it->second;
}
int TerrainTable::id(int number) const {
  if (number < 0 || number >= static_cast<int>(list_.size())) throw std::range_error("No terrain type #" + std::to_string(number) + ".");
  return number;
}
const TerrainType& TerrainTable::get(int id) const { return list_.at(static_cast<std::size_t>(this->id(id))); }
bool TerrainTable::has(std::string_view name) const { return by_name_.find(name) != by_name_.end(); }

std::span<const TerrainTypeSpec> default_terrain_types() { return specs(); }
std::shared_ptr<const TerrainTable> default_terrain_table() {
  static const std::shared_ptr<const TerrainTable> table = std::make_shared<const TerrainTable>(default_terrain_types());
  return table;
}

Terrain::Terrain(const TerrainSpec& s) : id(s.id), width(s.width), depth(s.depth), tile_size(s.tile_size), step_height(s.step_height), chunk(s.chunk), types(s.types ? s.types : default_terrain_table()) {
  if (width < 1 || depth < 1 || width > 4096 || depth > 4096) throw std::range_error("Terrain width and depth are whole numbers 1..4096.");
  if (!(tile_size > 0) || !(step_height > 0)) throw std::range_error("tileSize and stepHeight must be positive.");
  if (chunk < 4 || chunk > 256) throw std::range_error("chunk is a whole number 4..256.");
  const auto n = static_cast<std::size_t>(width) * static_cast<std::size_t>(depth);
  chunks_x = ceil_div(width, chunk);
  chunks_z = ceil_div(depth, chunk);
  height.assign(n, static_cast<std::int16_t>(s.level));
  type.assign(n, static_cast<std::uint8_t>(types->id(s.fill)));
  flags.assign(n, 0);
  dir.assign(n, 0);
  water.assign(n, static_cast<std::int16_t>(kWaterNone));
  deck.assign(n, static_cast<std::int16_t>(kWaterNone));
  chunk_version.assign(static_cast<std::size_t>(chunks_x) * static_cast<std::size_t>(chunks_z), 0);
  dirty_.assign(chunk_version.size(), 0);
  pending_.assign(chunk_version.size(), 0);
}

int Terrain::chunk_of(int i, int j) const { return floor_div(j, chunk) * chunks_x + floor_div(i, chunk); }
std::array<int, 4> Terrain::chunk_rect(int c) const {
  const int ci = c % chunks_x, cj = floor_div(c, chunks_x);
  return {ci * chunk, cj * chunk, std::min(width, (ci + 1) * chunk), std::min(depth, (cj + 1) * chunk)};
}

void Terrain::emit(const std::vector<int>& chunks, const std::array<int, 4>& rect) {
  if (listeners_.empty()) return;
  const TerrainChange change{chunks, rect};
  // (A copy: a listener may take itself off, as a Set's for..of allows.)
  const auto list = listeners_;
  for (const auto& l : list) l.second(change);
}

void Terrain::touch(int i, int j) {
  version_ += 1;
  std::vector<int> touched;
  const int ci0 = std::max(0, floor_div(i - kReach, chunk)), ci1 = std::min(chunks_x - 1, floor_div(i + kReach, chunk));
  const int cj0 = std::max(0, floor_div(j - kReach, chunk)), cj1 = std::min(chunks_z - 1, floor_div(j + kReach, chunk));
  for (int cj = cj0; cj <= cj1; cj += 1)
    for (int ci = ci0; ci <= ci1; ci += 1) {
      const int c = cj * chunks_x + ci;
      chunk_version[static_cast<std::size_t>(c)] += 1;
      dirty_[static_cast<std::size_t>(c)] = 1;
      touched.push_back(c);
    }
  if (batching_) {
    for (const int c : touched) pending_[static_cast<std::size_t>(c)] = 1;
    if (rect_) {
      auto& r = *rect_;
      r = {std::min(r[0], i), std::min(r[1], j), std::max(r[2], i), std::max(r[3], j)};
    } else {
      rect_ = std::array<int, 4>{i, j, i, j};
    }
  } else {
    emit(touched, {i, j, i, j});
  }
}

int Terrain::check(int i, int j) const {
  if (!inside(i, j)) throw std::range_error("Tile " + std::to_string(i) + "," + std::to_string(j) + " is off the map.");
  return index(i, j);
}

Terrain::Batch::Batch(Terrain& terrain) : t(terrain) {
  if (t.batching_ == 0) {
    std::fill(t.pending_.begin(), t.pending_.end(), 0);
    t.rect_.reset();
  }
  t.batching_ += 1;
}
Terrain::Batch::~Batch() noexcept(false) {
  t.batching_ -= 1;
  if (t.batching_ != 0) return;
  const auto r = t.rect_;
  t.rect_.reset();
  std::vector<int> list;
  for (std::size_t c = 0; c < t.pending_.size(); c += 1)
    if (t.pending_[c]) list.push_back(static_cast<int>(c));
  if (r && !list.empty()) t.emit(list, *r);
}

void Terrain::set_height(int i, int j, int h) {
  const auto k = static_cast<std::size_t>(check(i, j));
  whole(h, "height");
  if (height[k] == h) return;
  height[k] = static_cast<std::int16_t>(h);
  touch(i, j);
}
void Terrain::set_type(int i, int j, int type_id) {
  const auto k = static_cast<std::size_t>(check(i, j));
  const int v = types->id(type_id);
  if (type[k] == v) return;
  type[k] = static_cast<std::uint8_t>(v);
  touch(i, j);
}
void Terrain::set_type(int i, int j, std::string_view name) {
  check(i, j);
  set_type(i, j, types->id(name));
}
void Terrain::set_flag(int i, int j, int flag, bool on) {
  const auto k = static_cast<std::size_t>(check(i, j));
  const int v = on ? flags[k] | flag : flags[k] & ~flag;
  if (v == flags[k]) return;
  flags[k] = static_cast<std::uint8_t>(v);
  touch(i, j);
}
void Terrain::set_ramp(int i, int j, std::optional<int> d) {
  const auto k = static_cast<std::size_t>(check(i, j));
  if (!d) {
    if (!(flags[k] & kRamp)) return;
    flags[k] = static_cast<std::uint8_t>(flags[k] & ~kRamp);
    touch(i, j);
    return;
  }
  if (*d < 0 || *d > 3) throw std::range_error("A ramp's dir is 0..3 (n, e, s, w).");
  if ((flags[k] & kRamp) && dir[k] == *d && !(flags[k] & kBridge)) return;
  flags[k] = static_cast<std::uint8_t>((flags[k] | kRamp) & ~kBridge);
  dir[k] = static_cast<std::uint8_t>(*d);
  touch(i, j);
}
void Terrain::set_water(int i, int j, std::optional<int> level) {
  const auto k = static_cast<std::size_t>(check(i, j));
  const int v = level ? whole(*level, "water level") : kWaterNone;
  if (water[k] == v) return;
  water[k] = static_cast<std::int16_t>(v);
  touch(i, j);
}
void Terrain::set_deck(int i, int j, std::optional<int> level, int axis) {
  const auto k = static_cast<std::size_t>(check(i, j));
  if (!level) {
    if (!(flags[k] & kBridge)) return;
    flags[k] = static_cast<std::uint8_t>(flags[k] & ~kBridge);
    deck[k] = static_cast<std::int16_t>(kWaterNone);
    touch(i, j);
    return;
  }
  whole(*level, "deck level");
  flags[k] = static_cast<std::uint8_t>((flags[k] | kBridge) & ~kRamp);
  deck[k] = static_cast<std::int16_t>(*level);
  dir[k] = static_cast<std::uint8_t>(axis);
  touch(i, j);
}

int Terrain::on_change(Listener fn) {
  listeners_.emplace_back(next_listener_, std::move(fn));
  return next_listener_++;
}
void Terrain::off_change(int listener) {
  std::erase_if(listeners_, [&](const auto& l) { return l.first == listener; });
}
std::vector<int> Terrain::take_dirty() {
  std::vector<int> out;
  for (std::size_t c = 0; c < dirty_.size(); c += 1)
    if (dirty_[c]) {
      out.push_back(static_cast<int>(c));
      dirty_[c] = 0;
    }
  return out;
}

bool Terrain::is_ramp(int i, int j) const { return inside(i, j) && (flags[static_cast<std::size_t>(index(i, j))] & kRamp) != 0; }
bool Terrain::is_bridge(int i, int j) const { return inside(i, j) && (flags[static_cast<std::size_t>(index(i, j))] & kBridge) != 0; }
int Terrain::water_depth(int i, int j) const {
  if (!inside(i, j)) return 0;
  const auto k = static_cast<std::size_t>(index(i, j));
  const int w = water[k];
  return w == kWaterNone ? 0 : std::max(0, w - height[k]);
}
std::array<int, 2> Terrain::tile_at(double x, double z) const {
  return {static_cast<int>(js::max(0, js::min(width - 1, std::floor(x / tile_size)))), static_cast<int>(js::max(0, js::min(depth - 1, std::floor(z / tile_size))))};
}
double Terrain::height_at(double x, double z) const {
  const auto [i, j] = tile_at(x, z);
  const auto k = static_cast<std::size_t>(index(i, j));
  double lv = height[k];
  if (flags[k] & kRamp) {
    const double u = js::max(0, js::min(1, x / tile_size - i)), v = js::max(0, js::min(1, z / tile_size - j));
    const int d = dir[k];
    lv += d == 0 ? v : d == 1 ? u : d == 2 ? 1 - v : 1 - u;
  }
  return lv * step_height;
}
SurfaceAt Terrain::surface_at(double x, double z) const {
  const auto [i, j] = tile_at(x, z);
  const auto k = static_cast<std::size_t>(index(i, j));
  SurfaceAt out;
  out.i = i;
  out.j = j;
  out.ground = height_at(x, z);
  out.type = type[k];
  if (water[k] != kWaterNone) out.water = water[k] * step_height;
  if (flags[k] & kBridge) out.deck = deck[k] * step_height;
  return out;
}
std::array<double, 3> Terrain::centre(int i, int j) const {
  const double x = (i + 0.5) * tile_size, z = (j + 0.5) * tile_size;
  return {x, height_at(x, z), z};
}

TilePatch Terrain::read(int i0, int j0, int w, int d) const {
  TilePatch p{i0, j0, w, d, {}, {}, {}, {}, {}, {}};
  const auto n = static_cast<std::size_t>(w) * static_cast<std::size_t>(d);
  p.height.resize(n);
  p.type.resize(n);
  p.flags.resize(n);
  p.dir.resize(n);
  p.water.resize(n);
  p.deck.resize(n);
  for (int dj = 0; dj < d; dj += 1)
    for (int di = 0; di < w; di += 1) {
      const auto k = static_cast<std::size_t>(check(i0 + di, j0 + dj)), o = static_cast<std::size_t>(dj * w + di);
      p.height[o] = height[k];
      p.type[o] = type[k];
      p.flags[o] = flags[k];
      p.dir[o] = dir[k];
      p.water[o] = water[k];
      p.deck[o] = deck[k];
    }
  return p;
}
void Terrain::write(const TilePatch& p) {
  batch([&] {
    for (int dj = 0; dj < p.d; dj += 1)
      for (int di = 0; di < p.w; di += 1) {
        const int i = p.i0 + di, j = p.j0 + dj;
        const auto k = static_cast<std::size_t>(check(i, j)), o = static_cast<std::size_t>(dj * p.w + di);
        if (height[k] == p.height[o] && type[k] == p.type[o] && flags[k] == p.flags[o] && dir[k] == p.dir[o] && water[k] == p.water[o] && deck[k] == p.deck[o]) continue;
        height[k] = p.height[o];
        type[k] = p.type[o];
        flags[k] = p.flags[o];
        dir[k] = p.dir[o];
        water[k] = p.water[o];
        deck[k] = p.deck[o];
        touch(i, j);
      }
  });
}
Terrain Terrain::clone() const {
  Terrain t;
  t.id = id;
  t.width = width;
  t.depth = depth;
  t.tile_size = tile_size;
  t.step_height = step_height;
  t.chunk = chunk;
  t.chunks_x = chunks_x;
  t.chunks_z = chunks_z;
  t.types = types;
  t.height = height;
  t.type = type;
  t.flags = flags;
  t.dir = dir;
  t.water = water;
  t.deck = deck;
  t.chunk_version = chunk_version;
  t.dirty_.assign(chunk_version.size(), 0);
  t.pending_.assign(chunk_version.size(), 0);
  return t;
}

std::optional<std::array<int, 2>> neighbour(const Terrain& t, int i, int j, int d) {
  const int ni = i + kDx4[static_cast<std::size_t>(d)], nj = j + kDz4[static_cast<std::size_t>(d)];
  if (!t.inside(ni, nj)) return std::nullopt;
  return std::array<int, 2>{ni, nj};
}

std::uint32_t hash_tiles(const Terrain& t, int i0, int j0, int i1, int j1) {
  std::uint32_t h = 0x811c9dc5u;
  const auto mix = [&](int value) {
    const auto v = static_cast<std::uint32_t>(value);
    h = (h ^ (v & 0xff)) * 0x01000193u;
    h = (h ^ ((v >> 8) & 0xff)) * 0x01000193u;
  };
  for (int j = std::max(0, j0); j < std::min(t.depth, j1); j += 1)
    for (int i = std::max(0, i0); i < std::min(t.width, i1); i += 1) {
      const auto k = static_cast<std::size_t>(j * t.width + i);
      mix(t.height[k]);
      mix(t.type[k]);
      mix(t.flags[k] | (t.dir[k] << 8));
      mix(t.water[k]);
      mix(t.deck[k]);
    }
  return h;
}

std::vector<std::uint8_t> save_terrain(const Terrain& t) {
  PlainWriter w;
  w.text(t.id);
  for (const int v : {t.width, t.depth, t.chunk}) w.value(static_cast<std::int32_t>(v));
  w.value(t.tile_size);
  w.value(t.step_height);
  w.value(t.version());
  w.array(t.height);
  w.array(t.type);
  w.array(t.flags);
  w.array(t.dir);
  w.array(t.water);
  w.array(t.deck);
  w.array(t.chunk_version);
  const auto& list = t.types->list();
  w.value(static_cast<std::uint32_t>(list.size()));
  for (const TerrainType& s : list) {
    w.text(s.name);
    w.text(s.face);
    for (const double v : {s.priority, s.cost, s.colour.L[0], s.colour.L[1], s.colour.C, s.colour.h, s.glow}) w.value(v);
    w.value(static_cast<std::uint8_t>(s.texture));
    w.value(static_cast<std::uint8_t>((s.buildable ? 1 : 0) | (s.cycle ? 2 : 0)));
  }
  return w.take();
}

Terrain load_terrain(std::span<const std::uint8_t> bytes) {
  PlainReader r(bytes);
  TerrainSpec spec;
  spec.id = r.text();
  spec.width = r.value<std::int32_t>();
  spec.depth = r.value<std::int32_t>();
  spec.chunk = r.value<std::int32_t>();
  spec.tile_size = r.value<double>();
  spec.step_height = r.value<double>();
  const auto version = r.value<std::uint32_t>();
  auto height = r.array<std::int16_t>();
  auto type = r.array<std::uint8_t>();
  auto flags = r.array<std::uint8_t>();
  auto dir = r.array<std::uint8_t>();
  auto water = r.array<std::int16_t>();
  auto deck = r.array<std::int16_t>();
  auto chunk_version = r.array<std::uint32_t>();
  std::vector<TerrainTypeSpec> list(r.value<std::uint32_t>());
  for (TerrainTypeSpec& s : list) {
    s.name = r.text();
    s.face = r.text();
    s.priority = r.value<double>();
    s.cost = r.value<double>();
    s.colour.L[0] = r.value<double>();
    s.colour.L[1] = r.value<double>();
    s.colour.C = r.value<double>();
    s.colour.h = r.value<double>();
    s.glow = r.value<double>();
    s.texture = static_cast<TextureKind>(r.value<std::uint8_t>());
    const auto bits = r.value<std::uint8_t>();
    s.buildable = (bits & 1) != 0;
    s.cycle = (bits & 2) != 0;
  }
  spec.types = std::make_shared<const TerrainTable>(list);
  spec.fill = list.at(0).name;
  Terrain t(spec);
  t.height = std::move(height);
  t.type = std::move(type);
  t.flags = std::move(flags);
  t.dir = std::move(dir);
  t.water = std::move(water);
  t.deck = std::move(deck);
  t.chunk_version = std::move(chunk_version);
  t.version_ = version;
  return t;
}

}  // namespace keel::terrain
