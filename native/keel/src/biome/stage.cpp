// The stage: packages/biome/src/compose.ts's scene, built from a composition. Land as one tile surface, shells and cover over it, real
// plants and vines on it, water where it falls under the level, all reading one spring field. Plots are the same plants on someone
// else's ground.
#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>
#include <stdexcept>

#include "keel/biome.hpp"
#include "keel/js_math.hpp"
#include "keel/js_seeded.hpp"
#include "keel/jsmath.hpp"
#include "keel/lit_geometry.hpp"
#include "shared.hpp"

namespace keel::biome {
namespace {

using namespace keel::lit;

constexpr const char* kWaterHead = R"GLSL(
uniform vec4 uFloraWind;
varying vec2 vWaterAt;
)GLSL";
constexpr const char* kWaterNormal = R"GLSL(#include <normal_fragment_maps>
  {
    float t = uFloraWind.w;
    vec2 p = vWaterAt;
    vec2 ripple = vec2(cos(p.x * 2.1 + t * 1.2 + sin(p.y * 1.3)), cos(p.y * 2.7 - t * 0.9 + sin(p.x * 1.7))) * (0.03 + 0.05 * uFloraWind.x);
    vec3 moved = floraField(p);
    ripple += moved.xy * 0.8 + vec2(sin(p.y * 5.0 + t * 2.0), cos(p.x * 4.0 - t * 2.3)) * 0.02;
    normal = normalize(mat3(viewMatrix) * vec3(ripple.x, 1.0, ripple.y));
  })GLSL";

const std::map<std::string, std::map<std::string, double>, std::less<>>& plot_soils() {
  static const std::map<std::string, std::map<std::string, double>, std::less<>> all{
      {"soil", {{"grass", 1}, {"flower", 1}, {"understory", 0.6}, {"fungus", 0.7}, {"wetland", 0.5}, {"desert", 0.5}, {"bush", 0.05}}},
      {"sand", {{"desert", 1}, {"grass", 0.4}, {"flower", 0.15}}},
      {"stone", {{"grass", 0.3}, {"understory", 0.2}, {"fungus", 0.4}, {"flower", 0.15}, {"desert", 0.3}}},
      {"gem", {{"grass", 0.12}, {"flower", 0.08}}},
      {"ice", {{"grass", 0.08}}},
      {"fire", {}},
      {"unreal", {{"flower", 0.15}, {"grass", 0.15}}},
  };
  return all;
}

constexpr int kPlotBushes = 2;

}  // namespace

Biome::Biome(std::shared_ptr<const BiomeComposition> composition) : composition_(std::move(composition)) {
  const BiomeComposition& c = *composition_;
  const BiomeSpec& spec = c.spec;
  const BiomeOptions& o = c.options;
  Names names;
  for (const GroundLayer& l : spec.ground) names.push_back(l.name);
  auto grid = std::make_shared<tiles::TileGrid>(c.side, c.side, names, names[0]);
  for (int z = 0; z < c.side; z += 1)
    for (int x = 0; x < c.side; x += 1) grid->set(x, z, static_cast<int>(c.cells[static_cast<std::size_t>(z) * c.side + x]));
  tiles::TileSurfaceSpec look;
  look.cell = c.cell;
  look.origin = {-c.half, -c.half};
  look.texels = 8;
  look.height = c.heights;
  for (const GroundLayer& l : spec.ground) {
    tiles::TileMaterialSpec m;
    for (int k = 0; k < 4; k += 1) m.ramp[k] = Color(std::string_view(l.ramp[k]));
    m.pattern = l.pattern.value_or("noise");
    m.scale = l.scale.value_or(1.4);
    m.rough = 0.34;
    m.shadow = 0;
    look.materials[l.name] = std::move(m);
  }
  surface_ = std::make_unique<tiles::TileSurface>(grid, look);
  root_ = std::make_shared<Group>();
  root_->name = "keel-biome-" + spec.id;
  root_->add(surface_->mesh());
  flora::FloraMotionSpec field;
  field.bounds = {-c.half, -c.half, c.half, c.half};
  field.cells = js::min(128, jsmath::round(o.size * 2));
  motion_ = std::make_shared<flora::FloraMotion>(field);

  // Alone, a composition stages its own part and the land it stands on.
  const auto holds = [&](std::string_view layer) { return c.only < 0 || c.parts[c.only].layer == layer; };
  const bool shelled = std::any_of(c.parts.begin(), c.parts.end(), [](const BiomePart& p) { return p.layer == "shells"; });
  if (shelled && holds("shells")) {
    flora::GroundShellSpec shells;
    shells.geometry = surface_->data().geometry;
    shells.motion = motion_;
    shells.cells = c.cells;
    shells.width = c.side;
    shells.depth = c.side;
    shells.cell = c.cell;
    shells.origin = {-c.half, -c.half};
    for (const GroundLayer& l : spec.ground) {
      if (!l.shell) {
        shells.looks.push_back(std::nullopt);
        continue;
      }
      flora::ShellLook s;
      s.kind = l.shell->kind;
      s.scale = l.shell->scale.value_or(s.scale);
      s.height = l.shell->height.value_or(s.height);
      s.give = l.shell->give.value_or(s.give);
      s.low = Color(std::string_view(l.ramp[0]));
      s.high = Color(std::string_view(l.ramp[3]));
      shells.looks.push_back(std::move(s));
    }
    shells.layers = static_cast<int>(o.layers);
    shells.height = spec.depth.value_or(0.12);
    shells.far_ = js::max(30, o.size * 0.8);
    shells_ = std::make_unique<flora::GroundShells>(std::move(shells));
    root_->add(shells_->mesh());
  }

  flora::PlantFieldSpec plants;
  plants.motion = motion_;
  plants.detail = o.detail;
  plants.seed = o.seed;
  plants.shadows = o.shadows;
  plants.variants = 3;
  plants.reach = o.reach;
  plants_ = std::make_unique<flora::PlantField>(std::move(plants), c.plants);
  root_->add(plants_->root());

  if (spec.cover && holds("cover")) {
    Names kinds;
    for (const auto& [k, w] : spec.cover->kinds) kinds.push_back(k);
    flora::FloraFieldSpec cards;
    cards.atlas = flora::shared_foliage_atlas({.kinds = kinds, .variants = 4, .seed = o.seed + 3});
    cards.motion = motion_;
    cards.style = "both";
    cards.lodNear = 7;
    cards.lodBand = 0.8;
    cards.thinFrom = 14;
    cards.thinTo = 48;
    cards.thinKeep = 0.25;
    cards.planes = 2;
    cards.normals = "ground";
    cards.capacity = js::max(1, static_cast<double>(c.cover.size()));
    cards_ = std::make_unique<flora::FloraField>(std::move(cards), c.cover);
    root_->add(cards_->root());
  }

  if (spec.vines && !c.vines.empty() && holds("vines")) {
    flora::VineSpec vines;
    vines.motion = motion_;
    vines.paths = c.vines;
    vines.tint = Color(std::string_view(spec.vines->tint));
    if (spec.vines->bloom) {
      vines.bloom = Color(std::string_view(*spec.vines->bloom));
      vines.blooms = 0.2;
    }
    vines.seed = o.seed;
    vines_ = std::make_unique<flora::VineField>(std::move(vines));
    root_->add(vines_->root());
  }

  if (spec.water && holds("water")) {
    waterMaterial_ = std::make_shared<LitMaterial>();
    waterMaterial_->color = Color(std::string_view(spec.water->color));
    waterMaterial_->roughness = 0.16;
    waterMaterial_->metalness = 0.05;
    waterMaterial_->transparent = true;
    waterMaterial_->opacity = spec.water->clarity ? 1 - *spec.water->clarity * 0.4 : 0.8;
    waterMaterial_->userData["voxelDitherKeep"] = "true";
    waterPatch_.vertexHead = "varying vec2 vWaterAt;\n";
    waterPatch_.fragmentHead = std::string(kWaterHead) + std::string(flora::flora_motion_head()) + "\n";
    waterPatch_.vertex = {{"#include <begin_vertex>", "#include <begin_vertex>\n  vWaterAt = (modelMatrix * vec4(position, 1.0)).xz;"}};
    waterPatch_.fragment = {{"#include <normal_fragment_maps>", kWaterNormal}};
    waterPatch_.shared = {motion_->uniforms()};
    waterPatch_.cacheKey = "keel-biome-water";
    water_ = std::make_shared<Mesh>(plane(o.size, o.size), MaterialPtr(waterMaterial_));
    water_->rotation.x(-std::numbers::pi / 2);
    water_->position.y = c.level;
    water_->receiveShadow = true;
    root_->add(water_);
  }
  motion_->setWind(spec.wind, 0.6);
}

double Biome::heightAt(double x, double z) const { return land_height(*composition_, x, z); }

BiomeStats Biome::stats() const {
  const BiomeComposition& c = *composition_;
  const double indices = surface_->data().geometry->index != nullptr ? surface_->data().geometry->index->count : 0;
  const double shell = shells_ == nullptr ? 0 : (indices / 3) * c.options.layers;
  BiomeStats out;
  out.plants = static_cast<double>(c.plants.size());
  out.cards = cards_ != nullptr ? static_cast<double>(c.cover.size()) : 0;
  out.triangles = jsmath::round(plants_->triangles() + shell);
  out.draws = static_cast<double>(plants_->meshes().size()) + 1 + (shells_ ? 1 : 0) + (cards_ ? 1 : 0) + (vines_ ? 1 : 0) + (water_ ? 1 : 0);
  out.levels = plants_->levels();
  return out;
}

void Biome::update(const BiomeUpdate& in) {
  motion_->setTime(in.time);
  motion_->setWind(in.wind.value_or(composition_->spec.wind), in.direction.value_or(0.6));
  if (in.bodies) motion_->setBodies(*in.bodies);
  motion_->step(in.dt);
  surface_->setTime(in.time);
  if (in.view) plants_->setView((*in.view)[0], (*in.view)[1], (*in.view)[2]);
}

void Biome::impact(const flora::FloraImpact& blow) { motion_->impact(blow); }

std::optional<std::string> planter_soil(std::string_view material) {
  static const std::map<std::string, std::string, std::less<>> all{
      {"earth", "soil"}, {"goldOre", "stone"}, {"marble", "stone"}, {"granite", "stone"}, {"obsidian", "stone"}, {"sandstone", "sand"}, {"jade", "gem"}, {"gold", "gem"}, {"emerald", "gem"}, {"ruby", "gem"}, {"sapphire", "gem"}, {"amethyst", "gem"}, {"glitter", "gem"}, {"chrome", "gem"},
      {"ice", "ice"}, {"lava", "fire"}, {"cyber", "unreal"}, {"vapor", "unreal"}, {"antigravity", "unreal"}, {"hologram", "unreal"}, {"cosmic", "unreal"},
  };
  const auto it = all.find(material);
  if (it == all.end()) return std::nullopt;
  return it->second;
}

std::vector<flora::PlantPlacement> plot_plants(const BiomeSpec& spec, const BiomePlotOptions& o) {
  std::vector<flora::PlantPlacement> list;
  const auto& takes = plot_soils().at(o.soil);
  int bushes = 0;
  for (int index = 0; index < static_cast<int>(spec.plants.size()); index += 1) {
    const PlantRule& rule = spec.plants[index];
    const flora::PlantDef* def = flora::find_plant(rule.kind);
    const std::string group = def != nullptr ? def->group : "";
    const auto found = takes.find(group);
    const double share = found != takes.end() ? found->second : 0;
    const std::string water = rule.water.value_or("");
    if (share <= 0 || rule.hangFrom.value_or(0) != 0 || rule.size[1] > 2.4 || water == "float" || water == "in") continue;
    flora::ScatterSpec s;
    s.bounds = o.bounds;
    s.spacing = std::sqrt(100 / (rule.per100 * o.thick * share));
    s.seed = js::to_uint32(o.seed + text_hash(rule.kind) + index);
    s.limit = 400;
    s.density = [&](double x, double z) { return o.inside(x, z) ? 1 : 0; };
    for (const flora::ScatterPoint& p : flora::scatter(s)) {
      if (group == "bush" && (bushes += 1) > kPlotBushes) break;
      const std::string* bloom = pick(rule.blooms, p.roll2);
      const std::string* tint = pick(rule.tints, p.roll);
      flora::PlantPlacement out;
      out.kind = rule.kind;
      out.x = p.x;
      out.y = o.height - 0.01;
      out.z = p.z;
      out.size = (rule.size[0] + (rule.size[1] - rule.size[0]) * p.roll2) * o.scale;
      out.yaw = p.roll * 6.283;
      out.variant = std::floor(p.roll2 * 7);
      out.tint = Color(std::string_view(tint != nullptr ? *tint : std::string("#5f8f3e")));
      if (bloom != nullptr) out.bloom = Color(std::string_view(*bloom));
      list.push_back(std::move(out));
    }
  }
  return list;
}

BiomePlot::BiomePlot(const BiomeSpec& spec, const BiomePlotOptions& o) : wind_(spec.wind) {
  flora::FloraMotionSpec field;
  field.bounds = o.bounds;
  field.cells = 48;
  motion_ = std::make_shared<flora::FloraMotion>(field);
  std::vector<flora::PlantPlacement> list = plot_plants(spec, o);
  count_ = static_cast<double>(list.size());
  flora::PlantFieldSpec plants;
  plants.motion = motion_;
  plants.seed = o.seed;
  plants.variants = 2;
  plants.shadows = false;
  plants.detail = o.detail.value_or(plants.detail);
  plants_ = std::make_unique<flora::PlantField>(std::move(plants), std::move(list));
  motion_->setWind(spec.wind, 0.6);
}

BiomeStats BiomePlot::stats() const {
  BiomeStats out;
  out.plants = count_;
  out.triangles = jsmath::round(plants_->triangles());
  return out;
}

void BiomePlot::update(const BiomeUpdate& in) {
  motion_->setTime(in.time);
  motion_->setWind(in.wind.value_or(wind_), in.direction.value_or(0.6));
  if (in.bodies) motion_->setBodies(*in.bodies);
  motion_->step(in.dt);
  if (in.view) plants_->setView((*in.view)[0], (*in.view)[1], (*in.view)[2]);
}

}  // namespace keel::biome
