// The ops behind tree-render: vectors/tools/tree-render-ops.ts, op for op. Baked levels go through steps, save and load before they're
// read, and limbs are posed and baked alone, so answers that match show those too.
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "keel/jsmath.hpp"
#include "keel/json.hpp"
#include "keel/tree_growth.hpp"
#include "keel/tree_render.hpp"
#include "vectors/tree_growth_ops.hpp"
#include "vectors/vectors.hpp"

namespace keel::vectors {

using json::Value;

namespace {

std::vector<std::string> strings_of(const Value& v) {
  std::vector<std::string> out;
  for (const Value& x : v.as_array()) out.push_back(x.as_string());
  return out;
}

TreeColors colors_of(const Value& v) {
  TreeColors c{strings_of(v["trunk"]), strings_of(v["leaves"]), strings_of(v["spring"]), strings_of(v["autumn"]), v["leafScale"].as_number(), false};
  if (const Value* x = v.find("blossom")) c.blossom = x->as_bool();
  return c;
}

TreeGround ground_of(const Value& v) {
  TreeGround g;
  g.y = v["y"].as_number();
  g.radius = v["radius"].as_number();
  if (const Value* x = v.find("rootReach")) g.root_reach = x->as_number();
  if (const Value* x = v.find("lip")) {
    const double r = (*x)[0].as_number(), a = (*x)[1].as_number();
    g.lip = [r, a](double angle) { return r + a * jsmath::sin(3 * angle); };
  }
  if (const Value* x = v.find("wall")) g.wall = TreeWall{(*x)["depth"].as_number(), (*x)["flare"].as_number()};
  if (const Value* x = v.find("surface")) {
    const double r = (*x)[0].as_number(), a = (*x)[1].as_number(), b = (*x)[2].as_number();
    g.surface = [r, a, b](double angle, double y) { return r + a * jsmath::cos(angle * 2) + b * y; };
  }
  if (const Value* x = v.find("planter")) {
    TreePlanter p;
    if (const Value* y = x->find("colors")) p.colors = strings_of(*y);
    if (const Value* y = x->find("hard")) p.hard = y->as_bool();
    if (const Value* y = x->find("hang")) p.hang = y->as_number();
    g.planter = p;
  }
  return g;
}

TreeDraw draw_of(const Value& v) {
  TreeDraw draw;
  draw.colors = colors_of(v["colors"]);
  if (const Value* x = v.find("ground")) draw.ground = ground_of(*x);
  if (const Value* x = v.find("features")) draw.features = tree_features(x->as_string());
  if (const Value* x = v.find("seed")) draw.seed = x->as_number();
  if (const Value* x = v.find("form")) draw.smooth = x->as_string() != "voxel";
  if (const Value* x = v.find("skin")) {
    TreeSkin skin{strings_of((*x)["leaves"]), std::nullopt};
    if (const Value* y = x->find("leafSize")) skin.leaf_size = y->as_number();
    draw.skin = skin;
  }
  return draw;
}

TreeMotion motion_of(const Value& v) {
  TreeMotion m;
  m.elapsed = v["elapsed"].as_number();
  m.wind = v["wind"].as_number();
  if (const Value* x = v.find("windDir")) m.wind_dir = x->as_number();
  if (const Value* x = v.find("field")) m.field = x->as_number();
  if (const Value* x = v.find("snow")) m.snow = x->as_number();
  if (const Value* x = v.find("dead")) m.dead = x->as_bool();
  return m;
}

YearState year_of(const Value& v) {
  YearInput input;
  input.species = v["species"].as_string();
  input.day = v["day"].as_number();
  input.year = v["year"].as_number();
  input.hemisphere = v["hemisphere"].as_string();
  input.climate = v["climate"].as_string();
  return year_state(input);
}

std::string or_none(const std::vector<float>& a) { return a.empty() ? s("-") : vec_sha(a); }

Tokens mesh_tokens(const ShapeMesh& mesh) { return {u(mesh.position.size()), or_none(mesh.position), or_none(mesh.normal), or_none(mesh.color), mesh.index.empty() ? s("-") : vec_sha(mesh.index)}; }

ShapeMesh shape_named(const std::string& name) {
  const auto shapes = tree_shapes();
  if (name == "wood") return shapes->wood;
  if (name == "leaf") return shapes->leaf;
  if (name == "blade") return shapes->blade;
  if (name == "bud") return shapes->bud;
  if (name == "box") return shapes->box;
  if (name == "softBlade") return shapes->soft_blade;
  if (name == "spray") return shapes->spray;
  if (name.starts_with("sprig:")) {
    const std::size_t colon = name.find(':', 6);
    return light_sprig(name.substr(6, colon - 6), std::stod(name.substr(colon + 1)));
  }
  if (name == "needle:pine" || name == "needle:spruce" || name == "needle:redwood") return needle_geometry(name.substr(7));
  return *species_blade(name.substr(8));
}

Tokens write_tokens(const Tokens& in) {
  const std::string kind = s_of(in.at(0));
  const Value given = json::parse(s_of(in.at(1)));
  std::vector<double> a;
  for (const Value& v : given.as_array()) a.push_back(v.as_number());
  std::vector<float> m(32, 7.0F);
  if (kind == "clear") clear_slot(m, 1);
  if (kind == "box") write_box(m, 1, a[0], a[1], a[2], a[3], a[4], a[5], a[6]);
  if (kind == "slab") write_slab(m, 1, a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7], a[8], a[9]);
  if (kind == "voxel") write_voxel(m, 1, a[0], a[1], a[2], a[3], a[4], a[5]);
  if (kind == "segment") write_segment(m, 1, {a[0], a[1], a[2]}, {a[3], a[4], a[5]}, a[6]);
  if (kind == "blade") write_blade(m, 1, {a[0], a[1], a[2]}, {a[3], a[4], a[5]}, a[6], {a[7], a[8], a[9]}, a[10]);
  if (kind == "shard") {
    RootShard shard;
    shard.x = a[0];
    shard.y = a[1];
    shard.z = a[2];
    shard.size = {a[3], a[4], a[5]};
    shard.angle = a[6];
    shard.tilt = a[7];
    shard.roll = a[8];
    write_shard(m, 1, shard);
  }
  return {vec_sha(m)};
}

Tokens roots_tokens(const Tokens& in) {
  const auto model = grown(s_of(in.at(0)));
  const double trunk = d(in.at(1));
  const TreeGround ground = ground_of(json::parse(s_of(in.at(2))));
  const double seed = d(in.at(3));
  const std::vector<RootBreak> plans = root_breaks(model->roots, trunk, ground, seed);
  std::vector<double> numbers;
  for (std::size_t i = 0; i < model->roots.size(); ++i) {
    numbers.insert(numbers.end(), {plans[i].heave, plans[i].burst, plans[i].hang});
    for (const RootPoint& p : root_path(model->roots[i], trunk, ground, plans[i])) numbers.insert(numbers.end(), {p.x, p.y, p.z, p.radius, p.gone ? 1.0 : 0.0});
    for (const RootShard& p : root_shards(model->roots[i], static_cast<int>(i), trunk, ground, plans[i], seed)) numbers.insert(numbers.end(), {p.x, p.y, p.z, p.size[0], p.size[1], p.size[2], p.angle, p.tilt, p.roll, static_cast<double>(p.tone)});
  }
  return {u(numbers.size()), vec_sha(numbers)};
}

Tokens pose_tokens(const Tokens& in) {
  const auto model = grown(s_of(in.at(0)));
  const TreeFrame frame = tree_frame(*model, d(in.at(1)));
  const TreeDraw draw = draw_of(json::parse(s_of(in.at(4))));
  const TreeInstances o = pose_tree(*model, frame, year_of(json::parse(s_of(in.at(2)))), motion_of(json::parse(s_of(in.at(3)))), draw);
  return {or_none(o.wood), or_none(o.leaves), or_none(o.flowers), or_none(o.fruit), or_none(o.snow), or_none(o.shards), or_none(o.wood_color), or_none(o.leaves_color), or_none(o.shard_color)};
}

Tokens pose_limb_tokens(const Tokens& in) {
  const auto model = grown(s_of(in.at(0)));
  const int base = limb_base(*model, static_cast<int>(u(in.at(5))));
  if (base < 0) return {u(0)};
  const TreeFrame frame = tree_frame(*model, d(in.at(1)));
  const TreeDraw draw = draw_of(json::parse(s_of(in.at(4))));
  const TreeLimbInstances o = pose_limb(*model, frame, year_of(json::parse(s_of(in.at(2)))), motion_of(json::parse(s_of(in.at(3)))), draw, base);
  return {u(static_cast<unsigned long long>(base)), u(o.nodes.size()), u(o.slots.size()), or_none(o.wood), or_none(o.leaves), or_none(o.wood_color), or_none(o.leaves_color)};
}

Tokens baked_tokens(const BakedTree& b) { return {u(b.wind.size()), u(b.pieces.size()), or_none(b.position), or_none(b.normal), or_none(b.color), or_none(b.leaf), or_none(b.stalk), or_none(b.wind)}; }

Tokens bake_tokens(const Tokens& in) {
  const auto model = grown(s_of(in.at(0)));
  const TreeFrame frame = tree_frame(*model, d(in.at(1)));
  const TreeColors colors = colors_of(json::parse(s_of(in.at(2))));
  TreeBaker baker(*model, frame, colors, forest_rung(static_cast<int>(u(in.at(3)))));
  while (baker.step(97)) {
  }
  const std::vector<std::uint8_t> saved = save_baked(baker.finish());
  return baked_tokens(load_baked(saved));
}

Tokens bake_limb_tokens(const Tokens& in) {
  const auto model = grown(s_of(in.at(0)));
  const int base = limb_base(*model, static_cast<int>(u(in.at(4))));
  if (base < 0) return {u(0)};
  const TreeFrame frame = tree_frame(*model, d(in.at(1)));
  const TreeColors colors = colors_of(json::parse(s_of(in.at(2))));
  Tokens out{u(static_cast<unsigned long long>(base))};
  const Tokens rest = baked_tokens(baked_limb(*model, frame, colors, forest_rung(static_cast<int>(u(in.at(3)))), base));
  out.insert(out.end(), rest.begin(), rest.end());
  return out;
}

Tokens places_tokens(const Tokens& in) {
  const Value v = json::parse(s_of(in.at(0)));
  ForestPlacesInput input;
  input.seed = v["seed"].as_number();
  input.count = static_cast<int>(v["count"].as_number());
  input.inner = v["inner"].as_number();
  input.outer = v["outer"].as_number();
  input.variants = static_cast<int>(v["variants"].as_number());
  if (const Value* x = v.find("gap")) input.gap = x->as_number();
  if (const Value* x = v.find("clump")) input.clump = x->as_number();
  if (const Value* x = v.find("scale")) {
    input.low = (*x)[0].as_number();
    input.high = (*x)[1].as_number();
  }
  input.height = [](double x, double z) -> std::optional<double> {
    if (x + z * 0.5 > 30) return std::nullopt;
    return jsmath::sin(x * 0.1) * 2 + z * 0.01;
  };
  std::vector<double> numbers;
  const std::vector<ForestPlace> places = forest_places(input);
  for (const ForestPlace& p : places) numbers.insert(numbers.end(), {p.x, p.y, p.z, p.yaw, p.scale, static_cast<double>(p.variant), p.tint});
  return {u(places.size()), vec_sha(numbers)};
}

Tokens shared_tokens(const Tokens& in) {
  const auto model = std::make_shared<const TreeModel>(*grown(s_of(in.at(0))));
  const auto frame = std::make_shared<const TreeFrame>(tree_frame(*model, d(in.at(1))));
  const TreeColors colors = colors_of(json::parse(s_of(in.at(2))));
  const auto first = shared_baked(model, frame, colors, forest_rung(2));
  const auto second = shared_baked(model, frame, colors, forest_rung(2));
  const auto shapes = tree_shapes();
  const auto blade = species_blade(model->species.id);
  return {s(shapes == tree_shapes() ? "same" : "two"), s(blade == species_blade(model->species.id) ? "same" : "two"), s(first == second ? "same" : "two")};
}

}  // namespace

void add_tree_render_ops(Table& t) {
  t["tree-render.features"] = [](const Tokens& in) {
    const TreeFeatures f = tree_features(s_of(in.at(0)));
    std::string text;
    for (const bool on : {f.roots, f.leaves, f.flowers, f.fruit, f.deadwood, f.litter, f.snow, f.fallers, f.sway, f.shadows, f.crown_shade, f.bark, f.sprays, f.clumps, f.root_sink, f.root_break}) text += on ? '1' : '0';
    return Tokens{s(text)};
  };
  t["tree-render.math"] = [](const Tokens& in) { return Tokens{d(tree_smoothstep(d(in.at(0)), d(in.at(1)), d(in.at(2)))), u(tree_hash32(d(in.at(2))))}; };
  t["tree-render.random"] = [](const Tokens& in) {
    TreeRandom random(to_u32(d(in.at(0))));
    Tokens out;
    for (int i = 0; i < 4; ++i) out.push_back(d(random()));
    return out;
  };
  t["tree-render.wind"] = [](const Tokens& in) {
    const Value v = json::parse(s_of(in.at(0)));
    const auto n = [&](std::size_t i) { return v[i].as_number(); };
    const Breeze breeze = breeze_at(n(0), n(1), n(2));
    const Offset offset = sway_at(n(3), n(4), n(5), n(0), n(1), n(6), n(7));
    const Flutter one = leaf_flutter(n(0), n(1), n(8), n(9));
    const Flutter two = leaf_flutter(n(0), n(1), n(8), n(9), n(3));
    return Tokens{d(breeze.wind), d(breeze.dir), d(offset.x), d(offset.z), d(one.droop), d(one.twist), d(one.nod), d(two.droop), d(two.twist), d(two.nod)};
  };
  t["tree-render.write"] = write_tokens;
  t["tree-render.shape"] = [](const Tokens& in) { return mesh_tokens(shape_named(s_of(in.at(0)))); };
  t["tree-render.look"] = [](const Tokens& in) {
    const OrnamentLook& look = ornament_look(s_of(in.at(0)), s_of(in.at(1)));
    std::string colors;
    for (const std::string& c : look.colors) colors += c + ",";
    return Tokens{d(look.size[0]), d(look.size[1]), d(look.size[2]), d(look.lift), s(colors + "|" + look.green), d(look.fall)};
  };
  t["tree-render.roots"] = roots_tokens;
  t["tree-render.shade"] = [](const Tokens& in) {
    const auto model = grown(s_of(in.at(0)));
    return Tokens{or_none(crown_shade(tree_frame(*model, d(in.at(1))), model->leaves))};
  };
  t["tree-render.pose"] = pose_tokens;
  t["tree-render.pose-limb"] = pose_limb_tokens;
  t["tree-render.bake"] = bake_tokens;
  t["tree-render.bake-limb"] = bake_limb_tokens;
  t["tree-render.places"] = places_tokens;
  t["tree-render.shared"] = shared_tokens;
}

}  // namespace keel::vectors
