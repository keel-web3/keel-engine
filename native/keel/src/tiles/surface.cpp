// packages/tiles/src/surface.ts: a grid drawn by keel/lit as one mesh, one LitMaterial and a shader patch. Each material's look is
// a row of plain tables; the patch hands those tables to the shader.
#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "glsl.hpp"
#include "keel/js_math.hpp"
#include "keel/jsmath.hpp"
#include "keel/lit_geometry.hpp"
#include "keel/plain.hpp"
#include "keel/tiles.hpp"

namespace keel::tiles {

using namespace keel::lit;

namespace {

std::shared_ptr<Geometry> surface_geometry(const TileGrid& grid, double cell, const std::array<double, 2>& origin, const TileSurfaceSpec& spec) {
  const int W = grid.width(), D = grid.depth();
  const auto* heights = std::get_if<std::vector<float>>(&spec.height);
  const double flat = heights == nullptr ? std::get<double>(spec.height) : 0;
  if (heights != nullptr && heights->size() != static_cast<std::size_t>(W + 1) * (D + 1)) throw std::runtime_error("A tile surface needs one height per grid vertex.");
  std::vector<double> positions(static_cast<std::size_t>(W + 1) * (D + 1) * 3);
  for (int j = 0; j <= D; j += 1) {
    for (int i = 0; i <= W; i += 1) {
      const std::size_t v = static_cast<std::size_t>(j) * (W + 1) + i;
      positions[v * 3] = origin[0] + i * cell;
      positions[v * 3 + 1] = heights == nullptr ? flat : static_cast<double>((*heights)[v]);
      positions[v * 3 + 2] = origin[1] + j * cell;
    }
  }
  std::vector<double> index;
  index.reserve(static_cast<std::size_t>(W) * D * 6);
  for (int j = 0; j < D; j += 1) {
    for (int i = 0; i < W; i += 1) {
      const double a = j * (W + 1) + i, b = a + 1, c = a + W + 1, d = c + 1;
      index.insert(index.end(), {a, c, b, b, c, d});
    }
  }
  auto geometry = std::make_shared<Geometry>();
  geometry->setAttribute("position", std::make_shared<Attribute>(TypedArray(ArrayKind::f32, positions), 3));
  geometry->setIndex(index);
  geometry->computeVertexNormals();
  return geometry;
}

std::shared_ptr<DataTexture> byte_texture(const Bytes& bytes, int width, int height, const char* format) {
  std::vector<double> values(bytes.begin(), bytes.end());
  TextureOptions options = DataTexture::data_options();
  options.format = format;
  options.type = "u8";
  return std::make_shared<DataTexture>(TypedArray(ArrayKind::u8, values), width, height, options);
}

std::shared_ptr<DataTexture> red_texture(const Bytes& bytes, int width, int height) {
  auto t = byte_texture(bytes, width, height, "red");
  t->unpackAlignment = 1;
  return t;
}

void write_doubles(PlainWriter& w, std::span<const double> values) {
  for (const double v : values) w.value<double>(v);
}

}  // namespace

int pattern_code(std::string_view pattern) {
  static const std::array<std::string_view, 7> all{"flat", "noise", "speckle", "cobble", "ripple", "tufts", "stripes"};
  const auto it = std::find(all.begin(), all.end(), pattern);
  if (it == all.end()) throw std::runtime_error("Unknown tile pattern " + std::string(pattern) + ".");
  return static_cast<int>(it - all.begin());
}

TileSurface::TileSurface(std::shared_ptr<TileGrid> grid, const TileSurfaceSpec& spec) : grid_(std::move(grid)), clip_(spec.clip) {
  const TileGrid& g = *grid_;
  TileSurfaceData& d = data_;
  d.cell = spec.cell;
  d.origin = spec.origin;
  d.roughness = spec.roughness;
  d.texels = static_cast<int>(js::max(1, jsmath::round(spec.texels)));
  d.count = static_cast<int>(g.materials().size());
  if (d.count > kMaxTileMaterials) throw std::range_error("A tile surface draws up to 8 materials.");
  for (auto& c : d.ramp) c = {1, 1, 1};
  for (int i = 0; i < d.count; i += 1) {
    const std::string& name = g.materials()[i];
    const auto found = spec.materials.find(name);
    if (found == spec.materials.end()) throw std::runtime_error("Tile material " + name + " has no look.");
    const TileMaterialSpec& m = found->second;
    const std::string system = i == 0 ? "blend" : m.system;
    TileLook& look = d.looks[i];
    int slot = -1;
    if (system != "blend") {
      if (m.atlas == nullptr || m.atlas->system != system) throw std::runtime_error("Tile material " + name + " needs a " + system + " atlas.");
      slot = static_cast<int>(d.atlases.size());
      if (slot >= 4) throw std::range_error("A tile surface holds up to 4 atlases.");
      d.atlases.push_back(*m.atlas);
      look.c = {static_cast<double>(m.atlas->tile), static_cast<double>(system_tiles(system).cols), static_cast<double>(m.atlas->rows), static_cast<double>(m.atlas->variants)};
      look.b[3] = m.atlas->mode == "color" ? 1 : 0;
    }
    look.a = {static_cast<double>(system_code(system)), static_cast<double>(pattern_code(m.pattern)), m.scale, js::min(0.5, js::max(0, m.rough))};
    look.b[0] = m.rim ? 1 : 0;
    look.b[1] = js::min(3, js::max(0, m.shadow));
    look.b[2] = slot;
    for (int k = 0; k < 4; k += 1) d.ramp[i * 4 + k] = {m.ramp[k].r, m.ramp[k].g, m.ramp[k].b};
  }
  if (spec.clip) {
    const int w = g.width() * d.texels, h = g.depth() * d.texels;
    d.mask.resize(static_cast<std::size_t>(w) * h);
    for (int y = 0; y < h; y += 1)
      for (int x = 0; x < w; x += 1) d.mask[static_cast<std::size_t>(y) * w + x] = spec.clip(d.origin[0] + ((x + 0.5) / d.texels) * d.cell, d.origin[1] + ((y + 0.5) / d.texels) * d.cell) ? 255 : 0;
  }
  d.geometry = surface_geometry(g, d.cell, d.origin, spec);
  build();
}

TileSurface::TileSurface(std::shared_ptr<TileGrid> grid, TileSurfaceData data, std::function<bool(double, double)> clip) : grid_(std::move(grid)), data_(std::move(data)), clip_(std::move(clip)) { build(); }

void TileSurface::build() {
  const TileGrid& g = *grid_;
  const TileSurfaceData& d = data_;
  cells_.assign(static_cast<std::size_t>(g.width()) * g.depth(), 0);
  cell_texture_ = red_texture(cells_, g.width(), g.depth());
  const Bytes lut(blob_lut().begin(), blob_lut().end());
  auto lut_texture = red_texture(lut, 256, 1);
  const Bytes white{255, 255, 255, 255};
  auto fill = byte_texture(white, 1, 1, "rgba");
  std::array<TexturePtr, 4> atlases{fill, fill, fill, fill};
  for (std::size_t i = 0; i < d.atlases.size(); i += 1) atlases[i] = byte_texture(d.atlases[i].rgba, d.atlases[i].width, d.atlases[i].height, "rgba");
  TexturePtr mask = fill;
  if (!d.mask.empty()) mask = red_texture(d.mask, g.width() * d.texels, g.depth() * d.texels);
  std::vector<double> A, B, C, ramp;
  for (const TileLook& look : d.looks) {
    A.insert(A.end(), look.a.begin(), look.a.end());
    B.insert(B.end(), look.b.begin(), look.b.end());
    C.insert(C.end(), look.c.begin(), look.c.end());
  }
  for (const auto& c : d.ramp) ramp.insert(ramp.end(), c.begin(), c.end());
  patch_ = {};
  patch_.vertexHead = kTileVertexHead;
  patch_.fragmentHead = kTileFragmentHead;
  patch_.vertex = {{"#include <begin_vertex>", kTileVertexBegin}};
  patch_.fragment = {{"#include <map_fragment>", kTileFragmentMap}};
  patch_.cacheKey = "keel-tiles";
  patch_.uniforms = {
      {"uTileFrame", {Vector4(d.origin[0], d.origin[1], d.cell, 0)}},
      {"uTileCells", {TexturePtr(cell_texture_)}},
      {"uTileMask", {mask}},
      {"uTileLut", {TexturePtr(lut_texture)}},
      {"uTileAtlas0", {atlases[0]}},
      {"uTileAtlas1", {atlases[1]}},
      {"uTileAtlas2", {atlases[2]}},
      {"uTileAtlas3", {atlases[3]}},
      {"uTileGrid", {Vector4(g.width(), g.depth(), d.texels, d.time)}},
      {"uTileA", {A}},
      {"uTileB", {B}},
      {"uTileC", {C}},
      {"uTileRamp", {ramp}},
      {"uTileCount", {static_cast<double>(d.count)}},
      {"uTileMasked", {d.mask.empty() ? 0.0 : 1.0}},
  };
  material_ = std::make_shared<LitMaterial>();
  material_->color.set(std::string_view("#ffffff"));
  material_->roughness = d.roughness;
  material_->metalness = 0;
  material_->userData["voxelDitherKeep"] = "true";
  mesh_ = std::make_shared<Mesh>(d.geometry, MaterialPtr(material_));
  mesh_->receiveShadow = true;
  mesh_->name = "keel-tiles";
  update();
}

void TileSurface::update() {
  if (uploaded_ && *uploaded_ == grid_->version()) return;
  cells_ = grid_->cells();
  const std::vector<double> values(cells_.begin(), cells_.end());
  cell_texture_->image()->data = TypedArray(ArrayKind::u8, values);
  cell_texture_->needsUpdate();
  uploaded_ = grid_->version();
}

void TileSurface::setRamp(const MaterialRef& material, const std::array<Color, 4>& ramp) {
  const int i = grid_->index(material);
  auto& flat = std::get<std::vector<double>>(patch_uniform(patch_, "uTileRamp").value);
  for (int k = 0; k < 4; k += 1) {
    data_.ramp[i * 4 + k] = {ramp[k].r, ramp[k].g, ramp[k].b};
    for (int c = 0; c < 3; c += 1) flat[(i * 4 + k) * 3 + c] = data_.ramp[i * 4 + k][c];
  }
}

void TileSurface::setTime(double seconds) {
  data_.time = seconds;
  std::get<Vector4>(patch_uniform(patch_, "uTileGrid").value).w = seconds;
}

std::optional<std::array<int, 2>> TileSurface::cellAt(double x, double z) const {
  const double i = std::floor((x - data_.origin[0]) / data_.cell), j = std::floor((z - data_.origin[1]) / data_.cell);
  if (i < 0 || j < 0 || i >= grid_->width() || j >= grid_->depth()) return std::nullopt;
  return std::array<int, 2>{static_cast<int>(i), static_cast<int>(j)};
}

std::optional<std::string> TileSurface::materialAt(double x, double z) const {
  const auto c = cellAt(x, z);
  if (!c) return std::nullopt;
  return grid_->materials()[grid_->at((*c)[0], (*c)[1])];
}

bool TileSurface::covers(double x, double z) const { return cellAt(x, z).has_value() && (!clip_ || clip_(x, z)); }

Bytes TileSurface::save() const {
  PlainWriter w;
  const Bytes grid = grid_->save();
  w.array(grid);
  w.value<double>(data_.cell);
  w.value<double>(data_.roughness);
  w.value<double>(data_.time);
  w.value(data_.origin);
  w.value<std::int32_t>(data_.texels);
  w.value<std::int32_t>(data_.count);
  for (const TileLook& l : data_.looks) {
    write_doubles(w, l.a);
    write_doubles(w, l.b);
    write_doubles(w, l.c);
  }
  for (const auto& c : data_.ramp) write_doubles(w, c);
  w.value<std::uint64_t>(data_.atlases.size());
  for (const TileAtlas& a : data_.atlases) w.array(save_tile_atlas(a));
  w.array(data_.mask);
  w.array(save_geometry(*data_.geometry));
  return w.take();
}

TileSurface TileSurface::load(std::span<const std::uint8_t> bytes, std::function<bool(double, double)> clip) {
  PlainReader r(bytes);
  const Bytes grid = r.array<std::uint8_t>();
  TileSurfaceData d;
  d.cell = r.value<double>();
  d.roughness = r.value<double>();
  d.time = r.value<double>();
  d.origin = r.value<std::array<double, 2>>();
  d.texels = r.value<std::int32_t>();
  d.count = r.value<std::int32_t>();
  for (TileLook& l : d.looks) {
    for (double& v : l.a) v = r.value<double>();
    for (double& v : l.b) v = r.value<double>();
    for (double& v : l.c) v = r.value<double>();
  }
  for (auto& c : d.ramp)
    for (double& v : c) v = r.value<double>();
  const auto atlases = r.value<std::uint64_t>();
  for (std::uint64_t i = 0; i < atlases; i += 1) d.atlases.push_back(load_tile_atlas(r.array<std::uint8_t>()));
  d.mask = r.array<std::uint8_t>();
  d.geometry = load_geometry(r.array<std::uint8_t>());
  return TileSurface(std::make_shared<TileGrid>(TileGrid::load(grid)), std::move(d), std::move(clip));
}

}  // namespace keel::tiles
