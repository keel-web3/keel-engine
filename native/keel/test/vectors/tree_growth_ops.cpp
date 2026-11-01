// The ops behind tree-growth: vectors/tools/tree-growth-ops.ts, op for op. A model goes through save and load before it's read, and
// a limb is grown alone, so answers that match show those too.
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "keel/json.hpp"
#include "keel/jsmath.hpp"
#include "keel/sha256.hpp"
#include "keel/tree_fit.hpp"
#include "keel/tree_growth.hpp"
#include "keel/tree_mechanics.hpp"
#include "vectors/tree_growth_ops.hpp"
#include "vectors/vectors.hpp"

namespace keel::vectors {

using json::Value;

GrowInput grow_input(const Value& v) {
  GrowInput input;
  if (const Value* x = v.find("species")) input.species = x->as_string();
  input.seed = v["seed"].as_number();
  if (const Value* x = v.find("maxNodes")) input.max_nodes = x->as_number();
  if (const Value* x = v.find("mix")) {
    input.mix.emplace();
    for (const auto& [id, weight] : x->as_object()) (*input.mix)[id] = weight.as_number();
  }
  return input;
}

std::shared_ptr<const TreeModel> grown(const std::string& text) {
  static std::map<std::string, std::shared_ptr<const TreeModel>> held;
  auto& hit = held[text];
  if (!hit) {
    const GrowInput input = grow_input(json::parse(text));
    auto shared = shared_tree(input);
    if (shared != shared_tree(input)) throw std::runtime_error("the same tree on two pointers");
    hit = std::make_shared<const TreeModel>(load_tree(save_tree(*shared)));
  }
  return hit;
}

Tokens slot_tokens(const LeafSlots& x) { return {u(static_cast<unsigned long long>(x.count)), vec_sha(x.node), vec_sha(x.dx), vec_sha(x.dy), vec_sha(x.dz), vec_sha(x.rank), vec_sha(x.size), vec_sha(x.tone)}; }

Tokens frame_tokens(const TreeFrame& f) {
  Tokens out{d(f.cycle), u(static_cast<unsigned long long>(f.visible)), d(f.height), d(f.scale)};
  for (const std::vector<float>* a : {&f.grow, &f.radius, &f.dead, &f.fall, &f.rot, &f.tips, &f.x, &f.y, &f.z, &f.base_x, &f.base_y, &f.base_z}) out.push_back(vec_sha(*a));
  return out;
}

namespace {

void append(Tokens& out, const Tokens& more) { out.insert(out.end(), more.begin(), more.end()); }

Tokens model_tokens(const TreeModel& m) {
  Tokens out{u(static_cast<unsigned long long>(m.count)), u(m.seed), d(m.cycles), d(m.mature_at), vec_sha(m.parent), vec_sha(m.x), vec_sha(m.y), vec_sha(m.z), vec_sha(m.order), vec_sha(m.birth), vec_sha(m.span), vec_sha(m.dead_at), vec_sha(m.shed_at), vec_sha(m.phase)};
  append(out, slot_tokens(m.leaves));
  append(out, slot_tokens(m.blossoms));
  append(out, slot_tokens(m.fruit));
  std::vector<double> roots;
  for (const TreeRoot& r : m.roots) {
    roots.push_back(r.angle);
    roots.push_back(r.reach);
  }
  out.push_back(vec_sha(roots));
  return out;
}

std::string ornament_text(const std::optional<OrnamentSpec>& o) {
  if (!o) return "-";
  std::string out = o->kind + "|" + (o->tip ? "tip" : "spur") + "|" + d(o->per_node);
  for (const double v : o->window) out += "," + d(v);
  return out + "," + d(o->from) + "," + d(o->above);
}

Tokens species_tokens(const Species& p) {
  Tokens out{s(p.id)};
  for (const double v : {p.cycles, p.height, p.apical, p.vigor, p.max_shoot, p.side_shoot, p.angle, p.divergence, p.whorl, p.straight, p.light, p.up, p.lateral_up, p.weep, p.flat, p.crown_at, p.lift, p.spread, p.cone, p.ceiling, p.shed, p.leaf_slots, p.leaf_spread, p.hang, p.radius_tip, p.pipe}) out.push_back(d(v));
  out.push_back(s(ornament_text(p.flower)));
  out.push_back(s(ornament_text(p.fruit)));
  out.push_back(s(p.evergreen ? "true" : "false"));
  std::string palm = "-";
  if (p.palm) palm = d(p.palm->fronds) + "," + d(p.palm->frond) + "," + d(p.palm->frond_life) + "," + d(p.palm->trunk) + "," + d(p.palm->lean);
  out.push_back(s(palm));
  const PhenologySpec& f = p.phenology;
  for (const double v : {f.leaf[0], f.leaf[1], f.color[0], f.color[1], f.drop[0], f.drop[1], f.drop_max, f.flush[0], f.flush[1], f.marcescent}) out.push_back(d(v));
  return out;
}

Tokens limb_tokens(const Tokens& in) {
  const std::string text = s_of(in.at(0));
  const int base = limb_base(*grown(text), static_cast<int>(u(in.at(1))));
  if (base < 0) return {u(0)};
  const TreeLimb l = tree_limb(grow_input(json::parse(text)), base);
  Tokens out{u(static_cast<unsigned long long>(base)), u(l.nodes.size()), vec_sha(l.parent), vec_sha(l.x), vec_sha(l.y), vec_sha(l.z), vec_sha(l.order), vec_sha(l.birth), vec_sha(l.span), vec_sha(l.dead_at), vec_sha(l.shed_at), vec_sha(l.phase)};
  append(out, slot_tokens(l.leaves));
  append(out, slot_tokens(l.blossoms));
  append(out, slot_tokens(l.fruit));
  return out;
}

Tokens steps_tokens(const Tokens& in) {
  TreeGrower grower(grow_input(json::parse(s_of(in.at(0)))));
  const auto every = static_cast<int>(u(in.at(1)));
  for (int n = 1;; n += 1) {
    if (!grower.step()) break;
    if (n % every == 0) grower = TreeGrower::load(grower.save());
  }
  return model_tokens(grower.finish());
}

Tokens year_tokens(const Tokens& in) {
  YearInput input;
  input.species = s_of(in.at(0));
  input.day = d(in.at(1));
  input.year = d(in.at(2));
  input.hemisphere = s_of(in.at(3));
  input.climate = s_of(in.at(4));
  const YearState y = year_state(input);
  Tokens out;
  for (const double v : {y.bloom, y.petals, y.fruit, y.fruit_drop, y.leaf, y.color, y.drop, y.litter, y.flush}) out.push_back(d(v));
  out.push_back(s(std::string(y.withered ? "true" : "false") + "," + (y.dormant ? "true" : "false")));
  return out;
}

Tokens sectors_tokens(const Tokens& in) {
  const auto m = grown(s_of(in.at(0)));
  std::vector<double> shares;
  const Value list = json::parse(s_of(in.at(1)));
  for (const Value& v : list.as_array()) shares.push_back(v.as_number());
  const std::vector<std::uint8_t> kinds = sectors(*m, shares);
  const KindOrnaments o = kind_ornaments(*m, s_of(in.at(2)), kinds, 1);
  Tokens out{vec_sha(kinds)};
  if (o.flower) append(out, slot_tokens(o.flower->slots));
  else out.push_back(s("-"));
  if (o.fruit) append(out, slot_tokens(o.fruit->slots));
  else out.push_back(s("-"));
  return out;
}

Tokens drive_tokens(const Tokens& in) {
  const Value scene = json::parse(s_of(in.at(0)));
  const TreeModel model = grow_tree(grow_input(scene["grow"]));
  MechanicsOptions options;
  if (const Value* o = scene.find("options")) {
    if (const Value* x = o->find("gale")) options.gale = x->as_number();
    if (const Value* x = o->find("wood"))
      if (const Value* y = x->find("strength")) options.wood.strength = y->as_number();
  }
  TreeMechanics m(tree_shape_of(model), options);
  std::shared_ptr<const TreePose> frame = tree_pose_of(tree_frame(model, scene["cycle"].as_number()));
  std::vector<double> seen;
  double elapsed = 0;
  for (const Value& e : scene["script"].as_array()) {
    if (const Value* c = e.find("cycle")) frame = tree_pose_of(tree_frame(model, c->as_number()));
    const auto number = [&](const char* name, double fallback) { const Value* x = e.find(name); return x ? x->as_number() : fallback; };
    const int steps = static_cast<int>(number("steps", 1));
    for (int i = 0; i < steps; i += 1) {
      TreeForces forces;
      forces.elapsed = elapsed;
      forces.dt = 1.0 / 60;
      forces.wind = number("wind", 0);
      forces.dir = number("dir", 0);
      forces.snow = number("snow", 0);
      if (const Value* loads = e.find("loads"))
        for (const Value& l : loads->as_array()) forces.loads.push_back({static_cast<int>(l["node"].as_number()), l["mass"].as_number()});
      const MovedPose& o = m.update(frame, forces);
      for (const std::vector<float>* a : {&o.x, &o.y, &o.z, &o.base_x, &o.base_y, &o.base_z, &o.fall, &o.rot}) seen.insert(seen.end(), a->begin(), a->end());
      elapsed += 1.0 / 60;
    }
  }
  return {u(static_cast<unsigned long long>(model.count)), vec_sha(seen), u(m.breaks().size())};
}

}  // namespace

int limb_base(const TreeModel& m, int k) {
  const std::vector<int> part = node_parts(m);
  std::vector<int> limbs;
  for (int node = 1; node < m.count; node += 1) {
    const auto i = static_cast<std::size_t>(node);
    if (part[i] == node && part[static_cast<std::size_t>(m.parent[i])] == 0) limbs.push_back(node);
  }
  if (limbs.empty()) return -1;
  return limbs[std::min(static_cast<std::size_t>(k), limbs.size() - 1)];
}

void add_tree_growth_ops(Table& t) {
  t["js.log2"] = [](const Tokens& in) { return Tokens{d(jsmath::log2(d(in.at(0))))}; };
  t["js.cbrt"] = [](const Tokens& in) { return Tokens{d(jsmath::cbrt(d(in.at(0))))}; };
  t["tree-growth.species"] = [](const Tokens& in) { return species_tokens(species_of(s_of(in.at(0)))); };
  t["tree-growth.blend"] = [](const Tokens& in) {
    std::map<std::string, double> mix;
    const Value given = json::parse(s_of(in.at(0)));
    for (const auto& [id, weight] : given.as_object()) mix[id] = weight.as_number();
    Tokens out;
    for (const auto& [id, share] : mix_shares(mix)) {
      out.push_back(s(id));
      out.push_back(d(share));
    }
    append(out, species_tokens(blend_species(mix)));
    return out;
  };
  t["tree-growth.grow"] = [](const Tokens& in) { return model_tokens(*grown(s_of(in.at(0)))); };
  t["tree-growth.parts"] = [](const Tokens& in) {
    std::string text;
    const auto parts = tree_parts(*grown(s_of(in.at(0))), true);
    for (const TreePart& p : parts) text += (text.empty() ? "" : "\n") + p.path + "|" + p.kind + "|" + std::to_string(p.id) + "|" + std::to_string(p.base) + "|" + std::to_string(p.nodes);
    return Tokens{u(parts.size()), s(sha256_hex(text))};
  };
  t["tree-growth.limb"] = limb_tokens;
  t["tree-growth.steps"] = steps_tokens;
  t["tree-growth.age"] = [](const Tokens& in) {
    const auto m = grown(s_of(in.at(0)));
    const double c = cycle_at(*m, d(in.at(1)), d(in.at(2)));
    const Grandeur g = grand_at(*m, c), h = grand_at(*m, c, 0.5);
    return Tokens{d(c), d(g.up), d(g.out), d(g.girth), d(h.up), d(h.out), d(h.girth)};
  };
  t["tree-growth.frame"] = [](const Tokens& in) {
    const Value o = json::parse(s_of(in.at(2)));
    FrameOptions options;
    if (const Value* x = o.find("ground")) options.ground = x->as_number();
    if (const Value* x = o.find("grand")) options.grand = x->is_bool() ? 1.0 : x->as_number();
    return frame_tokens(tree_frame(*grown(s_of(in.at(0))), d(in.at(1)), options));
  };
  t["tree-growth.bend"] = [](const Tokens& in) {
    const auto m = grown(s_of(in.at(0)));
    std::vector<LimbLoad> loads;
    const Value list = json::parse(s_of(in.at(2)));
    for (const Value& l : list.as_array()) loads.push_back({static_cast<int>(l["node"].as_number()), l["weight"].as_number()});
    return frame_tokens(bend_frame(*m, tree_frame(*m, d(in.at(1))), loads));
  };
  t["tree-growth.year"] = year_tokens;
  t["tree-growth.sectors"] = sectors_tokens;
  t["tree-growth.drive"] = drive_tokens;
}

}  // namespace keel::vectors
