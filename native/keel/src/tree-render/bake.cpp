// The forest's baked levels: a grown tree cut down to one mesh a level, and where its trees stand.
#include <stdexcept>
#include <cmath>
#include <map>
#include <mutex>
#include <string>
#include <tuple>

#include "detail.hpp"
#include "keel/lit_core.hpp"
#include "keel/lit_geometry.hpp"
#include "keel/plain.hpp"

namespace keel {

using tree::at;
using tree::is_needle;
using tree::kTau;
using tree::NodeMask;
using tree::norm3;

namespace {

struct Template {
  std::vector<float> position, normal, color;
};
struct Extra {
  std::array<double, 2> leaf;
  TreeV3 stalk;
  double wind;
  double taper = 1;
};
using Matrix = std::array<float, 16>;

Template template_of(const lit::GeometryPtr& geometry) {
  const lit::GeometryPtr flat = geometry->index ? geometry->toNonIndexed(geometry) : geometry;
  const auto read = [&](const char* name) {
    std::vector<float> out;
    if (const lit::AttributePtr attribute = flat->getAttribute(name))
      for (int i = 0; i < attribute->array.length(); ++i) out.push_back(static_cast<float>(attribute->array.get(i)));
    return out;
  };
  return {read("position"), read("normal"), read("color")};
}

double length2(const TreeV3& v) { return js::max(v[0] * v[0] + v[1] * v[1] + v[2] * v[2], 1e-12); }

void append_shape(BakedTree& bake, const Template& shape, const Matrix& m, const TreeV3& rgb, const Extra& extra) {
  const TreeV3 a{m[0], m[1], m[2]}, b{m[4], m[5], m[6]}, c{m[8], m[9], m[10]};
  const double ia = 1 / length2(a), ib = 1 / length2(b), ic = 1 / length2(c);
  const double ox = m[12], oy = m[13], oz = m[14];
  const auto put = [](std::vector<float>& out, double value) { out.push_back(static_cast<float>(value)); };
  for (std::size_t v = 0; v < shape.position.size(); v += 3) {
    const int i = static_cast<int>(v);
    const double py = at(shape.position, i + 1);
    const double narrow = py > 0 ? extra.taper : 1;
    const double px = at(shape.position, i) * narrow, pz = at(shape.position, i + 2) * narrow;
    const double nx = at(shape.normal, i) * ia, ny = at(shape.normal, i + 1) * ib, nz = at(shape.normal, i + 2) * ic;
    put(bake.position, ox + a[0] * px + b[0] * py + c[0] * pz);
    put(bake.position, oy + a[1] * px + b[1] * py + c[1] * pz);
    put(bake.position, oz + a[2] * px + b[2] * py + c[2] * pz);
    put(bake.normal, a[0] * nx + b[0] * ny + c[0] * nz);
    put(bake.normal, a[1] * nx + b[1] * ny + c[1] * nz);
    put(bake.normal, a[2] * nx + b[2] * ny + c[2] * nz);
    const double tone = shape.color.empty() ? 1 : at(shape.color, i);
    put(bake.color, rgb[0] * tone);
    put(bake.color, rgb[1] * tone);
    put(bake.color, rgb[2] * tone);
    put(bake.leaf, extra.leaf[0]);
    put(bake.leaf, extra.leaf[1]);
    put(bake.stalk, extra.stalk[0]);
    put(bake.stalk, extra.stalk[1]);
    put(bake.stalk, extra.stalk[2]);
    put(bake.wind, extra.wind);
  }
}

Template blade_template(const TreeModel& model, double sprig) {
  if (is_needle(model.species.id)) {
    const ShapeMesh mesh = light_sprig(model.species.id, sprig);
    return {mesh.position, mesh.normal, mesh.color};
  }
  const auto mesh = species_blade(model.species.id);
  return {mesh->position, mesh->normal, mesh->color};
}

}  // namespace

struct TreeBaker::State {
  const TreeModel& model;
  const TreeFrame& frame;
  const TreeColors& colors;
  RungSpec spec;
  NodeMask mask;
  BakedTree out;
  int stage = 0, cursor = 0;
  double height, tip_limit;
  bool needles;
  Template wood, blade;
  std::vector<float> onward, shade;
  int stride;
  double size;
  Matrix m{};

  State(const TreeModel& model_, const TreeFrame& frame_, const TreeColors& colors_, const RungSpec& spec_, NodeMask mask_)
      : model(model_), frame(frame_), colors(colors_), spec(spec_), mask(std::move(mask_)), height(js::max(frame.height, 1)), needles(is_needle(model.species.id)) {
    tip_limit = needles ? 40 : model.species.evergreen ? 7 : 2.6;
    wood = template_of(lit::cylinder(0.5, 0.5, 1, spec.sides, 1));
    blade = blade_template(model, spec.needles);
    onward.assign(static_cast<std::size_t>(model.count), 0);
    for (int node = 0; node < model.count; ++node) {
      const int parent = static_cast<int>(at(model.parent, node));
      if (parent >= 0 && at(frame.grow, node) >= 0.5) onward[static_cast<std::size_t>(parent)] = static_cast<float>(js::max(at(onward, parent), at(frame.radius, node)));
    }
    shade = crown_shade(frame, model.leaves);
    stride = static_cast<int>(js::max(1, std::ceil(model.leaves.count / spec.leaves)));
    size = colors.leaf_scale * 1.9 * std::sqrt(stride) * spec.leaf_size.value_or(1);
  }

  BakedPiece open(BakedKind kind, int id, int node) const { return {kind, id, node, static_cast<std::int32_t>(out.wind.size()), 0}; }
  void close(BakedPiece piece) {
    piece.count = static_cast<std::int32_t>(out.wind.size()) - piece.first;
    out.pieces.push_back(piece);
  }

  void wood_piece(int node) {
    const double radius = at(frame.radius, node);
    if (at(frame.grow, node) < 0.5 || at(frame.fall, node) > 0 || at(frame.rot, node) > 0.5 || radius < spec.wood) return;
    write_segment(m, 0, {at(frame.base_x, node), at(frame.base_y, node), at(frame.base_z, node)}, {at(frame.x, node), at(frame.y, node), at(frame.z, node)}, radius);
    const std::size_t tone = radius > 0.2 ? 0 : radius > 0.07 ? 1 : 2;
    lit::Color color;
    color.set(std::string_view(tone < colors.trunk.size() ? colors.trunk[tone] : std::string("#6b4a33")));
    if (at(frame.dead, node) > 0.3) color.lerp(lit::Color(std::string_view("#8e897f")), 0.6);
    BakedPiece piece = open(BakedKind::wood, node, node);
    append_shape(out, wood, m, {color.r, color.g, color.b}, {{-1, 0}, {0, 0, 0}, jsmath::pow(at(frame.y, node) / height, 2), js::min(1, js::max(at(onward, node), 0.0225) / js::max(radius, 0.0225))});
    close(piece);
  }

  void clumps() {
    const LeafSlots& slots = model.leaves;
    const double cell = js::max(height / spec.clumps, 0.5);
    struct Mass {
      double x = 0, y = 0, z = 0, n = 0, rank = 0, shade = 0, tone = 0;
    };
    std::map<std::array<double, 3>, std::size_t> keys;
    std::vector<Mass> masses;
    for (int index = 0; index < slots.count; ++index) {
      const int node = static_cast<int>(at(slots.node, index));
      if (!tree::leafy_node(frame, node, tip_limit)) continue;
      const double x = at(frame.x, node), y = at(frame.y, node), z = at(frame.z, node);
      const std::array<double, 3> key{std::floor(x / cell), std::floor(y / cell), std::floor(z / cell)};
      auto hit = keys.find(key);
      if (hit == keys.end()) {
        hit = keys.emplace(key, masses.size()).first;
        Mass fresh;
        fresh.tone = std::fmod(at(slots.tone, index), 3);
        masses.push_back(fresh);
      }
      Mass& mass = masses[hit->second];
      mass.x += x;
      mass.y += y;
      mass.z += z;
      mass.n += 1;
      mass.rank += at(slots.rank, index);
      mass.shade += at(shade, index);
    }
    Template ball = template_of(lit::icosahedron(1, 1));
    ball.normal = ball.position;
    for (std::size_t id = 0; id < masses.size(); ++id) {
      const Mass& mass = masses[id];
      const double x = mass.x / mass.n, y = mass.y / mass.n, z = mass.z / mass.n;
      const double r = cell * js::min(0.5, 0.2 + 0.05 * std::sqrt(mass.n));
      m.fill(0);
      m[0] = static_cast<float>(r);
      m[5] = static_cast<float>(r * 0.8);
      m[10] = static_cast<float>(r);
      m[12] = static_cast<float>(x);
      m[13] = static_cast<float>(y);
      m[14] = static_cast<float>(z);
      m[15] = 1;
      const double s = (mass.shade / mass.n) * 0.7;
      BakedPiece piece = open(BakedKind::clump, static_cast<std::int32_t>(id), -1);
      append_shape(out, ball, m, {s, s, s}, {{mass.rank / mass.n, mass.tone}, {x, y, z}, jsmath::pow(y / height, 2)});
      close(piece);
    }
  }

  void leaf_piece(int index) {
    const LeafSlots& slots = model.leaves;
    const int node = static_cast<int>(at(slots.node, index));
    if (!tree::in_mask(mask, node) || !tree::leafy_node(frame, node, tip_limit)) return;
    const double rank = at(slots.rank, index);
    TreeV3 stalk{}, d{};
    if (needles) {
      const tree::SprigPlace place = tree::sprig_place(frame, slots, index);
      stalk = place.p;
      d = place.n;
    } else {
      d = norm3(at(slots.dx, index), at(slots.dy, index), at(slots.dz, index));
      const double reach = js::min(dhypot(at(slots.dx, index), at(slots.dy, index), at(slots.dz, index)) * 0.3, 0.22);
      stalk = {at(frame.x, node) + d[0] * reach, at(frame.y, node) + d[1] * reach, at(frame.z, node) + d[2] * reach};
    }
    write_blade(m, 0, stalk, d, size * at(slots.size, index), needles ? Flutter{0.04, rank * kTau, 0} : Flutter{0.35 + 0.25 * rank, rank * kTau * 0.25, 0});
    const double s = at(shade, index);
    const double tone = std::fmod(at(slots.tone, index), 3);
    BakedPiece piece = open(BakedKind::leaf, index, node);
    append_shape(out, blade, m, {s, s, s}, {{rank, tone}, stalk, jsmath::pow(stalk[1] / height, 2)});
    for (int extra = 1; stride == 1 && !needles && extra < spec.fill; ++extra) {
      const double spin = rank * kTau + extra * 2.4, off = 0.1 + 0.05 * extra;
      const TreeV3 near{stalk[0] + jsmath::cos(spin) * off, stalk[1] + jsmath::sin(spin * 1.7) * off * 0.6, stalk[2] + jsmath::sin(spin) * off};
      write_blade(m, 0, near, norm3(d[0] + jsmath::cos(spin) * 0.5, d[1], d[2] + jsmath::sin(spin) * 0.5), size * at(slots.size, index) * 0.82, {0.3 + 0.3 * rank, spin * 0.25, 0});
      append_shape(out, blade, m, {s, s, s}, {{js::min(1, rank + extra * 0.04), tone}, near, jsmath::pow(near[1] / height, 2)});
    }
    close(piece);
  }

  bool step(int pieces) {
    while (pieces > 0) {
      if (stage == 0) {
        if (cursor >= model.count) {
          stage = 1;
          cursor = 0;
          continue;
        }
        if (tree::in_mask(mask, cursor)) wood_piece(cursor);
        cursor += 1;
      } else if (stage == 1) {
        if (spec.clumps > 0 && !needles && mask.empty()) clumps();
        stage = 2;
      } else if (stage == 2) {
        if (cursor >= model.leaves.count) {
          stage = 3;
          return false;
        }
        leaf_piece(cursor);
        cursor += stride;
      } else {
        return false;
      }
      pieces -= 1;
    }
    return stage != 3;
  }
};

TreeBaker::TreeBaker(const TreeModel& model, const TreeFrame& frame, const TreeColors& colors, const RungSpec& spec) : s_(std::make_unique<State>(model, frame, colors, spec, NodeMask{})) {}
TreeBaker::~TreeBaker() = default;
bool TreeBaker::step(int pieces) { return s_->step(pieces); }
BakedTree TreeBaker::finish() {
  while (s_->step(1 << 20)) {
  }
  return std::move(s_->out);
}

BakedTree baked_tree(const TreeModel& model, const TreeFrame& frame, const TreeColors& colors, const RungSpec& spec) { return TreeBaker(model, frame, colors, spec).finish(); }

BakedTree baked_limb(const TreeModel& model, const TreeFrame& frame, const TreeColors& colors, const RungSpec& spec, int base) {
  TreeBaker::State state(model, frame, colors, spec, tree::limb_mask(model, base));
  while (state.step(1 << 20)) {
  }
  return std::move(state.out);
}

std::vector<std::uint8_t> save_baked(const BakedTree& baked) {
  PlainWriter w;
  w.text("keel-tree-render-bake@1");
  w.array(baked.position);
  w.array(baked.normal);
  w.array(baked.color);
  w.array(baked.leaf);
  w.array(baked.stalk);
  w.array(baked.wind);
  w.array(baked.pieces);
  return w.take();
}

BakedTree load_baked(std::span<const std::uint8_t> bytes) {
  PlainReader r(bytes);
  if (r.text() != "keel-tree-render-bake@1") throw std::runtime_error("not a baked tree");
  BakedTree out;
  out.position = r.array<float>();
  out.normal = r.array<float>();
  out.color = r.array<float>();
  out.leaf = r.array<float>();
  out.stalk = r.array<float>();
  out.wind = r.array<float>();
  out.pieces = r.array<BakedPiece>();
  return out;
}

std::shared_ptr<const BakedTree> shared_baked(const std::shared_ptr<const TreeModel>& model, const std::shared_ptr<const TreeFrame>& frame, const TreeColors& colors, const RungSpec& spec) {
  struct Held {
    std::weak_ptr<const TreeFrame> frame;
    std::weak_ptr<const BakedTree> baked;
  };
  static std::mutex lock;
  static std::map<std::string, Held> held;
  std::string key = std::to_string(reinterpret_cast<std::uintptr_t>(frame.get()));
  for (const double value : {spec.wood, spec.sides, spec.leaves, spec.fill, spec.leaf_size.value_or(-1), spec.needles, spec.clumps, colors.leaf_scale}) key += '|' + std::to_string(value);
  for (const std::string& trunk : colors.trunk) key += '|' + trunk;
  {
    const std::lock_guard<std::mutex> guard(lock);
    const auto hit = held.find(key);
    if (hit != held.end() && hit->second.frame.lock() == frame)
      if (auto baked = hit->second.baked.lock()) return baked;
  }
  auto made = std::make_shared<const BakedTree>(baked_tree(*model, *frame, colors, spec));
  const std::lock_guard<std::mutex> guard(lock);
  Held& entry = held[key];
  if (entry.frame.lock() == frame)
    if (auto raced = entry.baked.lock()) return raced;
  entry = {frame, made};
  return made;
}

std::vector<ForestPlace> forest_places(const ForestPlacesInput& input) {
  TreeRandom random(to_u32(input.seed) ^ 0xf0e57U);
  const double phase = random() * kTau;
  std::vector<ForestPlace> places;
  for (int attempt = 0; attempt < input.count * 30 && static_cast<int>(places.size()) < input.count; ++attempt) {
    const double angle = random() * kTau;
    const double radius = std::sqrt(jsmath::pow(input.inner, 2) + random() * (jsmath::pow(input.outer, 2) - jsmath::pow(input.inner, 2)));
    const double x = jsmath::cos(angle) * radius, z = jsmath::sin(angle) * radius;
    const double grove = 0.5 + 0.5 * jsmath::sin(angle * 3 + phase) * jsmath::cos(radius * 0.21 + phase * 0.7);
    if (random() < input.clump * (1 - grove)) continue;
    const std::optional<double> y = input.height(x, z);
    if (!y) continue;
    bool crowded = false;
    for (const ForestPlace& p : places) crowded = crowded || dhypot(p.x - x, p.z - z) < input.gap;
    if (crowded) continue;
    ForestPlace place;
    place.x = x;
    place.y = *y;
    place.z = z;
    place.yaw = random() * kTau;
    place.scale = input.low + random() * (input.high - input.low);
    place.variant = static_cast<int>(std::floor(random() * input.variants));
    place.tint = 0.82 + random() * 0.3;
    places.push_back(place);
  }
  return places;
}

RungSpec forest_rung(int level, std::optional<double> min_radius, std::optional<double> max_leaves) {
  if (level == 0) return {0.012, 9, 6000, 4, 0.7, 24, 0};
  if (level == 1) return {min_radius.value_or(0.025), 6, max_leaves.value_or(1600), 1, std::nullopt, 9, 0};
  return {0.03, 3, 280, 1, 1.3, 4, 6};
}

}  // namespace keel
