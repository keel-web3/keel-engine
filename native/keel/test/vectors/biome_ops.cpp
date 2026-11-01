// The ops behind packages/biome: vectors/tools/biome-ops.ts, op for op. A stage is read as the TS's: its land, trees, shells, plants,
// cover, vines and water, drawn from a composition made whole, in steps, or through save and load. A part generates alone and is held
// to the same reading of a TS biome with everything else ruled out, and to the slice of the whole it came from.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "keel/biome.hpp"
#include "keel/json.hpp"
#include "keel/lit_shader.hpp"
#include "keel/sha256.hpp"
#include "vectors/flora_tokens.hpp"
#include "vectors/maths_draw.hpp"
#include "vectors/vectors.hpp"

namespace keel::vectors {
namespace {

using json::Value;
using namespace keel::biome;
using namespace keel::flora;
using namespace keel::lit;

template <class T>
std::string sha(const std::vector<T>& a) {
  return s(sha256_hex(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(a.data()), a.size() * sizeof(T))));
}
void extend(Tokens& out, const Tokens& more) { out.insert(out.end(), more.begin(), more.end()); }
void append(std::vector<std::uint8_t>& out, std::span<const std::uint8_t> bytes) { out.insert(out.end(), bytes.begin(), bytes.end()); }
double num(const Value& v, std::string_view key, double fallback) {
  const Value* x = v.find(key);
  return x == nullptr ? fallback : x->as_number();
}

BiomeOptions options_of(const Value& c) {
  BiomeOptions o;
  o.size = num(c, "size", o.size);
  o.cell = num(c, "cell", o.cell);
  o.seed = num(c, "seed", o.seed);
  o.detail = num(c, "detail", o.detail);
  o.thick = num(c, "thick", o.thick);
  o.reach = num(c, "reach", o.reach);
  o.layers = num(c, "layers", o.layers);
  if (const Value* x = c.find("shadows")) o.shadows = x->as_bool();
  if (const Value* x = c.find("tall")) {
    const double tall = x->as_number();
    o.treeHeight = [tall](const TreePlace& p) { return tall * p.scale; };
  }
  return o;
}

Tokens land_tokens(Biome& b) {
  Geometry& g = *b.surface().data().geometry;
  return {s(b.root()->name), u(b.composition().side), sha(g.getAttribute("position")->array.bytes), sha(g.getAttribute("normal")->array.bytes), sha(b.composition().cells)};
}

Tokens tree_tokens(const std::vector<TreePlace>& trees) {
  std::vector<double> at;
  std::string names;
  for (const TreePlace& t : trees) {
    at.insert(at.end(), {t.x, t.y, t.z, t.scale, t.yaw});
    names += t.species + ",";
  }
  return {u(trees.size()), s(names.empty() ? "-" : names), sha(at)};
}

Tokens shell_tokens(Biome& b) {
  if (b.shells() == nullptr) return {u(0)};
  Instances& mesh = *b.shells()->mesh();
  Tokens out{u(1), u(mesh.count), sha(mesh.geometry->getAttribute("aShellLayer")->array.bytes)};
  extend(out, patched(b.shells()->patch(), *std::dynamic_pointer_cast<LitMaterial>(std::get<MaterialPtr>(mesh.material))));
  return out;
}

Tokens plant_tokens(const PlantField& field) {
  Tokens out{u(field.meshes().size())};
  for (const PlantLevel* level : field.built()) {
    const Geometry& g = *level->mesh->geometry;
    const std::size_t n = static_cast<std::size_t>(level->mesh->count);
    std::vector<std::uint8_t> all;
    const auto cut = [&](const InstanceAttribute& a) { append(all, std::span<const std::uint8_t>(a.array.bytes).first(n * a.itemSize * 4)); };
    cut(*level->mesh->instanceMatrix);
    cut(*level->tint);
    cut(*level->bloom);
    cut(*level->life);
    cut(*level->band);
    std::vector<std::uint8_t> shape;
    for (const char* name : {"position", "normal", "aPart", "aShade", "aOwn"}) append(shape, g.getAttribute(name)->array.bytes);
    out.push_back(u(n));
    out.push_back(sha(all));
    out.push_back(sha(shape));
    out.push_back(u(level->mesh->castShadow ? 1 : 0));
  }
  return out;
}

Tokens cover_tokens(Biome& b) {
  if (b.cards() == nullptr) return {u(0)};
  Tokens out{u(1)};
  extend(out, flora_mesh_tokens(b.cards()->cards()));
  extend(out, flora_mesh_tokens(b.cards()->blades()));
  return out;
}

Tokens vine_tokens(Biome& b) {
  if (b.vines() == nullptr) return {u(0)};
  const VineField& field = *b.vines();
  const Geometry& g = *field.mesh()->geometry;
  std::vector<std::uint8_t> shape;
  for (const char* name : {"position", "normal", "aPart", "aShade", "aOwn"}) append(shape, g.getAttribute(name)->array.bytes);
  Tokens out{u(1), sha(shape)};
  extend(out, patched(field.patch(), *std::dynamic_pointer_cast<LitMaterial>(std::get<MaterialPtr>(field.mesh()->material))));
  return out;
}

Tokens water_tokens(Biome& b) {
  if (b.water() == nullptr) return {u(0)};
  const Mesh& w = *b.water();
  const LitMaterial& m = *b.waterMaterial();
  Tokens out{u(1), d(m.color.r), d(m.color.g), d(m.color.b), d(m.opacity), d(m.metalness), u(m.transparent ? 1 : 0), d(w.position.y), d(w.rotation._x), u(w.receiveShadow ? 1 : 0), sha(w.geometry->getAttribute("position")->array.bytes)};
  extend(out, patched(b.waterPatch(), m));
  return out;
}

Tokens scene_tokens(Biome& b) {
  Tokens out = land_tokens(b);
  extend(out, tree_tokens(b.composition().trees));
  extend(out, shell_tokens(b));
  b.plants().setView(0, 1, 0);
  const BiomeStats stats = b.stats();
  extend(out, {d(stats.plants), d(stats.cards), d(stats.triangles), d(stats.draws), u(stats.levels[0]), u(stats.levels[1]), u(stats.levels[2])});
  extend(out, plant_tokens(b.plants()));
  extend(out, cover_tokens(b));
  extend(out, vine_tokens(b));
  extend(out, water_tokens(b));
  return out;
}

bool same_plant(const PlantPlacement& a, const PlantPlacement& b) {
  const auto bits = [](const PlantPlacement& p) { return std::array<double, 8>{p.x, p.y, p.z, p.variant, p.size, p.wide, p.yaw, p.tilt}; };
  const auto colour = [](const Color& c) { return std::array<double, 3>{c.r, c.g, c.b}; };
  const auto x = bits(a), y = bits(b);
  const auto i = colour(a.tint), j = colour(b.tint);
  const bool bloom = a.bloom.has_value() == b.bloom.has_value() && (!a.bloom || std::memcmp(colour(*a.bloom).data(), colour(*b.bloom).data(), 24) == 0);
  return a.kind == b.kind && std::memcmp(x.data(), y.data(), 64) == 0 && std::memcmp(i.data(), j.data(), 24) == 0 && bloom;
}

/** A part against the slice of the whole it came from: any bit apart and the case stops here. */
void hold_to_whole(const BiomeComposition& part, const BiomeComposition& whole) {
  const BiomePart& p = part.parts.at(part.only);
  const auto fail = [&] { throw std::runtime_error("Part " + p.name + " differs from the whole."); };
  if (part.heights != whole.heights || part.cells != whole.cells) fail();
  if (p.layer == "plants") {
    const std::size_t from = p.index == 0 ? 0 : whole.ruleEnds[p.index - 1], to = whole.ruleEnds[p.index];
    if (part.plants.size() != to - from) fail();
    for (std::size_t i = 0; i < part.plants.size(); i += 1)
      if (!same_plant(part.plants[i], whole.plants[from + i])) fail();
  } else if (p.layer == "trees") {
    const auto at = std::find_if(whole.trees.begin(), whole.trees.end(), [&](const TreePlace& t) { return t.species == (*part.spec.trees)[p.index].species; });
    for (std::size_t i = 0; i < part.trees.size(); i += 1) {
      const TreePlace& a = part.trees[i];
      const TreePlace& b = *(at + static_cast<std::ptrdiff_t>(i));
      if (a.x != b.x || a.y != b.y || a.z != b.z || a.scale != b.scale || a.yaw != b.yaw) fail();
    }
  } else if (p.layer == "cover") {
    if (part.cover.size() != whole.cover.size()) fail();
    for (std::size_t i = 0; i < part.cover.size(); i += 1) {
      const FloraPlacement& a = part.cover[i];
      const FloraPlacement& b = whole.cover[i];
      if (a.kind != b.kind || a.x != b.x || a.y != b.y || a.z != b.z || a.scale != b.scale || a.yaw != b.yaw || a.ground != b.ground) fail();
    }
  } else if (p.layer == "vines") {
    if (part.vines != whole.vines) fail();
  }
}

int part_id(const BiomeSpec& spec, const BiomeOptions& o, const Value& c) {
  return static_cast<int>(c["part"].as_number()) % static_cast<int>(biome_parts(spec, o).size());
}

}  // namespace

void add_biome_ops(Table& t) {
  t["biome.ids"] = [](const Tokens&) -> Tokens {
    std::string all;
    for (const std::string& id : biome_ids()) all += id + ",";
    return {s(all)};
  };
  t["biome.noise"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in.at(0))));
    const std::size_t n = static_cast<std::size_t>(u(in.at(1)));
    std::vector<double> out;
    for (std::size_t i = 0; i < n; i += 1) {
      const double x = (r() - 0.5) * 80, z = (r() - 0.5) * 80, seed = std::floor(r() * 100000);
      out.push_back(noise2(x, z, seed));
      out.push_back(fbm(x, z, seed));
      out.push_back(fbm(x, z, seed, 2));
    }
    return {sha(out)};
  };
  t["biome.relief"] = [](const Tokens& in) -> Tokens {
    const Relief relief{s_of(in.at(0)), d(in.at(1)), d(in.at(2))};
    Draw r = drawer(static_cast<std::uint32_t>(u(in.at(3))));
    const std::size_t n = static_cast<std::size_t>(u(in.at(4)));
    std::vector<double> out;
    for (std::size_t i = 0; i < n; i += 1) {
      const double x = (r() - 0.5) * 120, z = (r() - 0.5) * 120;
      out.push_back(relief_height(relief, x, z, 1 + std::floor(r() * 1000)));
    }
    return {sha(out)};
  };
  t["biome.spec"] = [](const Tokens& in) -> Tokens {
    const BiomeSpec& b = biome_spec(s_of(in.at(0)));
    return {s(b.label), d(b.temperature), d(b.rain), s(b.relief.kind), d(b.relief.amp), d(b.relief.scale), d(b.wind), s(b.light.sun), d(b.light.power), s(b.light.sky), s(b.light.earth), s(b.light.fog), d(b.light.haze[0]), d(b.light.haze[1]), u(b.ground.size()), u(b.plants.size())};
  };
  t["biome.climate"] = [](const Tokens& in) -> Tokens { return {s(biome_for_climate(d(in.at(0)), d(in.at(1))).id)}; };
  t["biome.soil"] = [](const Tokens& in) -> Tokens { return {s(planter_soil(s_of(in.at(0))).value_or("-"))}; };
  t["biome.parts"] = [](const Tokens& in) -> Tokens {
    const Value c = json::parse(s_of(in.at(0)));
    std::string all;
    for (const BiomePart& p : biome_parts(biome_spec(c["id"].as_string()), options_of(c))) all += std::to_string(p.id) + ":" + p.layer + ":" + p.name + "|";
    return {s(all)};
  };
  // made: whole, steps, saved or prepared; the reading doesn't change.
  t["biome.whole"] = [](const Tokens& in) -> Tokens {
    const Value c = json::parse(s_of(in.at(0)));
    const BiomeSpec& spec = biome_spec(c["id"].as_string());
    const BiomeOptions o = options_of(c);
    const std::string made = s_of(in.at(1));
    std::shared_ptr<const BiomeComposition> composition;
    if (made == "steps") {
      BiomeSteps steps(spec, o);
      while (steps.step()) {
      }
      composition = std::make_shared<const BiomeComposition>(steps.finish());
    } else if (made == "saved") {
      composition = std::make_shared<const BiomeComposition>(load_biome(save_biome(compose_biome(spec, o))));
    } else {
      composition = std::make_shared<const BiomeComposition>(compose_biome(spec, o));
    }
    Biome b(composition);
    if (made == "prepared")
      for (const auto& [stand, level] : b.plants().needed(0, 1, 0)) b.plants().prepare(stand, level);
    return scene_tokens(b);
  };
  t["biome.part"] = [](const Tokens& in) -> Tokens {
    const Value c = json::parse(s_of(in.at(0)));
    const BiomeSpec& spec = biome_spec(c["id"].as_string());
    const BiomeOptions o = options_of(c);
    const int id = part_id(spec, o, c);
    const BiomeComposition whole = compose_biome(spec, o);
    BiomeComposition part = BiomeSteps::alone(spec, o, id);
    hold_to_whole(part, whole);
    const BiomePart p = part.parts[id];
    if (p.layer == "ground") {
      std::vector<std::uint8_t> mask(part.cells.size());
      for (std::size_t i = 0; i < mask.size(); i += 1) mask[i] = part.cells[i] == p.index ? 255 : 0;
      return {s(p.name), sha(mask)};
    }
    if (p.layer == "trees") {
      Tokens out{s(p.name)};
      extend(out, tree_tokens(part.trees));
      return out;
    }
    // A hanging rule reads with the rules that lent it boughs: a TS biome can't have one without the other.
    if (p.layer == "plants" && spec.plants[p.index].hangFrom.value_or(0) != 0 && !spec.plants[p.index].on) {
      std::vector<PlantPlacement> plants;
      for (int i = 0; i < p.index; i += 1) {
        if (!spec.plants[i].bears) continue;
        for (const BiomePart& other : part.parts)
          if (other.layer == "plants" && other.index == i) {
            const BiomeComposition lent = BiomeSteps::alone(spec, o, other.id);
            plants.insert(plants.end(), lent.plants.begin(), lent.plants.end());
          }
      }
      plants.insert(plants.end(), part.plants.begin(), part.plants.end());
      part.plants = std::move(plants);
    }
    const auto held = std::make_shared<const BiomeComposition>(load_biome(save_biome(part)));
    Biome b(held);
    Tokens out{s(p.name)};
    if (p.layer == "plants") {
      b.plants().setView(0, 1, 0);
      extend(out, plant_tokens(b.plants()));
    } else if (p.layer == "shells") {
      extend(out, shell_tokens(b));
    } else if (p.layer == "cover") {
      extend(out, cover_tokens(b));
    } else if (p.layer == "vines") {
      extend(out, vine_tokens(b));
    } else {
      extend(out, water_tokens(b));
    }
    return out;
  };
  t["biome.steps"] = [](const Tokens& in) -> Tokens {
    const Value c = json::parse(s_of(in.at(0)));
    BiomeSteps steps(biome_spec(c["id"].as_string()), options_of(c));
    std::vector<double> seen{steps.progress()};
    while (steps.step()) seen.push_back(steps.progress());
    seen.push_back(steps.progress());
    return {u(seen.size()), sha(seen)};
  };
  t["biome.shared"] = [](const Tokens&) -> Tokens {
    BiomeOptions o;
    o.size = 6;
    o.cell = 1;
    const auto a = shared_biome("prairie", o), b = shared_biome("prairie", o);
    o.seed = 2;
    const auto c = shared_biome("prairie", o);
    return {u(a == b ? 1 : 0), u(a == c ? 1 : 0)};
  };
  t["biome.update"] = [](const Tokens& in) -> Tokens {
    const Value c = json::parse(s_of(in.at(0)));
    Biome b(std::make_shared<const BiomeComposition>(compose_biome(biome_spec(c["id"].as_string()), options_of(c))));
    for (const Value& v : c["frames"].as_array()) {
      BiomeUpdate frame;
      frame.time = v["time"].as_number();
      frame.dt = v["dt"].as_number();
      if (const Value* x = v.find("wind")) frame.wind = x->as_number();
      if (const Value* x = v.find("direction")) frame.direction = x->as_number();
      if (const Value* x = v.find("bodies")) {
        std::vector<FloraBody> bodies;
        for (const Value& one : x->as_array()) {
          FloraBody body;
          body.x = one["x"].as_number();
          body.z = one["z"].as_number();
          body.radius = one["radius"].as_number();
          bodies.push_back(body);
        }
        frame.bodies = std::move(bodies);
      }
      if (const Value* x = v.find("view")) frame.view = std::array<double, 3>{x->as_array()[0].as_number(), x->as_array()[1].as_number(), x->as_array()[2].as_number()};
      if (const Value* x = v.find("impact")) {
        FloraImpact blow;
        blow.x = (*x)["x"].as_number();
        blow.z = (*x)["z"].as_number();
        blow.radius = (*x)["radius"].as_number();
        b.impact(blow);
      }
      b.update(frame);
    }
    std::vector<double> seen;
    for (double x = -4; x <= 4; x += 0.75)
      for (double z = -4; z <= 4; z += 0.75) {
        const auto m = b.motion().at(x, z);
        seen.insert(seen.end(), {m[0], m[1], m[2], b.heightAt(x, z)});
      }
    const BiomeStats stats = b.stats();
    return {sha(seen), d(stats.triangles), u(stats.levels[0]), u(stats.levels[1]), u(stats.levels[2])};
  };
  t["biome.plot"] = [](const Tokens& in) -> Tokens {
    const Value c = json::parse(s_of(in.at(0)));
    BiomePlotOptions o;
    const double r = c["round"].as_number();
    o.bounds = {-r, -r, r, r};
    o.inside = [r](double x, double z) { return x * x + z * z < r * r; };
    o.height = c["height"].as_number();
    o.soil = c["soil"].as_string();
    o.scale = num(c, "scale", o.scale);
    o.thick = num(c, "thick", o.thick);
    o.seed = num(c, "seed", o.seed);
    if (const Value* x = c.find("detail")) o.detail = x->as_number();
    const BiomeSpec& spec = biome_spec(c["id"].as_string());
    BiomePlot plot(spec, o);
    BiomeUpdate frame;
    frame.time = 0.5;
    frame.dt = 0.1;
    frame.view = std::array<double, 3>{0, 1, 0};
    plot.update(frame);
    const BiomeStats stats = plot.stats();
    Tokens out{d(stats.plants), d(stats.triangles)};
    extend(out, plant_tokens(plot.plants()));
    return out;
  };
  t["biome.define"] = [](const Tokens&) -> Tokens {
    BiomeSpec spec = biome_spec("prairie");
    spec.id = "vector-biome";
    spec.temperature = -300;
    spec.rain = 1;
    define_biome(spec);
    const std::size_t listed = biome_ids().size();
    const std::string id = biome_for_climate(-300, 1).id;
    spec.label = "Again";
    define_biome(spec);
    return {s(id), u(listed), s(biome_spec("vector-biome").label)};
  };
  t["biome.errors"] = [](const Tokens&) -> Tokens {
    try {
      biome_spec("no-such-biome");
    } catch (const std::exception& e) {
      return {s(e.what())};
    }
    return {s("-")};
  };
}

}  // namespace keel::vectors
