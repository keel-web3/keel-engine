// packages/terrain/src/tileset.ts: a creator's atlas driving the ground, quantised into one ramp.
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <unordered_map>

#include "keel/js_math.hpp"
#include "keel/terrain_ground.hpp"

namespace keel::terrain {
namespace {
using Px = std::array<int, 4>;
using Tile = std::vector<Px>;
double luma(const RGB& c) { return 0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2]; }
int colour_key(const Px& c) { return (c[0] << 16) | (c[1] << 8) | c[2]; }
int colour_key(const RGB& c) { return (c[0] << 16) | (c[1] << 8) | c[2]; }
}  // namespace

std::array<int, 2> a2_quarter(int q, bool edge_v, bool edge_h, bool diag) {
  struct Row {
    std::array<int, 2> outer, v_edge, h_edge, inner, centre;
  };
  static constexpr std::array<Row, 4> T{{
      {{0, 2}, {2, 2}, {0, 4}, {2, 0}, {2, 4}},
      {{3, 2}, {1, 2}, {3, 4}, {3, 0}, {1, 4}},
      {{0, 5}, {2, 5}, {0, 3}, {2, 1}, {2, 3}},
      {{3, 5}, {1, 5}, {3, 3}, {3, 1}, {1, 3}},
  }};
  const Row& t = T[static_cast<std::size_t>(q)];
  if (!edge_v && !edge_h) return t.outer;
  if (!edge_v && edge_h) return t.v_edge;
  if (edge_v && !edge_h) return t.h_edge;
  return diag ? t.centre : t.inner;
}

int wang_index(int mask) {
  const auto on = [&](int a, int b, int c) { return (mask & (1 << a)) != 0 && (mask & (1 << b)) != 0 && (mask & (1 << c)) != 0; };
  return (on(0, 1, 2) ? 1 : 0) | (on(2, 3, 4) ? 2 : 0) | (on(4, 5, 6) ? 4 : 0) | (on(6, 7, 0) ? 8 : 0);
}

Tileset import_tileset(const TilesetImage& image, const TilesetRules& rules) {
  const int T = rules.tile;
  if (T < 2 || T % 2) throw std::out_of_range("A tileset's tile size is an even number of pixels.");
  const auto px = [&](int x, int y) -> Px {
    if (x < 0 || y < 0 || x >= image.width || y >= image.height) throw std::out_of_range("Tileset " + rules.id + ": pixel " + std::to_string(x) + "," + std::to_string(y) + " is outside the " + std::to_string(image.width) + " x " + std::to_string(image.height) + " image.");
    const auto o = static_cast<std::size_t>(y * image.width + x) * 4;
    return {image.rgba[o], image.rgba[o + 1], image.rgba[o + 2], image.rgba[o + 3]};
  };
  const auto cut = [&](int tx, int ty) {
    Tile out;
    for (int y = 0; y < T; y += 1)
      for (int x = 0; x < T; x += 1) out.push_back(px(tx * T + x, ty * T + y));
    return out;
  };
  const auto& blobs = blob47();
  std::vector<std::pair<std::string, std::vector<Tile>>> raw;
  for (const TilesetMaterial& m : rules.materials) {
    std::vector<Tile> list;
    for (int v = 0; v < std::max(1, m.variants.value_or(1)); v += 1) {
      if (rules.layout == TilesetLayout::blob47) {
        const int bx = m.at[0] + v * 8;
        for (int i = 0; i < 47; i += 1) list.push_back(cut(bx + (i % 8), m.at[1] + i / 8));
      } else if (rules.layout == TilesetLayout::wang16) {
        const int bx = m.at[0] + v * 4;
        std::vector<Tile> wang;
        for (int c = 0; c < 16; c += 1) wang.push_back(cut(bx + (c % 4), m.at[1] + c / 4));
        for (int i = 0; i < 47; i += 1) list.push_back(wang[static_cast<std::size_t>(wang_index(blobs[static_cast<std::size_t>(i)]))]);
      } else {
        const int H = T / 2, bx = (m.at[0] + v * 2) * T, by = m.at[1] * T;
        for (int i = 0; i < 47; i += 1) {
          const int mask = blobs[static_cast<std::size_t>(i)];
          const bool N = mask & 1, NE = mask & 2, E = mask & 4, SE = mask & 8, S = mask & 16, SW = mask & 32, W = mask & 64, NW = mask & 128;
          const std::array<std::array<int, 2>, 4> quads{a2_quarter(0, N, W, NW), a2_quarter(1, N, E, NE), a2_quarter(2, S, W, SW), a2_quarter(3, S, E, SE)};
          Tile tile;
          for (int y = 0; y < T; y += 1)
            for (int x = 0; x < T; x += 1) {
              const auto [mx, my] = quads[static_cast<std::size_t>((y >= H ? 2 : 0) + (x >= H ? 1 : 0))];
              tile.push_back(px(bx + mx * H + (x % H), by + my * H + (y % H)));
            }
          list.push_back(std::move(tile));
        }
      }
    }
    const auto it = std::find_if(raw.begin(), raw.end(), [&](const auto& r) { return r.first == m.type; });
    if (it != raw.end()) it->second = std::move(list);
    else raw.emplace_back(m.type, std::move(list));
  }
  std::unordered_map<int, RGB> seen;
  for (const auto& [type, list] : raw)
    for (const Tile& tile : list)
      for (const Px& p : tile)
        if (p[3] >= 128) seen[colour_key(p)] = {p[0], p[1], p[2]};
  Tileset ts;
  for (const auto& row : seen) ts.colours.push_back(row.second);
  std::sort(ts.colours.begin(), ts.colours.end(), [](const RGB& a, const RGB& b) {
    const double la = luma(a), lb = luma(b);
    return la != lb ? la < lb : colour_key(a) < colour_key(b);
  });
  if (ts.colours.size() > 4096) throw std::out_of_range("Tileset " + rules.id + ": " + std::to_string(ts.colours.size()) + " colours; pixel art keeps it under 4096.");
  std::unordered_map<int, int> index;
  for (std::size_t i = 0; i < ts.colours.size(); i += 1) index[colour_key(ts.colours[i])] = static_cast<int>(i);
  const std::uint16_t clear = ts.colours.size() > 255 ? 65535 : 255;
  for (const auto& [type, list] : raw) {
    auto& tiles = ts.tiles_[type];
    for (const Tile& tile : list) {
      std::vector<std::uint16_t> out(tile.size());
      for (std::size_t n = 0; n < tile.size(); n += 1) out[n] = tile[n][3] < 128 ? clear : static_cast<std::uint16_t>(index[colour_key(tile[n])]);
      tiles.push_back(std::move(out));
    }
  }
  ts.rules = rules;
  ts.tile = T;
  ts.ramp = "tileset:" + rules.id;
  for (const TilesetMaterial& m : rules.materials) ts.materials.push_back(m.type);
  return ts;
}

const std::vector<std::vector<std::uint16_t>>* Tileset::tiles_of(std::string_view type) const {
  const auto it = tiles_.find(type);
  return it == tiles_.end() ? nullptr : &it->second;
}
std::span<const std::uint16_t> Tileset::tile_for(std::string_view type, int mask, int variant) const {
  const auto* list = tiles_of(type);
  if (!list) return {};
  const int v = std::abs(variant) % std::max(1, static_cast<int>(list->size()) / 47);
  const auto at = static_cast<std::size_t>(v * 47 + blob_index(mask));
  return at < list->size() ? std::span<const std::uint16_t>((*list)[at]) : std::span<const std::uint16_t>{};
}

GroundPalette tileset_palette(const GroundPalette& base, const Tileset& ts) {
  GroundPalette p = base;
  p.ramps[ts.ramp] = {static_cast<int>(p.colours.size()), static_cast<int>(ts.colours.size())};
  p.colours.insert(p.colours.end(), ts.colours.begin(), ts.colours.end());
  p.key = base.key + "+" + ts.ramp + "." + std::to_string(ts.colours.size());
  return p;
}

GroundPainter tileset_painter(std::shared_ptr<const Tileset> ts, const Terrain& t, std::array<int, 2> origin) {
  auto masks = std::make_shared<std::vector<std::int16_t>>(static_cast<std::size_t>(t.width * t.depth), std::int16_t{-1});
  const auto mask_of = [&t, masks](int k) {
    const auto uk = static_cast<std::size_t>(k);
    int m = (*masks)[uk];
    if (m >= 0) return m;
    const int i = k % t.width, j = (k - i) / t.width, ty = t.type[uk];
    m = 0;
    for (std::size_t d = 0; d < 8; d += 1) {
      const int ni = i + kDx8[d], nj = j + kDz8[d];
      if (!t.inside(ni, nj)) {
        m |= 1 << d;
        continue;
      }
      const auto n = static_cast<std::size_t>(t.index(ni, nj));
      if (t.type[n] == ty && t.height[n] == t.height[uk]) m |= 1 << d;
    }
    (*masks)[uk] = static_cast<std::int16_t>(m);
    return m;
  };
  return [ts = std::move(ts), &t, origin, mask_of](const TexelInfo& texel) -> std::optional<PaintAnswer> {
    if (texel.kind != TexelKind::top || texel.tile < 0 || std::find(ts->materials.begin(), ts->materials.end(), texel.material) == ts->materials.end()) return std::nullopt;
    const int k = texel.tile, i = k % t.width, j = (k - i) / t.width;
    const double u = texel.x / t.tile_size - (i + origin[0]), v = texel.z / t.tile_size - (j + origin[1]);
    const int T = ts->tile;
    const int x = static_cast<int>(js::max(0, js::min(T - 1, std::floor(u * T)))), y = static_cast<int>(js::max(0, js::min(T - 1, std::floor((1 - v) * T))));
    const int variant = ((i + origin[0]) * 7 + (j + origin[1]) * 13) & 3;
    const auto tile = ts->tile_for(texel.material, mask_of(k), variant);
    if (tile.empty()) return std::nullopt;
    const int p = tile[static_cast<std::size_t>(y * T + x)];
    if (p == 255 || p == 65535) return std::nullopt;
    const int len = static_cast<int>(ts->colours.size());
    return PaintAnswer{ts->ramp, len > 1 ? static_cast<double>(p) / (len - 1) : 0};
  };
}

GroundStyle tileset_style(std::shared_ptr<const Tileset> ts, const Terrain& t, std::array<int, 2> origin) {
  GroundStyle s;
  s.name = GroundStyleName::custom;
  s.id = "tileset." + ts->rules.id;
  s.screen = 0;
  s.dither = 0;
  s.outline = 2;
  s.paint = tileset_painter(std::move(ts), t, origin);
  return s;
}

}  // namespace keel::terrain
