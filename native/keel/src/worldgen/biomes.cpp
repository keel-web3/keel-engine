// packages/worldgen/src/biomes.ts: the table's code; the data is biomes_data.cpp.
#include <array>
#include <cmath>
#include <limits>
#include <stdexcept>

#include "keel/js_math.hpp"
#include "worldgen_private.hpp"

namespace keel::worldgen {

using detail::opt_number;
using detail::opt_string;

namespace detail {

std::optional<double> opt_number(const Value* v, std::string_view key) {
  if (!v) return std::nullopt;
  const Value* x = v->find(key);
  if (!x || x->is_null()) return std::nullopt;
  return x->as_number();
}
std::optional<std::string> opt_string(const Value& v, std::string_view key) {
  const Value* x = v.find(key);
  if (!x || x->is_null()) return std::nullopt;
  return x->as_string();
}
Value strings_json(const std::vector<std::string>& list) {
  json::Array a;
  for (const std::string& s : list) a.emplace_back(s);
  return Value(std::move(a));
}
std::vector<std::string> strings_of(const Value& v) {
  std::vector<std::string> out;
  for (const Value& x : v.as_array()) out.push_back(x.as_string());
  return out;
}

}  // namespace detail

namespace {
constexpr std::array<std::string_view, 6> kLayerNames{"canopy", "understory", "shrub", "grass", "flower", "rock"};
constexpr std::array<double, 6> kSpacing{3.4, 2.3, 1.6, 0.62, 0.9, 3};
constexpr double kInf = std::numeric_limits<double>::infinity();

FoliageRule rule_of(const Value& v) {
  FoliageRule r;
  r.layer = *foliage_layer_named(v["layer"].as_string());
  r.object = v["object"].as_string();
  r.pack = opt_string(v, "pack");
  r.weight = v["weight"].as_number();
  r.density = v["density"].as_number();
  if (const Value* x = v.find("on")) r.on = detail::strings_of(*x);
  if (const Value* x = v.find("scale")) r.scale = std::array<double, 2>{(*x)[std::size_t{0}].as_number(), (*x)[std::size_t{1}].as_number()};
  r.grove = opt_number(&v, "grove");
  r.where = opt_string(v, "where");
  r.water = opt_number(&v, "water");
  if (const Value* x = v.find("pins")) r.pins = *x;
  return r;
}
}  // namespace

std::string_view name_of(FoliageLayer layer) { return kLayerNames[static_cast<std::size_t>(layer)]; }
std::optional<FoliageLayer> foliage_layer_named(std::string_view name) {
  for (const FoliageLayer l : FOLIAGE_LAYERS)
    if (name_of(l) == name) return l;
  return std::nullopt;
}
double layer_spacing(FoliageLayer layer) { return kSpacing[static_cast<std::size_t>(layer)]; }

BiomeDef biome_of(const Value& v) {
  BiomeDef b;
  b.json = v;
  b.id = v["id"].as_string();
  b.kind = opt_string(v, "kind");
  const Value& c = v["climate"];
  b.temperature = c["temperature"].as_number();
  b.humidity = c["humidity"].as_number();
  b.erosion = opt_number(&c, "erosion");
  b.weirdness = opt_number(&c, "weirdness");
  const Value* h = v.find("height");
  b.height_min = opt_number(h, "min");
  b.height_max = opt_number(h, "max");
  const Value* r = v.find("relief");
  b.relief_base = opt_number(r, "base");
  b.relief_amp = opt_number(r, "amp");
  b.relief_mountains = opt_number(r, "mountains");
  for (const Value& g : v["ground"].as_array()) b.ground.push_back({g["type"].as_string(), g["weight"].as_number()});
  b.bed = opt_string(v, "bed");
  b.shore = opt_string(v, "shore");
  b.steep = opt_string(v, "steep");
  b.snowline = opt_number(&v, "snowline");
  b.forest = opt_number(&v, "forest");
  for (const Value& f : v["foliage"].as_array()) b.foliage.push_back(rule_of(f));
  b.rivers = opt_number(&v, "rivers");
  b.lakes = opt_number(&v, "lakes");
  return b;
}

terrain::SurfaceBiome surface_biome_of(const BiomeDef& def) {
  terrain::SurfaceBiome s;
  s.name = def.id;
  const Value* v = def.json.find("surface");
  if (!v) return s;
  if (const Value* t = v->find("tint")) s.tint = terrain::Tint{opt_number(t, "hue"), opt_number(t, "chroma"), opt_number(t, "light")};
  if (const Value* c = v->find("colours")) {
    std::vector<std::pair<std::string, terrain::PartColour>> list;
    for (const auto& [name, x] : c->as_object()) {
      terrain::PartColour p;
      if (const Value* L = x.find("L")) p.L = std::array<double, 2>{(*L)[std::size_t{0}].as_number(), (*L)[std::size_t{1}].as_number()};
      p.C = opt_number(&x, "C");
      p.h = opt_number(&x, "h");
      list.emplace_back(name, p);
    }
    s.colours = std::move(list);
  }
  if (const Value* d = v->find("decals")) {
    std::vector<std::pair<terrain::DecalKind, double>> list;
    for (const auto& [name, x] : d->as_object())
      for (int k = 0; k < terrain::kDecalKinds; ++k)
        if (terrain::name_of(static_cast<terrain::DecalKind>(k)) == name) list.emplace_back(static_cast<terrain::DecalKind>(k), x.as_number());
    s.decals = std::move(list);
  }
  if (const Value* p = v->find("petals")) {
    std::vector<double> list;
    for (const Value& x : p->as_array()) list.push_back(x.as_number());
    s.petals = std::move(list);
  }
  return s;
}

const std::vector<BiomeDef>& default_biomes() {
  static const std::vector<BiomeDef> list = [] {
    std::vector<BiomeDef> out;
    for (std::size_t i = 0; i < detail::kBiomeTexts; ++i) out.push_back(biome_of(json::parse(detail::kBiomeText[i])));
    return out;
  }();
  return list;
}

ActDef act_of(const Value& v) { return {v["id"].as_string(), v["name"].as_string(), detail::strings_of(v["biomes"]), v["theme"].as_string()}; }
Value to_json(const ActDef& a) {
  Value v(json::Object{});
  v.set("id", a.id);
  v.set("name", a.name);
  v.set("biomes", detail::strings_json(a.biomes));
  v.set("theme", a.theme);
  return v;
}
const std::vector<ActDef>& default_acts() {
  static const std::vector<ActDef> list = [] {
    std::vector<ActDef> out;
    for (std::size_t i = 0; i < detail::kActTexts; ++i) out.push_back(act_of(json::parse(detail::kActText[i])));
    return out;
  }();
  return list;
}

void BiomeSet::add(int i) {
  if (!has(i)) list_.push_back(i);
}
bool BiomeSet::has(int i) const {
  for (const int x : list_)
    if (x == i) return true;
  return false;
}

BiomeTable::BiomeTable(std::vector<BiomeDef> defs) : defs_(std::move(defs)) {
  if (defs_.size() > 250) throw std::range_error("At most 250 biomes.");
  for (std::size_t i = 0; i < defs_.size(); ++i) {
    if (!by_id_.emplace(defs_[i].id, static_cast<int>(i)).second) throw std::range_error("Two biomes called \"" + defs_[i].id + "\".");
    if (defs_[i].kind_or_land() == "land") land_.push_back(static_cast<int>(i));
  }
}

int BiomeTable::index(std::string_view id) const {
  const auto it = by_id_.find(id);
  if (it == by_id_.end()) throw std::range_error("No biome \"" + std::string(id) + "\".");
  return it->second;
}
bool BiomeTable::has(std::string_view id) const { return by_id_.find(id) != by_id_.end(); }

Nearest BiomeTable::nearest(const Climate& c, std::optional<double> height, const BiomeSet* allowed) const {
  int first = -1, second = -1;
  double d1 = kInf, d2 = kInf;
  for (const int i : land_) {
    if (allowed && !allowed->has(i)) continue;
    const BiomeDef& d = defs_[static_cast<std::size_t>(i)];
    if (height && (d.height_min.value_or(-kInf) > *height || d.height_max.value_or(kInf) < *height)) continue;
    const double dt = c.temperature - d.temperature, dh = c.humidity - d.humidity;
    const double de = !d.erosion ? 0 : (c.erosion - *d.erosion) * 0.6;
    const double dw = !d.weirdness ? (std::fabs(c.weirdness) > 0.75 ? (std::fabs(c.weirdness) - 0.75) * 1.2 : 0) : (c.weirdness - *d.weirdness) * 0.9;
    const double e = dt * dt * 1.2 + dh * dh + de * de + dw * dw;
    if (e < d1) {
      second = first;
      d2 = d1;
      first = i;
      d1 = e;
    } else if (e < d2) {
      second = i;
      d2 = e;
    }
  }
  if (first < 0) first = land_.empty() ? 0 : land_[0];
  if (second < 0) second = first;
  return {first, second, js::min(1, (std::sqrt(d2) - std::sqrt(d1)) / 0.25)};
}

std::vector<terrain::SurfaceBiome> BiomeTable::surface_biomes() const {
  std::vector<terrain::SurfaceBiome> out;
  for (const BiomeDef& d : defs_) out.push_back(surface_biome_of(d));
  return out;
}

std::optional<BiomeSet> BiomeTable::allowed_for(const std::optional<std::vector<std::string>>& ids) const {
  if (!ids) return std::nullopt;
  BiomeSet set;
  for (const std::string& id : *ids)
    if (has(id)) set.add(index(id));
  return set;
}

int BiomeTable::of_kind(std::string_view kind, double temperature, const BiomeSet* allowed) const {
  int best = -1;
  double bd = kInf;
  for (std::size_t i = 0; i < defs_.size(); ++i) {
    const BiomeDef& d = defs_[i];
    if (d.kind_or_land() != kind || (allowed && !allowed->has(static_cast<int>(i)))) continue;
    const double e = std::fabs(d.temperature - temperature);
    if (e < bd) {
      bd = e;
      best = static_cast<int>(i);
    }
  }
  if (best < 0)
    for (std::size_t i = 0; i < defs_.size(); ++i)
      if (best < 0 && defs_[i].kind_or_land() == kind) best = static_cast<int>(i);
  return best;
}

Biomes default_biome_table() {
  static const Biomes table = std::make_shared<const BiomeTable>(default_biomes());
  return table;
}

}  // namespace keel::worldgen
