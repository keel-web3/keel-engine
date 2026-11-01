// Vines that climb: packages/flora/src/vines.ts. crawl walks a path over anything that says how far a point is from its surface, and a
// vine field turns paths into one mesh of stem and leaves.
#include <algorithm>
#include <cmath>

#include "keel/flora.hpp"
#include "keel/js_math.hpp"
#include "keel/js_seeded.hpp"
#include "keel/jsmath.hpp"
#include "keel/plain.hpp"

namespace keel::flora {
namespace {

using namespace keel::lit;

void grow_vines(PlantBuilder& b, const VineSpec& spec) {
  const auto r = [&] { return b.random(); };
  const double len = spec.leaf[0], wid = spec.leaf[1];
  for (const std::vector<V3>& path : spec.paths) {
    const int n = static_cast<int>(path.size());
    const double N = n;
    for (int k = 0; k < n - 1; k += 8) {
      const std::vector<V3> piece(path.begin() + k, path.begin() + std::min(n, k + 9));
      const double phase = r();
      b.tube(piece, 0.007 * (1 - (k / N) * 0.6), 0.007 * (1 - ((k + 8) / N) * 0.6), 3, {.role = kRoleOwn, .tone = spec.stem, .phase = phase, .along = k / N});
    }
    for (int i = 1; i < n - 1; i += 1) {
      const double along = i / N;
      const V3 ahead = v3_unit(v3_add(path[i + 1], v3_mul(path[i - 1], -1)));
      const double count = spec.leaves + r() - 0.5;
      for (int l = 0; l < count; l += 1) {
        const V3 side = v3_unit(v3_cross(ahead, V3{r() - 0.5, r() - 0.5, r() - 0.5}));
        const double length = len * (0.7 + 0.6 * r());
        const double width = wid * (0.7 + 0.6 * r());
        const double phase = r();
        const double shade = 0.8 + 0.3 * r();
        b.leaf(path[i], v3_unit(v3_add(side, v3_mul(ahead, 0.4))), v3_unit(v3_add(v3_cross(ahead, side), side)), length, width, {.shade = shade, .phase = phase, .flutter = 1, .along = along, .outline = &leaf_round(), .fold = 0.1});
      }
      if (r() < spec.blooms) b.lump(v3_add(path[i], {0, 0.02, 0}), {0.024, 0.018, 0.024}, 0, 0, {.role = kRoleBloom, .along = along});
      if (r() < spec.tendrils) {
        const double drop = 0.1 + r() * 0.2, phase = r();
        std::vector<V3> hang;
        for (int q = 0; q < 4; q += 1) hang.push_back(v3_add(path[i], {jsmath::sin(q + phase * 6) * 0.012, (-q / 3.0) * drop, jsmath::cos(q + phase * 6) * 0.012}));
        b.tube(hang, 0.003, 0.0015, 3, {.role = kRoleOwn, .tone = spec.stem, .phase = phase, .flutter = 1, .along = along});
      }
    }
  }
}

void hold_to_wall(const Geometry& geometry) {
  const AttributePtr bend = geometry.getAttribute("aPart");
  for (int i = 0; i < bend->count; i += 1) bend->setY(i, 0.05 + bend->getW(i) * 0.05);
  bend->needsUpdate();
}

}  // namespace

std::vector<V3> crawl(const Surface& surface, const CrawlOptions& o) {
  js::Seeded r(o.seed);
  const double e = 1e-3;
  const auto grad = [&](const V3& p) { return v3_unit({surface(p[0] + e, p[1], p[2]) - surface(p[0] - e, p[1], p[2]), surface(p[0], p[1] + e, p[2]) - surface(p[0], p[1] - e, p[2]), surface(p[0], p[1], p[2] + e) - surface(p[0], p[1], p[2] - e)}); };
  const auto snap = [&](const V3& p) {
    V3 at = p;
    for (int i = 0; i < 4; i += 1) at = v3_add(at, v3_mul(grad(at), o.gap - surface(at[0], at[1], at[2])));
    return at;
  };
  std::vector<V3> path{snap(o.start)};
  V3 dir = v3_unit(o.toward);
  for (int i = 0; i < o.steps; i += 1) {
    const V3 at = path.back(), n = grad(at);
    const V3 turn = v3_cross(n, dir);
    dir = v3_unit(v3_add(v3_add(dir, v3_mul(turn, (r() - 0.5) * o.wander * 2)), v3_mul(v3_unit(o.toward), 0.12)));
    const V3 tangent = v3_unit(v3_add(dir, v3_mul(n, -(dir[0] * n[0] + dir[1] * n[1] + dir[2] * n[2]))));
    dir = tangent;
    path.push_back(snap(v3_add(at, v3_mul(tangent, o.step))));
  }
  return path;
}

GeometryPtr vine_part(const VineSpec& spec, int part) {
  PlantBuilder b(spec.seed, 1, part);
  grow_vines(b, spec);
  GeometryPtr geometry = b.finish({.give = 1, .keepScale = true});
  hold_to_wall(*geometry);
  return geometry;
}

VineField::VineField(VineSpec spec) : spec_(std::move(spec)) {
  PlantBuilder b(spec_.seed);
  grow_vines(b, spec_);
  GeometryPtr geometry = b.finish({.give = 1, .keepScale = true});
  parts_ = b.parts();
  hold_to_wall(*geometry);
  grow_ = std::make_shared<Uniforms>(Uniforms{{"uPlantGrow", {Vector2(1, 2)}}});
  look_ = plant_material(*spec_.motion, grow_, true, {{"uPlantTint", {spec_.tint}}, {"uPlantBloom", {spec_.bloom.value_or(spec_.tint)}}, {"uPlantFar", {spec_.far_}}});
  mesh_ = std::make_shared<Mesh>(std::move(geometry), MaterialPtr(look_.material));
  mesh_->frustumCulled = false;
  mesh_->castShadow = true;
  mesh_->receiveShadow = true;
  root_ = std::make_shared<Group>();
  root_->name = "keel-vines";
  root_->add(mesh_);
}

void VineField::setReach(double amount) {
  reach_ = amount >= 1 ? 2 : js::max(0, amount);
  std::get<Vector2>(patch_uniform(look_.patch, "uPlantGrow").value).y = reach_;
}

Bytes VineField::save() const {
  PlainWriter w;
  w.value<std::uint64_t>(spec_.paths.size());
  for (const auto& path : spec_.paths) w.array(path);
  w.value(std::array<double, 12>{spec_.far_, spec_.tint.r, spec_.tint.g, spec_.tint.b, spec_.leaves, spec_.leaf[0], spec_.leaf[1], spec_.blooms, spec_.tendrils, spec_.seed, reach_, spec_.bloom.has_value() ? 1.0 : 0.0});
  const Color bloom = spec_.bloom.value_or(spec_.tint);
  w.value(std::array<double, 3>{bloom.r, bloom.g, bloom.b});
  w.text(spec_.stem);
  return w.take();
}

std::unique_ptr<VineField> VineField::load(std::span<const std::uint8_t> bytes, std::shared_ptr<FloraMotion> motion) {
  PlainReader r(bytes);
  VineSpec spec;
  spec.motion = std::move(motion);
  spec.paths.resize(static_cast<std::size_t>(r.value<std::uint64_t>()));
  for (auto& path : spec.paths) path = r.array<V3>();
  const auto n = r.value<std::array<double, 12>>();
  spec.far_ = n[0];
  spec.tint.r = n[1];
  spec.tint.g = n[2];
  spec.tint.b = n[3];
  spec.leaves = n[4];
  spec.leaf = {n[5], n[6]};
  spec.blooms = n[7];
  spec.tendrils = n[8];
  spec.seed = n[9];
  const auto bloom = r.value<std::array<double, 3>>();
  if (n[11] != 0) {
    Color c;
    c.r = bloom[0];
    c.g = bloom[1];
    c.b = bloom[2];
    spec.bloom = c;
  }
  spec.stem = r.text();
  auto field = std::make_unique<VineField>(std::move(spec));
  field->setReach(n[10] == 2 ? 1 : n[10]);
  return field;
}

}  // namespace keel::flora
