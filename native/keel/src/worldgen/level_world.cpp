// packages/worldgen/src/level.ts.
#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <stdexcept>

#include "keel/codec.hpp"
#include "keel/colour.hpp"
#include "keel/worldgen_pipeline.hpp"
#include "worldgen_private.hpp"

namespace keel::worldgen {

using detail::at;
using terrain::kBlocked;
using terrain::kRiver;

namespace {

std::string stage_uses(const WorldRecipe& r) {
  std::string out;
  for (const StageSpec& s : r.stages) out += (out.empty() ? "" : "+") + s.use;
  return out;
}

/** btoa: the standard alphabet, padded. */
std::string btoa(std::span<const std::uint8_t> bytes) {
  std::string out = to_base64(bytes);
  std::replace(out.begin(), out.end(), '-', '+');
  std::replace(out.begin(), out.end(), '_', '/');
  out.append((4 - out.size() % 4) % 4, '=');
  return out;
}

void add_things(level::Level& level, const WorldMap& m) {
  terrain::Terrain& t = level.terrain;
  static constexpr std::array<std::string_view, 5> RESOURCE_KINDS{"mass", "crystal", "flux", "fertile", "wreck"};
  for (const WorldThing& th : m.things) {
    const auto [i, j] = t.tile_at(th.pos[0], th.pos[2]);
    if (!th.pack || th.pack->empty() || !th.object || th.object->empty()) {
      const Value empty(json::Object{});
      const Value& d = th.data ? *th.data : empty;
      const auto number = [&d](const char* key) -> std::optional<double> {
        const Value* x = d.find(key);
        return x && x->is_number() ? std::optional<double>(x->as_number()) : std::nullopt;
      };
      if (th.kind == "spawn" && t.inside(i, j) && number("player")) {
        const auto ni = number("naturalI"), nj = number("naturalJ");
        level::Spawn sp;
        sp.id = th.id;
        sp.player = *number("player");
        sp.team = number("team").value_or(sp.player);
        sp.at = {i, j};
        if (ni && nj) sp.natural = level::Tile{static_cast<int>(*ni), static_cast<int>(*nj)};
        level.spawns.push_back(std::move(sp));
        continue;
      }
      const Value* res = d.find("resource");
      if (th.kind == "resource" && t.inside(i, j) && res && res->is_string() && std::find(RESOURCE_KINDS.begin(), RESOURCE_KINDS.end(), res->as_string()) != RESOURCE_KINDS.end()) {
        level::Resource r;
        r.id = th.id;
        r.kind = res->as_string();
        r.at = {i, j};
        r.amount = number("amount").value_or(1500);
        r.owner = number("owner");
        level.resources.push_back(std::move(r));
        continue;
      }
      const Value* mk = d.find("marker");
      const Value* value = d.find("value");
      level::Marker marker;
      marker.id = th.id;
      marker.kind = th.kind == "marker" && mk && mk->is_string() ? mk->as_string() : th.kind;
      marker.pos = th.pos;
      marker.tags = th.tags;
      if (th.kind == "marker") {
        if (value) marker.data = *value;
      } else if (th.data) {
        Value rest(json::Object{});
        for (const auto& [key, x] : d.as_object())
          if (key != "marker") rest.set(key, x);
        marker.data = std::move(rest);
      }
      level.markers.push_back(std::move(marker));
      continue;
    }
    if (!t.inside(i, j)) continue;
    level::Thing thing;
    thing.id = th.id;
    thing.layer = th.kind == "building" ? "buildings" : th.kind == "bridge" ? "bridges" : "props";
    thing.pack = *th.pack;
    thing.object = *th.object;
    thing.tier = th.kind == "building" || th.kind == "bridge" ? "ground" : "background";
    thing.pos = th.pos;
    thing.yaw = wrap_yaw(th.yaw);
    thing.scale = th.scale;
    thing.tags = th.tags;
    if (th.footprint) thing.footprint = level::Rect{(*th.footprint)[0], (*th.footprint)[1], (*th.footprint)[2], (*th.footprint)[3]};
    level.put(std::move(thing));
  }
  for (const MapRegion& r : m.regions) {
    level::Region region;
    region.id = r.id;
    region.kind = "area";
    region.rect = {r.rect[0], r.rect[1], r.rect[2], r.rect[3]};
    region.tags = {r.kind};
    region.tags.insert(region.tags.end(), r.tags.begin(), r.tags.end());
    level.regions.push_back(std::move(region));
  }
}

}  // namespace

RecipeWorld::RecipeWorld(WorldRecipe recipe, PipelineOptions options) : recipe_(std::move(recipe)), options_(std::move(options)) {}
std::string RecipeWorld::key() const { return "worldgen:" + recipe_.seed + ":" + stage_uses(recipe_); }
void RecipeWorld::fill(terrain::Terrain& t, const std::string&, double) {
  last_ = run_pipeline(recipe_sized(recipe_, t.width, t.depth), options_);
  write_terrain(*last_, t);
}
std::optional<std::string> RecipeWorld::type_at(int i, int j, int) {
  if (!last_ || i < 0 || j < 0 || i >= last_->w || j >= last_->d) return std::nullopt;
  return last_->types->get(last_->type[at(j * last_->w + i)]).name;
}
void RecipeWorld::finish(level::Level& level) {
  if (!last_) return;
  level.meta.set("recipe", btoa(encode_recipe(recipe_sized(recipe_, level.terrain.width, level.terrain.depth).json)));
  add_things(level, *last_);
}

WorldLevel generate_world_level(const WorldRecipe& recipe, const WorldLevelOptions& o) {
  if (!recipe.width || !recipe.depth) throw std::range_error("A level is finite: give the recipe a width and depth.");
  WorldLevel out;
  if (o.players > 0) {
    auto world = std::make_shared<RecipeWorld>(recipe, o.pipeline);
    level::GenerateOptions go;
    go.seed = recipe.seed;
    go.width = recipe.width;
    go.depth = recipe.depth;
    go.players = o.players;
    go.chunk = recipe.chunk.value_or(32);
    go.world = world;
    go.settings = o.settings;
    go.locks = o.locks;
    go.content = o.content;
    out.level = level::generate_level(std::move(go)).level;
    const int joined = join_bases(*out.level);
    if (joined) out.level->meta.set("joined", joined);
    out.map = *world->last();
    return out;
  }
  out.map = run_pipeline(recipe, o.pipeline);
  level::LevelSpec spec;
  spec.id = "world";
  spec.name = "world " + recipe.seed;
  spec.seed = recipe.seed;
  spec.width = recipe.width;
  spec.depth = recipe.depth;
  spec.tile_size = recipe.tile_size.value_or(2);
  spec.step_height = recipe.step_height.value_or(1);
  spec.chunk = recipe.chunk.value_or(32);
  out.level = std::make_unique<level::Level>(spec);
  write_terrain(out.map, out.level->terrain);
  add_things(*out.level, out.map);
  out.level->meta.set("recipe", btoa(encode_recipe(recipe.json)));
  out.level->meta.set("world", stage_uses(recipe));
  return out;
}

std::string biome_surface_key(const BiomeTable& table) {
  std::string text = "[[";
  bool first = true;
  for (const BiomeDef& def : table.list()) {
    Value entry(json::Object{});
    entry.set("name", def.id);
    if (const Value* own = def.json.find("surface"))
      for (const auto& [key, x] : own->as_object()) entry.set(key, x);
    text += (first ? "" : ",") + world::stringify(entry);
    first = false;
  }
  return "sf" + terrain::hash_text(text + "],{},{},null,null,null,true,4]");
}

WorldSurface world_surface(const TileLayers& L, const BiomeTable& table, bool light, const terrain::SurfacePaletteOptions& palette) {
  const std::vector<terrain::SurfaceBiome> biomes = table.surface_biomes();
  bool lit = false;
  if (light)
    for (int k = 0; k < L.w * L.d; ++k)
      if (L.light[at(k)] != 255) {
        lit = true;
        break;
      }
  terrain::GroundSurface spec;
  spec.biomes = biomes;
  spec.biome = L.biome;
  if (lit) spec.light = L.light;
  spec.key = biome_surface_key(table);
  return {std::move(spec), terrain::surface_palette(*terrain::default_terrain_table(), biomes, palette)};
}

Value interior_recipe(const std::string& id, const Value& data, const std::optional<std::string>& act, double size) {
  const Value* given_seed = data.is_object() ? data.find("seed") : nullptr;
  const std::string seed = !given_seed || given_seed->is_null() ? id : given_seed->is_string() ? given_seed->as_string() : given_seed->is_number() ? json::number_text(given_seed->as_number()) : world::stringify(*given_seed);
  const Value* given_rooms = data.is_object() ? data.find("rooms") : nullptr;
  double rooms = 10;
  if (given_rooms && !given_rooms->is_null()) rooms = given_rooms->is_number() ? given_rooms->as_number() : given_rooms->is_bool() ? (given_rooms->as_bool() ? 1 : 0) : std::stod(given_rooms->as_string());
  static constexpr std::array<std::string_view, 5> algorithms{"rooms", "bsp", "cave", "wfc", "drunkard"};
  const std::string_view algorithm = algorithms[static_cast<std::size_t>(std::floor(hash2(rooms, static_cast<double>(utf16_units(seed).size()), 17) * static_cast<double>(algorithms.size())))];
  Value params(json::Object{});
  params.set("algorithm", algorithm);
  params.set("rooms", rooms);
  Value stage(json::Object{});
  stage.set("id", "dungeon");
  stage.set("use", "dungeon@1");
  stage.set("params", std::move(params));
  Value v(json::Object{});
  v.set("format", "keel-worldgen");
  v.set("version", 1);
  v.set("seed", seed);
  v.set("width", size);
  v.set("depth", js_round(size * 0.75));
  v.set("chunk", 32);
  v.set("tileSize", 2);
  v.set("stepHeight", 1);
  v.set("act", act ? Value(*act) : Value());
  v.set("pins", Value(json::Array{}));
  v.set("locks", "");
  v.set("stages", Value(json::Array{std::move(stage)}));
  return v;
}

int join_bases(level::Level& level) {
  terrain::Terrain& t = level.terrain;
  const int W = t.width, D = t.depth, N = W * D;
  const std::vector<level::Spawn>& spawns = level.spawns;
  if (spawns.size() < 2) return 0;
  const level::Spawn& s0 = spawns[0];
  const int home_tile = t.index(s0.at[0], s0.at[1]);
  const int base = t.height[at(home_tile)];
  std::vector<std::array<int, 2>> targets;
  for (std::size_t n = 1; n < spawns.size(); ++n) targets.push_back({spawns[n].at[0], spawns[n].at[1]});
  targets.push_back({W / 2, D / 2});
  int cut = 0;
  const std::string road = t.types->has("path") ? std::string("path") : t.types->get(t.type[at(home_tile)]).name;
  for (std::size_t pass = 0; pass < targets.size() + 1; ++pass) {
    const terrain::Regions reg = terrain::regions(level.path_grid());
    const auto home = reg.label[at(home_tile)];
    const auto stranded = std::find_if(targets.begin(), targets.end(), [&](const std::array<int, 2>& p) { return reg.label[at(t.index(p[0], p[1]))] != home; });
    if (stranded == targets.end()) break;
    const std::vector<std::uint8_t> blocked = level.blocked();
    std::vector<double> cost(at(N), std::numeric_limits<double>::infinity());
    std::vector<std::int32_t> prev(at(N), -1);
    const int start = t.index((*stranded)[0], (*stranded)[1]), goal = home_tile;
    cost[at(start)] = 0;
    std::vector<int> open{start};
    static constexpr std::array<int, 4> DX{1, -1, 0, 0}, DZ{0, 0, 1, -1};
    while (!open.empty()) {
      std::size_t bi = 0;
      for (std::size_t q = 1; q < open.size(); ++q)
        if (cost[at(open[q])] < cost[at(open[bi])]) bi = q;
      const int k = open[bi];
      open[bi] = open.back();
      open.pop_back();
      if (k == goal) break;
      const int i = k % W, j = (k - i) / W;
      for (std::size_t q = 0; q < 4; ++q) {
        const int a = i + DX[q], b = j + DZ[q];
        if (a < 1 || b < 1 || a >= W - 1 || b >= D - 1) continue;
        const int n = b * W + a;
        const double c = cost[at(k)] + 1 + std::abs(t.height[at(n)] - base) * 3 + (t.water_depth(a, b) > 0 ? 6 : 0) + (blocked[at(n)] ? 4 : 0);
        if (c < cost[at(n)]) {
          if (std::isinf(cost[at(n)])) open.push_back(n);
          cost[at(n)] = c;
          prev[at(n)] = k;
        }
      }
    }
    if (prev[at(goal)] < 0 && goal != start) break;
    std::vector<int> path;
    for (int k = goal; k >= 0; k = prev[at(k)]) path.push_back(k);
    const std::set<int> on_path(path.begin(), path.end());
    std::vector<int> lane;
    std::set<int> in_lane;
    for (const int k : path) {
      const int i = k % W, j = (k - i) / W;
      for (int dj = -1; dj <= 1; ++dj)
        for (int di = -1; di <= 1; ++di) {
          const int a = i + di, b = j + dj;
          if (a >= 0 && b >= 0 && a < W && b < D && in_lane.insert(b * W + a).second) lane.push_back(b * W + a);
        }
    }
    t.batch([&] {
      for (const int k : lane) {
        const int i = k % W, j = (k - i) / W;
        t.set_height(i, j, base);
        t.set_ramp(i, j, std::nullopt);
        t.set_water(i, j, std::nullopt);
        t.set_flag(i, j, kBlocked | kRiver, false);
        if (on_path.count(k)) t.set_type(i, j, road);
        cut += 1;
      }
    });
    std::vector<std::string> gone;
    for (const level::Thing& th : level.things) {
      if (!th.footprint) continue;
      const auto& f = *th.footprint;
      if (std::any_of(lane.begin(), lane.end(), [&](int k) {
            const int i = k % W, j = (k - i) / W;
            return i >= f[0] && i < f[2] && j >= f[1] && j < f[3];
          }))
        gone.push_back(th.id);
    }
    for (const std::string& id : gone) level.erase(id);
    level.resources.erase(std::remove_if(level.resources.begin(), level.resources.end(), [&](const level::Resource& r) { return in_lane.count(t.index(r.at[0], r.at[1])) > 0; }), level.resources.end());
  }
  return cut;
}

}  // namespace keel::worldgen
