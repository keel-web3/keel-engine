// A field of real 3D plants, every kind and variant its own instanced mesh over one LitMaterial, three levels chosen on the CPU:
// packages/flora/src/plant-field.ts. On top of the TS: a level holds which placement each instance came from, its shape is the one
// shared copy, and a view can say what it will need so those pieces build ahead.
#include <cmath>
#include <cstring>
#include <map>
#include <stdexcept>

#include "keel/dmath.hpp"
#include "keel/flora.hpp"
#include "keel/js_math.hpp"
#include "keel/js_seeded.hpp"
#include "keel/jsmath.hpp"
#include "keel/plain.hpp"
#include "glsl.hpp"

namespace keel::flora {
namespace {

using namespace keel::lit;
constexpr int kStride = 16;
constexpr std::array<double, 3> kLevelDetail{1.8, 0.7, 0.22};

Vector2& grow_of(Uniforms& grow) { return std::get<Vector2>(grow.at(0).second.value); }

double wrapped(double variant, double variants) { return std::fmod(std::fmod(variant, variants) + variants, variants); }

std::array<double, 3> colour(const Color& c) { return {c.r, c.g, c.b}; }

void write_colour(PlainWriter& w, const Color& c) { w.value(colour(c)); }
Color read_colour(PlainReader& r) {
  const auto v = r.value<std::array<double, 3>>();
  Color c;
  c.r = v[0];
  c.g = v[1];
  c.b = v[2];
  return c;
}

}  // namespace

std::string_view flora_motion_head() { return kFloraMotionHead; }

PatchedMaterial plant_material(const FloraMotion& motion, const std::shared_ptr<Uniforms>& grow, bool world, Uniforms extra) {
  PatchedMaterial out;
  out.material = std::make_shared<LitMaterial>();
  out.material->color.set(std::string_view("#ffffff"));
  out.material->roughness = 0.85;
  out.material->metalness = 0;
  out.material->side = "both";
  if (world) out.material->defines.push_back({"PLANT_WORLD", ""});
  out.material->userData["voxelDitherKeep"] = "true";
  out.patch.vertexHead = kPlantVertexHead;
  out.patch.fragmentHead = kPlantFragmentHead;
  out.patch.vertex = {{"#include <begin_vertex>", kPlantVertexBegin}};
  out.patch.fragment = {{"#include <map_fragment>", kPlantFragmentMap}};
  out.patch.uniforms = std::move(extra);
  out.patch.shared = {motion.uniforms(), grow};
  out.patch.cacheKey = std::string("keel-plants|") + (world ? "world" : "instanced");
  return out;
}

PlantInstance plant_instance(const PlantPlacement& p, const PlantDef& def, double reach) {
  PlantInstance out;
  const Vector3 pos(p.x, p.y, p.z), up(0, 1, 0), lean(1, 0, 0);
  Quaternion q, t;
  q.setFromAxisAngle(up, p.yaw);
  if (p.tilt != 0 && !std::isnan(p.tilt)) {
    t.setFromAxisAngle(lean, p.tilt);
    q.multiply(t);
  }
  const double wide = p.size * p.wide;
  const Vector3 scl(wide, p.size, wide);
  Matrix4 m;
  m.compose(pos, q, scl);
  for (int i = 0; i < 16; i += 1) out.matrix[i] = static_cast<float>(m.elements[i]);
  const Color bloom = p.bloom.value_or(p.tint);
  out.tint = {static_cast<float>(p.tint.r), static_cast<float>(p.tint.g), static_cast<float>(p.tint.b)};
  out.bloom = {static_cast<float>(bloom.r), static_cast<float>(bloom.g), static_cast<float>(bloom.b)};
  const double beat = std::fmod(std::fmod(jsmath::sin(p.x * 12.9898 + p.z * 78.233) * 43758.5453, 1.0) + 1, 1.0);
  out.life = {static_cast<float>(beat), static_cast<float>(def.sway.value_or(1))};
  const double big = js::max(p.size, wide * 0.6);
  out.edges = {static_cast<float>(def.group == "object" ? -1 : reach * (4 + big * 6)), static_cast<float>(reach * (14 + big * 16)), static_cast<float>(reach * (42 + big * 70))};
  return out;
}

PlantField::PlantField(PlantFieldSpec spec, std::vector<PlantPlacement> placements) : spec_(std::move(spec)), placements_(std::move(placements)) {
  grow_ = std::make_shared<Uniforms>(Uniforms{{"uPlantGrow", {Vector2(1, 2)}}});
  look_ = plant_material(*spec_.motion, grow_, false);
  root_ = std::make_shared<Group>();
  root_->name = "keel-plants";
  std::map<std::pair<std::string, double>, int> groups;
  for (std::uint32_t i = 0; i < placements_.size(); i += 1) {
    const PlantPlacement& p = placements_[i];
    const std::pair<std::string, double> key{p.kind, wrapped(p.variant, spec_.variants)};
    const auto [it, fresh] = groups.try_emplace(key, static_cast<int>(stands_.size()));
    if (fresh) {
      stands_.emplace_back();
      stands_.back().kind = key.first;
      stands_.back().variant = key.second;
    }
    stands_[it->second].list.push_back(i);
  }
  for (Stand& stand : stands_) {
    const PlantDef& def = plant_def(stand.kind);
    const std::size_t n = stand.list.size();
    stand.matrices.resize(n * kStride);
    stand.tint.resize(n * 3);
    stand.bloom.resize(n * 3);
    stand.life.resize(n * 2);
    stand.edges.resize(n * 3);
    for (std::size_t i = 0; i < n; i += 1) {
      const PlantInstance one = plant_instance(placements_[stand.list[i]], def, spec_.reach);
      std::memcpy(&stand.matrices[i * kStride], one.matrix.data(), sizeof(one.matrix));
      std::memcpy(&stand.tint[i * 3], one.tint.data(), sizeof(one.tint));
      std::memcpy(&stand.bloom[i * 3], one.bloom.data(), sizeof(one.bloom));
      std::memcpy(&stand.life[i * 2], one.life.data(), sizeof(one.life));
      std::memcpy(&stand.edges[i * 3], one.edges.data(), sizeof(one.edges));
    }
  }
  place(0, 200, 0);
}

PlantLevel& PlantField::level(Stand& stand, int l) {
  if (stand.levels[l] != nullptr) return *stand.levels[l];
  const int n = static_cast<int>(stand.list.size());
  const PlantDef& def = plant_def(stand.kind);
  const double thin = l == 0 ? 1 : n > 400 ? 0.5 : n > 120 ? 0.75 : 1;
  const double seed = js::to_uint32(spec_.seed * 2654435761.0 + static_cast<double>(stand.kind.size()) * 7919 + stand.variant * 104729 + l * 17);
  auto built = std::make_unique<PlantLevel>();
  built->shape = shared_plant(stand.kind, seed, spec_.detail * kLevelDetail[def.group == "object" && l == 1 ? 0 : l] * thin);
  const Geometry& shape = *built->shape->geometry;
  auto geometry = std::make_shared<Geometry>();
  for (const std::string& name : shape.attributeOrder) geometry->setAttribute(name, shape.attributes.at(name));
  geometry->setIndex(shape.index);
  geometry->boundingSphere = shape.boundingSphere;
  const auto attribute = [&](const char* name, int size) {
    auto a = std::make_shared<InstanceAttribute>(TypedArray(ArrayKind::f32, n * size), size);
    geometry->setAttribute(name, a);
    return a;
  };
  built->tint = attribute("aPlantTint", 3);
  built->bloom = attribute("aPlantBloom", 3);
  built->life = attribute("aPlantLife", 2);
  built->band = attribute("aPlantBand", 4);
  built->mesh = std::make_shared<Instances>(geometry, MaterialPtr(look_.material), n);
  built->mesh->count = 0;
  built->mesh->castShadow = spec_.shadows && def.shadow.value_or(false) && l < 2;
  built->mesh->receiveShadow = true;
  built->mesh->frustumCulled = false;
  built->ids.assign(n, 0);
  built->triangles = (shape.index != nullptr ? shape.index->count : 0) / 3.0;
  root_->add(built->mesh);
  meshes_.push_back(built->mesh);
  built_.push_back(built.get());
  stand.levels[l] = std::move(built);
  return *stand.levels[l];
}

void PlantField::place(double x, double y, double z) {
  counts_ = {0, 0, 0};
  triangles_ = 0;
  for (Stand& stand : stands_) {
    const int n = static_cast<int>(stand.list.size());
    std::array<int, 3> used{0, 0, 0};
    for (int i = 0; i < n; i += 1) {
      const int o = i * kStride;
      const double d = dhypot(static_cast<double>(stand.matrices[o + 12]) - x, static_cast<double>(stand.matrices[o + 13]) - y, static_cast<double>(stand.matrices[o + 14]) - z);
      double start = -1e4;
      for (int l = 0; l < 3; l += 1) {
        const double end = stand.edges[i * 3 + l], width = l == 2 ? end * 0.2 : js::min(end * 0.05, 1);
        if (d >= start - width * 1.5 && d <= end + width * 1.5) {
          PlantLevel& to = level(stand, l);
          const int at = used[l];
          used[l] = at + 1;
          std::memcpy(to.mesh->instanceMatrix->array.bytes.data() + static_cast<std::size_t>(at) * kStride * 4, &stand.matrices[o], kStride * 4);
          std::memcpy(to.tint->array.bytes.data() + static_cast<std::size_t>(at) * 12, &stand.tint[i * 3], 12);
          std::memcpy(to.bloom->array.bytes.data() + static_cast<std::size_t>(at) * 12, &stand.bloom[i * 3], 12);
          std::memcpy(to.life->array.bytes.data() + static_cast<std::size_t>(at) * 8, &stand.life[i * 2], 8);
          const std::array<float, 4> band{static_cast<float>(start), static_cast<float>(end), static_cast<float>(width), static_cast<float>(l == 2 ? 2 : l)};
          std::memcpy(to.band->array.bytes.data() + static_cast<std::size_t>(at) * 16, band.data(), 16);
          to.ids[at] = stand.list[i];
        }
        start = end;
      }
    }
    for (int l = 0; l < 3; l += 1) {
      PlantLevel* to = stand.levels[l].get();
      if (to == nullptr) continue;
      to->mesh->count = used[l];
      to->mesh->instanceMatrix->needsUpdate();
      to->tint->needsUpdate();
      to->bloom->needsUpdate();
      to->life->needsUpdate();
      to->band->needsUpdate();
      counts_[l] += used[l];
      triangles_ += used[l] * to->triangles;
    }
  }
}

void PlantField::setView(double x, double y, double z) {
  Vector3 eye(x, y, z);
  root_->worldToLocal(eye);
  if (at_ && dhypot(eye.x - (*at_)[0], eye.y - (*at_)[1], eye.z - (*at_)[2]) < 0.75) return;
  at_ = {eye.x, eye.y, eye.z};
  place(eye.x, eye.y, eye.z);
}

void PlantField::setGrow(double amount) { grow_of(*grow_).x = js::max(0.001, amount); }

std::vector<std::array<int, 2>> PlantField::needed(double x, double y, double z) const {
  std::vector<std::array<int, 2>> out;
  for (std::size_t s = 0; s < stands_.size(); s += 1) {
    const Stand& stand = stands_[s];
    std::array<bool, 3> listed{false, false, false};
    for (std::size_t i = 0; i < stand.list.size(); i += 1) {
      const std::size_t o = i * kStride;
      const double d = dhypot(static_cast<double>(stand.matrices[o + 12]) - x, static_cast<double>(stand.matrices[o + 13]) - y, static_cast<double>(stand.matrices[o + 14]) - z);
      double start = -1e4;
      for (int l = 0; l < 3; l += 1) {
        const double end = stand.edges[i * 3 + l], width = l == 2 ? end * 0.2 : js::min(end * 0.05, 1);
        if (d >= start - width * 1.5 && d <= end + width * 1.5 && stand.levels[l] == nullptr && !listed[l]) {
          listed[l] = true;
          out.push_back({static_cast<int>(s), l});
        }
        start = end;
      }
    }
  }
  return out;
}

void PlantField::prepare(int stand, int l) { level(stands_.at(stand), l); }

Bytes PlantField::save() const {
  PlainWriter w;
  w.value(std::array<double, 4>{spec_.variants, spec_.detail, spec_.reach, spec_.seed});
  w.value<std::uint8_t>(spec_.shadows ? 1 : 0);
  w.value<std::uint64_t>(placements_.size());
  for (const PlantPlacement& p : placements_) {
    w.text(p.kind);
    w.value(std::array<double, 8>{p.x, p.y, p.z, p.variant, p.size, p.wide, p.yaw, p.tilt});
    write_colour(w, p.tint);
    write_colour(w, p.bloom.value_or(p.tint));
  }
  std::vector<std::array<std::int32_t, 2>> built;
  for (const PlantLevel* level : built_)
    for (std::size_t s = 0; s < stands_.size(); s += 1)
      for (int l = 0; l < 3; l += 1)
        if (stands_[s].levels[l].get() == level) built.push_back({static_cast<std::int32_t>(s), l});
  w.array(built);
  w.value<std::uint8_t>(at_ ? 1 : 0);
  w.value(at_.value_or(std::array<double, 3>{0, 0, 0}));
  w.value(std::array<double, 2>{grow_of(*grow_).x, grow_of(*grow_).y});
  return w.take();
}

std::unique_ptr<PlantField> PlantField::load(std::span<const std::uint8_t> bytes, std::shared_ptr<FloraMotion> motion) {
  PlainReader r(bytes);
  PlantFieldSpec spec;
  spec.motion = std::move(motion);
  const auto numbers = r.value<std::array<double, 4>>();
  spec.variants = numbers[0];
  spec.detail = numbers[1];
  spec.reach = numbers[2];
  spec.seed = numbers[3];
  spec.shadows = r.value<std::uint8_t>() != 0;
  std::vector<PlantPlacement> placements(static_cast<std::size_t>(r.value<std::uint64_t>()));
  for (PlantPlacement& p : placements) {
    p.kind = r.text();
    const auto v = r.value<std::array<double, 8>>();
    p.x = v[0];
    p.y = v[1];
    p.z = v[2];
    p.variant = v[3];
    p.size = v[4];
    p.wide = v[5];
    p.yaw = v[6];
    p.tilt = v[7];
    p.tint = read_colour(r);
    p.bloom = read_colour(r);
  }
  auto field = std::make_unique<PlantField>(std::move(spec), std::move(placements));
  for (const auto& b : r.array<std::array<std::int32_t, 2>>()) field->prepare(b[0], b[1]);
  const bool viewed = r.value<std::uint8_t>() != 0;
  const auto at = r.value<std::array<double, 3>>();
  if (viewed) field->setView(at[0], at[1], at[2]);
  const auto grow = r.value<std::array<double, 2>>();
  grow_of(*field->grow_).x = grow[0];
  grow_of(*field->grow_).y = grow[1];
  return field;
}

}  // namespace keel::flora
