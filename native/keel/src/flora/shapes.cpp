// Real 3D plant geometry from tapered tubes, folded leaves and lumps: packages/flora/src/shapes.ts. On top of the TS: every tube, leaf
// and lump is a part with an id, the table holds what each took, and aPlantPart says which part a vertex is. With `only` set the recipe
// runs all the same, every draw and every height, and only that part's vertices are kept, so its bits are the whole's.
#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>

#include "keel/dmath.hpp"
#include "keel/flora.hpp"
#include "keel/js_math.hpp"
#include "keel/js_seeded.hpp"
#include "keel/jsmath.hpp"

namespace keel::flora {
namespace {

using lit::ArrayKind;
using lit::Attribute;
using lit::Color;
using lit::Geometry;
using lit::TypedArray;

struct SphereMesh {
  std::vector<V3> points;
  std::vector<int> faces;
};

SphereMesh sphere_mesh(int depth) {
  const double t = (1 + std::sqrt(5.0)) / 2;
  SphereMesh out;
  const V3 raw[12] = {{-1, t, 0}, {1, t, 0}, {-1, -t, 0}, {1, -t, 0}, {0, -1, t}, {0, 1, t}, {0, -1, -t}, {0, 1, -t}, {t, 0, -1}, {t, 0, 1}, {-t, 0, -1}, {-t, 0, 1}};
  for (const V3& p : raw) out.points.push_back(v3_unit(p));
  out.faces = {0, 11, 5, 0, 5, 1, 0, 1, 7, 0, 7, 10, 0, 10, 11, 1, 5, 9, 5, 11, 4, 11, 10, 2, 10, 7, 6, 7, 1, 8, 3, 9, 4, 3, 4, 2, 3, 2, 6, 3, 6, 8, 3, 8, 9, 4, 9, 5, 2, 4, 11, 6, 2, 10, 8, 6, 7, 9, 8, 1};
  for (int d = 0; d < depth; d += 1) {
    std::map<int, int> mid;
    std::vector<int> next;
    const auto at = [&](int a, int b) {
      const int key = std::min(a, b) * 4096 + std::max(a, b);
      const auto it = mid.find(key);
      if (it != mid.end()) return it->second;
      const int m = static_cast<int>(out.points.size());
      out.points.push_back(v3_unit(v3_add(out.points[a], out.points[b])));
      mid[key] = m;
      return m;
    };
    for (std::size_t i = 0; i < out.faces.size(); i += 3) {
      const int a = out.faces[i], b = out.faces[i + 1], c = out.faces[i + 2];
      const int ab = at(a, b), bc = at(b, c), ca = at(c, a);
      next.insert(next.end(), {a, ab, ca, b, bc, ab, c, ca, bc, ab, bc, ca});
    }
    out.faces = std::move(next);
  }
  return out;
}

const SphereMesh& sphere(int depth) {
  static const SphereMesh all[3] = {sphere_mesh(0), sphere_mesh(1), sphere_mesh(2)};
  return all[depth];
}

}  // namespace

V3 v3_add(const V3& a, const V3& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
V3 v3_mul(const V3& a, double k) { return {a[0] * k, a[1] * k, a[2] * k}; }
V3 v3_cross(const V3& a, const V3& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
V3 v3_unit(const V3& a) {
  double l = dhypot(a[0], a[1], a[2]);
  if (l == 0 || std::isnan(l)) l = 1;
  return {a[0] / l, a[1] / l, a[2] / l};
}

const std::vector<double>& leaf_oval() {
  static const std::vector<double> v{0, 0.55, 0.95, 1, 0.75, 0.4, 0};
  return v;
}
const std::vector<double>& leaf_blade() {
  static const std::vector<double> v{0.5, 0.75, 0.7, 0.55, 0.4, 0.2, 0};
  return v;
}
const std::vector<double>& leaf_round() {
  static const std::vector<double> v{0, 0.8, 1, 1, 0.85, 0.5, 0};
  return v;
}
const std::vector<double>& leaf_needle() {
  static const std::vector<double> v{0.6, 0.6, 0};
  return v;
}

std::string plant_part_name(const PlantPart& part, int nth) { return part.kind + "[" + std::to_string(nth) + "]"; }

PlantBuilder::PlantBuilder(double seed, double detail, int only) : random_(js::Seeded(seed)), detail_(detail), only_(only) {}

double PlantBuilder::many(double count) const { return js::max(1, jsmath::round(count * detail_)); }

double PlantBuilder::between(double low, double high) { return low + (high - low) * random_(); }

void PlantBuilder::begin(const char* kind, int role) {
  if (!parts_.empty()) {
    PlantPart& last = parts_.back();
    last.vertices = counted_ - last.firstVertex;
    last.indices = static_cast<int>(indexed_) - last.firstIndex;
  }
  parts_.push_back({static_cast<int>(parts_.size()), kind, role, counted_, 0, static_cast<int>(indexed_), 0});
}

int PlantBuilder::vertex(const V3& p, const V3& n, const PartStyle& style, const std::optional<double>& along) {
  const int at = counted_;
  counted_ += 1;
  up_ = js::max(up_, p[1]);
  down_ = js::max(down_, -p[1]);
  const int part = parts_.back().id;
  if (only_ >= 0 && part != only_) return at;
  position_.insert(position_.end(), p.begin(), p.end());
  normal_.insert(normal_.end(), n.begin(), n.end());
  part_.insert(part_.end(), {static_cast<double>(style.role), 0, style.phase, style.flutter});
  shade_.insert(shade_.end(), {style.shade, along.value_or(0)});
  const std::string_view tone = style.tone ? std::string_view(*style.tone) : std::string_view("#6b4f38");
  if (!toned_ || tone != tone_) {
    Color c;
    c.set(tone);
    color_ = {c.r, c.g, c.b};
    tone_ = tone;
    toned_ = true;
  }
  own_.insert(own_.end(), color_.begin(), color_.end());
  ids_.push_back(static_cast<std::uint32_t>(part));
  return at;
}

void PlantBuilder::push(int a) {
  indexed_ += 1;
  if (only_ >= 0) {
    if (parts_.back().id != only_) return;
    a -= parts_.back().firstVertex;
  }
  index_.push_back(a);
}

void PlantBuilder::tube(const std::vector<V3>& path, double r0, double r1, int sides, const PartStyle& style) {
  const int n = static_cast<int>(path.size());
  if (n < 2) return;
  begin("tube", style.role);
  V3 side = v3_unit(v3_cross(v3_unit(v3_add(path[1], v3_mul(path[0], -1))), {0.31, 0.11, 0.94}));
  const int base = vertices();
  for (int i = 0; i < n; i += 1) {
    const V3 ahead = v3_unit(v3_add(path[std::min(n - 1, i + 1)], v3_mul(path[std::max(0, i - 1)], -1)));
    side = v3_unit(v3_cross(v3_cross(ahead, side), ahead));
    const V3 other = v3_cross(ahead, side);
    const double t = static_cast<double>(i) / (n - 1), r = r0 + (r1 - r0) * t;
    std::optional<double> along;
    if (style.along) along = *style.along + t * 0.02;
    for (int s = 0; s < sides; s += 1) {
      const double a = (static_cast<double>(s) / sides) * std::numbers::pi * 2;
      const V3 out = v3_add(v3_mul(side, jsmath::cos(a)), v3_mul(other, jsmath::sin(a)));
      vertex(v3_add(path[i], v3_mul(out, r)), out, style, along);
    }
  }
  for (int i = 0; i < n - 1; i += 1) {
    for (int s = 0; s < sides; s += 1) {
      const int a = base + i * sides + s, b = base + i * sides + (s + 1) % sides, c = a + sides, d = b + sides;
      for (const int v : {a, b, c, b, d, c}) push(v);
    }
  }
}

void PlantBuilder::leaf(const V3& base, const V3& dir, const V3& up, double length, double width, const PartStyle& o) {
  begin("leaf", o.role);
  const std::vector<double>& outline = o.outline != nullptr ? *o.outline : leaf_oval();
  const double fold = o.fold, droop = o.droop;
  const V3 along = v3_unit(dir), side = v3_unit(v3_cross(along, up)), face = v3_unit(v3_cross(side, along));
  const int rows = static_cast<int>(outline.size()), start = vertices();
  for (int i = 0; i < rows; i += 1) {
    const double t = static_cast<double>(i) / (rows - 1);
    const V3 middle = v3_add(v3_add(base, v3_mul(along, t * length)), {0, -droop * length * t * t, 0});
    const double half = outline[i] * width * 0.5;
    const V3 lift = v3_mul(face, half * fold);
    vertex(v3_add(v3_add(middle, v3_mul(side, -half)), lift), v3_unit(v3_add(face, v3_mul(side, -fold))), o, o.along);
    vertex(middle, face, o, o.along);
    vertex(v3_add(v3_add(middle, v3_mul(side, half)), lift), v3_unit(v3_add(face, v3_mul(side, fold))), o, o.along);
  }
  for (int i = 0; i < rows - 1; i += 1) {
    const int a = start + i * 3;
    for (const int v : {a, a + 1, a + 3, a + 1, a + 4, a + 3, a + 1, a + 2, a + 4, a + 2, a + 5, a + 4}) push(v);
  }
}

void PlantBuilder::lump(const V3& center, const V3& size, double rough, int depth, const PartStyle& style) {
  begin("lump", style.role);
  const SphereMesh& mesh = sphere(std::max(0, std::min(2, depth)));
  const double w0 = random_() * 9, w1 = random_() * 9, w2 = random_() * 9, w3 = 1.5 + random_() * 2;
  const auto out = [&](const V3& p) -> V3 {
    const double k = 1 + rough * (jsmath::sin(p[0] * w3 + w0) * jsmath::sin(p[1] * w3 + w1) + 0.6 * jsmath::sin(p[2] * w3 * 2 + w2));
    return v3_add(center, {p[0] * size[0] * k, p[1] * size[1] * k, p[2] * size[2] * k});
  };
  if (style.facets) {
    for (std::size_t i = 0; i < mesh.faces.size(); i += 3) {
      const V3 a = out(mesh.points[mesh.faces[i]]), b = out(mesh.points[mesh.faces[i + 1]]), c = out(mesh.points[mesh.faces[i + 2]]);
      const V3 n = v3_unit(v3_cross(v3_add(b, v3_mul(a, -1)), v3_add(c, v3_mul(a, -1))));
      const int at = vertex(a, n, style, style.along);
      vertex(b, n, style, style.along);
      vertex(c, n, style, style.along);
      for (const int v : {at, at + 1, at + 2}) push(v);
    }
    return;
  }
  const int base = vertices();
  for (const V3& p : mesh.points) vertex(out(p), v3_unit({p[0] / size[0], p[1] / size[1], p[2] / size[2]}), style, style.along);
  for (const int f : mesh.faces) push(base + f);
}

lit::GeometryPtr PlantBuilder::finish(const FinishOptions& o) {
  if (!parts_.empty()) {
    PlantPart& last = parts_.back();
    last.vertices = counted_ - last.firstVertex;
    last.indices = static_cast<int>(indexed_) - last.firstIndex;
  }
  const int count = static_cast<int>(position_.size() / 3);
  std::vector<double>& p = position_;
  std::vector<double>& nrm = normal_;
  const double high = o.hang ? down_ : up_;
  const double scale = o.keepScale ? 1 : 1 / high;
  for (int i = 0; i < count; i += 1) {
    const double x = p[i * 3], y = p[i * 3 + 1], z = p[i * 3 + 2];
    if (o.round > 0) {
      const V3 out = v3_unit({x, y - high * 0.35, z});
      const V3 n = v3_unit({nrm[i * 3] * (1 - o.round) + out[0] * o.round, nrm[i * 3 + 1] * (1 - o.round) + out[1] * o.round, nrm[i * 3 + 2] * (1 - o.round) + out[2] * o.round});
      nrm[i * 3] = n[0];
      nrm[i * 3 + 1] = n[1];
      nrm[i * 3 + 2] = n[2];
    }
    part_[i * 4 + 1] = jsmath::pow(js::max(0, js::min(1, ((o.hang ? -y : y) / high))), o.give);
    p[i * 3] = x * scale;
    p[i * 3 + 1] = y * scale;
    p[i * 3 + 2] = z * scale;
  }
  auto g = std::make_shared<Geometry>();
  g->setAttribute("position", std::make_shared<Attribute>(TypedArray(ArrayKind::f32, p), 3));
  g->setAttribute("normal", std::make_shared<Attribute>(TypedArray(ArrayKind::f32, nrm), 3));
  g->setAttribute("aPart", std::make_shared<Attribute>(TypedArray(ArrayKind::f32, part_), 4));
  g->setAttribute("aShade", std::make_shared<Attribute>(TypedArray(ArrayKind::f32, shade_), 2));
  g->setAttribute("aOwn", std::make_shared<Attribute>(TypedArray(ArrayKind::f32, own_), 3));
  const std::vector<double> ids(ids_.begin(), ids_.end());
  g->setAttribute("aPlantPart", std::make_shared<Attribute>(TypedArray(ArrayKind::u32, ids), 1));
  g->setIndex(index_);
  g->computeBoundingSphere();
  return g;
}

}  // namespace keel::flora
