// packages/terrain/src/autotile.ts.
#include <algorithm>
#include <cmath>
#include <set>
#include <stdexcept>

#include "keel/noise.hpp"
#include "keel/plain.hpp"
#include "keel/terrain_autotile.hpp"
#include "keel/terrain_cliffs.hpp"

namespace keel::terrain {
namespace {

std::array<int, 47> make_blob47() {
  std::set<int> seen;
  for (int m = 0; m < 256; m += 1) seen.insert(reduce_blob(m));
  std::array<int, 47> out{};
  std::copy(seen.begin(), seen.end(), out.begin());
  return out;
}

std::set<int> ids_of(const Terrain& t, const std::vector<std::string>& names) {
  std::set<int> out;
  for (const std::string& n : names)
    if (t.types->has(n)) out.insert(t.types->id(n));
  return out;
}

class Compiled {
 public:
  Compiled(const Terrain& t, const AutoRule& rule) : t_(t), rule_(rule), self_types_(ids_of(t, rule.self_types)), other_types_(ids_of(t, rule.other_types)), road_(t.types->has("road") ? t.types->id("road") : -1) {
    bridges_ = other_types_.count(road_) != 0;
    for (const TerrainType& ty : t.types->list()) priority_.push_back(ty.priority);
  }
  bool self(std::size_t k) const {
    switch (rule_.self) {
      case TileClass::list: return self_types_.count(t_.type[k]) != 0 && depth(k) == 0;
      case TileClass::land: return depth(k) == 0;
      case TileClass::water: return depth(k) > 0;
      case TileClass::shallow: return depth(k) == 1;
      case TileClass::deep: return depth(k) >= 2;
      default: return true;
    }
  }
  bool other(std::size_t k, std::size_t n, int i, int j, int ni, int nj, int d) const {
    switch (rule_.other) {
      case Relation::list: return (other_types_.count(t_.type[n]) != 0 && depth(n) == 0) || (bridges_ && (t_.flags[n] & kBridge) != 0);
      case Relation::water: return depth(n) > 0;
      case Relation::land: return depth(n) == 0;
      case Relation::shallow: return depth(n) == 1;
      case Relation::deep: return depth(n) >= 2;
      case Relation::same: return t_.type[k] == t_.type[n];
      case Relation::higher: return level_toward(ni, nj, (d + 4) & 7) > level_toward(i, j, d);
      case Relation::lower: return level_toward(ni, nj, (d + 4) & 7) < level_toward(i, j, d);
      default: return depth(n) == 0 && t_.height[n] == t_.height[k] && !((t_.flags[n] | t_.flags[k]) & kRamp) && priority_[t_.type[n]] > priority_[t_.type[k]];
    }
  }
  const AutoRule& rule() const { return rule_; }

 private:
  int depth(std::size_t k) const {
    const int w = t_.water[k];
    return w == kWaterNone ? 0 : std::max(0, w - t_.height[k]);
  }
  // The top's level at the shared edge (dir8: an edge's two corners; a corner's one).
  int level_toward(int i, int j, int d) const {
    if (d & 1) {
      const auto e = edge_levels(t_, i, j, (d - 1) >> 1), f = edge_levels(t_, i, j, ((d + 1) & 7) >> 1);
      return std::max({e[0], e[1], f[0], f[1]});
    }
    const auto e = edge_levels(t_, i, j, d >> 1);
    return std::max(e[0], e[1]);
  }
  const Terrain& t_;
  const AutoRule& rule_;
  std::set<int> self_types_, other_types_;
  int road_;
  bool bridges_ = false;
  std::vector<double> priority_;
};

}  // namespace

std::span<const AutoRule> autotile_rules() {
  static const std::vector<AutoRule> rules = {
      {"overlay", AutoShape::blob47, TileClass::land, Relation::overlay, {}, {}, false},
      {"shore", AutoShape::blob47, TileClass::land, Relation::water, {}, {}, false},
      {"foam", AutoShape::blob47, TileClass::water, Relation::land, {}, {}, false},
      {"deep", AutoShape::blob47, TileClass::deep, Relation::shallow, {}, {}, false},
      {"cliff", AutoShape::blob47, TileClass::any, Relation::lower, {}, {}, false},
      {"road", AutoShape::cardinal16, TileClass::list, Relation::list, {"road"}, {"road"}, false},
      {"path", AutoShape::cardinal16, TileClass::list, Relation::list, {"path"}, {"path", "road"}, false},
  };
  return rules;
}

int reduce_blob(int mask) {
  int m = mask & 0x55;
  for (int c = 1; c < 8; c += 2) {
    const int a = (c + 7) & 7, b = (c + 1) & 7;
    if ((mask & (1 << c)) && (mask & (1 << a)) && (mask & (1 << b))) m |= 1 << c;
  }
  return m;
}
const std::array<int, 47>& blob47() {
  static const std::array<int, 47> list = make_blob47();
  return list;
}
int blob_index(int mask) {
  const auto& list = blob47();
  return static_cast<int>(std::lower_bound(list.begin(), list.end(), reduce_blob(mask & 255)) - list.begin());
}
int cardinal_index(int mask) { return (mask & 1) | ((mask >> 1) & 2) | ((mask >> 2) & 4) | ((mask >> 3) & 8); }

int AutoTiles::rule(std::string_view name) const {
  for (std::size_t r = 0; r < rules.size(); r += 1)
    if (rules[r].name == name) return static_cast<int>(r);
  return -1;
}
AutoAt AutoTiles::at(int i, int j, int r) const {
  const auto k = static_cast<std::size_t>(j * width + i), ri = static_cast<std::size_t>(r);
  const int mask = masks.at(ri)[k];
  return {mask, rules[ri].shape == AutoShape::blob47 ? blob_index(mask) : cardinal_index(mask), variant[k], applies[ri][k] == 1};
}
AutoAt AutoTiles::at(int i, int j, std::string_view name) const {
  const int r = rule(name);
  if (r < 0) throw std::range_error("No auto-tile rule \"" + std::string(name) + "\".");
  return at(i, j, r);
}

AutoTiles auto_tile(const Terrain& t, const AutoOptions& options) {
  AutoTiles out;
  const auto rules = options.rules.empty() ? autotile_rules() : options.rules;
  const auto n = static_cast<std::size_t>(t.width) * static_cast<std::size_t>(t.depth);
  out.rules.assign(rules.begin(), rules.end());
  out.masks.assign(rules.size(), std::vector<std::uint8_t>(n));
  out.applies.assign(rules.size(), std::vector<std::uint8_t>(n));
  out.overlay.assign(n, 255);
  out.variant.assign(n, 0);
  out.width = t.width;
  auto_tile_into(t, out, options);
  return out;
}

void auto_tile_into(const Terrain& t, AutoTiles& out, const AutoOptions& options) {
  std::vector<Compiled> compiled;
  compiled.reserve(out.rules.size());
  for (const AutoRule& r : out.rules) compiled.emplace_back(t, r);
  int overlay_rule = -1;
  for (std::size_t r = 0; r < out.rules.size() && overlay_rule < 0; r += 1)
    if (out.rules[r].other == Relation::overlay) overlay_rule = static_cast<int>(r);
  std::vector<double> pr;
  for (const TerrainType& ty : t.types->list()) pr.push_back(ty.priority);
  const auto rect = options.rect.value_or(std::array<int, 4>{0, 0, t.width, t.depth});
  const int i0 = std::max(0, rect[0]), j0 = std::max(0, rect[1]), i1 = std::min(t.width, rect[2]), j1 = std::min(t.depth, rect[3]);
  const auto neighbour_type = [&](int i, int j, int d) { return static_cast<int>(t.type[static_cast<std::size_t>(t.index(i + kDx8[static_cast<std::size_t>(d)], j + kDz8[static_cast<std::size_t>(d)]))]); };
  for (int j = j0; j < j1; j += 1)
    for (int i = i0; i < i1; i += 1) {
      const auto k = static_cast<std::size_t>(t.index(i, j));
      out.variant[k] = static_cast<std::uint8_t>(std::floor(hash2(i, j, options.seed + 0x5eed) * 4));
      for (std::size_t r = 0; r < compiled.size(); r += 1) {
        const Compiled& c = compiled[r];
        if (!c.self(k)) {
          out.masks[r][k] = 0;
          out.applies[r][k] = 0;
          continue;
        }
        out.applies[r][k] = 1;
        int mask = 0;
        const bool cardinal = c.rule().shape == AutoShape::cardinal16;
        for (int d = 0; d < 8; d += cardinal ? 2 : 1) {
          const int ni = i + kDx8[static_cast<std::size_t>(d)], nj = j + kDz8[static_cast<std::size_t>(d)];
          const bool hit = t.inside(ni, nj) ? c.other(k, static_cast<std::size_t>(t.index(ni, nj)), i, j, ni, nj, d) : c.rule().edges;
          if (hit) mask |= 1 << d;
        }
        if (static_cast<int>(r) == overlay_rule && mask) {
          // (The overlay is ONE type: the highest priority among the neighbours that count; the mask keeps only its tiles.)
          int best = -1;
          for (int d = 0; d < 8; d += 1)
            if (mask & (1 << d)) {
              const int ty = neighbour_type(i, j, d);
              const auto a = static_cast<std::size_t>(ty), b = static_cast<std::size_t>(best);
              if (best < 0 || pr[a] > pr[b] || (pr[a] == pr[b] && ty < best)) best = ty;
            }
          int m = 0;
          for (int d = 0; d < 8; d += 1)
            if ((mask & (1 << d)) && neighbour_type(i, j, d) == best) m |= 1 << d;
          mask = m;
          out.overlay[k] = static_cast<std::uint8_t>(best);
        } else if (static_cast<int>(r) == overlay_rule) {
          out.overlay[k] = 255;
        }
        out.masks[r][k] = static_cast<std::uint8_t>(mask);
      }
    }
}

std::vector<std::uint8_t> save_auto(const AutoTiles& a) {
  PlainWriter w;
  w.value(static_cast<std::int32_t>(a.width));
  w.value(static_cast<std::uint32_t>(a.masks.size()));
  for (std::size_t r = 0; r < a.masks.size(); r += 1) {
    w.array(a.masks[r]);
    w.array(a.applies[r]);
  }
  w.array(a.overlay);
  w.array(a.variant);
  return w.take();
}

AutoTiles load_auto(std::span<const std::uint8_t> bytes, std::span<const AutoRule> rules) {
  PlainReader r(bytes);
  AutoTiles a;
  const auto names = rules.empty() ? autotile_rules() : rules;
  a.rules.assign(names.begin(), names.end());
  a.width = r.value<std::int32_t>();
  const auto n = r.value<std::uint32_t>();
  if (n != a.rules.size()) throw std::runtime_error("saved auto-tiles have another rule count");
  for (std::uint32_t q = 0; q < n; q += 1) {
    a.masks.push_back(r.array<std::uint8_t>());
    a.applies.push_back(r.array<std::uint8_t>());
  }
  a.overlay = r.array<std::uint8_t>();
  a.variant = r.array<std::uint8_t>();
  return a;
}

}  // namespace keel::terrain
