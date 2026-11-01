// packages/worldgen/src/pipeline.ts.
#include <algorithm>
#include <cmath>
#include <limits>
#include <mutex>
#include <stdexcept>

#include "keel/codec.hpp"
#include "keel/dmath.hpp"
#include "keel/js_math.hpp"
#include "keel/worldgen_pipeline.hpp"
#include "worldgen_private.hpp"

namespace keel::worldgen {

using detail::at;
using terrain::kBlocked;
using terrain::kRamp;
using terrain::kRiver;
using terrain::kWaterNone;

namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();
int int_at(const Value& v, std::size_t n) { return static_cast<int>(v[n].as_number()); }
Rect rect_of(const Value& v) { return {int_at(v, 0), int_at(v, 1), int_at(v, 2), int_at(v, 3)}; }
const Value* member(const Value& v, std::string_view key) {
  if (!v.is_object()) return nullptr;
  const Value* x = v.find(key);
  return x && !x->is_null() ? x : nullptr;
}
double num(const Value& v, double fallback) { return v.is_number() ? v.as_number() : fallback; }
std::string text_of(const Value& v, std::string_view fallback) { return v.is_string() ? v.as_string() : std::string(fallback); }
bool use_ok(const std::string& use) {
  const std::size_t c = use.find('@');
  if (c == std::string::npos || c == 0 || c + 1 == use.size()) return false;
  for (std::size_t i = 0; i < c; ++i)
    if (!((use[i] >= 'a' && use[i] <= 'z') || (use[i] >= '0' && use[i] <= '9') || use[i] == '-')) return false;
  for (std::size_t i = c + 1; i < use.size(); ++i)
    if (use[i] < '0' || use[i] > '9') return false;
  return true;
}

std::map<std::string, StageDef, std::less<>>& registry();

}  // namespace

WorldRecipe recipe_of(const Value& v) {
  WorldRecipe r;
  r.json = v;
  r.seed = v["seed"].as_string();
  r.width = static_cast<int>(v["width"].as_number());
  r.depth = static_cast<int>(v["depth"].as_number());
  if (const auto x = detail::opt_number(&v, "chunk")) r.chunk = static_cast<int>(*x);
  r.tile_size = detail::opt_number(&v, "tileSize");
  r.step_height = detail::opt_number(&v, "stepHeight");
  r.act = detail::opt_string(v, "act");
  for (const Value& s : v["stages"].as_array()) {
    StageSpec stage;
    stage.id = s["id"].as_string();
    stage.use = s["use"].as_string();
    stage.seed = detail::opt_string(s, "seed");
    if (const Value* x = s.find("params")) stage.params = *x;
    if (const Value* x = s.find("mask")) stage.mask = *x;
    r.stages.push_back(std::move(stage));
  }
  if (const Value* pins = member(v, "pins"))
    for (const Value& p : pins->as_array()) {
      PinSpec pin;
      pin.rect = rect_of(p["rect"]);
      pin.height = detail::opt_number(&p, "height");
      pin.type = detail::opt_string(p, "type");
      pin.biome = detail::opt_string(p, "biome");
      if (const Value* w = p.find("water")) {
        pin.has_water = true;
        if (!w->is_null()) pin.water = w->as_number();
      }
      r.pins.push_back(std::move(pin));
    }
  r.locks = detail::opt_string(v, "locks").value_or("");
  return r;
}

WorldRecipe define_recipe(const Value& v) {
  if (v["stages"].as_array().empty()) throw std::range_error("A recipe needs at least one stage.");
  std::set<std::string> ids;
  for (const Value& s : v["stages"].as_array()) {
    const std::string id = s["id"].as_string(), use = s["use"].as_string();
    if (ids.count(id)) throw std::range_error("Two stages called \"" + id + "\".");
    ids.insert(id);
    if (!use_ok(use)) throw std::range_error("Stage " + id + ": \"use\" is \"<stage>@<major>\" (got \"" + use + "\").");
  }
  Value out(json::Object{});
  out.set("format", RECIPE_FORMAT);
  out.set("version", RECIPE_VERSION);
  out.set("chunk", 32);
  out.set("tileSize", 2);
  out.set("stepHeight", 1);
  out.set("act", Value());
  out.set("pins", Value(json::Array{}));
  out.set("locks", "");
  for (const auto& [key, x] : v.as_object()) out.set(key, x);
  return recipe_of(out);
}

WorldRecipe recipe_sized(const WorldRecipe& r, int width, int depth) {
  WorldRecipe out = r;
  out.width = width;
  out.depth = depth;
  out.json.set("width", width);
  out.json.set("depth", depth);
  return out;
}

const StageDef& define_stage(StageDef def) {
  const std::string key = def.id + "@" + def.version.substr(0, def.version.find('.'));
  std::map<std::string, StageDef, std::less<>>& list = registry();
  if (list.count(key)) throw std::range_error("Stage " + key + " is defined twice.");
  return list.emplace(key, std::move(def)).first->second;
}
const StageDef* stage_of(std::string_view use) {
  const auto& list = registry();
  const auto it = list.find(use);
  return it == list.end() ? nullptr : &it->second;
}
std::vector<std::string> stage_kinds() {
  std::vector<std::string> out;
  for (const auto& [key, def] : registry()) out.push_back(key);
  return out;
}

MaskFn mask_fn(const Value& m, const std::string& seed, const TileLayers& L, const BiomeTable& table) {
  if (m.is_null() || m["kind"].as_string() == "all") return [](int, int) { return true; };
  const std::string kind = m["kind"].as_string();
  if (kind == "rect") {
    const Rect r = rect_of(m["rect"]);
    const double f = detail::opt_number(&m, "feather").value_or(0);
    const int s = seed_of(seed, "feather");
    return [r, f, s](int i, int j) {
      const auto [a, b, c, d] = r;
      if (i < a || j < b || i >= c || j >= d) return false;
      if (f == 0) return true;
      const double e = std::min({i - a, j - b, c - 1 - i, d - 1 - j});
      NoiseSpec spec;
      spec.freq = 0.15;
      spec.octaves = 2;
      return e >= f || hash2(i, j, s) * f < e + fbm(spec, i, j, wrap(s, 1)) * f * 0.6;
    };
  }
  if (kind == "circle") {
    const double ax = m["at"][std::size_t{0}].as_number(), az = m["at"][std::size_t{1}].as_number(), radius = m["r"].as_number();
    const double f = detail::opt_number(&m, "feather").value_or(0);
    const int s = seed_of(seed, "feather");
    return [=](int i, int j) {
      const double q = dhypot(i + 0.5 - ax, j + 0.5 - az);
      NoiseSpec spec;
      spec.freq = 0.12;
      spec.octaves = 2;
      return q < radius + (f != 0 ? (fbm(spec, i, j, s) - 0.5) * 2 * f : 0);
    };
  }
  if (kind == "noise") {
    const int s = seed_of(detail::opt_string(m, "seed").value_or(seed), "mask");
    NoiseSpec spec;
    spec.freq = m["freq"].as_number();
    spec.octaves = 3;
    const double threshold = m["threshold"].as_number();
    return [spec, s, threshold](int i, int j) { return fbm(spec, i, j, s) > threshold; };
  }
  if (kind == "biome") {
    std::set<int> ids;
    for (const Value& b : m["biomes"].as_array())
      if (table.has(b.as_string())) ids.insert(table.index(b.as_string()));
    return [ids, &L](int i, int j) {
      const int k = (j - L.j0) * L.w + (i - L.i0);
      return k >= 0 && k < L.w * L.d && ids.count(L.biome[at(k)]) > 0;
    };
  }
  if (kind == "height") {
    const double lo = detail::opt_number(&m, "min").value_or(-kInf), hi = detail::opt_number(&m, "max").value_or(kInf);
    return [lo, hi, &L](int i, int j) {
      const int k = (j - L.j0) * L.w + (i - L.i0);
      if (k < 0 || k >= L.w * L.d) return false;
      const double h = L.height[at(k)];
      return h >= lo && h <= hi;
    };
  }
  if (kind == "not") {
    MaskFn f = mask_fn(m["mask"], seed, L, table);
    return [f = std::move(f)](int i, int j) { return !f(i, j); };
  }
  std::vector<MaskFn> fs;
  for (const Value& x : m["masks"].as_array()) fs.push_back(mask_fn(x, seed, L, table));
  if (kind == "and")
    return [fs = std::move(fs)](int i, int j) {
      for (const MaskFn& f : fs)
        if (!f(i, j)) return false;
      return true;
    };
  return [fs = std::move(fs)](int i, int j) {
    for (const MaskFn& f : fs)
      if (f(i, j)) return true;
    return false;
  };
}

Rect mask_bounds(const Value& m, const Rect& within) {
  const auto clip = [&within](const Rect& r) -> Rect { return {std::max(within[0], r[0]), std::max(within[1], r[1]), std::min(within[2], r[2]), std::min(within[3], r[3])}; };
  if (m.is_null()) return within;
  const std::string kind = m["kind"].as_string();
  if (kind == "rect") return clip(rect_of(m["rect"]));
  if (kind == "circle") {
    const double r = m["r"].as_number() + detail::opt_number(&m, "feather").value_or(0) + 1;
    const double ax = m["at"][std::size_t{0}].as_number(), az = m["at"][std::size_t{1}].as_number();
    return clip({static_cast<int>(std::floor(ax - r)), static_cast<int>(std::floor(az - r)), static_cast<int>(std::ceil(ax + r)), static_cast<int>(std::ceil(az + r))});
  }
  if (kind == "and") {
    Rect acc = within;
    for (const Value& x : m["masks"].as_array()) {
      const Rect b = mask_bounds(x, within);
      acc = {std::max(acc[0], b[0]), std::max(acc[1], b[1]), std::min(acc[2], b[2]), std::min(acc[3], b[3])};
    }
    return acc;
  }
  return within;
}

std::vector<const RoomTemplate*> template_pool(const std::optional<std::vector<RoomTemplate>>& given) {
  std::vector<const RoomTemplate*> out;
  const auto has = [&given](const std::string& id) {
    if (!given) return false;
    return std::any_of(given->begin(), given->end(), [&id](const RoomTemplate& t) { return t.id == id; });
  };
  for (const RoomTemplate& t : room_templates())
    if (!has(t.id)) out.push_back(&t);
  if (given)
    for (const RoomTemplate& t : *given) out.push_back(&t);
  return out;
}

std::vector<const RoomTemplate*> choose_templates(const std::vector<const RoomTemplate*>& pool, const Value& pick) {
  if (pick.is_null() || (pick.is_string() && pick.as_string() == "all")) return pool;
  std::vector<const RoomTemplate*> engine;
  for (const RoomTemplate& t : room_templates()) engine.push_back(&t);
  if (pick.is_string() && pick.as_string() == "engine") return engine;
  std::vector<std::string> names;
  const auto name_of = [](const Value& v) { return v.is_string() ? v.as_string() : v.is_number() ? json::number_text(v.as_number()) : world::stringify(v); };
  if (pick.is_array())
    for (const Value& v : pick.as_array()) names.push_back(name_of(v));
  else
    names.push_back(name_of(pick));
  const auto match = [&names](const std::string& id) {
    for (const std::string& n : names) {
      if (!n.empty() && n.back() == '*' ? id.compare(0, n.size() - 1, n, 0, n.size() - 1) == 0 && id.size() >= n.size() - 1 : id == n) return true;
    }
    return false;
  };
  std::vector<const RoomTemplate*> chosen;
  for (const RoomTemplate* t : pool)
    if (match(t->id)) chosen.push_back(t);
  const auto plays = [](const RoomTemplate* t, const char* role) { return std::find(t->roles.begin(), t->roles.end(), role) != t->roles.end(); };
  for (const char* role : {"start", "room", "key", "boss", "exit"}) {
    if (std::any_of(chosen.begin(), chosen.end(), [&](const RoomTemplate* t) { return plays(t, role); })) continue;
    const std::vector<const RoomTemplate*> before = chosen;
    for (const RoomTemplate* t : engine)
      if (plays(t, role) && std::find(before.begin(), before.end(), t) == before.end()) chosen.push_back(t);
  }
  return chosen;
}

namespace {

struct Shared {
  Biomes table;
  Types types;
  std::vector<ActDef> acts;
  std::shared_ptr<level::Settings> settings;
  std::shared_ptr<level::Chooser> choose;
  std::optional<std::vector<RoomTemplate>> templates;
  std::map<std::string, std::shared_ptr<const Overworld>> overworlds;
};

Value overworld_params(const Value& p, const ActDef* act) {
  Value out(json::Object{});
  if (p.is_object())
    for (const char* key : {"scale", "land", "relief", "rivers", "lakes"})
      if (const Value* x = p.find(key); x && x->is_number()) out.set(key, *x);
  if (p.is_object())
    for (const char* key : {"structures", "caves", "ores"})
      if (const Value* x = p.find(key); x && x->is_bool()) out.set(key, *x);
  if (p.is_object())
    if (const Value* x = p.find("only"); x && x->is_string()) out.set("only", *x);
  const Value* biomes = p.is_object() ? p.find("biomes") : nullptr;
  if (biomes && biomes->is_array()) out.set("biomes", *biomes);
  else if (act) out.set("biomes", detail::strings_json(act->biomes));
  else out.set("biomes", Value());
  return out;
}

std::shared_ptr<Shared> shared_of(const WorldRecipe& recipe, const PipelineOptions& o) {
  auto sh = std::make_shared<Shared>();
  sh->settings = o.settings ? o.settings : std::make_shared<level::Settings>();
  if (!o.settings && !recipe.locks.empty())
    for (const world::LockText& l : world::parse_locks(recipe.locks)) {
      if (l.lock) sh->settings->lock(l.scope, l.key, l.value);
      else sh->settings->set(l.scope, l.key, l.value);
    }
  sh->table = o.biomes ? std::make_shared<const BiomeTable>(*o.biomes) : default_biome_table();
  sh->types = o.types ? o.types : terrain::default_terrain_table();
  sh->acts = o.acts ? *o.acts : default_acts();
  sh->choose = std::make_shared<level::Chooser>(recipe.seed, sh->settings);
  sh->templates = o.templates;
  return sh;
}

StageContext context_for(const WorldRecipe& recipe, const StageSpec& stage, int index, WorldMap& map, const std::shared_ptr<Shared>& sh, const Rect& bounds) {
  std::string seed = stage.seed ? *stage.seed : recipe.seed + "/" + stage.id;
  const ActDef* act = nullptr;
  if (recipe.act)
    for (const ActDef& a : sh->acts)
      if (a.id == *recipe.act) {
        act = &a;
        break;
      }
  MaskFn mask = mask_fn(stage.mask, seed, map, *sh->table);
  const world::Thing thing(stage.id, {"stage", "use:" + stage.use});
  auto param = [&stage, thing, sh](std::string_view name, const Value& fallback) -> Value {
    const Value* v = stage.params.is_object() ? stage.params.find(name) : nullptr;
    if (!v) return sh->choose->propose(name, fallback, thing);
    if (v->is_object()) {
      const Value* x = v->find("int");
      if (x && x->is_array()) return sh->choose->int_(name, (*x)[std::size_t{0}].as_number(), (*x)[std::size_t{1}].as_number(), thing);
      x = v->find("between");
      if (x && x->is_array()) return sh->choose->between(name, (*x)[std::size_t{0}].as_number(), (*x)[std::size_t{1}].as_number(), thing);
      x = v->find("pick");
      if (x && x->is_array()) return sh->choose->choose(name, x->as_array(), thing);
    }
    return sh->choose->propose(name, *v, thing);
  };
  auto overworld = [&recipe, sh, act]() -> std::shared_ptr<const Overworld> {
    const auto first = std::find_if(recipe.stages.begin(), recipe.stages.end(), [](const StageSpec& s) { return s.use == "overworld@1"; });
    const bool any = first != recipe.stages.end();
    const std::string key = any ? first->id : "(default)";
    std::shared_ptr<const Overworld>& ow = sh->overworlds[key];
    if (!ow) {
      OverworldOptions o;
      o.table = sh->table;
      o.types = sh->types;
      o.params = overworld_params_of(overworld_params(any ? first->params : Value(json::Object{}), act));
      const std::string seed2 = any && first->seed ? *first->seed : recipe.seed + "/" + (any ? first->id : std::string("overworld"));
      ow = std::make_shared<const Overworld>(seed2, std::move(o));
    }
    return ow;
  };
  return StageContext{recipe, stage, index, std::move(seed), map, *sh->table, sh->table, *sh->types, sh->types, act, std::move(mask), mask_bounds(stage.mask, bounds), std::move(param), std::move(overworld), template_pool(sh->templates)};
}

void apply_pins(const WorldRecipe& recipe, WorldMap& map, const Shared& sh) {
  for (const PinSpec& pin : recipe.pins) {
    const auto [a, b, c, d] = pin.rect;
    for (int j = std::max(b, map.j0); j < std::min(d, map.j0 + map.d); ++j)
      for (int i = std::max(a, map.i0); i < std::min(c, map.i0 + map.w); ++i) {
        const std::size_t k = at((j - map.j0) * map.w + (i - map.i0));
        if (pin.height) {
          map.height[k] = static_cast<std::int16_t>(*pin.height);
          map.flags[k] = static_cast<std::uint8_t>(map.flags[k] & ~kRamp);
        }
        if (pin.type && !pin.type->empty() && sh.types->has(*pin.type)) map.type[k] = static_cast<std::uint8_t>(sh.types->id(*pin.type));
        if (pin.has_water) map.water[k] = pin.water ? static_cast<std::int16_t>(*pin.water) : static_cast<std::int16_t>(kWaterNone);
        if (pin.biome && !pin.biome->empty() && sh.table->has(*pin.biome)) map.biome[k] = static_cast<std::uint8_t>(sh.table->index(*pin.biome));
        map.zone[k] = 250;
      }
  }
}

using RegionCache = std::map<std::string, std::shared_ptr<const WorldMap>>;
WorldMap new_map(const WorldRecipe& recipe, int i0, int j0, int w, int d, const Shared& sh) {
  MapSpec spec;
  spec.seed = recipe.seed;
  spec.width = w;
  spec.depth = d;
  spec.i0 = i0;
  spec.j0 = j0;
  spec.types = sh.types;
  spec.tile_size = recipe.tile_size.value_or(2);
  spec.step_height = recipe.step_height.value_or(1);
  return create_map(spec);
}
WorldMap run_rect(const WorldRecipe& recipe, int i0, int j0, int w, int d, const std::shared_ptr<Shared>& sh, bool local_only, RegionCache* cache);

void run_stage(const WorldRecipe& recipe, int index, WorldMap& map, const Rect& bounds, int i0, int j0, int w, int d, const std::shared_ptr<Shared>& sh, bool local_only, RegionCache* cache) {
  const StageSpec& stage = recipe.stages[at(index)];
  const StageDef* def = stage_of(stage.use);
  if (!def) {
    std::string kinds;
    for (const std::string& k : stage_kinds()) kinds += (kinds.empty() ? "" : ", ") + k;
    throw std::range_error("Stage " + stage.id + ": no stage kind \"" + stage.use + "\" (" + kinds + ").");
  }
  if (local_only && !def->local) {
    const Rect mb = mask_bounds(stage.mask, {-10000000, -10000000, 10000000, 10000000});
    if (mb[2] - mb[0] > 4096 || mb[3] - mb[1] > 4096) throw std::range_error("Stage " + stage.id + " (" + stage.use + ") isn't local: in an infinite world it needs a bounded mask (rect or circle).");
    if (mb[2] <= i0 || mb[3] <= j0 || mb[0] >= i0 + w || mb[1] >= j0 + d) return;
    std::shared_ptr<const WorldMap> region;
    if (cache) {
      const auto it = cache->find(stage.id);
      if (it != cache->end()) region = it->second;
    }
    if (!region) {
      WorldRecipe sub = recipe;
      sub.width = 0;
      sub.depth = 0;
      sub.stages.resize(at(index + 1));
      sub.pins.clear();
      region = std::make_shared<const WorldMap>(run_rect(sub, mb[0], mb[1], mb[2] - mb[0], mb[3] - mb[1], sh, false, nullptr));
      if (cache) (*cache)[stage.id] = region;
    }
    const int zone = index + 1;
    blit(*region, map, [&region, zone](int k) { return region->zone[at(k)] == zone || region->zone[at(k)] >= 200; });
    for (const WorldThing& th : region->things) {
      const double ti = std::floor(th.pos[0] / map.tile_size), tj = std::floor(th.pos[2] / map.tile_size);
      if (ti >= i0 && tj >= j0 && ti < i0 + w && tj < j0 + d && std::none_of(map.things.begin(), map.things.end(), [&th](const WorldThing& x) { return x.id == th.id; })) map.things.push_back(th);
    }
    apply_pins(recipe, map, *sh);
    return;
  }
  StageContext ctx = context_for(recipe, stage, index, map, sh, bounds);
  def->run(ctx);
  apply_pins(recipe, map, *sh);
}

Rect bounds_of(const WorldRecipe& recipe, int i0, int j0, int w, int d) {
  if (recipe.width) return {0, 0, recipe.width, recipe.depth};
  return {i0, j0, i0 + w, j0 + d};
}

WorldMap run_rect(const WorldRecipe& recipe, int i0, int j0, int w, int d, const std::shared_ptr<Shared>& sh, bool local_only, RegionCache* cache) {
  WorldMap map = new_map(recipe, i0, j0, w, d, *sh);
  const Rect bounds = bounds_of(recipe, i0, j0, w, d);
  for (std::size_t index = 0; index < recipe.stages.size(); ++index) run_stage(recipe, static_cast<int>(index), map, bounds, i0, j0, w, d, sh, local_only, cache);
  return map;
}

// ---------------------------------------------------------------- the engine's stages

void stage_overworld(StageContext& ctx) {
  const std::shared_ptr<const Overworld> ow = ctx.overworld();
  WorldMap& m = ctx.map;
  const TileLayers B = ow->block(m.i0, m.j0, m.w, m.d);
  const int zone = ctx.index + 1;
  for (int k = 0; k < m.w * m.d; ++k) {
    const int i = m.i0 + k % m.w, j = m.j0 + k / m.w;
    if (!ctx.mask(i, j)) continue;
    const std::size_t q = at(k);
    m.height[q] = B.height[q];
    m.type[q] = B.type[q];
    m.water[q] = B.water[q];
    m.flags[q] = B.flags[q];
    m.dir[q] = B.dir[q];
    m.biome[q] = B.biome[q];
    m.under[q] = B.under[q];
    m.ore[q] = B.ore[q];
    m.light[q] = 255;
    m.zone[q] = B.zone[q] >= 200 ? B.zone[q] : static_cast<std::uint8_t>(zone);
  }
  for (WorldThing& th : ow->things_in(m.i0, m.j0, m.i0 + m.w, m.j0 + m.d)) {
    const int ti = static_cast<int>(std::floor(th.pos[0] / m.tile_size)), tj = static_cast<int>(std::floor(th.pos[2] / m.tile_size));
    if (ctx.mask(ti, tj)) m.things.push_back(std::move(th));
  }
}

void stage_biome(StageContext& ctx) {
  const std::string to = text_of(ctx.param("biome", "desert"), "desert");
  if (!ctx.table.has(to)) throw std::range_error("Stage " + ctx.stage.id + ": no biome \"" + to + "\".");
  ReskinOptions o;
  o.seed = ctx.seed;
  o.keep_paved = true;
  reskin(ctx.map, ctx.table, ctx.types, to, ctx.mask, o);
}

void copy_in(StageContext& ctx, DungeonLayers& made, int a, int b, int w, bool all_things) {
  const int zone = ctx.index + 1;
  std::fill(made.layers.zone.begin(), made.layers.zone.end(), static_cast<std::uint8_t>(zone));
  blit(made.layers, ctx.map, [&](int k) { return ctx.mask(a + k % w, b + k / w); });
  for (WorldThing& th : made.things) {
    if (!all_things && th.kind != "prop") continue;
    th.id = ctx.stage.id + ":" + th.id;
    ctx.map.things.push_back(std::move(th));
  }
}

void stage_dungeon(StageContext& ctx) {
  const auto [a, b, c, d] = ctx.bounds;
  const int w = c - a, h = d - b;
  if (w < 12 || h < 12) throw std::range_error("Stage " + ctx.stage.id + ": a dungeon needs at least 12 x 12 tiles.");
  const std::string algorithm = text_of(ctx.param("algorithm", "rooms"), "rooms");
  const double rooms = num(ctx.param("rooms", 10), 10);
  const std::string fallback_theme = ctx.act ? ctx.act->theme : std::string("crypt");
  const std::string theme_id = text_of(ctx.param("theme", fallback_theme), fallback_theme);
  const DungeonTheme& theme = themes().count(theme_id) ? theme_named(theme_id) : theme_named("crypt");
  const double level = num(ctx.param("level", 0), 0);
  const std::vector<const RoomTemplate*> chosen = choose_templates(ctx.templates, ctx.param("templates", Value()));
  DungeonParams P;
  P.algorithm = algorithm;
  P.rooms = rooms;
  std::vector<RoomTemplate> list;
  for (const RoomTemplate* t : chosen) list.push_back(*t);
  P.templates = std::move(list);
  const Dungeon D = generate_dungeon(ctx.seed, w, h, std::move(P));
  LayerOptions o;
  o.i0 = a;
  o.j0 = b;
  o.level = static_cast<int>(level);
  o.theme = &theme;
  o.biome = ctx.table.has(theme.biome) ? ctx.table.index(theme.biome) : 0;
  o.tile_size = ctx.map.tile_size;
  DungeonLayers made = dungeon_layers(D, ctx.types, o);
  copy_in(ctx, made, a, b, w, true);
  ctx.map.meta.set(ctx.stage.id + ".algorithm", D.algorithm);
  std::string names;
  for (const Room& r : D.rooms)
    if (r.template_id && !r.template_id->empty()) names += (names.empty() ? "" : ",") + *r.template_id;
  ctx.map.meta.set(ctx.stage.id + ".rooms", names);
  ctx.map.regions.push_back({ctx.stage.id, "dungeon", {a, b, c, d}, {D.algorithm, theme.id}});
}

void stage_cave(StageContext& ctx) {
  const auto [a, b, c, d] = ctx.bounds;
  const int w = c - a, h = d - b;
  DungeonParams P;
  P.algorithm = "cave";
  P.boss = false;
  P.fill = num(ctx.param("fill", 0.46), 0.46);
  const Dungeon D = generate_dungeon(ctx.seed, w, h, std::move(P));
  WorldMap& m = ctx.map;
  double lo = kInf;
  for (int j = b; j < d; ++j)
    for (int i = a; i < c; ++i) {
      const std::size_t k = at((j - m.j0) * m.w + (i - m.i0));
      if (ctx.mask(i, j) && (m.water[k] == kWaterNone || m.water[k] <= m.height[k])) lo = std::min<double>(lo, m.height[k]);
    }
  const double level = std::isfinite(lo) ? lo : 0;
  const std::string theme_id = text_of(ctx.param("theme", "crypt"), "crypt");
  DungeonTheme theme = themes().count(theme_id) ? theme_named(theme_id) : theme_named("crypt");
  theme.cave = text_of(ctx.param("floor", "gravel"), "gravel");
  theme.wall = text_of(ctx.param("wall", "rock"), "rock");
  theme.ambient = num(ctx.param("ambient", 255), 255);
  const std::string biome = text_of(ctx.param("biome", "mountains"), "mountains");
  LayerOptions o;
  o.i0 = a;
  o.j0 = b;
  o.level = static_cast<int>(level);
  o.theme = &theme;
  o.biome = ctx.table.has(biome) ? ctx.table.index(biome) : 0;
  o.tile_size = m.tile_size;
  DungeonLayers made = dungeon_layers(D, ctx.types, o);
  copy_in(ctx, made, a, b, w, false);
}

void stage_town(StageContext& ctx) {
  const auto [a, b, c, d] = ctx.bounds;
  const int w = c - a, h = d - b;
  WorldMap& m = ctx.map;
  const double steps = num(ctx.param("steps", 0), 0);
  const WfcTown town = wfc_town(ctx.seed, w, h, steps > 0 ? std::optional<int>(static_cast<int>(steps)) : std::nullopt);
  const std::vector<std::string>& plan = town.plan;
  const int mid = ((b + d) / 2 - m.j0) * m.w + (a + c) / 2 - m.i0;
  const int level = std::max(1, mid >= 0 && at(mid) < m.height.size() ? static_cast<int>(m.height[at(mid)]) : 1);
  const std::string road_name = text_of(ctx.param("road", "path"), "path");
  const std::uint8_t road = static_cast<std::uint8_t>(ctx.types.id(road_name)), lot = static_cast<std::uint8_t>(ctx.types.id("dirt")), garden = static_cast<std::uint8_t>(ctx.types.id("moss"));
  static constexpr std::array<std::string_view, 6> houses{"cottage", "cottage", "shop", "hall", "workshop", "tower"};
  static constexpr std::array<int, 4> DXF{0, 1, 0, -1}, DZF{1, 0, -1, 0};
  const auto plan_at = [&plan](int y, int x) { return y >= 0 && at(y) < plan.size() && x >= 0 && at(x) < plan[at(y)].size() ? plan[at(y)][at(x)] : '\0'; };
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      const int i = a + x, j = b + y;
      if (!ctx.mask(i, j)) continue;
      const std::size_t k = at((j - m.j0) * m.w + (i - m.i0));
      const char ch = plan[at(y)][at(x)];
      m.height[k] = static_cast<std::int16_t>(level);
      m.water[k] = static_cast<std::int16_t>(kWaterNone);
      m.flags[k] = static_cast<std::uint8_t>(m.flags[k] & ~(kRamp | kRiver));
      m.zone[k] = 210;
      if (ch == 'r') m.type[k] = road;
      else if (ch == 'f') m.type[k] = garden;
      else if (ch == 'h') {
        m.type[k] = lot;
        int face = -1;
        for (int q = 0; q < 4 && face < 0; ++q)
          if (plan_at(y + DZF[at(q)], x + DXF[at(q)]) == 'r') face = q;
        const double yaw = face >= 0 ? datan2(DXF[at(face)], DZF[at(face)]) : 0;
        WorldThing th;
        th.id = ctx.stage.id + ":house-" + std::to_string(x) + "-" + std::to_string(y);
        th.kind = "building";
        th.pack = "packs/buildings";
        th.object = std::string(houses[static_cast<std::size_t>(std::floor(hash2(i, j, 3) * static_cast<double>(houses.size())))]);
        th.pos = {(i + 0.5) * m.tile_size, static_cast<double>(level), (j + 0.5) * m.tile_size};
        th.yaw = yaw;
        th.scale = 1;
        th.footprint = Rect{i, j, i + 1, j + 1};
        th.tags = {"house", "town"};
        m.things.push_back(std::move(th));
        m.flags[k] = static_cast<std::uint8_t>(m.flags[k] | kBlocked);
      }
    }
  for (int ring = 1; ring <= 4; ++ring)
    for (int j = b - ring; j < d + ring; ++j)
      for (int i = a - ring; i < c + ring; ++i) {
        if (i >= a && i < c && j >= b && j < d) continue;
        if (std::max({a - i, i - c + 1, b - j, j - d + 1}) != ring) continue;
        if (i < m.i0 || j < m.j0 || i >= m.i0 + m.w || j >= m.j0 + m.d) continue;
        const std::size_t k = at((j - m.j0) * m.w + (i - m.i0));
        m.height[k] = static_cast<std::int16_t>(std::max(level - ring, std::min(level + ring, static_cast<int>(m.height[k]))));
        if (m.water[k] != kWaterNone && m.water[k] <= m.height[k]) m.water[k] = static_cast<std::int16_t>(kWaterNone);
        m.flags[k] = static_cast<std::uint8_t>(m.flags[k] & ~kRamp);
      }
  m.regions.push_back({ctx.stage.id, "town", {a, b, c, d}, {"wfc"}});
}

void stage_level(StageContext& ctx) {
  const int a = ctx.bounds[0], b = ctx.bounds[1], c = ctx.bounds[2], d = ctx.bounds[3];
  const int w = c - a, h = d - b;
  const std::string tpl = text_of(ctx.param("template", "valley"), "valley"), biome = text_of(ctx.param("biome", "temperate"), "temperate");
  level::GenerateOptions go;
  go.seed = ctx.seed;
  go.width = w;
  go.depth = h;
  go.players = static_cast<int>(num(ctx.param("players", 0), 0));
  go.chunk = 32;
  go.locks = "scene/level.template=" + tpl + ";scene/level.biome=" + biome + ";scene/level.towns=" + json::number_text(num(ctx.param("towns", 1), 1));
  const level::Generated made = level::generate_level(std::move(go));
  const level::Level& L = *made.level;
  const terrain::Terrain& t = L.terrain;
  WorldMap& m = ctx.map;
  const int zone = ctx.index + 1;
  const std::string world_biome = text_of(ctx.param("worldBiome", "plains"), "plains");
  const int wb = ctx.table.has(world_biome) ? ctx.table.index(world_biome) : 0;
  const double lift = num(ctx.param("lift", 1), 1);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      const int i = a + x, j = b + y;
      if (!ctx.mask(i, j)) continue;
      const std::size_t k = at((j - m.j0) * m.w + (i - m.i0)), q = at(y * w + x);
      m.height[k] = static_cast<std::int16_t>(t.height[q] + lift);
      m.type[k] = static_cast<std::uint8_t>(m.types->id(t.types->get(t.type[q]).name));
      m.water[k] = t.water[q] == kWaterNone ? static_cast<std::int16_t>(kWaterNone) : static_cast<std::int16_t>(t.water[q] + lift);
      m.flags[k] = t.flags[q];
      m.dir[k] = t.dir[q];
      m.biome[k] = static_cast<std::uint8_t>(wb);
      m.zone[k] = static_cast<std::uint8_t>(zone);
    }
  const std::string prefix = ctx.stage.id + ":";
  for (const level::Thing& th : L.things) {
    WorldThing x;
    x.id = prefix + th.id;
    x.kind = th.layer == "buildings" ? "building" : th.layer == "bridges" ? "bridge" : "prop";
    x.pack = th.pack;
    x.object = th.object;
    x.pos = {th.pos[0] + a * m.tile_size, th.pos[1] + lift, th.pos[2] + b * m.tile_size};
    x.yaw = wrap_yaw(th.yaw);
    x.scale = th.scale;
    if (th.footprint) x.footprint = Rect{(*th.footprint)[0] + a, (*th.footprint)[1] + b, (*th.footprint)[2] + a, (*th.footprint)[3] + b};
    x.tags = th.tags;
    Value data(json::Object{});
    data.set("pins", world::stringify(th.pins));
    x.data = std::move(data);
    m.things.push_back(std::move(x));
  }
  const auto spot = [&](int i, int j) -> std::array<double, 3> {
    const int k = (b + j - m.j0) * m.w + (a + i - m.i0);
    const double height = k >= 0 && at(k) < m.height.size() ? m.height[at(k)] : 0;
    return {(a + i + 0.5) * m.tile_size, height * m.step_height, (b + j + 0.5) * m.tile_size};
  };
  for (const level::Spawn& sp : L.spawns) {
    WorldThing x;
    x.id = prefix + sp.id;
    x.kind = "spawn";
    x.pos = spot(sp.at[0], sp.at[1]);
    x.tags = {"spawn"};
    Value data(json::Object{});
    data.set("player", sp.player);
    data.set("team", sp.team);
    if (sp.natural) {
      data.set("naturalI", (*sp.natural)[0] + a);
      data.set("naturalJ", (*sp.natural)[1] + b);
    }
    x.data = std::move(data);
    m.things.push_back(std::move(x));
  }
  for (const level::Resource& r : L.resources) {
    WorldThing x;
    x.id = prefix + r.id;
    x.kind = "resource";
    x.pos = spot(r.at[0], r.at[1]);
    x.tags = {"resource", r.kind};
    Value data(json::Object{});
    data.set("resource", r.kind);
    data.set("amount", r.amount);
    if (r.owner) data.set("owner", *r.owner);
    x.data = std::move(data);
    m.things.push_back(std::move(x));
  }
  for (const level::Marker& mk : L.markers) {
    WorldThing x;
    x.id = prefix + mk.id;
    x.kind = "marker";
    x.pos = {mk.pos[0] + a * m.tile_size, mk.pos[1] + lift, mk.pos[2] + b * m.tile_size};
    x.tags = {mk.kind};
    x.tags.insert(x.tags.end(), mk.tags.begin(), mk.tags.end());
    Value data(json::Object{});
    data.set("marker", mk.kind);
    if (!mk.data.is_null()) data.set("value", mk.data.is_object() || mk.data.is_array() ? Value(world::stringify(mk.data)) : mk.data);
    x.data = std::move(data);
    m.things.push_back(std::move(x));
  }
  const Value* template_used = L.meta.find("template");
  m.meta.set(ctx.stage.id + ".template", template_used ? (template_used->is_string() ? template_used->as_string() : world::stringify(*template_used)) : std::string("undefined"));
}

void stage_foliage(StageContext& ctx) { ctx.map.meta.set("foliage.density", num(ctx.param("density", 1), 1)); }

std::map<std::string, StageDef, std::less<>>& registry() {
  static std::map<std::string, StageDef, std::less<>> list{
      {"overworld@1", {"overworld", "1.0.0", true, "The infinite chunked overworld: climate biomes, heights, rivers, lakes, structures, ores, caves.", stage_overworld}},
      {"biome@1", {"biome", "1.0.0", true, "Re-skin a region to a biome, keeping its shape (heights, water): materials, palette and foliage follow.", stage_biome}},
      {"dungeon@1", {"dungeon", "1.0.0", false, "An action-RPG dungeon in the mask's bounds: BSP, stitched rooms, caves, drunkard walks or WFC; the act's theme.", stage_dungeon}},
      {"cave@1", {"cave", "1.0.0", false, "A cellular-automaton cave region carved into the ground: rock walls up, floors at the region's ground level, pools.", stage_cave}},
      {"town@1", {"town", "1.0.0", false, "A wave-function-collapse town: a road net, lots with houses facing the roads, gardens; its ground flattened to the region's middle.", stage_town}},
      {"level@1", {"level", "1.0.0", false, "keel/level's generator (its templates: island, valley, highlands, archipelago) run in the mask's bounds and copied in.", stage_level}},
      {"foliage@1", {"foliage", "1.0.0", true, "Foliage density for the scatter (recorded in the map's meta).", stage_foliage}},
  };
  return list;
}

}  // namespace

WorldMap run_pipeline(const WorldRecipe& recipe, const PipelineOptions& options) {
  PipelineSteps steps(recipe, options);
  return steps.take();
}

struct PipelineSteps::State {
  WorldRecipe recipe;
  std::shared_ptr<Shared> sh;
  WorldMap map;
  std::size_t index = 0;
};
PipelineSteps::PipelineSteps(WorldRecipe recipe, const PipelineOptions& options) {
  if (!recipe.width || !recipe.depth) throw std::range_error("An infinite recipe (0 x 0) streams chunks: WorldStream.");
  state_ = std::make_unique<State>();
  state_->recipe = std::move(recipe);
  state_->sh = shared_of(state_->recipe, options);
  state_->map = new_map(state_->recipe, 0, 0, state_->recipe.width, state_->recipe.depth, *state_->sh);
}
PipelineSteps::PipelineSteps(PipelineSteps&&) noexcept = default;
PipelineSteps::~PipelineSteps() = default;
bool PipelineSteps::done() const { return state_->index >= state_->recipe.stages.size(); }
std::string PipelineSteps::next() {
  State& s = *state_;
  if (done()) return {};
  const int w = s.recipe.width, d = s.recipe.depth;
  run_stage(s.recipe, static_cast<int>(s.index), s.map, bounds_of(s.recipe, 0, 0, w, d), 0, 0, w, d, s.sh, false, nullptr);
  s.index += 1;
  return s.recipe.stages[s.index - 1].id;
}
WorldMap PipelineSteps::take() {
  while (!done()) next();
  return std::move(state_->map);
}

std::shared_ptr<const WorldMap> shared_world(const WorldRecipe& recipe) {
  static std::mutex lock;
  static std::map<std::string, std::weak_ptr<const WorldMap>> kept;
  const std::string key = json::canonical(recipe.json);
  const std::lock_guard<std::mutex> guard(lock);
  std::weak_ptr<const WorldMap>& slot = kept[key];
  if (std::shared_ptr<const WorldMap> have = slot.lock()) return have;
  auto made = std::make_shared<const WorldMap>(run_pipeline(recipe));
  slot = made;
  return made;
}

TileLayers region_alone(const WorldMap& map, std::string_view id) {
  for (const MapRegion& r : map.regions)
    if (r.id == id) return crop_layers(map, r.rect[0], r.rect[1], r.rect[2] - r.rect[0], r.rect[3] - r.rect[1], *map.types);
  throw std::range_error("No region \"" + std::string(id) + "\".");
}

Value to_json(const WorldMap& map) {
  json::Array things, regions;
  for (const WorldThing& t : map.things) things.push_back(to_json(t));
  for (const MapRegion& r : map.regions) regions.push_back(to_json(r));
  Value v(json::Object{});
  v.set("layers", to_base64(save_layers(map)));
  v.set("seed", map.seed);
  v.set("tileSize", map.tile_size);
  v.set("stepHeight", map.step_height);
  v.set("things", Value(std::move(things)));
  v.set("regions", Value(std::move(regions)));
  v.set("meta", map.meta);
  return v;
}

WorldMap world_map_of(const Value& v, Types types) {
  WorldMap map;
  static_cast<TileLayers&>(map) = load_layers(from_base64(v["layers"].as_string()));
  map.seed = v["seed"].as_string();
  map.types = types ? types : terrain::default_terrain_table();
  map.tile_size = v["tileSize"].as_number();
  map.step_height = v["stepHeight"].as_number();
  for (const Value& t : v["things"].as_array()) map.things.push_back(world_thing_of(t));
  for (const Value& r : v["regions"].as_array()) map.regions.push_back({r["id"].as_string(), r["kind"].as_string(), rect_of(r["rect"]), detail::strings_of(r["tags"])});
  map.meta = v["meta"];
  return map;
}

struct WorldStream::State {
  WorldRecipe recipe;
  std::shared_ptr<Shared> sh;
  int C = 32;
  RegionCache cache;
  std::shared_ptr<const Overworld> ow;
};
WorldStream::WorldStream(WorldRecipe recipe, const PipelineOptions& options) : state_(std::make_unique<State>()) {
  State& s = *state_;
  s.sh = shared_of(recipe, options);
  s.C = recipe.chunk.value_or(32);
  s.recipe = recipe_sized(recipe, 0, 0);
  for (std::size_t n = 0; n < s.recipe.stages.size(); ++n) {
    if (s.recipe.stages[n].use != "overworld@1") continue;
    WorldMap one = new_map(s.recipe, 0, 0, 1, 1, *s.sh);
    s.ow = context_for(s.recipe, s.recipe.stages[n], static_cast<int>(n), one, s.sh, {0, 0, 1, 1}).overworld();
    break;
  }
}
WorldStream::WorldStream(WorldStream&&) noexcept = default;
WorldStream::~WorldStream() = default;
const WorldRecipe& WorldStream::recipe() const { return state_->recipe; }
const Biomes& WorldStream::table() const { return state_->sh->table; }
const Types& WorldStream::types() const { return state_->sh->types; }
int WorldStream::chunk_size() const { return state_->C; }
const Overworld* WorldStream::overworld() const { return state_->ow.get(); }
WorldMap WorldStream::block(int i0, int j0, int w, int d) { return run_rect(state_->recipe, i0, j0, w, d, state_->sh, true, &state_->cache); }
WorldChunk WorldStream::chunk(int cx, int cz, int apron) {
  const int C = state_->C;
  WorldChunk out;
  out.cx = cx;
  out.cz = cz;
  out.layers = block(cx * C - apron, cz * C - apron, C + 2 * apron, C + 2 * apron);
  for (const WorldThing& th : out.layers.things) {
    const double ti = std::floor(th.pos[0] / out.layers.tile_size), tj = std::floor(th.pos[2] / out.layers.tile_size);
    if (ti >= cx * C && tj >= cz * C && ti < (cx + 1) * C && tj < (cz + 1) * C) out.things.push_back(th);
  }
  return out;
}

}  // namespace keel::worldgen
