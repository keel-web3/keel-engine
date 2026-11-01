// Ground with depth: the surface drawn again in stacked shells, each texel kept only as high as a height function says it reaches:
// packages/flora/src/shells.ts. The shells take the surface's own vertex buffers; what they add is one attribute per layer.
#include <algorithm>
#include <stdexcept>

#include "keel/flora.hpp"
#include "keel/lit_geometry.hpp"
#include "keel/plain.hpp"
#include "glsl.hpp"

namespace keel::flora {

using namespace keel::lit;

const std::vector<std::string>& shell_kinds() {
  static const std::vector<std::string> all{"none", "fuzz", "moss", "pebbles", "cracks", "ripples", "mounds", "strata", "litter"};
  return all;
}

GroundShells::GroundShells(GroundShellSpec spec) : spec_(std::move(spec)) {
  if (spec_.looks.size() > kMaxShellMaterials) throw std::range_error("Ground shells hold up to 8 looks.");
  const int layers = spec_.layers;
  TextureOptions options = DataTexture::data_options();
  options.format = "red";
  TypedArray data(ArrayKind::u8, static_cast<int>(spec_.cells.size()));
  data.bytes = spec_.cells;
  auto cells = std::make_shared<DataTexture>(std::move(data), spec_.width, spec_.depth, options);
  cells->unpackAlignment = 1;
  cells->needsUpdate();
  std::vector<double> A, low, high;
  for (int i = 0; i < kMaxShellMaterials; i += 1) {
    const bool has = i < static_cast<int>(spec_.looks.size()) && spec_.looks[i].has_value();
    if (!has) {
      A.insert(A.end(), {0, 1, 0, 0});
      low.insert(low.end(), {1, 1, 1});
      high.insert(high.end(), {1, 1, 1});
      continue;
    }
    const ShellLook& look = *spec_.looks[i];
    const auto kinds = shell_kinds();
    const auto it = std::find(kinds.begin(), kinds.end(), look.kind);
    A.insert(A.end(), {it == kinds.end() ? -1.0 : static_cast<double>(it - kinds.begin()), look.scale, look.height, look.give});
    low.insert(low.end(), {look.low.r, look.low.g, look.low.b});
    high.insert(high.end(), {look.high.r, look.high.g, look.high.b});
  }
  patch_.vertexHead = kShellVertexHead;
  patch_.fragmentHead = kShellFragmentHead;
  patch_.vertex = {{"#include <begin_vertex>", kShellVertexBegin}};
  patch_.fragment = {{"#include <map_fragment>", kShellFragmentMap}};
  patch_.cacheKey = "keel-shells";
  patch_.shared = {spec_.motion->uniforms()};
  patch_.uniforms = {
      {"uShellCells", {TexturePtr(cells)}},
      {"uShellFrame", {Vector4(spec_.origin[0], spec_.origin[1], spec_.cell, spec_.width)}},
      {"uShellSize", {Vector4(spec_.height, spec_.far_, spec_.texels, spec_.depth)}},
      {"uShellA", {A}},
      {"uShellLow", {low}},
      {"uShellHigh", {high}},
  };
  auto geometry = std::make_shared<Geometry>();
  for (const char* name : {"position", "normal"}) geometry->setAttribute(name, spec_.geometry->getAttribute(name));
  geometry->setIndex(spec_.geometry->index);
  auto layer = std::make_shared<InstanceAttribute>(TypedArray(ArrayKind::f32, layers), 1);
  for (int i = 0; i < layers; i += 1) layer->array.set(i, static_cast<double>(i + 1) / layers);
  geometry->setAttribute("aShellLayer", layer);
  material_ = std::make_shared<LitMaterial>();
  material_->color.set(std::string_view("#ffffff"));
  material_->roughness = 0.95;
  material_->metalness = 0;
  material_->userData["voxelDitherKeep"] = "true";
  mesh_ = std::make_shared<Instances>(std::move(geometry), MaterialPtr(material_), layers);
  mesh_->receiveShadow = true;
  mesh_->frustumCulled = false;
  mesh_->name = "keel-shells";
}

Bytes GroundShells::save() const {
  PlainWriter w;
  w.array(save_geometry(*spec_.geometry));
  w.array(spec_.cells);
  w.value(std::array<std::int32_t, 3>{spec_.width, spec_.depth, spec_.layers});
  w.value(std::array<double, 6>{spec_.cell, spec_.origin[0], spec_.origin[1], spec_.height, spec_.texels, spec_.far_});
  w.value<std::uint64_t>(spec_.looks.size());
  for (const auto& look : spec_.looks) {
    w.value<std::uint8_t>(look ? 1 : 0);
    if (!look) continue;
    w.text(look->kind);
    w.value(std::array<double, 9>{look->scale, look->height, look->give, look->low.r, look->low.g, look->low.b, look->high.r, look->high.g, look->high.b});
  }
  return w.take();
}

std::unique_ptr<GroundShells> GroundShells::load(std::span<const std::uint8_t> bytes, std::shared_ptr<FloraMotion> motion) {
  PlainReader r(bytes);
  GroundShellSpec spec;
  spec.motion = std::move(motion);
  spec.geometry = load_geometry(r.array<std::uint8_t>());
  spec.cells = r.array<std::uint8_t>();
  const auto ints = r.value<std::array<std::int32_t, 3>>();
  spec.width = ints[0];
  spec.depth = ints[1];
  spec.layers = ints[2];
  const auto n = r.value<std::array<double, 6>>();
  spec.cell = n[0];
  spec.origin = {n[1], n[2]};
  spec.height = n[3];
  spec.texels = n[4];
  spec.far_ = n[5];
  const auto looks = r.value<std::uint64_t>();
  for (std::uint64_t i = 0; i < looks; i += 1) {
    if (r.value<std::uint8_t>() == 0) {
      spec.looks.push_back(std::nullopt);
      continue;
    }
    ShellLook look;
    look.kind = r.text();
    const auto v = r.value<std::array<double, 9>>();
    look.scale = v[0];
    look.height = v[1];
    look.give = v[2];
    look.low.r = v[3];
    look.low.g = v[4];
    look.low.b = v[5];
    look.high.r = v[6];
    look.high.g = v[7];
    look.high.b = v[8];
    spec.looks.push_back(std::move(look));
  }
  return std::make_unique<GroundShells>(std::move(spec));
}

}  // namespace keel::flora
