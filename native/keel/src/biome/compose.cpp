// A biome as plain data: the land, then each layer on it, from packages/biome/src/compose.ts with the scene left out. Heights and cells
// are the identity. Trees and the rules that bear lend their boughs to hanging plants; a rule's own plants lend rocks to the vines.
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <mutex>
#include <stdexcept>

#include "keel/biome.hpp"
#include "keel/dmath.hpp"
#include "keel/js_math.hpp"
#include "keel/js_seeded.hpp"
#include "keel/jsmath.hpp"
#include "keel/plain.hpp"
#include "shared.hpp"

namespace keel::biome {
namespace {

using flora::FloraPlacement;
using flora::PlantPlacement;
using flora::V3;
using lit::Color;
constexpr double kInf = std::numeric_limits<double>::infinity();

bool has(const Names& list, const std::optional<std::string>& name) { return std::find(list.begin(), list.end(), name.value_or("")) != list.end(); }

Color colour(std::string_view text) { return Color(text); }

struct Bough {
  double x = 0, y = 0, z = 0, reach = 0;
};
struct Rock {
  double x = 0, y = 0, z = 0, r = 0;
};

}  // namespace

struct BiomeSteps::Land {
  BiomeComposition out;
  std::vector<std::string> names;
  std::unique_ptr<tiles::TileGrid> grid;
  std::vector<Bough> boughs;
  std::vector<Rock> rocks;

  double heightAt(double x, double z) const { return land_height(out, x, z); }
  double slopeAt(double x, double z) const { return dhypot(heightAt(x + out.cell, z) - heightAt(x - out.cell, z), heightAt(x, z + out.cell) - heightAt(x, z - out.cell)) / (2 * out.cell); }
  V3 normalAt(double x, double z) const {
    const double a = heightAt(x + out.cell, z) - heightAt(x - out.cell, z), b = heightAt(x, z + out.cell) - heightAt(x, z - out.cell), l = dhypot(a, 2 * out.cell, b);
    return {-a / l, (2 * out.cell) / l, -b / l};
  }
  std::optional<std::string> materialAt(double x, double z) const {
    const double i = std::floor((x + out.half) / out.cell), j = std::floor((z + out.half) / out.cell);
    if (i < 0 || j < 0 || i >= out.side || j >= out.side) return std::nullopt;
    return names[grid->at(static_cast<int>(i), static_cast<int>(j))];
  }
  bool holds(const std::optional<GroundRule>& rule, double x, double z, int layer) const {
    if (!rule) return true;
    const double y = heightAt(x, z), level = out.level;
    if (rule->height && (y < (*rule->height)[0] || y > (*rule->height)[1])) return false;
    if (rule->shore && (y - level < (*rule->shore)[0] || y - level > (*rule->shore)[1])) return false;
    if (rule->slope) {
      const double s = slopeAt(x, z);
      if (s < (*rule->slope)[0] || s > (*rule->slope)[1]) return false;
    }
    if (rule->patches && fbm(x / (*rule->patches)[0], z / (*rule->patches)[0], out.options.seed + layer * 53 + 11, 3) < 0.72 - (*rule->patches)[1] * 0.44) return false;
    return true;
  }

  void relief() {
    const BiomeSpec& spec = out.spec;
    const double seed = out.options.seed, cell = out.cell, origin = -out.half;
    const int side = out.side;
    out.heights.resize(static_cast<std::size_t>(side + 1) * (side + 1));
    for (int j = 0; j <= side; j += 1)
      for (int i = 0; i <= side; i += 1) out.heights[static_cast<std::size_t>(j) * (side + 1) + i] = static_cast<float>(relief_height(spec.relief, origin + i * cell, origin + j * cell, seed));
    for (const GroundLayer& l : spec.ground) names.push_back(l.name);
    grid = std::make_unique<tiles::TileGrid>(side, side, names, names[0]);
  }
  void paint(int i) {
    const GroundLayer& layer = out.spec.ground[i];
    const double origin = -out.half, cell = out.cell;
    if (i > 0) grid->paint(layer.name, [&](double cx, double cz) { return holds(layer.when, origin + (cx + 0.5) * cell, origin + (cz + 0.5) * cell, i); });
    if (i + 1 == static_cast<int>(out.spec.ground.size())) out.cells = grid->cells();
  }
  void tree(int r) {
    const TreeRule& rule = (*out.spec.trees)[r];
    const double half = out.half, level = out.level, seed = out.options.seed;
    flora::ScatterSpec o;
    o.bounds = {-half, -half, half, half};
    o.spacing = std::sqrt(100 / rule.per100);
    o.seed = js::to_uint32(seed + text_hash(rule.species));
    o.density = [&](double x, double z) { return heightAt(x, z) > level + 0.05 && slopeAt(x, z) < 0.7 && (!rule.on || has(*rule.on, materialAt(x, z))) ? 1 : 0; };
    for (const flora::ScatterPoint& p : flora::scatter(o)) {
      const TreePlace place{rule.species, p.x, heightAt(p.x, p.z) - 0.05, p.z, 0.7 + p.roll2 * 0.5, p.roll * 6.283};
      out.trees.push_back(place);
      const double tall = out.options.treeHeight ? out.options.treeHeight(place) : 9 * place.scale;
      boughs.push_back({p.x, place.y + tall * 0.62, p.z, tall * 0.26});
    }
  }
  void plant(int index) {
    const BiomeSpec& spec = out.spec;
    const PlantRule& rule = spec.plants[index];
    const double half = out.half, level = out.level, seed = out.options.seed, thick = out.options.thick, size = out.options.size;
    const double spacing = std::sqrt(100 / (rule.per100 * thick));
    const std::string mode = rule.water.value_or("dry");
    const double standAt = rule.stand.value_or(0), hangFrom = rule.hangFrom.value_or(0);
    const std::string fallback = "#5f8f3e";
    if (hangFrom != 0 && !rule.on) {
      const double each = js::max(1, jsmath::round((rule.per100 * thick * size * size) / 100 / js::max(1, static_cast<double>(boughs.size()))));
      for (std::size_t b = 0; b < boughs.size(); b += 1) {
        const Bough bough = boughs[b];
        for (int i = 0; i < each; i += 1) {
          const double db = static_cast<double>(b), di = i;
          const double a = flora::hash3(db, di, seed + index + 101) * 6.283, q = bough.reach * std::sqrt(flora::hash3(db, di, seed + index + 211)), roll = flora::hash3(db, di, seed + index + 307);
          const double x = bough.x + jsmath::cos(a) * q, z = bough.z + jsmath::sin(a) * q;
          PlantPlacement p;
          p.kind = rule.kind;
          p.x = x;
          p.y = bough.y;
          p.z = z;
          p.size = js::min(bough.y - heightAt(x, z) - 0.2, rule.size[0] + (rule.size[1] - rule.size[0]) * roll);
          p.yaw = a;
          p.variant = i;
          const std::string* tint = pick(rule.tints, roll);
          p.tint = colour(tint != nullptr ? *tint : fallback);
          if (const std::string* bloom = pick(rule.blooms, roll)) p.bloom = colour(*bloom);
          out.plants.push_back(std::move(p));
        }
      }
      return;
    }
    flora::ScatterSpec o;
    o.bounds = {-half, -half, half, half};
    o.spacing = spacing;
    o.seed = js::to_uint32(seed + text_hash(rule.kind) + index);
    o.limit = 6000;
    o.density = [&](double x, double z) -> double {
      const double y = heightAt(x, z), gap = y - level;
      if (spec.water) {
        if (mode == "dry" && gap < 0.02) return 0;
        if (mode == "shore" && (gap < -0.22 || gap > 0.42)) return 0;
        if ((mode == "float" || mode == "in") && gap > -0.03) return 0;
      }
      if (slopeAt(x, z) > rule.slope.value_or(0.9)) return 0;
      if (rule.height && (y < (*rule.height)[0] || y > (*rule.height)[1])) return 0;
      if (rule.on && !has(*rule.on, materialAt(x, z))) return 0;
      return standAt != 0 ? js::max(0, (fbm(x / standAt, z / standAt, seed + index * 31, 2) - 0.42) * 7) : 1;
    };
    for (const flora::ScatterPoint& at : flora::scatter(o)) {
      const double ground = heightAt(at.x, at.z);
      const double s = rule.size[0] + (rule.size[1] - rule.size[0]) * at.roll2;
      const std::string* tint = pick(rule.tints, at.roll);
      const std::string* bloom = pick(rule.blooms, at.roll2);
      const double y = mode == "float" ? level + 0.012 : hangFrom != 0 ? ground + hangFrom + s * 0.1 : ground - 0.02;
      const V3 n = normalAt(at.x, at.z);
      PlantPlacement p;
      p.kind = rule.kind;
      p.x = at.x;
      p.y = y;
      p.z = at.z;
      p.size = s;
      p.yaw = at.roll * 6.283;
      p.variant = std::floor(at.roll2 * 7);
      p.tilt = mode == "float" || hangFrom != 0 ? 0 : jsmath::acos(js::min(1, n[1])) * 0.3;
      p.tint = colour(tint != nullptr ? *tint : fallback);
      if (rule.wide && *rule.wide != 0) p.wide = *rule.wide;
      if (bloom != nullptr) p.bloom = colour(*bloom);
      out.plants.push_back(std::move(p));
      if (rule.bears) boughs.push_back({at.x, ground + s * 0.7, at.z, s * 0.3});
      if (spec.vines && spec.vines->on == rule.kind) rocks.push_back({at.x, ground + s * 0.3, at.z, s * 0.62});
    }
  }
  void cover() {
    if (!out.spec.cover) return;
    const BiomeCover& c = *out.spec.cover;
    const double half = out.half, level = out.level, seed = out.options.seed;
    flora::ScatterSpec o;
    o.bounds = {-half, -half, half, half};
    o.spacing = 1 / std::sqrt(c.per1 * out.options.thick);
    o.seed = static_cast<std::int32_t>(js::to_uint32(seed) ^ 0x51edu);
    o.limit = 12000;
    o.density = [&](double x, double z) { return has(c.on, materialAt(x, z)) && heightAt(x, z) > level + 0.02 ? 1 : 0; };
    const std::optional<Names> tints = c.tints;
    for (const flora::ScatterPoint& p : flora::scatter(o)) {
      FloraPlacement f;
      f.x = p.x;
      f.y = heightAt(p.x, p.z) - 0.01;
      f.z = p.z;
      f.kind = flora::pick_weighted(c.kinds, p.roll).value_or(c.kinds[0].first);
      f.variant = std::floor(p.roll2 * 4);
      f.scale = c.size[0] + (c.size[1] - c.size[0]) * p.roll2;
      f.yaw = p.roll2 * 6.28;
      const std::string& tint = *pick(tints, p.roll);
      f.tint = colour(tint);
      const std::string* bloom = pick(c.blooms, p.roll2);
      f.bloom = colour(bloom != nullptr ? *bloom : tint);
      f.ground = normalAt(p.x, p.z);
      out.cover.push_back(std::move(f));
    }
  }
  void vines() {
    if (!out.spec.vines || rocks.empty()) return;
    const double size = out.options.size, seed = out.options.seed;
    const std::size_t count = std::min(rocks.size(), static_cast<std::size_t>(std::ceil(out.spec.vines->per100 * (size * size) / 100)));
    for (std::size_t i = 0; i < count; i += 1) {
      const Rock rock = rocks[i];
      const flora::Surface round = [rock](double x, double y, double z) { return dhypot(x - rock.x, y - rock.y, z - rock.z) - rock.r; };
      for (int k = 0; k < 3; k += 1) {
        const double a = static_cast<double>(i) * 1.7 + k * 2.1;
        flora::CrawlOptions c;
        c.start = {rock.x + jsmath::cos(a) * rock.r, heightAt(rock.x, rock.z), rock.z + jsmath::sin(a) * rock.r};
        c.steps = static_cast<int>(std::ceil(rock.r * 28));
        c.step = 0.07;
        c.seed = seed + static_cast<double>(i) * 13 + k;
        c.gap = 0.03;
        out.vines.push_back(flora::crawl(round, c));
      }
    }
  }
};

std::vector<BiomePart> biome_parts(const BiomeSpec& spec, const BiomeOptions& options) {
  std::vector<BiomePart> out;
  const auto add = [&](const std::string& layer, const std::string& name, int index) { out.push_back({static_cast<int>(out.size()), layer, name, index}); };
  for (int i = 0; i < static_cast<int>(spec.ground.size()); i += 1) add("ground", "ground." + spec.ground[i].name, i);
  const bool shelled = std::any_of(spec.ground.begin(), spec.ground.end(), [](const GroundLayer& l) { return l.shell.has_value(); });
  if (options.layers > 0 && shelled) add("shells", "shells", 0);
  if (spec.trees)
    for (int i = 0; i < static_cast<int>(spec.trees->size()); i += 1) add("trees", "trees." + (*spec.trees)[i].species, i);
  for (int i = 0; i < static_cast<int>(spec.plants.size()); i += 1) add("plants", "plants." + spec.plants[i].kind + "[" + std::to_string(i) + "]", i);
  if (spec.cover) add("cover", "cover", 0);
  if (spec.vines) add("vines", "vines", 0);
  if (spec.water) add("water", "water", 0);
  return out;
}

BiomeSteps::BiomeSteps(BiomeSpec spec, BiomeOptions options) : land_(std::make_unique<Land>()) {
  BiomeComposition& o = land_->out;
  o.spec = std::move(spec);
  o.options = std::move(options);
  o.side = static_cast<int>(std::ceil(o.options.size / o.options.cell));
  o.cell = o.options.cell;
  o.half = (o.side * o.cell) / 2;
  o.level = o.spec.water ? o.spec.water->level : -kInf;
  o.parts = biome_parts(o.spec, o.options);
  total_ = 1 + static_cast<int>(o.spec.ground.size()) + (o.spec.trees ? static_cast<int>(o.spec.trees->size()) : 0) + static_cast<int>(o.spec.plants.size()) + 2;
}

BiomeSteps::~BiomeSteps() = default;

bool BiomeSteps::step() {
  if (at_ >= total_) return false;
  Land& land = *land_;
  const BiomeSpec& spec = land.out.spec;
  int i = at_;
  at_ += 1;
  const int grounds = static_cast<int>(spec.ground.size()), trees = spec.trees ? static_cast<int>(spec.trees->size()) : 0, plants = static_cast<int>(spec.plants.size());
  if (i == 0) {
    land.relief();
  } else if ((i -= 1) < grounds) {
    land.paint(i);
  } else if ((i -= grounds) < trees) {
    land.tree(i);
  } else if ((i -= trees) < plants) {
    land.plant(i);
    land.out.ruleEnds.push_back(static_cast<std::uint32_t>(land.out.plants.size()));
  } else if (i == plants) {
    land.cover();
  } else {
    land.vines();
  }
  return at_ < total_;
}

double BiomeSteps::progress() const { return static_cast<double>(at_) / total_; }

BiomeComposition BiomeSteps::finish() {
  while (at_ < total_) step();
  return std::move(land_->out);
}

BiomeComposition compose_biome(const BiomeSpec& spec, const BiomeOptions& options) { return BiomeSteps(spec, options).finish(); }

BiomeComposition BiomeSteps::alone(const BiomeSpec& spec, const BiomeOptions& options, int id) {
  BiomeSteps steps(spec, options);
  Land& land = *steps.land_;
  BiomeComposition& out = land.out;
  const BiomePart part = out.parts.at(id);
  out.only = id;
  land.relief();
  const int grounds = static_cast<int>(spec.ground.size());
  for (int i = 0; i < grounds; i += 1) land.paint(i);
  if (part.layer == "trees") {
    land.tree(part.index);
  } else if (part.layer == "plants") {
    const PlantRule& rule = spec.plants[part.index];
    if (rule.hangFrom.value_or(0) != 0 && !rule.on) {
      if (spec.trees)
        for (int i = 0; i < static_cast<int>(spec.trees->size()); i += 1) land.tree(i);
      // Boughs are all it takes from what came before it, and only bearing rules leave any.
      for (int i = 0; i < part.index; i += 1)
        if (spec.plants[i].bears) land.plant(i);
      out.plants.clear();
      out.trees.clear();
    }
    land.plant(part.index);
  } else if (part.layer == "cover") {
    land.cover();
  } else if (part.layer == "vines") {
    for (int i = 0; i < static_cast<int>(spec.plants.size()); i += 1)
      if (spec.plants[i].kind == spec.vines->on) land.plant(i);
    out.plants.clear();
    land.vines();
  }
  return std::move(out);
}

std::shared_ptr<const BiomeComposition> shared_biome(std::string_view id, const BiomeOptions& options) {
  if (options.treeHeight) return std::make_shared<const BiomeComposition>(compose_biome(biome_spec(id), options));
  static std::mutex lock;
  static std::map<std::string, std::weak_ptr<const BiomeComposition>> held;
  PlainWriter key;
  key.text(id);
  key.value(std::array<double, 7>{options.size, options.cell, options.seed, options.detail, options.thick, options.reach, options.layers});
  key.value<std::uint8_t>(options.shadows ? 1 : 0);
  const Bytes bytes = key.take();
  const std::string text(bytes.begin(), bytes.end());
  const std::lock_guard guard(lock);
  std::shared_ptr<const BiomeComposition> had = held[text].lock();
  if (had != nullptr) return had;
  auto made = std::make_shared<const BiomeComposition>(compose_biome(biome_spec(id), options));
  held[text] = made;
  return made;
}

// ---- plain bytes

namespace {

template <class T, class Write>
void write_optional(PlainWriter& w, const std::optional<T>& v, Write write) {
  w.value<std::uint8_t>(v ? 1 : 0);
  if (v) write(*v);
}
template <class T, class Read>
std::optional<T> read_optional(PlainReader& r, Read read) {
  if (r.value<std::uint8_t>() == 0) return std::nullopt;
  return read();
}
void write_number(PlainWriter& w, const std::optional<double>& v) {
  write_optional(w, v, [&](double x) { w.value(x); });
}
std::optional<double> read_number(PlainReader& r) {
  return read_optional<double>(r, [&] { return r.value<double>(); });
}
void write_range(PlainWriter& w, const std::optional<Range>& v) {
  write_optional(w, v, [&](const Range& x) { w.value(x); });
}
std::optional<Range> read_range(PlainReader& r) {
  return read_optional<Range>(r, [&] { return r.value<Range>(); });
}
void write_names(PlainWriter& w, const Names& names) {
  w.value<std::uint64_t>(names.size());
  for (const std::string& n : names) w.text(n);
}
Names read_names(PlainReader& r) {
  Names out(static_cast<std::size_t>(r.value<std::uint64_t>()));
  for (std::string& n : out) n = r.text();
  return out;
}
void write_opt_names(PlainWriter& w, const std::optional<Names>& v) {
  write_optional(w, v, [&](const Names& x) { write_names(w, x); });
}
std::optional<Names> read_opt_names(PlainReader& r) {
  return read_optional<Names>(r, [&] { return read_names(r); });
}
void write_text(PlainWriter& w, const std::optional<std::string>& v) {
  write_optional(w, v, [&](const std::string& x) { w.text(x); });
}
std::optional<std::string> read_text(PlainReader& r) {
  return read_optional<std::string>(r, [&] { return r.text(); });
}
void write_colour(PlainWriter& w, const Color& c) { w.value(std::array<double, 3>{c.r, c.g, c.b}); }
Color read_colour(PlainReader& r) {
  const auto v = r.value<std::array<double, 3>>();
  Color c;
  c.r = v[0];
  c.g = v[1];
  c.b = v[2];
  return c;
}

void write_spec(PlainWriter& w, const BiomeSpec& s) {
  w.text(s.id);
  w.text(s.label);
  w.value(std::array<double, 4>{s.temperature, s.rain, s.relief.amp, s.relief.scale});
  w.text(s.relief.kind);
  write_optional(w, s.water, [&](const BiomeWater& x) {
    w.value(x.level);
    w.text(x.color);
    write_number(w, x.clarity);
  });
  w.value<std::uint64_t>(s.ground.size());
  for (const GroundLayer& l : s.ground) {
    w.text(l.name);
    for (const std::string& c : l.ramp) w.text(c);
    write_text(w, l.pattern);
    write_number(w, l.scale);
    write_optional(w, l.when, [&](const GroundRule& x) {
      write_range(w, x.height);
      write_range(w, x.slope);
      write_range(w, x.shore);
      write_range(w, x.patches);
    });
    write_optional(w, l.shell, [&](const GroundShell& x) {
      w.text(x.kind);
      write_number(w, x.scale);
      write_number(w, x.height);
      write_number(w, x.give);
    });
  }
  write_number(w, s.depth);
  w.value<std::uint64_t>(s.plants.size());
  for (const PlantRule& p : s.plants) {
    w.text(p.kind);
    w.value(p.per100);
    w.value(p.size);
    write_number(w, p.wide);
    write_opt_names(w, p.on);
    write_range(w, p.height);
    write_number(w, p.slope);
    write_text(w, p.water);
    write_number(w, p.stand);
    write_opt_names(w, p.tints);
    write_opt_names(w, p.blooms);
    write_number(w, p.hangFrom);
    w.value<std::uint8_t>(p.bears ? 1 : 0);
  }
  write_optional(w, s.cover, [&](const BiomeCover& x) {
    w.value<std::uint64_t>(x.kinds.size());
    for (const auto& [k, weight] : x.kinds) {
      w.text(k);
      w.value(weight);
    }
    w.value(x.per1);
    write_names(w, x.on);
    w.value(x.size);
    write_names(w, x.tints);
    write_opt_names(w, x.blooms);
  });
  write_optional(w, s.vines, [&](const BiomeVines& x) {
    w.value(x.per100);
    w.text(x.on);
    w.text(x.tint);
    write_text(w, x.bloom);
  });
  write_optional(w, s.trees, [&](const std::vector<TreeRule>& x) {
    w.value<std::uint64_t>(x.size());
    for (const TreeRule& t : x) {
      w.text(t.species);
      w.value(t.per100);
      write_opt_names(w, t.on);
    }
  });
  w.text(s.light.sun);
  w.value(s.light.power);
  w.text(s.light.sky);
  w.text(s.light.earth);
  w.text(s.light.fog);
  w.value(s.light.haze);
  w.value(s.wind);
}

BiomeSpec read_spec(PlainReader& r) {
  BiomeSpec s;
  s.id = r.text();
  s.label = r.text();
  const auto n = r.value<std::array<double, 4>>();
  s.temperature = n[0];
  s.rain = n[1];
  s.relief.amp = n[2];
  s.relief.scale = n[3];
  s.relief.kind = r.text();
  s.water = read_optional<BiomeWater>(r, [&] {
    BiomeWater x;
    x.level = r.value<double>();
    x.color = r.text();
    x.clarity = read_number(r);
    return x;
  });
  s.ground.resize(static_cast<std::size_t>(r.value<std::uint64_t>()));
  for (GroundLayer& l : s.ground) {
    l.name = r.text();
    for (std::string& c : l.ramp) c = r.text();
    l.pattern = read_text(r);
    l.scale = read_number(r);
    l.when = read_optional<GroundRule>(r, [&] {
      GroundRule x;
      x.height = read_range(r);
      x.slope = read_range(r);
      x.shore = read_range(r);
      x.patches = read_range(r);
      return x;
    });
    l.shell = read_optional<GroundShell>(r, [&] {
      GroundShell x;
      x.kind = r.text();
      x.scale = read_number(r);
      x.height = read_number(r);
      x.give = read_number(r);
      return x;
    });
  }
  s.depth = read_number(r);
  s.plants.resize(static_cast<std::size_t>(r.value<std::uint64_t>()));
  for (PlantRule& p : s.plants) {
    p.kind = r.text();
    p.per100 = r.value<double>();
    p.size = r.value<Range>();
    p.wide = read_number(r);
    p.on = read_opt_names(r);
    p.height = read_range(r);
    p.slope = read_number(r);
    p.water = read_text(r);
    p.stand = read_number(r);
    p.tints = read_opt_names(r);
    p.blooms = read_opt_names(r);
    p.hangFrom = read_number(r);
    p.bears = r.value<std::uint8_t>() != 0;
  }
  s.cover = read_optional<BiomeCover>(r, [&] {
    BiomeCover x;
    x.kinds.resize(static_cast<std::size_t>(r.value<std::uint64_t>()));
    for (auto& [k, weight] : x.kinds) {
      k = r.text();
      weight = r.value<double>();
    }
    x.per1 = r.value<double>();
    x.on = read_names(r);
    x.size = r.value<Range>();
    x.tints = read_names(r);
    x.blooms = read_opt_names(r);
    return x;
  });
  s.vines = read_optional<BiomeVines>(r, [&] {
    BiomeVines x;
    x.per100 = r.value<double>();
    x.on = r.text();
    x.tint = r.text();
    x.bloom = read_text(r);
    return x;
  });
  s.trees = read_optional<std::vector<TreeRule>>(r, [&] {
    std::vector<TreeRule> x(static_cast<std::size_t>(r.value<std::uint64_t>()));
    for (TreeRule& t : x) {
      t.species = r.text();
      t.per100 = r.value<double>();
      t.on = read_opt_names(r);
    }
    return x;
  });
  s.light.sun = r.text();
  s.light.power = r.value<double>();
  s.light.sky = r.text();
  s.light.earth = r.text();
  s.light.fog = r.text();
  s.light.haze = r.value<Range>();
  s.wind = r.value<double>();
  return s;
}

}  // namespace

Bytes save_biome(const BiomeComposition& c) {
  PlainWriter w;
  write_spec(w, c.spec);
  const BiomeOptions& o = c.options;
  w.value(std::array<double, 7>{o.size, o.cell, o.seed, o.detail, o.thick, o.reach, o.layers});
  w.value<std::uint8_t>(o.shadows ? 1 : 0);
  w.value<std::int32_t>(c.side);
  w.value<std::int32_t>(c.only);
  w.value(std::array<double, 3>{c.cell, c.half, c.level});
  w.array(c.heights);
  w.array(c.cells);
  w.value<std::uint64_t>(c.trees.size());
  for (const TreePlace& t : c.trees) {
    w.text(t.species);
    w.value(std::array<double, 5>{t.x, t.y, t.z, t.scale, t.yaw});
  }
  w.value<std::uint64_t>(c.plants.size());
  for (const PlantPlacement& p : c.plants) {
    w.text(p.kind);
    w.value(std::array<double, 8>{p.x, p.y, p.z, p.variant, p.size, p.wide, p.yaw, p.tilt});
    write_colour(w, p.tint);
    write_optional(w, p.bloom, [&](const Color& x) { write_colour(w, x); });
  }
  w.array(c.ruleEnds);
  w.value<std::uint64_t>(c.cover.size());
  for (const FloraPlacement& f : c.cover) {
    w.text(f.kind);
    w.value(std::array<double, 6>{f.x, f.y, f.z, f.variant, f.scale, f.yaw});
    write_colour(w, f.tint);
    write_optional(w, f.bloom, [&](const Color& x) { write_colour(w, x); });
    w.value(f.ground);
  }
  w.value<std::uint64_t>(c.vines.size());
  for (const auto& path : c.vines) w.array(path);
  return w.take();
}

BiomeComposition load_biome(std::span<const std::uint8_t> bytes) {
  PlainReader r(bytes);
  BiomeComposition c;
  c.spec = read_spec(r);
  const auto n = r.value<std::array<double, 7>>();
  BiomeOptions& o = c.options;
  o.size = n[0];
  o.cell = n[1];
  o.seed = n[2];
  o.detail = n[3];
  o.thick = n[4];
  o.reach = n[5];
  o.layers = n[6];
  o.shadows = r.value<std::uint8_t>() != 0;
  c.side = r.value<std::int32_t>();
  c.only = r.value<std::int32_t>();
  const auto m = r.value<std::array<double, 3>>();
  c.cell = m[0];
  c.half = m[1];
  c.level = m[2];
  c.heights = r.array<float>();
  c.cells = r.array<std::uint8_t>();
  c.trees.resize(static_cast<std::size_t>(r.value<std::uint64_t>()));
  for (TreePlace& t : c.trees) {
    t.species = r.text();
    const auto v = r.value<std::array<double, 5>>();
    t.x = v[0];
    t.y = v[1];
    t.z = v[2];
    t.scale = v[3];
    t.yaw = v[4];
  }
  c.plants.resize(static_cast<std::size_t>(r.value<std::uint64_t>()));
  for (PlantPlacement& p : c.plants) {
    p.kind = r.text();
    const auto v = r.value<std::array<double, 8>>();
    p.x = v[0];
    p.y = v[1];
    p.z = v[2];
    p.variant = v[3];
    p.size = v[4];
    p.wide = v[5];
    p.yaw = v[6];
    p.tilt = v[7];
    p.tint = read_colour(r);
    p.bloom = read_optional<Color>(r, [&] { return read_colour(r); });
  }
  c.ruleEnds = r.array<std::uint32_t>();
  c.cover.resize(static_cast<std::size_t>(r.value<std::uint64_t>()));
  for (FloraPlacement& f : c.cover) {
    f.kind = r.text();
    const auto v = r.value<std::array<double, 6>>();
    f.x = v[0];
    f.y = v[1];
    f.z = v[2];
    f.variant = v[3];
    f.scale = v[4];
    f.yaw = v[5];
    f.tint = read_colour(r);
    f.bloom = read_optional<Color>(r, [&] { return read_colour(r); });
    f.ground = r.value<std::array<double, 3>>();
  }
  c.vines.resize(static_cast<std::size_t>(r.value<std::uint64_t>()));
  for (auto& path : c.vines) path = r.array<V3>();
  c.parts = biome_parts(c.spec, c.options);
  return c;
}

}  // namespace keel::biome
