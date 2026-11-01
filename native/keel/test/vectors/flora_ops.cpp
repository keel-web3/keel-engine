// The ops behind packages/flora: vectors/tools/flora-ops.ts, op for op. Atlases, plants, motion, fields, shells and vines go through
// save and load, so a matching answer shows both; a sprite, a card plane, a blade, a plant's part and an instance generate alone where
// the TS reads them from the whole.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "keel/dmath.hpp"
#include "keel/flora.hpp"
#include "keel/js_math.hpp"
#include "keel/js_number.hpp"
#include "keel/json.hpp"
#include "keel/jsmath.hpp"
#include "keel/lit_shader.hpp"
#include "keel/sha256.hpp"
#include "vectors/flora_tokens.hpp"
#include "vectors/maths_draw.hpp"
#include "vectors/vectors.hpp"

namespace keel::vectors {
namespace {

using json::Value;
using namespace keel::flora;
using namespace keel::lit;

template <class T>
std::string sha(const std::vector<T>& a) {
  return s(sha256_hex(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(a.data()), a.size() * sizeof(T))));
}
std::string sha_text(std::string_view t) { return s(sha256_hex(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(t.data()), t.size()))); }

void append(std::vector<std::uint8_t>& out, std::span<const std::uint8_t> bytes) { out.insert(out.end(), bytes.begin(), bytes.end()); }

std::vector<double> index_of(const Geometry& g) {
  std::vector<double> out;
  const Attribute& a = *g.getIndex();
  const int n = a.array.length();
  out.reserve(n);
  for (int i = 0; i < n; i += 1) out.push_back(a.array.get(i));
  return out;
}

const std::vector<std::string> kPlantAttributes{"position", "normal", "aPart", "aShade", "aOwn"};
const std::vector<std::string> kCardAttributes{"position", "normal", "aCard"};

Tokens geometry_tokens(Geometry& g, const std::vector<std::string>& names) {
  std::vector<std::uint8_t> all;
  for (const std::string& n : names) append(all, g.getAttribute(n)->array.bytes);
  const std::vector<double> index = index_of(g);
  if (!g.boundingSphere) g.computeBoundingSphere();
  const Sphere& sphere = *g.boundingSphere;
  return {sha(all), sha(index), u(g.getAttribute("position")->count), u(index.size()), d(sphere.center.x), d(sphere.center.y), d(sphere.center.z), d(sphere.radius)};
}

Tokens alone_tokens(const Geometry& g, const std::vector<std::string>& names) {
  std::vector<std::uint8_t> all;
  for (const std::string& n : names) append(all, g.getAttribute(n)->array.bytes);
  const std::vector<double> index = index_of(g);
  return {sha(all), sha(index), u(g.getAttribute("position")->count), u(index.size())};
}

double num(const Value& v, const char* key, double fallback) {
  const Value* x = v.find(key);
  return x != nullptr ? x->as_number() : fallback;
}
std::vector<std::string> strings(const Value& v) {
  std::vector<std::string> out;
  for (const Value& x : v.as_array()) out.push_back(x.as_string());
  return out;
}

const std::vector<std::string> kPalette{"#3f7a34", "#6b8f3a", "#a1b04a", "#d9734e", "#c94f7c", "#e8d27a", "#8a5a9c", "#4f9fb0"};
Color pick_colour(Draw& r) { return Color(std::string_view(kPalette[static_cast<int>(std::floor(r() * static_cast<double>(kPalette.size())))])); }

std::vector<PlantPlacement> plants_of(const Value& c) {
  Draw r = drawer(static_cast<std::uint32_t>(c["seed"].as_number()));
  const int n = static_cast<int>(c["n"].as_number());
  const double area = c["area"].as_number();
  const std::vector<std::string> kinds = strings(c["kinds"]);
  std::vector<PlantPlacement> out;
  for (int i = 0; i < n; i += 1) {
    PlantPlacement p;
    p.x = (r() - 0.5) * area;
    p.z = (r() - 0.5) * area;
    p.y = r() * 2;
    p.variant = std::floor(r() * 5) - 1;
    p.size = 0.4 + r() * 3;
    p.wide = 0.5 + r();
    p.yaw = r() * 6.28;
    p.tilt = i % 3 == 0 ? r() * 0.3 : 0;
    p.tint = pick_colour(r);
    const Color bloom = pick_colour(r);
    if (i % 2 == 0) p.bloom = bloom;
    p.kind = kinds[i % kinds.size()];
    out.push_back(std::move(p));
  }
  return out;
}

std::vector<FloraPlacement> flora_of(const Value& c) {
  Draw r = drawer(static_cast<std::uint32_t>(c["seed"].as_number()));
  const int n = static_cast<int>(c["n"].as_number());
  const double area = c["area"].as_number();
  const std::vector<std::string> kinds = strings(c["kinds"]);
  std::vector<FloraPlacement> out;
  for (int i = 0; i < n; i += 1) {
    FloraPlacement p;
    p.x = (r() - 0.5) * area;
    p.z = (r() - 0.5) * area;
    p.y = r() * 2;
    p.variant = std::floor(r() * 9) - 3;
    const double scale = 0.2 + r(), yaw = r() * 6.28;
    p.tint = pick_colour(r);
    const Color bloom = pick_colour(r);
    const double gx = r() - 0.5, gz = r() - 0.5;
    if (i % 2 == 0) {
      p.bloom = bloom;
      p.scale = scale;
      p.yaw = yaw;
    }
    if (i % 3 == 0) p.ground = {gx, 1, gz};
    p.kind = kinds[i % kinds.size()];
    out.push_back(std::move(p));
  }
  return out;
}

FloraMotionSpec motion_spec(const Value& v) {
  FloraMotionSpec o;
  const auto& b = v["bounds"].as_array();
  for (int i = 0; i < 4; i += 1) o.bounds[i] = b[i].as_number();
  o.cells = num(v, "cells", o.cells);
  o.stiffness = num(v, "stiffness", o.stiffness);
  o.damping = num(v, "damping", o.damping);
  o.coupling = num(v, "coupling", o.coupling);
  o.recovery = num(v, "recovery", o.recovery);
  return o;
}

std::string uniform_text(const UniformValue& value) {
  const auto list = [](std::initializer_list<double> v) {
    std::string out;
    for (const double x : v) out += (out.empty() ? "" : ",") + d(x);
    return out;
  };
  if (const auto* v = std::get_if<double>(&value)) return d(*v);
  if (const auto* v = std::get_if<Vector2>(&value)) return list({v->x, v->y});
  if (const auto* v = std::get_if<Vector3>(&value)) return list({v->x, v->y, v->z});
  if (const auto* v = std::get_if<Vector4>(&value)) return list({v->x, v->y, v->z, v->w});
  if (const auto* v = std::get_if<Color>(&value)) return list({v->r, v->g, v->b});
  if (const auto* v = std::get_if<std::vector<double>>(&value)) {
    std::string out;
    for (const double x : *v) out += (out.empty() ? "" : ",") + d(x);
    return out;
  }
  const auto& t = std::get<TexturePtr>(value);
  return std::to_string(static_cast<int>(t->image()->width)) + "x" + std::to_string(static_cast<int>(t->image()->height)) + ":" + sha(t->image()->data->bytes);
}

}  // namespace

Tokens patched(const ShaderPatch& patch, const LitMaterial& material) {
  std::map<std::string, const UniformValue*> all;
  for (const auto& [key, value] : patch.uniforms) all[key] = &value.value;
  for (const auto& group : patch.shared)
    for (const auto& [key, value] : *group) all[key] = &value.value;
  std::string uniforms;
  for (const auto& [key, value] : all) uniforms += (uniforms.empty() ? "" : "|") + key + "=" + uniform_text(*value);
  std::string defines;
  for (const auto& [key, value] : material.defines) defines += (defines.empty() ? "" : ",") + key;
  return {sha_text(patched_vertex(patch, shader_vertex_text("lit"))), sha_text(patched_fragment(patch, shader_fragment_text("lit"))), sha_text(uniforms), s(patch.cacheKey), s(defines), d(material.roughness), s(material.side), u(material.userData.at("voxelDitherKeep") == "true" ? 1 : 0)};
}

namespace {

void extend(Tokens& out, const Tokens& more) { out.insert(out.end(), more.begin(), more.end()); }

AtlasOptions atlas_options(const Value& v) {
  AtlasOptions o;
  if (const Value* x = v.find("kinds")) o.kinds = strings(*x);
  o.variants = num(v, "variants", o.variants);
  if (const Value* x = v.find("cell")) o.cell = {x->as_array()[0].as_number(), x->as_array()[1].as_number()};
  o.seed = num(v, "seed", o.seed);
  return o;
}

Tokens atlas_tokens(const FloraAtlas& a) {
  std::string kinds, first;
  for (const std::string& k : a.kinds) {
    kinds += (kinds.empty() ? "" : ",") + k;
    first += (first.empty() ? "" : ",") + std::to_string(a.first.at(k));
  }
  return {u(a.width), u(a.height), u(a.cols), u(a.variants), s(std::to_string(a.cell[0]) + "x" + std::to_string(a.cell[1])), s(kinds), s(first), sha(a.rgba)};
}

CardOptions card_options(const Value& v) {
  CardOptions o;
  o.aspect = num(v, "aspect", o.aspect);
  o.tilt = num(v, "tilt", o.tilt);
  o.rows = static_cast<int>(num(v, "rows", o.rows));
  return o;
}
BladeOptions blade_options(const Value& v) {
  BladeOptions o;
  o.blades = static_cast<int>(num(v, "blades", o.blades));
  o.width = num(v, "width", o.width);
  o.spread = num(v, "spread", o.spread);
  o.bend = num(v, "bend", o.bend);
  o.segments = static_cast<int>(num(v, "segments", o.segments));
  o.seed = num(v, "seed", o.seed);
  return o;
}

ScatterSpec scatter_spec(const Value& c) {
  ScatterSpec o;
  const auto& b = c["bounds"].as_array();
  for (int i = 0; i < 4; i += 1) o.bounds[i] = b[i].as_number();
  o.spacing = c["spacing"].as_number();
  o.seed = num(c, "seed", o.seed);
  o.jitter = num(c, "jitter", o.jitter);
  o.limit = num(c, "limit", o.limit);
  if (const Value* x = c.find("radius")) {
    const double radius = x->as_number();
    o.density = [radius](double px, double pz) { return (px * px + pz * pz) / (radius * radius); };
  }
  return o;
}

Tokens scatter_tokens(const std::vector<ScatterPoint>& points) {
  const std::vector<ScatterPoint> back = load_scatter(save_scatter(points));
  std::vector<double> flat;
  for (const ScatterPoint& p : back) flat.insert(flat.end(), {p.x, p.z, p.roll, p.roll2});
  return {u(back.size()), sha(flat)};
}

std::shared_ptr<PlantField> plant_field(const Value& c, const std::shared_ptr<FloraMotion>& motion) {
  PlantFieldSpec spec;
  spec.motion = motion;
  const Value& f = c["field"];
  spec.variants = num(f, "variants", spec.variants);
  spec.detail = num(f, "detail", spec.detail);
  spec.reach = num(f, "reach", spec.reach);
  spec.seed = num(f, "seed", spec.seed);
  if (const Value* x = f.find("shadows")) spec.shadows = x->as_bool();
  return std::make_shared<PlantField>(std::move(spec), plants_of(c));
}

Tokens plant_field_tokens(const Value& c, bool prepared) {
  auto motion = std::make_shared<FloraMotion>(motion_spec(c["motion"]));
  std::unique_ptr<PlantField> field;
  {
    auto first = plant_field(c, motion);
    field = PlantField::load(first->save(), motion);
  }
  std::vector<double> seen;
  const auto note = [&] {
    const auto levels = field->levels();
    seen.insert(seen.end(), {static_cast<double>(levels[0]), static_cast<double>(levels[1]), static_cast<double>(levels[2]), field->triangles()});
  };
  note();
  const auto& views = c["views"].as_array();
  const std::size_t half = views.size() / 2;
  for (std::size_t i = 0; i < views.size(); i += 1) {
    const auto& v = views[i].as_array();
    const double x = v[0].as_number(), y = v[1].as_number(), z = v[2].as_number();
    if (prepared) {
      const auto pieces = field->needed(x, y, z);
      for (const auto& piece : pieces) field->prepare(piece[0], piece[1]);
      const std::size_t built = field->built().size();
      field->setView(x, y, z);
      if (field->built().size() != built) throw std::runtime_error("A prepared view built something.");
    } else {
      field->setView(x, y, z);
    }
    note();
    if (i + 1 == half) {
      auto mid = field->save();
      field = PlantField::load(mid, motion);
    }
  }
  if (const Value* x = c.find("grow")) field->setGrow(x->as_number());
  const auto meshes = field->meshes();
  Tokens out{sha(seen), u(meshes.size())};
  extend(out, patched(field->patch(), *field->material()));
  std::size_t shown = 0;
  for (const PlantLevel* level : field->built()) {
    const Geometry& g = *level->mesh->geometry;
    const std::size_t n = static_cast<std::size_t>(level->mesh->count);
    std::vector<std::uint8_t> all;
    const auto cut = [&](const InstanceAttribute& a) { append(all, std::span<const std::uint8_t>(a.array.bytes).first(n * a.itemSize * 4)); };
    cut(*level->mesh->instanceMatrix);
    cut(*level->tint);
    cut(*level->bloom);
    cut(*level->life);
    cut(*level->band);
    out.push_back(u(n));
    out.push_back(sha(all));
    std::vector<std::uint8_t> shape;
    for (const std::string& name : kPlantAttributes) append(shape, g.getAttribute(name)->array.bytes);
    out.push_back(sha(shape));
    out.push_back(sha(index_of(g)));
    out.push_back(u(level->mesh->castShadow ? 1 : 0));
    // The placement each instance came from has to be a real one, of this mesh's kind.
    const Attribute& ids = *g.getAttribute("aPlantPart");
    const auto parts = level->shape->parts;
    for (int v = 0; v < ids.count; v += 1) {
      const std::size_t part = static_cast<std::size_t>(ids.array.get(v));
      if (part >= parts.size() || v < parts[part].firstVertex || v >= parts[part].firstVertex + parts[part].vertices) throw std::runtime_error("A vertex's part doesn't hold it.");
    }
    if (level->mesh != meshes[shown]) throw std::runtime_error("built() and meshes() disagree.");
    shown += 1;
  }
  return out;
}

}  // namespace

Tokens flora_mesh_tokens(const FloraMesh* m) {
  if (m == nullptr) return {u(0)};
  const Geometry& g = *m->mesh->geometry;
  const std::size_t n = static_cast<std::size_t>(m->mesh->count);
  std::vector<std::uint8_t> all;
  const auto cut = [&](const InstanceAttribute& a) { append(all, std::span<const std::uint8_t>(a.array.bytes).first(n * a.itemSize * 4)); };
  cut(*m->mesh->instanceMatrix);
  cut(*m->flora);
  cut(*m->tint);
  cut(*m->bloom);
  cut(*m->ground);
  std::vector<std::uint8_t> shape;
  for (const std::string& name : kCardAttributes) append(shape, g.getAttribute(name)->array.bytes);
  Tokens out{u(1), u(n), sha(all), sha(shape), sha(index_of(g)), u(m->mesh->castShadow ? 1 : 0)};
  extend(out, patched(m->patch, *m->material));
  return out;
}

namespace {

Surface surface_named(const std::string& name) {
  if (name == "sphere") return [](double x, double y, double z) { return dhypot(x, y, z) - 1; };
  if (name == "wall") return [](double x, double y, double z) { return z - 0.2 * jsmath::sin(x * 3) - 0.1 * jsmath::cos(y * 2); };
  return [](double x, double y, double z) { return dhypot(x, z) - 0.4 - 0.05 * jsmath::sin(y * 5); };
}

V3 v3_of(const Value& v) { return {v.as_array()[0].as_number(), v.as_array()[1].as_number(), v.as_array()[2].as_number()}; }

std::vector<V3> crawl_of(const Value& c) {
  CrawlOptions o;
  o.start = v3_of(c["start"]);
  if (const Value* x = c.find("toward")) o.toward = v3_of(*x);
  o.steps = static_cast<int>(num(c, "steps", o.steps));
  o.step = num(c, "step", o.step);
  o.wander = num(c, "wander", o.wander);
  o.gap = num(c, "gap", o.gap);
  o.seed = num(c, "seed", o.seed);
  return crawl(surface_named(c["surface"].as_string()), o);
}

VineSpec vine_spec(const Value& c) {
  VineSpec o;
  o.motion = std::make_shared<FloraMotion>(motion_spec(c["motion"]));
  for (const Value& x : c["crawls"].as_array()) o.paths.push_back(crawl_of(x));
  o.tint = Color(std::string_view(c["tint"].as_string()));
  if (const Value* x = c.find("bloom")) o.bloom = Color(std::string_view(x->as_string()));
  if (const Value* x = c.find("stem")) o.stem = x->as_string();
  o.leaves = num(c, "leaves", o.leaves);
  if (const Value* x = c.find("leaf")) o.leaf = {x->as_array()[0].as_number(), x->as_array()[1].as_number()};
  o.blooms = num(c, "blooms", o.blooms);
  o.tendrils = num(c, "tendrils", o.tendrils);
  o.seed = num(c, "seed", o.seed);
  o.far_ = num(c, "far", o.far_);
  return o;
}

template <class F>
std::string message(F run) {
  try {
    run();
    return "none";
  } catch (const std::exception& e) {
    return e.what();
  }
}

}  // namespace

void add_flora_ops(Table& t) {
  t["flora.kinds"] = [](const Tokens&) -> Tokens {
    std::string kinds, plants;
    for (const std::string& k : flora_kinds()) kinds += (kinds.empty() ? "" : ",") + k;
    const auto number = [](const std::optional<double>& v) { return v ? js::number_text(*v) : std::string("-"); };
    const auto flag = [](const std::optional<bool>& v) { return v ? std::string(*v ? "true" : "false") : std::string("-"); };
    for (const std::string& k : plant_kinds()) {
      if (k == "vector-plant") continue;
      const PlantDef& p = plant_def(k);
      plants += (plants.empty() ? "" : ";") + k + ":" + p.group + ":" + number(p.give) + ":" + number(p.sway) + ":" + number(p.round) + ":" + flag(p.hang) + ":" + flag(p.shadow);
    }
    return {s(kinds), s(plants)};
  };
  t["flora.atlas"] = [](const Tokens& in) -> Tokens { return atlas_tokens(load_foliage_atlas(save_foliage_atlas(paint_foliage_atlas(atlas_options(json::parse(s_of(in.at(0)))))))); };
  t["flora.atlas_steps"] = [](const Tokens& in) -> Tokens {
    FoliageAtlasSteps steps(atlas_options(json::parse(s_of(in.at(0)))));
    double last = -1;
    while (steps.step()) {
      if (!(steps.progress() > last)) throw std::runtime_error("Atlas progress stalled.");
      last = steps.progress();
    }
    return atlas_tokens(steps.finish());
  };
  t["flora.atlas_shared"] = [](const Tokens&) -> Tokens {
    const auto a = shared_foliage_atlas({.variants = 1}), b = shared_foliage_atlas({.variants = 1});
    return {u(a == b ? 1 : 0)};
  };
  t["flora.sprite"] = [](const Tokens& in) -> Tokens { return {sha(paint_sprite(atlas_options(json::parse(s_of(in.at(0)))), static_cast<int>(u(in.at(1))), static_cast<int>(u(in.at(2)))))}; };
  t["flora.cells"] = [](const Tokens& in) -> Tokens {
    const FloraAtlas a = paint_foliage_atlas(atlas_options(json::parse(s_of(in.at(0)))));
    std::vector<double> out;
    for (const std::string& k : a.kinds)
      for (const double v : {0.0, 1.0, 3.0, 4.0, -1.0, -5.0, 2.5, -0.5, 100.0}) out.push_back(sprite_cell(a, k, v));
    return {sha(out)};
  };
  t["flora.cards"] = [](const Tokens& in) -> Tokens { return geometry_tokens(*cross_cards(static_cast<int>(u(in.at(0))), card_options(json::parse(s_of(in.at(1))))), kCardAttributes); };
  t["flora.blades"] = [](const Tokens& in) -> Tokens { return geometry_tokens(*blade_clump(blade_options(json::parse(s_of(in.at(0))))), kCardAttributes); };
  t["flora.card"] = [](const Tokens& in) -> Tokens { return alone_tokens(*cross_card(static_cast<int>(u(in.at(0))), static_cast<int>(u(in.at(1))), card_options(json::parse(s_of(in.at(2))))), kCardAttributes); };
  t["flora.blade"] = [](const Tokens& in) -> Tokens { return alone_tokens(*clump_blade(blade_options(json::parse(s_of(in.at(0)))), static_cast<int>(u(in.at(1)))), kCardAttributes); };
  t["flora.motion"] = [](const Tokens& in) -> Tokens {
    const Value c = json::parse(s_of(in.at(0)));
    const FloraMotionSpec spec = motion_spec(c["spec"]);
    auto m = std::make_shared<FloraMotion>(spec);
    const auto [x0, z0, x1, z1] = spec.bounds;
    std::vector<double> out;
    int steps = 0;
    for (const Value& v : c["script"].as_array()) {
      const auto& command = v.as_array();
      const std::string& kind = command[0].as_string();
      if (kind == "wind") m->setWind(command[1].as_number(), command[2].as_number());
      else if (kind == "time") m->setTime(command[1].as_number());
      else if (kind == "bodies") {
        std::vector<FloraBody> bodies;
        for (const Value& b : command[1].as_array()) bodies.push_back({b["x"].as_number(), b["z"].as_number(), b["radius"].as_number(), num(b, "strength", 1), num(b, "vx", 0), num(b, "vz", 0)});
        m->setBodies(std::move(bodies));
      } else if (kind == "impact") {
        const Value& b = command[1];
        FloraImpact blow{b["x"].as_number(), b["z"].as_number(), b["radius"].as_number(), num(b, "strength", 1), std::nullopt};
        if (const Value* x = b.find("direction")) blow.direction = x->as_number();
        m->impact(blow);
      } else {
        m->step(command[1].as_number());
        for (int i = -1; i <= 7; i += 1) {
          const auto at = m->at(x0 + ((x1 - x0) * i) / 6, z0 + ((z1 - z0) * (i * 0.7 + 1)) / 6);
          out.insert(out.end(), at.begin(), at.end());
        }
        steps += 1;
        if (steps == 5) m = FloraMotion::load(m->save());
      }
    }
    Uniforms& all = *m->uniforms();
    return {sha(out), u(out.size()), sha(m->bytes()), s(uniform_text(all[0].second.value)), s(uniform_text(all[1].second.value))};
  };
  t["flora.hash3"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in.at(0))));
    std::vector<double> out;
    for (auto i = u(in.at(1)); i > 0; i -= 1) {
      const auto v = take<3>(r);
      out.push_back(hash3(std::floor((v[0] - 0.5) * 2e5), std::floor(v[1] * 1e4), (v[2] - 0.5) * 1e6));
    }
    return {sha(out)};
  };
  t["flora.scatter"] = [](const Tokens& in) -> Tokens { return scatter_tokens(scatter(scatter_spec(json::parse(s_of(in.at(0)))))); };
  t["flora.scatter_steps"] = [](const Tokens& in) -> Tokens {
    ScatterSteps steps(scatter_spec(json::parse(s_of(in.at(0)))));
    while (steps.step()) {
    }
    return scatter_tokens(steps.finish());
  };
  t["flora.pick"] = [](const Tokens& in) -> Tokens {
    std::vector<std::pair<std::string, double>> weights;
    const Value list = json::parse(s_of(in.at(0)));
    for (const Value& w : list.as_array()) weights.push_back({w.as_array()[0].as_string(), w.as_array()[1].as_number()});
    Draw r = drawer(static_cast<std::uint32_t>(u(in.at(1))));
    std::string out;
    for (int i = 0; i < 64; i += 1) out += (i ? "," : "") + pick_weighted(weights, r()).value_or("-");
    out += "," + pick_weighted(weights, 1).value_or("-") + "," + pick_weighted(weights, 0).value_or("-");
    return {s(out)};
  };
  t["flora.plant"] = [](const Tokens& in) -> Tokens {
    const PlantShape shape = load_plant(save_plant(plant_shape(s_of(in.at(0)), keel::vectors::d(in.at(1)), keel::vectors::d(in.at(2)))));
    Tokens out = geometry_tokens(*shape.geometry, kPlantAttributes);
    std::string text;
    for (const PlantPart& p : shape.parts) text += (text.empty() ? "" : ";") + p.kind + ":" + std::to_string(p.firstVertex) + ":" + std::to_string(p.vertices) + ":" + std::to_string(p.firstIndex) + ":" + std::to_string(p.indices);
    out.push_back(u(shape.parts.size()));
    out.push_back(sha_text(text));
    return out;
  };
  t["flora.plant_shared"] = [](const Tokens&) -> Tokens {
    const auto a = shared_plant("boxwood", 3, 0.5), b = shared_plant("boxwood", 3, 0.5);
    return {u(a == b ? 1 : 0)};
  };
  t["flora.part"] = [](const Tokens& in) -> Tokens {
    const std::string kind = s_of(in.at(0));
    const double seed = keel::vectors::d(in.at(1)), detail = keel::vectors::d(in.at(2));
    const PlantShape whole = plant_shape(kind, seed, detail);
    const int at = static_cast<int>(std::floor(keel::vectors::d(in.at(3)) * static_cast<double>(whole.parts.size() - 1)));
    Tokens out{s(whole.parts[at].kind)};
    extend(out, alone_tokens(*plant_part(kind, seed, detail, at), kPlantAttributes));
    return out;
  };
  t["flora.define"] = [](const Tokens&) -> Tokens {
    define_plant("vector-plant", {.make = [](PlantBuilder& b) {
                                    const double h = b.between(0.5, 2);
                                    b.tube({{0, 0, 0}, {0, h, 0}}, 0.1, 0.05, 4, {.role = 1, .tone = "#336699", .along = 0.25});
                                    b.lump({0, h, 0}, {0.2, 0.2, 0.2}, 0.1, 1, {.role = kRoleBloom});
                                    b.leaf({0, h * 0.5, 0}, {1, 0, 0}, {0, 1, 0}, 0.4, 0.2, {.flutter = b.vertices() / 100.0, .outline = &leaf_round()});
                                  },
                                  .group = "object"});
    const PlantShape shape = plant_shape("vector-plant", 9);
    Tokens out = geometry_tokens(*shape.geometry, kPlantAttributes);
    const auto& kinds = plant_kinds();
    out.push_back(u(std::find(kinds.begin(), kinds.end(), "vector-plant") != kinds.end() ? 0 : 1));
    return out;
  };
  t["flora.plants"] = [](const Tokens& in) -> Tokens { return plant_field_tokens(json::parse(s_of(in.at(0))), false); };
  t["flora.plants_prepared"] = [](const Tokens& in) -> Tokens { return plant_field_tokens(json::parse(s_of(in.at(0))), true); };
  t["flora.instance"] = [](const Tokens& in) -> Tokens {
    const Value c = json::parse(s_of(in.at(0)));
    auto motion = std::make_shared<FloraMotion>(motion_spec(c["motion"]));
    auto field = plant_field(c, motion);
    field->setView(0, 690, 0);
    const std::vector<PlantPlacement> placements = plants_of(c);
    const std::size_t at = static_cast<std::size_t>(u(in.at(1)));
    const PlantLevel* level = nullptr;
    for (const PlantLevel* one : field->built())
      if (one->mesh->count == static_cast<double>(placements.size())) level = one;
    if (level->ids.at(at) != at) throw std::runtime_error("An instance lost its placement.");
    const PlantInstance one = plant_instance(placements[at], plant_def(placements[at].kind), num(c["field"], "reach", 1));
    std::vector<std::uint8_t> all;
    const auto put = [&](const auto& a) { append(all, std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(a.data()), a.size() * sizeof(float))); };
    put(one.matrix);
    put(one.tint);
    put(one.bloom);
    put(one.life);
    put(std::array<float, 2>{one.edges[1], one.edges[2]});
    return {u(field->levels()[2]), sha(all)};
  };
  t["flora.field"] = [](const Tokens& in) -> Tokens {
    const Value c = json::parse(s_of(in.at(0)));
    FloraFieldSpec spec;
    auto atlas = std::make_shared<const FloraAtlas>(paint_foliage_atlas(atlas_options(c["atlas"])));
    spec.atlas = atlas;
    const Value& f = c["field"];
    if (const Value* x = f.find("style")) spec.style = x->as_string();
    spec.planes = static_cast<int>(num(f, "planes", spec.planes));
    if (const Value* x = f.find("normals")) spec.normals = x->as_string();
    if (const Value* x = f.find("lod")) {
      spec.lodNear = (*x)["near"].as_number();
      spec.lodBand = (*x)["band"].as_number();
    }
    if (const Value* x = f.find("thin")) {
      spec.thinFrom = (*x)["from"].as_number();
      spec.thinTo = (*x)["to"].as_number();
      spec.thinKeep = (*x)["keep"].as_number();
    }
    if (const Value* x = f.find("accent")) spec.accent = Color(std::string_view(x->as_string()));
    if (const Value* x = f.find("root")) {
      spec.rootShade = (*x)["shade"].as_number();
      spec.rootHeight = (*x)["height"].as_number();
    }
    if (const Value* x = f.find("capacity")) spec.capacity = x->as_number();
    if (const Value* x = f.find("castShadow")) spec.castShadow = x->as_bool();
    spec.seed = num(f, "seed", spec.seed);
    std::shared_ptr<FloraMotion> motion;
    if (const Value* x = c.find("motion")) motion = std::make_shared<FloraMotion>(motion_spec(*x));
    spec.motion = motion;
    auto first = std::make_unique<FloraField>(std::move(spec), flora_of(c));
    if (const Value* x = c.find("pushers")) {
      std::vector<Pusher> list;
      for (const Value& p : x->as_array()) list.push_back({p["x"].as_number(), p["z"].as_number(), p["radius"].as_number(), num(p, "strength", 1)});
      first->setPushers(list);
    }
    if (const Value* x = c.find("wind")) first->setWind(x->as_array()[0].as_number(), x->as_array()[1].as_number());
    if (const Value* x = c.find("time")) first->setTime(x->as_number());
    if (const Value* x = c.find("grow")) first->setGrow(x->as_number());
    auto field = FloraField::load(first->save(), atlas, motion);
    if (const Value* x = c.find("again")) field->update(flora_of(*x));
    Tokens out = flora_mesh_tokens(field->cards());
    extend(out, flora_mesh_tokens(field->blades()));
    out.push_back(s(field->root()->name));
    return out;
  };
  t["flora.shells"] = [](const Tokens& in) -> Tokens {
    const Value c = json::parse(s_of(in.at(0)));
    GroundShellSpec spec;
    spec.geometry = plant_shape("boulder").geometry;
    spec.motion = std::make_shared<FloraMotion>(motion_spec(c["motion"]));
    spec.width = static_cast<int>(c["width"].as_number());
    spec.depth = static_cast<int>(c["depth"].as_number());
    spec.cell = c["cell"].as_number();
    spec.origin = {c["origin"].as_array()[0].as_number(), c["origin"].as_array()[1].as_number()};
    for (const Value& v : c["looks"].as_array()) {
      if (v.is_null()) {
        spec.looks.push_back(std::nullopt);
        continue;
      }
      ShellLook look;
      look.kind = v["kind"].as_string();
      look.scale = num(v, "scale", look.scale);
      look.height = num(v, "height", look.height);
      look.give = num(v, "give", look.give);
      look.low = Color(std::string_view(v["low"].as_string()));
      look.high = Color(std::string_view(v["high"].as_string()));
      spec.looks.push_back(std::move(look));
    }
    Draw r = drawer(static_cast<std::uint32_t>(c["seed"].as_number()));
    spec.cells.resize(static_cast<std::size_t>(spec.width) * spec.depth);
    for (std::uint8_t& v : spec.cells) v = static_cast<std::uint8_t>(std::floor(r() * static_cast<double>(spec.looks.size())));
    spec.layers = static_cast<int>(num(c, "layers", spec.layers));
    spec.height = num(c, "height", spec.height);
    spec.texels = num(c, "texels", spec.texels);
    spec.far_ = num(c, "far", spec.far_);
    auto motion = spec.motion;
    GeometryPtr surface = spec.geometry;
    GroundShells first(std::move(spec));
    const bool one = first.mesh()->geometry->getAttribute("position") == surface->getAttribute("position");
    auto shells = GroundShells::load(first.save(), motion);
    const Instances& mesh = *shells->mesh();
    Tokens out{u(one ? 1 : 0), sha(mesh.geometry->getAttribute("aShellLayer")->array.bytes), u(static_cast<std::uint64_t>(mesh.count)), s(mesh.name)};
    extend(out, patched(shells->patch(), *std::dynamic_pointer_cast<LitMaterial>(std::get<MaterialPtr>(mesh.material))));
    return out;
  };
  t["flora.crawl"] = [](const Tokens& in) -> Tokens {
    const std::vector<V3> path = crawl_of(json::parse(s_of(in.at(0))));
    std::vector<double> flat;
    for (const V3& p : path) flat.insert(flat.end(), p.begin(), p.end());
    return {u(path.size()), sha(flat)};
  };
  t["flora.vines"] = [](const Tokens& in) -> Tokens {
    const Value c = json::parse(s_of(in.at(0)));
    VineSpec spec = vine_spec(c);
    auto motion = spec.motion;
    VineField first(std::move(spec));
    if (const Value* x = c.find("reach")) first.setReach(x->as_number());
    auto field = VineField::load(first.save(), motion);
    Tokens out = geometry_tokens(*field->mesh()->geometry, kPlantAttributes);
    out.push_back(u(field->parts().size()));
    out.push_back(s(field->root()->name));
    extend(out, patched(field->patch(), *std::dynamic_pointer_cast<LitMaterial>(std::get<MaterialPtr>(field->mesh()->material))));
    return out;
  };
  t["flora.vine_part"] = [](const Tokens& in) -> Tokens {
    const VineSpec spec = vine_spec(json::parse(s_of(in.at(0))));
    const VineField whole(spec);
    const int at = static_cast<int>(std::floor(keel::vectors::d(in.at(1)) * static_cast<double>(whole.parts().size() - 1)));
    return alone_tokens(*vine_part(spec, at), kPlantAttributes);
  };
  t["flora.errors"] = [](const Tokens&) -> Tokens {
    const std::vector<std::string> all{
        message([] { paint_foliage_atlas({.cell = {4, 24}}); }),
        message([] { paint_foliage_atlas({.variants = 17}); }),
        message([] { paint_foliage_atlas({.kinds = {"moss"}}); }),
        message([] { sprite_cell(paint_foliage_atlas({.kinds = {"grass"}, .variants = 1}), "reed"); }),
        message([] { FloraMotion({.bounds = {0, 0, 0, 1}}); }),
        message([] { FloraMotion({.bounds = {0, 0, 1, 1}, .cells = 3}); }),
        message([] { scatter({.bounds = {0, 0, 1, 1}, .spacing = 0}); }),
        message([] { scatter({.bounds = {0, 0, 1e4, 1e4}, .spacing = 0.1}); }),
        message([] { plant_shape("no-such-plant"); }),
    };
    std::string out;
    for (const std::string& m : all) out += (out.empty() ? "" : "|") + m;
    return {s(out)};
  };
}

}  // namespace keel::vectors
