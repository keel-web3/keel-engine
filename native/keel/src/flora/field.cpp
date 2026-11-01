// A foliage field: every plant one instance of crossed sprite cards, of 3D blades, or of both: packages/flora/src/field.ts. Placement i
// is instance i of each mesh, so what a card belongs to is its instance id.
#include <algorithm>
#include <cmath>
#include <set>
#include <stdexcept>

#include "keel/flora.hpp"
#include "keel/js_math.hpp"
#include "keel/jsmath.hpp"
#include "keel/plain.hpp"
#include "glsl.hpp"

namespace keel::flora {
namespace {

using namespace keel::lit;

std::array<double, 3> colour(const Color& c) { return {c.r, c.g, c.b}; }
Color from(const std::array<double, 3>& v) {
  Color c;
  c.r = v[0];
  c.g = v[1];
  c.b = v[2];
  return c;
}

}  // namespace

FloraField::FloraField(FloraFieldSpec spec, std::vector<FloraPlacement> placements) : spec_(std::move(spec)), placements_(std::move(placements)) {
  capacity_ = static_cast<int>(js::max(1, spec_.capacity.value_or(static_cast<double>(placements_.size()))));
  const FloraAtlas& atlas = *spec_.atlas;
  const double aspect = static_cast<double>(atlas.cell[0]) / atlas.cell[1];
  TypedArray pixels(ArrayKind::u8, static_cast<int>(atlas.rgba.size()));
  pixels.bytes = atlas.rgba;
  texture_ = std::make_shared<DataTexture>(std::move(pixels), atlas.width, atlas.height);
  texture_->needsUpdate();
  if (spec_.motion != nullptr) wind_ = spec_.motion->uniforms();
  else wind_ = std::make_shared<Uniforms>(Uniforms{{"uFloraWind", {Vector4(0, 1, 0, 0)}}});
  std::vector<double> push;
  for (int i = 0; i < kMaxPushers; i += 1) push.insert(push.end(), {0, 0, 1, 0});
  shared_ = std::make_shared<Uniforms>(Uniforms{
      {"uFloraPush", {push}},
      {"uFloraAtlas", {TexturePtr(texture_)}},
      {"uFloraCell", {Vector4(static_cast<double>(atlas.cell[0]) / atlas.width, static_cast<double>(atlas.cell[1]) / atlas.height, atlas.cols, 0)}},
      {"uFloraAccent", {spec_.accent}},
      {"uFloraRoot", {Vector2(spec_.rootShade, spec_.rootHeight)}},
      {"uFloraThin", {Vector3(spec_.thinFrom, spec_.thinTo, spec_.thinKeep)}},
  });
  root_ = std::make_shared<Group>();
  root_->name = "keel-flora";
  if (spec_.style != "blades") cards_ = build(cross_cards(spec_.planes, {.aspect = aspect}), true, 2);
  if (spec_.style != "cards") blades_ = build(blade_clump({.seed = spec_.seed}), false, 1);
  for (const auto* part : {&cards_, &blades_})
    if (*part != nullptr) root_->add((*part)->mesh);
  write();
}

std::unique_ptr<FloraMesh> FloraField::build(GeometryPtr geometry, bool sprite, int mode) {
  auto out = std::make_unique<FloraMesh>();
  const auto attribute = [&](const char* name, int size) {
    auto a = std::make_shared<InstanceAttribute>(TypedArray(ArrayKind::f32, capacity_ * size), size);
    geometry->setAttribute(name, a);
    return a;
  };
  out->flora = attribute("aFlora", 4);
  out->tint = attribute("aFloraTint", 3);
  out->bloom = attribute("aFloraBloom", 3);
  out->ground = attribute("aFloraGround", 3);
  const std::string& normals = spec_.normals;
  out->material = std::make_shared<LitMaterial>();
  out->material->color.set(std::string_view("#ffffff"));
  out->material->roughness = 0.92;
  out->material->metalness = 0;
  out->material->side = "both";
  if (sprite) out->material->defines.push_back({"FLORA_SPRITE", ""});
  if (spec_.planes == 1 && sprite) out->material->defines.push_back({"FLORA_FACE", ""});
  if (normals != "card") out->material->defines.push_back({"FLORA_KEEP_NORMAL", ""});
  if (spec_.motion != nullptr) out->material->defines.push_back({"FLORA_MOTION", ""});
  out->material->userData["voxelDitherKeep"] = "true";
  ShaderPatch& p = out->patch;
  p.vertexHead = kFloraVertexHead;
  p.fragmentHead = kFloraFragmentHead;
  p.vertex = {{"#include <beginnormal_vertex>", kFloraVertexNormal}, {"#include <begin_vertex>", kFloraVertexBegin}};
  p.fragment = {{"#include <map_fragment>", kFloraFragmentMap}, {"#include <normal_fragment_begin>", kFloraNormal}};
  p.uniforms = {
      {"uFloraMode", {Vector4(normals == "card" ? 0 : normals == "ground" ? 1 : 2, 1, 0, 1)}},
      {"uFloraLod", {Vector4(spec_.lodNear, spec_.lodBand, spec_.style == "both" ? mode : 0, 0)}},
  };
  p.shared = {shared_, wind_};
  p.cacheKey = std::string("keel-flora|") + (sprite ? "card" : "blade") + "|" + std::to_string(spec_.planes) + "|" + normals + "|" + (spec_.motion != nullptr ? "m" : "");
  out->mesh = std::make_shared<Instances>(std::move(geometry), MaterialPtr(out->material), capacity_);
  out->mesh->castShadow = spec_.castShadow;
  out->mesh->receiveShadow = true;
  out->mesh->frustumCulled = false;
  return out;
}

void FloraField::write() {
  static const std::set<std::string, std::less<>> kBladeKinds{"grass", "tall-grass", "reed"};
  const int n = std::min(static_cast<int>(placements_.size()), capacity_);
  const Vector3 up(0, 1, 0);
  for (FloraMesh* part : {cards_.get(), blades_.get()}) {
    if (part == nullptr) continue;
    for (int i = 0; i < n; i += 1) {
      const FloraPlacement& p = placements_[i];
      const double h = p.scale;
      Quaternion q;
      q.setFromAxisAngle(up, p.yaw);
      Matrix4 m;
      m.compose(Vector3(p.x, p.y, p.z), q, Vector3(h, h, h));
      part->mesh->setMatrixAt(i, m);
      const double phase = std::fmod(std::fmod(jsmath::sin(p.x * 12.9898 + p.z * 78.233) * 43758.5453, 1.0) + 1, 1.0);
      const std::array<double, 4> flora{static_cast<double>(sprite_cell(*spec_.atlas, p.kind, p.variant)), phase, kBladeKinds.contains(p.kind) ? 1.0 : 0.0, 0};
      part->flora->array.set(flora, i * 4);
      const Color bloom = p.bloom.value_or(p.tint);
      part->tint->array.set(colour(p.tint), i * 3);
      part->bloom->array.set(colour(bloom), i * 3);
      part->ground->array.set(p.ground, i * 3);
    }
    part->mesh->count = n;
    part->mesh->instanceMatrix->needsUpdate();
    part->flora->needsUpdate();
    part->tint->needsUpdate();
    part->bloom->needsUpdate();
    part->ground->needsUpdate();
  }
}

Uniform& FloraField::shared(std::string_view name) {
  for (auto* group : {&shared_, &wind_})
    for (auto& [key, value] : **group)
      if (key == name) return value;
  throw std::runtime_error("No uniform " + std::string(name) + ".");
}

void FloraField::setWind(double strength, double direction) {
  auto& wind = std::get<Vector4>(shared("uFloraWind").value);
  wind.x = js::max(0, strength);
  wind.y = jsmath::cos(direction);
  wind.z = jsmath::sin(direction);
}

void FloraField::setTime(double seconds) { std::get<Vector4>(shared("uFloraWind").value).w = seconds; }

void FloraField::setPushers(std::span<const Pusher> pushers) {
  auto& push = std::get<std::vector<double>>(shared("uFloraPush").value);
  for (std::size_t i = 0; i < kMaxPushers; i += 1) {
    const bool has = i < pushers.size();
    push[i * 4] = has ? pushers[i].x : 0;
    push[i * 4 + 1] = has ? pushers[i].z : 0;
    push[i * 4 + 2] = has ? pushers[i].radius : 1;
    push[i * 4 + 3] = has ? pushers[i].strength : 0;
  }
}

void FloraField::setGrow(double amount) {
  grow_ = js::max(0, amount);
  for (FloraMesh* part : {cards_.get(), blades_.get()})
    if (part != nullptr) std::get<Vector4>(patch_uniform(part->patch, "uFloraMode").value).y = grow_;
}

void FloraField::update(std::vector<FloraPlacement> placements) {
  placements_ = std::move(placements);
  write();
}

Bytes FloraField::save() const {
  PlainWriter w;
  w.text(spec_.style);
  w.text(spec_.normals);
  w.value<std::int32_t>(spec_.planes);
  w.value(std::array<double, 9>{spec_.lodNear, spec_.lodBand, spec_.thinFrom, spec_.thinTo, spec_.thinKeep, spec_.rootShade, spec_.rootHeight, static_cast<double>(capacity_), spec_.seed});
  w.value(colour(spec_.accent));
  w.value<std::uint8_t>(spec_.castShadow ? 1 : 0);
  w.value<std::uint64_t>(placements_.size());
  for (const FloraPlacement& p : placements_) {
    w.text(p.kind);
    w.value(std::array<double, 6>{p.x, p.y, p.z, p.variant, p.scale, p.yaw});
    w.value(colour(p.tint));
    w.value(colour(p.bloom.value_or(p.tint)));
    w.value(p.ground);
  }
  auto* self = const_cast<FloraField*>(this);
  w.array(std::get<std::vector<double>>(self->shared("uFloraPush").value));
  const auto& wind = std::get<Vector4>(self->shared("uFloraWind").value);
  w.value(std::array<double, 4>{wind.x, wind.y, wind.z, wind.w});
  w.value(grow_);
  return w.take();
}

std::unique_ptr<FloraField> FloraField::load(std::span<const std::uint8_t> bytes, std::shared_ptr<const FloraAtlas> atlas, std::shared_ptr<FloraMotion> motion) {
  PlainReader r(bytes);
  FloraFieldSpec spec;
  spec.atlas = std::move(atlas);
  spec.motion = std::move(motion);
  spec.style = r.text();
  spec.normals = r.text();
  spec.planes = r.value<std::int32_t>();
  const auto n = r.value<std::array<double, 9>>();
  spec.lodNear = n[0];
  spec.lodBand = n[1];
  spec.thinFrom = n[2];
  spec.thinTo = n[3];
  spec.thinKeep = n[4];
  spec.rootShade = n[5];
  spec.rootHeight = n[6];
  spec.capacity = n[7];
  spec.seed = n[8];
  spec.accent = from(r.value<std::array<double, 3>>());
  spec.castShadow = r.value<std::uint8_t>() != 0;
  std::vector<FloraPlacement> placements(static_cast<std::size_t>(r.value<std::uint64_t>()));
  for (FloraPlacement& p : placements) {
    p.kind = r.text();
    const auto v = r.value<std::array<double, 6>>();
    p.x = v[0];
    p.y = v[1];
    p.z = v[2];
    p.variant = v[3];
    p.scale = v[4];
    p.yaw = v[5];
    p.tint = from(r.value<std::array<double, 3>>());
    p.bloom = from(r.value<std::array<double, 3>>());
    p.ground = r.value<std::array<double, 3>>();
  }
  auto field = std::make_unique<FloraField>(std::move(spec), std::move(placements));
  std::get<std::vector<double>>(field->shared("uFloraPush").value) = r.array<double>();
  const auto wind = r.value<std::array<double, 4>>();
  std::get<Vector4>(field->shared("uFloraWind").value) = Vector4(wind[0], wind[1], wind[2], wind[3]);
  field->setGrow(r.value<double>());
  return field;
}

}  // namespace keel::flora
