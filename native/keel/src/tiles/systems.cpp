// packages/tiles/src/systems.ts and grid.ts: which tile a cell's neighbours pick, and the grid they read.
#include <algorithm>
#include <cmath>
#include <set>
#include <stdexcept>

#include "keel/plain.hpp"
#include "keel/tiles.hpp"

namespace keel::tiles {

const std::array<int, 8> kDX8{0, 1, 1, 1, 0, -1, -1, -1}, kDZ8{1, 1, 0, -1, -1, -1, 0, 1};

const std::vector<std::string>& tile_systems() {
  static const std::vector<std::string> all{"blend", "blob47", "wang16", "cardinal16", "dual16"};
  return all;
}

int system_code(std::string_view system) {
  const auto& all = tile_systems();
  const auto it = std::find(all.begin(), all.end(), system);
  if (it == all.end()) throw std::runtime_error("Unknown tile system " + std::string(system) + ".");
  return static_cast<int>(it - all.begin());
}

SystemTiles system_tiles(std::string_view system) {
  if (system == "blob47") return {47, 8};
  if (system == "wang16" || system == "cardinal16" || system == "dual16") return {16, 4};
  throw std::runtime_error("Unknown tile atlas system " + std::string(system) + ".");
}

int reduce_blob(int mask) {
  int m = mask & 0x55;
  for (int c = 1; c < 8; c += 2) {
    const int a = (c + 7) & 7, b = (c + 1) & 7;
    if ((mask & (1 << c)) && (mask & (1 << a)) && (mask & (1 << b))) m |= 1 << c;
  }
  return m;
}

const std::vector<int>& blob47() {
  static const std::vector<int> all = [] {
    std::set<int> seen;
    for (int m = 0; m < 256; m += 1) seen.insert(reduce_blob(m));
    return std::vector<int>(seen.begin(), seen.end());
  }();
  return all;
}

std::span<const std::uint8_t> blob_lut() {
  static const Bytes lut = [] {
    Bytes out(256);
    const auto& list = blob47();
    for (int m = 0; m < 256; m += 1) out[m] = static_cast<std::uint8_t>(std::find(list.begin(), list.end(), reduce_blob(m)) - list.begin());
    return out;
  }();
  return lut;
}

int blob_index(int mask) { return blob_lut()[mask & 255]; }

int wang_index(int mask) {
  const auto on = [&](int a, int b, int c) { return (mask & (1 << a)) != 0 && (mask & (1 << b)) != 0 && (mask & (1 << c)) != 0; };
  return (on(0, 1, 2) ? 1 : 0) | (on(2, 3, 4) ? 2 : 0) | (on(4, 5, 6) ? 4 : 0) | (on(6, 7, 0) ? 8 : 0);
}

int cardinal_index(int mask) { return (mask & 1) | ((mask >> 1) & 2) | ((mask >> 2) & 4) | ((mask >> 3) & 8); }

int dual_index(bool ne, bool se, bool sw, bool nw) { return (ne ? 1 : 0) | (se ? 2 : 0) | (sw ? 4 : 0) | (nw ? 8 : 0); }

int tile_for(std::string_view system, int mask) { return system == "blob47" ? blob_index(mask) : system == "wang16" ? wang_index(mask) : cardinal_index(mask); }

std::array<bool, 9> tile_neighbourhood(std::string_view system, int index) {
  if (system == "dual16") {
    const bool ne = (index & 1) != 0, se = (index & 2) != 0, sw = (index & 4) != 0, nw = (index & 8) != 0;
    return {nw, nw || ne, ne, nw || sw, true, ne || se, sw, sw || se, se};
  }
  int mask = 0;
  if (system == "blob47") {
    const auto& list = blob47();
    mask = index >= 0 && index < static_cast<int>(list.size()) ? list[index] : 0;
  } else if (system == "wang16") {
    const std::array<std::array<int, 3>, 4> corners{{{0, 1, 2}, {2, 3, 4}, {4, 5, 6}, {6, 7, 0}}};
    for (int c = 0; c < 4; c += 1)
      if (index & (1 << c))
        for (const int k : corners[c]) mask |= 1 << k;
  } else mask = (index & 1 ? 1 : 0) | (index & 2 ? 4 : 0) | (index & 4 ? 16 : 0) | (index & 8 ? 64 : 0);
  std::array<bool, 9> out{false, false, false, false, true, false, false, false, false};
  for (int k = 0; k < 8; k += 1)
    if (mask & (1 << k)) out[(1 - kDZ8[k]) * 3 + (kDX8[k] + 1)] = true;
  return out;
}

TileGrid::TileGrid(int width, int depth, std::vector<std::string> materials, MaterialRef fill_with) : width_(width), depth_(depth), materials_(std::move(materials)) {
  if (width < 1 || depth < 1 || width > 4096 || depth > 4096) throw std::range_error("A tile grid is 1..4096 cells on a side.");
  if (materials_.empty() || materials_.size() > 8) throw std::range_error("A tile grid has 1..8 materials.");
  if (std::set<std::string>(materials_.begin(), materials_.end()).size() != materials_.size()) throw std::runtime_error("Tile materials must be distinct.");
  cells_.assign(static_cast<std::size_t>(width) * depth, static_cast<std::uint8_t>(index(fill_with)));
}

int TileGrid::index(const MaterialRef& m) const {
  int i;
  if (const int* n = std::get_if<int>(&m)) i = *n;
  else {
    const auto it = std::find(materials_.begin(), materials_.end(), std::get<std::string>(m));
    i = it == materials_.end() ? -1 : static_cast<int>(it - materials_.begin());
  }
  if (i < 0 || i >= static_cast<int>(materials_.size())) throw std::runtime_error("Unknown tile material.");
  return i;
}

int TileGrid::at(int x, int z) const { return cells_[static_cast<std::size_t>(std::min(depth_ - 1, std::max(0, z))) * width_ + std::min(width_ - 1, std::max(0, x))]; }
bool TileGrid::has(int x, int z, int layer) const { return at(x, z) >= layer; }

int TileGrid::mask(int x, int z, int layer) const {
  int m = 0;
  for (int k = 0; k < 8; k += 1)
    if (has(x + kDX8[k], z + kDZ8[k], layer)) m |= 1 << k;
  return m;
}

void TileGrid::set(int x, int z, const MaterialRef& material) {
  if (x < 0 || z < 0 || x >= width_ || z >= depth_) return;
  const int i = index(material);
  std::uint8_t& cell = cells_[static_cast<std::size_t>(z) * width_ + x];
  if (cell == i) return;
  cell = static_cast<std::uint8_t>(i);
  version_ += 1;
}

void TileGrid::fill(const MaterialRef& material) {
  std::fill(cells_.begin(), cells_.end(), static_cast<std::uint8_t>(index(material)));
  version_ += 1;
}

void TileGrid::paint(const MaterialRef& material, const std::function<bool(double, double)>& inside) {
  const int i = index(material);
  for (int z = 0; z < depth_; z += 1)
    for (int x = 0; x < width_; x += 1)
      if (inside(x + 0.5, z + 0.5)) cells_[static_cast<std::size_t>(z) * width_ + x] = static_cast<std::uint8_t>(i);
  version_ += 1;
}

int TileGrid::tile(std::string_view system, int x, int z, int layer) const {
  if (system == "dual16") return dual_index(has(x, z, layer), has(x, z - 1, layer), has(x - 1, z - 1, layer), has(x - 1, z, layer));
  return tile_for(system, mask(x, z, layer));
}

Bytes TileGrid::save() const {
  PlainWriter w;
  w.value<std::int32_t>(width_);
  w.value<std::int32_t>(depth_);
  w.value<std::uint64_t>(materials_.size());
  for (const std::string& m : materials_) w.text(m);
  w.array(cells_);
  w.value<std::uint64_t>(version_);
  return w.take();
}

TileGrid TileGrid::load(std::span<const std::uint8_t> bytes) {
  PlainReader r(bytes);
  const int width = r.value<std::int32_t>(), depth = r.value<std::int32_t>();
  std::vector<std::string> materials(r.value<std::uint64_t>());
  for (std::string& m : materials) m = r.text();
  TileGrid out(width, depth, std::move(materials));
  out.cells_ = r.array<std::uint8_t>();
  out.version_ = r.value<std::uint64_t>();
  return out;
}

std::vector<TilePart> grid_parts(const TileGrid& grid) {
  std::vector<TilePart> out;
  for (int i = 0; i < static_cast<int>(grid.materials().size()); i += 1) out.push_back({grid.materials()[i], "material", i});
  return out;
}

std::vector<TilePart> atlas_parts(const TileAtlas& atlas) {
  std::vector<TilePart> out;
  const int count = system_tiles(atlas.system).count;
  for (int i = 0; i < count; i += 1) out.push_back({atlas.system + ".tile[" + std::to_string(i) + "]", "tile", i});
  return out;
}

}  // namespace keel::tiles
