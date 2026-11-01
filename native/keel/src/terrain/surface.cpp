// packages/terrain/src/surface.ts: how tile materials meet, per texel, anchored to the world.
#include <algorithm>
#include <cmath>
#include <limits>
#include <mutex>
#include <stdexcept>

#include "keel/colour.hpp"
#include "keel/jsmath.hpp"
#include "keel/js_math.hpp"
#include "keel/js_number.hpp"
#include "keel/json.hpp"
#include "keel/noise.hpp"
#include "keel/terrain_palette.hpp"

namespace keel::terrain {
namespace {
constexpr double kInf = std::numeric_limits<double>::infinity();
int wrap32(std::int64_t v) { return static_cast<int>(static_cast<std::uint32_t>(v)); }
using js::number_text;
std::string opt_number(const std::optional<double>& v) { return v ? number_text(*v) : "null"; }

// JSON.stringify of a plain record: undefined fields left out.
struct Fields {
  std::string text = "{";
  bool first = true;
  void raw(std::string_view name, const std::string& v) {
    text += (first ? "\"" : ",\"") + std::string(name) + "\":" + v;
    first = false;
  }
  void num(std::string_view name, const std::optional<double>& v) {
    if (v) raw(name, number_text(*v));
  }
  std::string end() { return text + "}"; }
};
std::string tint_json(const Tint& t) {
  Fields f;
  f.num("hue", t.hue);
  f.num("chroma", t.chroma);
  f.num("light", t.light);
  return f.end();
}
std::string biome_json(const SurfaceBiome& b) {
  Fields f;
  f.raw("name", json::quote(b.name));
  if (b.tint) f.raw("tint", tint_json(*b.tint));
  if (b.colours) {
    Fields c;
    for (const auto& [name, own] : *b.colours) {
      Fields e;
      if (own.L) e.raw("L", "[" + number_text((*own.L)[0]) + "," + number_text((*own.L)[1]) + "]");
      e.num("C", own.C);
      e.num("h", own.h);
      c.text += (c.first ? "" : ",") + json::quote(name) + ":" + e.end();
      c.first = false;
    }
    f.raw("colours", c.end());
  }
  if (b.decals) {
    Fields d;
    for (const auto& [kind, v] : *b.decals) d.num(name_of(kind), v);
    f.raw("decals", d.end());
  }
  if (b.petals) {
    std::string list = "[";
    for (std::size_t n = 0; n < b.petals->size(); n += 1) list += (n ? "," : "") + number_text((*b.petals)[n]);
    f.raw("petals", list + "]");
  }
  return f.end();
}

bool vegetation(TextureKind t) { return t == TextureKind::grass || t == TextureKind::moss || t == TextureKind::litter; }

Materials merged(const GroundPaletteOptions& o) {
  Materials all = ground_materials();
  if (o.materials)
    for (const auto& row : *o.materials) {
      const auto it = std::find_if(all.begin(), all.end(), [&](const auto& x) { return x.first == row.first; });
      if (it != all.end()) it->second = row.second;
      else all.push_back(row);
    }
  return all;
}

constexpr std::array<double, kDecalKinds> decals(double tufts, double flowers, double pebbles, double cracks, double leaves, double bones) { return {tufts, flowers, pebbles, cracks, leaves, bones}; }

using Mark = std::array<int, 3>;
using Shape = std::vector<Mark>;
const std::array<std::vector<Shape>, kDecalKinds>& shapes() {
  static const std::array<std::vector<Shape>, kDecalKinds> list{{
      {{{0, 0, 2}, {0, -1, 1}, {-1, 0, 2}}, {{0, 0, 2}, {0, -1, 1}, {1, -1, 1}, {-1, 0, 2}}, {{0, 0, 1}, {0, -1, 1}, {1, 0, 2}}},
      {{{0, 0, 1}, {0, 1, 3}}, {{0, 0, 1}, {-1, 0, 2}, {1, 0, 2}, {0, -1, 2}, {0, 1, 2}}, {{0, 0, 2}, {1, -1, 2}, {0, 1, 3}}},
      {{{0, 0, 1}, {1, 0, 2}}, {{0, 0, 1}, {0, 1, 2}, {1, 1, 2}}, {{0, 0, 2}}},
      {{}},
      {{{0, 0, 1}}, {{0, 0, 1}, {1, 0, 2}}, {{0, 0, 2}, {-1, 1, 1}}},
      {{{0, 0, 1}, {1, 0, 1}, {2, -1, 1}, {-1, 1, 1}}, {{0, 0, 1}, {0, -1, 2}, {1, 1, 1}}},
  }};
  return list;
}
constexpr std::array<int, 16> kBayer4{0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
double bayer4(double gx, double gy) {
  const int x = static_cast<int>(static_cast<std::int64_t>(gx)), y = static_cast<int>(static_cast<std::int64_t>(gy));
  return (kBayer4[static_cast<std::size_t>((y & 3) * 4 + (x & 3))] + 0.5) / 16;
}
}  // namespace

std::string_view name_of(DecalKind kind) {
  static constexpr std::array<std::string_view, kDecalKinds> names{"tufts", "flowers", "pebbles", "cracks", "leaves", "bones"};
  return names[static_cast<std::size_t>(kind)];
}

const SurfaceSeason& season(std::string_view name) {
  static const std::array<SurfaceSeason, 4> list{{
      {"spring", 6, 1.12, 1.04, std::nullopt, 1.2},
      {"summer", std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt},
      {"autumn", -50, 0.95, 0.98, std::nullopt, 0.5},
      {"winter", 40, 0.35, 1.1, 0.62, 0},
  }};
  for (const SurfaceSeason& s : list)
    if (s.name == name) return s;
  throw std::out_of_range("No season \"" + std::string(name) + "\".");
}

std::string surface_key(const GroundSurface& s) {
  std::string text = "[[";
  for (std::size_t n = 0; n < s.biomes.size(); n += 1) text += (n ? "," : "") + biome_json(s.biomes[n]);
  Fields b;
  b.num("jitter", s.blend.jitter);
  b.num("precedence", s.blend.precedence);
  b.num("dither", s.blend.dither);
  b.num("warp", s.blend.warp);
  b.num("rim", s.blend.rim);
  b.num("biomeJitter", s.blend.biome_jitter);
  b.num("biomeDither", s.blend.biome_dither);
  Fields m;
  m.num("size", s.macro.size);
  m.num("amount", s.macro.amount);
  m.num("lush", s.macro.lush);
  text += "]," + b.end() + "," + m.end() + "," + opt_number(s.ao) + "," + opt_number(s.ao_reach) + "," + opt_number(s.height_shade) + "," + (s.decals.value_or(true) ? "true" : "false") + "," + number_text(s.variants.value_or(4)) + "]";
  return "sf" + hash_text(text);
}
GroundSurface ground_surface(GroundSurface spec) {
  spec.key = surface_key(spec);
  return spec;
}

std::uint32_t hash_biome(const Terrain& t, std::span<const std::uint8_t> biome, int i0, int j0, int i1, int j1, std::span<const std::uint8_t> light) {
  if (biome.empty() && light.empty()) return 0;
  std::uint32_t h = 0x811c9dc5u;
  for (int j = std::max(0, j0); j < std::min(t.depth, j1); j += 1)
    for (int i = std::max(0, i0); i < std::min(t.width, i1); i += 1) {
      const auto k = static_cast<std::size_t>(j * t.width + i);
      h = (h ^ (biome.empty() ? 0u : biome[k])) * 0x01000193u;
      if (!light.empty()) h = (h ^ light[k]) * 0x01000193u;
    }
  return h;
}

GroundPalette surface_palette(const TerrainTable& types, std::span<const SurfaceBiome> biomes, const SurfacePaletteOptions& o) {
  GroundPaletteOptions bo = o;
  bo.materials = merged(o);
  GroundPalette p = ground_palette(types, bo);
  const int n = o.ramp_length;
  const SurfaceSeason sn = o.season ? *o.season : season("summer");
  const auto add = [&](const std::string& name, const std::vector<RGB>& list) {
    p.ramps[name] = {static_cast<int>(p.colours.size()), static_cast<int>(list.size())};
    p.colours.insert(p.colours.end(), list.begin(), list.end());
  };
  const double fr = sn.frost.value_or(0);
  for (std::size_t bi = 0; bi < biomes.size(); bi += 1) {
    const SurfaceBiome& b = biomes[bi];
    const std::string at = std::to_string(bi);
    const Tint own_tint = b.tint.value_or(Tint{});
    const RampTint tint{own_tint.hue.value_or(0), own_tint.chroma.value_or(1), own_tint.light.value_or(1)};
    for (const TerrainType& ty : types.list()) {
      PartColour own;
      if (b.colours)
        for (const auto& [name, c] : *b.colours)
          if (name == ty.name) own = c;
      const RampColour c{own.L.value_or(ty.colour.L), own.C.value_or(ty.colour.C), own.h.value_or(ty.colour.h)};
      RampTint t = ty.glow != 0 ? RampTint{tint.hue, tint.chroma, 1} : tint;
      RampColour col = c;
      const bool veg = vegetation(ty.texture);
      if (veg) {
        t = {t.hue + sn.hue.value_or(0), t.chroma * sn.chroma.value_or(1), t.light * sn.light.value_or(1)};
        if (fr != 0) col = {{c.L[0] + (0.6 - c.L[0]) * fr, c.L[1] + (0.97 - c.L[1]) * fr}, c.C * (1 - fr * 0.8), c.h + (225 - c.h) * fr * 0.5};
      }
      add(ty.name + "@" + at, ground_ramp(n, col, t));
      add(ty.name + "@" + at + "+", ground_ramp(n, {{col.L[0] + 0.02, js::min(0.98, col.L[1] + 0.03)}, col.C * 1.12, col.h + (veg ? 10 : 6)}, t));
    }
    const std::vector<double> petals = b.petals.value_or(std::vector<double>{350, 52, 280});
    for (std::size_t q = 0; q < 3; q += 1) add("petal@" + at + "." + std::to_string(q), ground_ramp(5, {{0.5, 0.95}, 0.16 * sn.bloom.value_or(1), petals[q % petals.size()]}, {}));
  }
  add("leaf.fall", ground_ramp(5, {{0.35, 0.78}, 0.14, 50}, {}));
  add("bone", ground_ramp(4, {{0.55, 0.93}, 0.025, 80}, {}));
  p.key = surface_layout_key(types, biomes, o);
  return p;
}

std::string surface_layout_key(const TerrainTable& types, std::span<const SurfaceBiome> biomes, const GroundPaletteOptions& o) {
  std::string text = "[[";
  bool first = true;
  for (const TerrainType& t : types.list()) {
    text += (first ? "" : ",") + json::quote(t.name);
    first = false;
  }
  text += "]," + number_text(static_cast<double>(biomes.size())) + "," + number_text(o.ramp_length) + ",[";
  first = true;
  for (const auto& [name, c] : merged(o)) {
    (void)c;
    text += (first ? "" : ",") + json::quote(name);
    first = false;
  }
  return "sl" + hash_text(text + "]]");
}

GroundPalette season_palette(const TerrainTable& types, std::span<const SurfaceBiome> biomes, const SurfaceSeason& sn, const GroundPaletteOptions& o) {
  SurfacePaletteOptions s;
  static_cast<GroundPaletteOptions&>(s) = o;
  s.season = sn;
  return surface_palette(types, biomes, s);
}

std::shared_ptr<const GroundPalette> shared_surface_palette(const std::shared_ptr<const TerrainTable>& types, std::span<const SurfaceBiome> biomes, const SurfacePaletteOptions& o) {
  // (By the table's pointer and everything else that makes a colour: the season, tints and materials are not in the layout key.)
  GroundSurface s;
  s.biomes.assign(biomes.begin(), biomes.end());
  std::string key = std::to_string(reinterpret_cast<std::uintptr_t>(types.get())) + "|" + surface_key(s) + "|" + number_text(o.ramp_length) + tint_json(o.biome) + opt_number(o.water_hue) + opt_number(o.water_chroma);
  if (o.materials)
    for (const auto& [name, c] : *o.materials) key += "|" + name + number_text(c.L[0]) + "," + number_text(c.L[1]) + "," + number_text(c.C) + "," + number_text(c.h);
  if (o.season) key += "|" + o.season->name + opt_number(o.season->hue) + opt_number(o.season->chroma) + opt_number(o.season->light) + opt_number(o.season->frost) + opt_number(o.season->bloom);
  static std::mutex lock;
  static std::map<std::string, std::weak_ptr<const GroundPalette>> held;
  const std::lock_guard<std::mutex> guard(lock);
  std::shared_ptr<const GroundPalette> p = held[key].lock();
  if (!p) {
    p = std::make_shared<const GroundPalette>(surface_palette(*types, biomes, o));
    held[key] = p;
  }
  return p;
}

int tile_variant(int i, int j, int seed, int n, const std::vector<double>* weights) {
  const auto draw = [&](int a, int b, int salt) {
    const double r = hash2(a, b, wrap32(static_cast<std::int64_t>(seed) + 0x7a11 + salt));
    if (!weights) return std::min(n - 1, static_cast<int>(std::floor(r * n)));
    const auto weight = [&](int v) { return static_cast<std::size_t>(v) < weights->size() ? (*weights)[static_cast<std::size_t>(v)] : 1.0; };
    double total = 0;
    for (int v = 0; v < n; v += 1) total += weight(v);
    double x = r * total;
    for (int v = 0; v < n; v += 1) {
      x -= weight(v);
      if (x < 0) return v;
    }
    return n - 1;
  };
  if (n <= 1) return 0;
  if (!weights) {
    const auto step = [&](int x, int s) { return n >= 4 ? x + 2 * (hash2(x, 0, s) < 0.5 ? 0 : 1) : x; };
    return (((step(i, wrap32(static_cast<std::int64_t>(seed) + 0x7a12)) + step(j, wrap32(static_cast<std::int64_t>(seed) + 0x7a13)) + static_cast<int>(std::floor(hash2(0, 0, seed) * n))) % n) + n) % n;
  }
  const int v0 = draw(i, j, 0);
  return v0 == draw(i - 1, j, 0) || v0 == draw(i, j - 1, 0) ? draw(i, j, 1) : v0;
}

const TextureTrait& texture_trait(TextureKind kind) {
  using V = std::string_view;
  static const std::array<TextureTrait, 20> list{{
      {2.1, 2, 0, 1.1, decals(0.5, 0.1, 0, 0, 0, 0), false, std::nullopt},
      {1.2, 2, 0, 0.9, decals(0, 0, 0.28, 0, 0, 0), false, std::nullopt},
      {0.55, 2, 0, 0.8, decals(0, 0, 0.05, 0, 0, 0), false, std::nullopt},
      {0.9, 1, 0.6, 1, decals(0, 0, 0.14, 1, 0, 0), false, std::nullopt},
      {0.7, 2, 0, 0.9, decals(0, 0, 0.03, 0, 0, 0), false, std::nullopt},
      {1.4, 1, 0.8, 1, decals(0, 0, 0, 0, 0, 0), false, std::nullopt},
      {0.8, 2, 0, 0.8, decals(0, 0, 0, 0, 0, 0), false, std::nullopt},
      {1.1, 2, 0, 0.9, decals(0, 0, 0.22, 0, 0, 0), false, std::nullopt},
      {0.9, 2, 0, 0.8, decals(0, 0, 0.08, 0, 0, 0), false, std::nullopt},
      {2, 1, 1, 0, decals(0, 0, 0, 0, 0, 0), true, V("path")},
      {1.3, 2, 0, 0.8, decals(0, 0, 0.22, 0, 0, 0), false, std::nullopt},
      {0.8, 1, 0.4, 0.8, decals(0, 0, 0, 0.7, 0, 0), false, std::nullopt},
      {1, 1, 0, 0.6, decals(0, 0, 0, 0, 0, 0), false, std::nullopt},
      {1.6, 1, 1, 0.8, decals(0, 0, 0.05, 0.7, 0, 0.02), false, std::nullopt},
      {1.8, 2, 0.2, 0.9, decals(0, 0, 0.75, 0, 0, 0), false, std::nullopt},
      {1.6, 2, 0, 1.1, decals(0.3, 0, 0, 0, 0, 0), false, std::nullopt},
      {1, 2, 0, 0.8, decals(0, 0, 0.05, 1.6, 0, 0), false, std::nullopt},
      {1.5, 2, 0, 1, decals(0.08, 0, 0.05, 0, 0.65, 0), false, std::nullopt},
      {1.6, 1, 1, 0.6, decals(0, 0, 0, 0.4, 0, 0), false, std::nullopt},
      {1.9, 2, 0, 1.2, decals(0, 0, 0.18, 0, 0, 0), false, std::nullopt},
  }};
  return list[static_cast<std::size_t>(kind)];
}

struct SurfaceShader::Impl {
  const Terrain& t;
  const GroundSurface& S;
  const GroundPalette& pal;
  int oi, oj, seed;
  double k, ts;
  std::function<double(TextureKind, double, double, double)> texture;
  std::function<int(int, int)> top_of;
  int nT, nB;
  bool has_biome, has_light;
  double jitter, precedence, per_px, band, warp, rim, rim_w, b_jitter, b_band, macro_f, macro_amt, lush, ao_s, ao_r, h_shade;
  bool decals_on;
  int n_var, sd;
  std::vector<const TextureTrait*> trait;
  std::vector<double> prio, glow;
  std::vector<char> crisp;
  std::vector<int> wear;
  std::vector<Ramp> ramp_tb;
  Ramp leaf_fall{}, bone{};
  std::vector<std::array<double, kDecalKinds>> decal_scale;  // missing kinds 1
  std::array<int, 4> m_id{}, b_id{};
  std::array<double, 4> m_w{}, b_w{};
  int lat_i = 0, lat_j = 0;
  double lat_x = 0, lat_z = 0, margin = kInf;
  int runner = -1;
  std::vector<std::int8_t> variant_of;
  int cw;
  std::vector<std::uint8_t> corner_b, corner_done;
  std::vector<float> corner_w, cum;
  std::vector<std::int16_t> ao_bits;
  std::vector<std::uint8_t> ao_up;

  explicit Impl(SurfaceShaderInput&& in)
      : t(*in.terrain), S(*in.surface), pal(*in.palette), oi(in.origin[0]), oj(in.origin[1]), seed(in.seed), k(in.k), ts(t.tile_size), texture(std::move(in.texture)), top_of(std::move(in.top_of)) {
    const auto& types = t.types->list();
    nT = static_cast<int>(types.size());
    nB = std::max(1, static_cast<int>(S.biomes.size()));
    has_biome = !S.biome.empty();
    has_light = !S.light.empty();
    const SurfaceBlend& blend = S.blend;
    jitter = blend.jitter.value_or(0.34);
    precedence = blend.precedence.value_or(0.09);
    per_px = 1 / (ts * k);
    band = blend.dither.value_or(1) * per_px;
    warp = blend.warp.value_or(0.42);
    rim = blend.rim.value_or(0.16);
    rim_w = 1.6 * per_px;
    b_jitter = blend.biome_jitter.value_or(0.8);
    b_band = blend.biome_dither.value_or(4) * per_px;
    macro_f = 1 / S.macro.size.value_or(55);
    macro_amt = S.macro.amount.value_or(0.2);
    lush = S.macro.lush.value_or(0.3);
    ao_s = S.ao.value_or(0.3);
    ao_r = S.ao_reach.value_or(0.3);
    h_shade = S.height_shade.value_or(0.022);
    decals_on = S.decals.value_or(true);
    n_var = std::max(1, S.variants.value_or(4));
    sd = wrap32(static_cast<std::int64_t>(seed) * 7919 + 101);
    for (const TerrainType& ty : types) {
      const TextureTrait& tr = texture_trait(ty.texture);
      trait.push_back(&tr);
      prio.push_back(ty.priority);
      crisp.push_back(tr.crisp ? 1 : 0);
      wear.push_back(tr.wear && t.types->has(*tr.wear) ? t.types->id(*tr.wear) : ty.id);
      glow.push_back(ty.glow);
    }
    const auto fallback = [&](const std::string& name) {
      const Ramp* r = pal.find(name);
      return r ? *r : pal.ramp("stone");
    };
    ramp_tb.resize(static_cast<std::size_t>(nB * nT * 2));
    for (int b = 0; b < nB; b += 1)
      for (int ty = 0; ty < nT; ty += 1) {
        const std::string& name = types[static_cast<std::size_t>(ty)].name;
        const std::string at = name + "@" + std::to_string(b);
        const Ramp* r0 = pal.find(at);
        const Ramp* r1 = pal.find(at + "+");
        ramp_tb[static_cast<std::size_t>((b * nT + ty) * 2)] = r0 ? *r0 : fallback(name);
        ramp_tb[static_cast<std::size_t>((b * nT + ty) * 2 + 1)] = r1 ? *r1 : fallback(name);
      }
    leaf_fall = fallback("leaf.fall");
    bone = fallback("bone");
    for (const SurfaceBiome& b : S.biomes) {
      std::array<double, kDecalKinds> row;
      row.fill(1);
      if (b.decals)
        for (const auto& [kind, v] : *b.decals) row[static_cast<std::size_t>(kind)] = v;
      decal_scale.push_back(row);
    }
    variant_of.assign(static_cast<std::size_t>(t.width * t.depth), -1);
    cw = t.width + 1;
    if (has_biome) {
      corner_b.assign(static_cast<std::size_t>(cw * (t.depth + 1) * 3), 255);
      corner_w.assign(static_cast<std::size_t>(cw * (t.depth + 1) * 3), 0);
      corner_done.assign(static_cast<std::size_t>(cw * (t.depth + 1)), 0);
    }
    cum.assign(static_cast<std::size_t>(nT * nB * kDecalKinds), 0);
    for (int b = 0; b < nB; b += 1)
      for (int ty = 0; ty < nT; ty += 1) {
        double acc = 0;
        for (int d = 0; d < kDecalKinds; d += 1) {
          if (static_cast<DecalKind>(d) != DecalKind::cracks) acc += trait[static_cast<std::size_t>(ty)]->decals[static_cast<std::size_t>(d)] * scale_of(b, d) * 0.5;
          cum[static_cast<std::size_t>((b * nT + ty) * kDecalKinds + d)] = static_cast<float>(acc);
        }
      }
    ao_bits.assign(static_cast<std::size_t>(t.width * t.depth), -1);
    ao_up.assign(static_cast<std::size_t>(t.width * t.depth * 4), 0);
  }
  double scale_of(int b, int d) const { return static_cast<std::size_t>(b) < decal_scale.size() ? decal_scale[static_cast<std::size_t>(b)][static_cast<std::size_t>(d)] : 1.0; }
  double edge_noise(int ty, double x, double z) const {
    const TextureTrait& tr = *trait[static_cast<std::size_t>(ty)];
    const int s = wrap32(static_cast<std::int64_t>(sd) + ty * 131);
    if (tr.blocky >= 1) {
      const double c = 0.5 * tr.freq;
      return hash2(std::floor(x * c), std::floor(z * c), s);
    }
    const double n = tr.octaves > 1 ? fbm2(x * tr.freq, z * tr.freq, s, tr.octaves) : vnoise2(x * tr.freq, z * tr.freq, s);
    if (tr.blocky == 0) return n;
    const double c = tr.freq;
    return n * (1 - tr.blocky) + hash2(std::floor(x * c), std::floor(z * c), wrap32(static_cast<std::int64_t>(s) + 7)) * tr.blocky;
  }
  int sa(int offset) const { return wrap32(static_cast<std::int64_t>(sd) + offset); }
  bool inside(int i, int j) const { return i >= 0 && j >= 0 && i < t.width && j < t.depth; }
  bool ramp_at(int k0) const { return (t.flags[static_cast<std::size_t>(k0)] & kRamp) != 0; }
  bool joins(int a, int b) const { return t.height[static_cast<std::size_t>(a)] == t.height[static_cast<std::size_t>(b)] && !ramp_at(a) && !ramp_at(b); }

  int corner(double x, double z, int kk) {
    const double wf = 0.2 / ts * 2;
    const double fx = x / ts - oi - 0.5 + (warp != 0 ? (vnoise2(x * wf, z * wf, sa(3)) - 0.5) * 2 * warp : 0);
    const double fz = z / ts - oj - 0.5 + (warp != 0 ? (vnoise2(x * wf + 17.3, z * wf, sa(4)) - 0.5) * 2 * warp : 0);
    const double fa = std::floor(fx), fb = std::floor(fz), ax = fx - fa, az = fz - fb;
    const int ia = static_cast<int>(fa), ja = static_cast<int>(fb);
    lat_i = ia;
    lat_j = ja;
    lat_x = ax;
    lat_z = az;
    const int own = t.type[static_cast<std::size_t>(kk)];
    int nm = 0;
    for (int q = 0; q < 4; q += 1) {
      const int ii = ia + (q & 1), jj = ja + (q >> 1);
      const double w0 = ((q & 1) ? ax : 1 - ax) * ((q >> 1) ? az : 1 - az);
      int ty = own;
      double wv = 1;
      if (ii >= 0 && jj >= 0 && ii < t.width && jj < t.depth) {
        const auto n = static_cast<std::size_t>(jj * t.width + ii);
        const auto uk = static_cast<std::size_t>(kk);
        if (static_cast<int>(n) != kk && t.height[n] == t.height[uk] && !((t.flags[n] | t.flags[uk]) & kRamp)) {
          ty = t.type[n];
          if (crisp[static_cast<std::size_t>(ty)]) {
            ty = wear[static_cast<std::size_t>(ty)];
            wv = 1.7;
          }
        }
      }
      const double w = w0 * wv;
      if (nm > 0 && m_id[0] == ty) {
        m_w[0] = m_w[0] + w;
        continue;
      }
      int m = 1;
      while (m < nm && m_id[static_cast<std::size_t>(m)] != ty) m += 1;
      if (m >= nm) {
        m = nm;
        m_id[static_cast<std::size_t>(m)] = ty;
        m_w[static_cast<std::size_t>(m)] = w;
        nm += 1;
      } else m_w[static_cast<std::size_t>(m)] = m_w[static_cast<std::size_t>(m)] + w;
    }
    return nm;
  }
  int choose_material(int kk, double x, double z, double gx, double gy, int nm) {
    const int own = t.type[static_cast<std::size_t>(kk)];
    if (crisp[static_cast<std::size_t>(own)] || nm == 1) {
      margin = kInf;
      runner = -1;
      return nm == 1 && !crisp[static_cast<std::size_t>(own)] ? m_id[0] : own;
    }
    int top = 0;
    for (int m = 1; m < nm; m += 1)
      if (prio[static_cast<std::size_t>(m_id[static_cast<std::size_t>(m)])] > prio[static_cast<std::size_t>(m_id[static_cast<std::size_t>(top)])]) top = m;
    const int top_id = m_id[static_cast<std::size_t>(top)];
    margin = kInf;
    runner = -1;
    int b1 = -1, b2 = -1;
    double s1 = -kInf, s2 = -kInf;
    for (int m = 0; m < nm; m += 1) {
      const int id = m_id[static_cast<std::size_t>(m)];
      const double s = m_w[static_cast<std::size_t>(m)] + jitter * trait[static_cast<std::size_t>(id)]->amp * (edge_noise(id, x, z) - 0.5) + (id == top_id ? precedence : 0);
      if (s > s1) {
        b2 = b1;
        s2 = s1;
        b1 = m;
        s1 = s;
      } else if (s > s2) {
        b2 = m;
        s2 = s;
      }
    }
    margin = s1 - s2;
    runner = b2 >= 0 ? m_id[static_cast<std::size_t>(b2)] : -1;
    if (band > 0 && b2 >= 0 && s1 - s2 < band && bayer4(gx, gy) < 0.5 * (1 - (s1 - s2) / band)) {
      runner = m_id[static_cast<std::size_t>(b1)];
      return m_id[static_cast<std::size_t>(b2)];
    }
    return m_id[static_cast<std::size_t>(b1)];
  }
  int tile_var(int i, int j) {
    const auto q = static_cast<std::size_t>(j * t.width + i);
    int v = variant_of[q];
    if (v < 0) {
      v = tile_variant(i + oi, j + oj, sd, n_var);
      variant_of[q] = static_cast<std::int8_t>(v);
    }
    return v;
  }
  int corner_of(int ci, int cj) {
    constexpr int R = 2;
    const int q = cj * cw + ci;
    if (corner_done[static_cast<std::size_t>(q)]) return q;
    corner_done[static_cast<std::size_t>(q)] = 1;
    std::vector<int> ids;
    std::vector<double> ws;
    double total = 0;
    for (int jj = cj - R; jj < cj + R; jj += 1)
      for (int ii = ci - R; ii < ci + R; ii += 1) {
        const int a = std::max(0, std::min(t.width - 1, ii)), b = std::max(0, std::min(t.depth - 1, jj));
        const int bi = S.biome[static_cast<std::size_t>(b * t.width + a)];
        const double w = (R + 0.5 - std::fabs(ii + 0.5 - ci)) * (R + 0.5 - std::fabs(jj + 0.5 - cj));
        const auto it = std::find(ids.begin(), ids.end(), bi);
        if (it == ids.end()) {
          ids.push_back(bi);
          ws.push_back(w);
        } else ws[static_cast<std::size_t>(it - ids.begin())] += w;
        total += w;
      }
    std::vector<std::size_t> order(ids.size());
    for (std::size_t n = 0; n < order.size(); n += 1) order[n] = n;
    std::stable_sort(order.begin(), order.end(), [&](std::size_t x, std::size_t y) { return ws[y] < ws[x]; });
    if (order.size() > 3) order.resize(3);
    for (std::size_t s0 = 0; s0 < order.size(); s0 += 1) {
      corner_b[static_cast<std::size_t>(q) * 3 + s0] = static_cast<std::uint8_t>(ids[order[s0]]);
      corner_w[static_cast<std::size_t>(q) * 3 + s0] = static_cast<float>(ws[order[s0]] / total);
    }
    return q;
  }
  int choose_biome(double x, double z, double gx, double gy) {
    const double fx = x / ts - oi, fz = z / ts - oj;
    const int ia = static_cast<int>(js::max(0, js::min(t.width - 1, std::floor(fx)))), ja = static_cast<int>(js::max(0, js::min(t.depth - 1, std::floor(fz))));
    const double ax = fx - ia, az = fz - ja;
    int nb = 0;
    for (int q = 0; q < 4; q += 1) {
      const auto c = static_cast<std::size_t>(corner_of(ia + (q & 1), ja + (q >> 1)));
      const double w = ((q & 1) ? ax : 1 - ax) * ((q >> 1) ? az : 1 - az);
      for (std::size_t s0 = 0; s0 < 3; s0 += 1) {
        const int id = corner_b[c * 3 + s0];
        if (id == 255) break;
        int m = 0;
        while (m < nb && b_id[static_cast<std::size_t>(m)] != id) m += 1;
        if (m == nb) {
          b_id[static_cast<std::size_t>(m)] = id;
          b_w[static_cast<std::size_t>(m)] = 0;
          nb += 1;
          if (nb > 3) {
            nb = 3;
            continue;
          }
        }
        b_w[static_cast<std::size_t>(m)] = b_w[static_cast<std::size_t>(m)] + w * static_cast<double>(corner_w[c * 3 + s0]);
      }
    }
    if (nb == 1) return b_id[0];
    const double th = bayer4(gx, gy) * (1 - b_jitter * 0.5) + b_jitter * 0.5 * fbm2(x * 0.35, z * 0.35, sa(900), 2);
    double acc = 0;
    int best = 0;
    for (int m = 1; m < nb; m += 1)
      if (b_w[static_cast<std::size_t>(m)] > b_w[static_cast<std::size_t>(best)]) best = m;
    for (int m = 0; m < nb; m += 1) {
      acc += b_w[static_cast<std::size_t>(m)];
      if (th < acc) return b_w[static_cast<std::size_t>(m)] < b_band ? b_id[static_cast<std::size_t>(best)] : b_id[static_cast<std::size_t>(m)];
    }
    return b_id[static_cast<std::size_t>(best)];
  }
  struct Decal {
    int kind = -1, role = 0, hue = 0;
    double cx = 0, cy = 0;
  };
  Decal decal_at(double gx, double gy, int ty, int b) const {
    Decal d;
    const auto o = static_cast<std::size_t>((b * nT + ty) * kDecalKinds);
    if (cum[o + kDecalKinds - 1] <= 0) return d;
    const double cx = std::floor(gx / kDecalCell), cy = std::floor(gy / kDecalCell);
    const double h = hash2(cx, cy, sa(1300));
    int kind = -1;
    for (int n = 0; n < kDecalKinds; n += 1)
      if (h < static_cast<double>(cum[o + static_cast<std::size_t>(n)])) {
        kind = n;
        break;
      }
    if (kind < 0) return d;
    const double hx = hash2(cx, cy, sa(1301));
    const double px = cx * kDecalCell + 1 + std::floor(hx * (kDecalCell - 3)), py = cy * kDecalCell + 1 + std::floor(std::fmod(hx * 997, 1) * (kDecalCell - 2));
    const double rx = gx - px, ry = gy - py;
    if (rx < -1 || rx > 2 || ry < -1 || ry > 1) return d;
    const auto& list = shapes()[static_cast<std::size_t>(kind)];
    const Shape& shape = list[static_cast<std::size_t>(std::floor(std::fmod(hx * 7919, 1) * static_cast<double>(list.size())))];
    for (const Mark& m : shape)
      if (m[0] == rx && m[1] == ry) {
        d.kind = kind;
        d.role = m[2];
        d.hue = static_cast<int>(std::floor(std::fmod(hx * 104729, 1) * 3));
        d.cx = cx;
        d.cy = cy;
        return d;
      }
    return d;
  }
  int ao_mask(int i, int j) {
    static constexpr std::array<int, 8> DI{0, 1, 0, -1, -1, 1, -1, 1}, DJ{1, 0, -1, 0, -1, -1, 1, 1};
    const auto q = static_cast<std::size_t>(j * t.width + i);
    int m = ao_bits[q];
    if (m >= 0) return m;
    m = 0;
    const int here = top_of(i, j);
    for (std::size_t d = 0; d < 8; d += 1) {
      const int ni = i + DI[d], nj = j + DJ[d];
      if (!inside(ni, nj)) continue;
      const int up = top_of(ni, nj) - here;
      if (up > 0) {
        m |= 1 << d;
        if (d < 4) ao_up[q * 4 + d] = static_cast<std::uint8_t>(std::min(255, up));
      }
    }
    ao_bits[q] = static_cast<std::int16_t>(m);
    return m;
  }
  double ao_of(double e, double up) const { return e < ao_r ? jsmath::pow(1 - e / ao_r, 2) * js::min(1.4, 0.7 + up * 0.3) : 0; }
  double light_at(double x, double z) const {
    if (!has_light) return 1;
    const double fx = x / ts - oi - 0.5, fz = z / ts - oj - 0.5;
    const double fa = std::floor(fx), fb = std::floor(fz), ax = fx - fa, az = fz - fb;
    const int ia = static_cast<int>(fa), ja = static_cast<int>(fb);
    const auto L = [&](int i, int j) { return S.light[static_cast<std::size_t>(std::max(0, std::min(t.depth - 1, j)) * t.width + std::max(0, std::min(t.width - 1, i)))] / 255.0; };
    return (L(ia, ja) * (1 - ax) + L(ia + 1, ja) * ax) * (1 - az) + (L(ia, ja + 1) * (1 - ax) + L(ia + 1, ja + 1) * ax) * az;
  }
  SurfaceTexel& top(int kk, double x, double y, double z, double gx, double gy, double light, SurfaceTexel& out) {
    const int counts = corner(x, z, kk);
    const int ty = choose_material(kk, x, z, gx, gy, counts);
    const double edge_m = margin;
    const int edge_r = runner;
    const int b = has_biome ? choose_biome(x, z, gx, gy) : 0;
    const int i = kk % t.width, j = (kk - i) / t.width;
    const double u = x / ts - oi - i, v = z / ts - oj - j;
    int vr = 0;
    if (n_var > 1) {
      const double th = (bayer4(gx, gy) - 0.5) * 3 * per_px;
      const int qi = lat_i + (lat_x + th >= 0.5 ? 1 : 0), qj = lat_j + (lat_z + th >= 0.5 ? 1 : 0);
      int vi = i, vj = j;
      if (inside(qi, qj)) {
        const int n = qj * t.width + qi;
        if (n != kk && joins(n, kk)) {
          vi = qi;
          vj = qj;
        }
      }
      vr = tile_var(vi, vj);
    }
    const double vx = x + vr * 13.37, vz = z + vr * 7.91;
    const auto uty = static_cast<std::size_t>(ty);
    const TextureKind tex = t.types->list()[uty].texture;
    double tv = 0.12 + light * 0.7 + texture(tex, vx, vz, y) + glow[uty] + (vr - (n_var - 1) / 2.0) * 0.012;
    const double m1 = vnoise2(x * macro_f, z * macro_f, sa(40)) * 0.65 + vnoise2(x * macro_f * 2.3, z * macro_f * 2.3, sa(41)) * 0.35;
    tv += (m1 - 0.5) * macro_amt * 2;
    const double m2 = vnoise2(x * macro_f * 1.6 + 31, z * macro_f * 1.6, sa(42));
    const int variant = m2 + (bayer4(gx, gy) - 0.5) * 0.1 > 1 - lush ? 1 : 0;
    const int h0 = t.height[static_cast<std::size_t>(kk)];
    tv += js::max(-0.12, js::min(0.12, (h0 - 2) * h_shade));
    if (ao_s > 0) {
      const int m = ao_mask(i, j);
      if (m) {
        double ao = 0;
        const double jit = (vnoise2(x * 3.1, z * 3.1, sa(60)) - 0.5) * 0.08;
        const auto up = [&](int n) { return static_cast<double>(ao_up[static_cast<std::size_t>(kk) * 4 + static_cast<std::size_t>(n)]); };
        if (m & 1) ao = js::max(ao, ao_of(1 - v + jit, up(0)));
        if (m & 2) ao = js::max(ao, ao_of(1 - u + jit, up(1)));
        if (m & 4) ao = js::max(ao, ao_of(v + jit, up(2)));
        if (m & 8) ao = js::max(ao, ao_of(u + jit, up(3)));
        if (m & 16) ao = js::max(ao, ao_of(js::max(u, v), 1) * 0.8);
        if (m & 32) ao = js::max(ao, ao_of(js::max(1 - u, v), 1) * 0.8);
        if (m & 64) ao = js::max(ao, ao_of(js::max(u, 1 - v), 1) * 0.8);
        if (m & 128) ao = js::max(ao, ao_of(js::max(1 - u, 1 - v), 1) * 0.8);
        tv -= ao * ao_s;
      }
    }
    if (rim != 0 && edge_r >= 0 && edge_m < rim_w + band) {
      if (prio[uty] > prio[static_cast<std::size_t>(edge_r)]) tv += rim * 0.7;
      else if (prio[uty] < prio[static_cast<std::size_t>(edge_r)]) tv -= rim;
    }
    Ramp r = ramp_tb[static_cast<std::size_t>((b * nT + ty) * 2 + variant)];
    out.exact = false;
    out.decal = -1;
    if (decals_on) {
      const double cr = trait[uty]->decals[static_cast<std::size_t>(DecalKind::cracks)] * scale_of(b, static_cast<int>(DecalKind::cracks));
      if (cr > 0) {
        const double ridge = std::fabs(vnoise2(x * 1.1 + 5, z * 1.1, sa(70)) - 0.5);
        if (ridge < 0.012 * cr && vnoise2(x * 0.3, z * 0.3, sa(71)) > 0.45) tv -= 0.32;
      }
      const Decal d = decal_at(gx, gy, ty, b);
      if (d.role) {
        out.decal = d.kind;
        out.decal_cx = static_cast<int>(d.cx);
        out.decal_cy = static_cast<int>(d.cy);
        const auto kind = static_cast<DecalKind>(d.kind);
        if (kind == DecalKind::tufts) tv += d.role == 1 ? 0.3 : 0.14;
        else if (kind == DecalKind::pebbles) tv += d.role == 1 ? 0.22 : -0.26;
        else if (kind == DecalKind::flowers) {
          if (d.role == 3) tv -= 0.1;
          else {
            const Ramp* p = pal.find("petal@" + std::to_string(b) + "." + std::to_string(d.hue));
            r = p ? *p : pal.find("glass") ? pal.ramp("glass") : pal.ramp("stone");
            tv = d.role == 1 ? 0.95 : 0.62;
            out.exact = true;
          }
        } else if (kind == DecalKind::leaves) {
          r = leaf_fall;
          tv = d.role == 1 ? 0.7 : 0.4;
          out.exact = true;
        } else if (kind == DecalKind::bones) {
          r = bone;
          tv = d.role == 1 ? 0.85 : 0.5;
          out.exact = true;
        }
      }
    }
    if (has_light) {
      const double lt = light_at(x, z);
      tv = tv * (0.25 + 0.75 * lt) - (1 - lt) * 0.18;
    }
    out.base = r[0];
    out.len = r[1];
    out.tv = tv;
    out.material = ty;
    out.biome = b;
    return out;
  }
};

SurfaceShader::SurfaceShader(SurfaceShaderInput input) : impl_(std::make_unique<Impl>(std::move(input))) {}
SurfaceShader::~SurfaceShader() = default;
SurfaceTexel& SurfaceShader::top(int kk, double x, double y, double z, double gx, double gy, double light, SurfaceTexel& out) { return impl_->top(kk, x, y, z, gx, gy, light, out); }
Ramp SurfaceShader::side(int kk, int face_type, double x, double z, double gx, double gy) {
  (void)kk;
  Impl& s = *impl_;
  const int b = s.has_biome ? s.choose_biome(x, z, gx, gy) : 0;
  return s.ramp_tb[static_cast<std::size_t>((b * s.nT + face_type) * 2)];
}
double SurfaceShader::light_at(double x, double z) const { return impl_->light_at(x, z); }
MaterialAt SurfaceShader::material_at(double x, double z, double gx, double gy) {
  Impl& s = *impl_;
  const int i = static_cast<int>(std::floor(x / s.ts)) - s.oi, j = static_cast<int>(std::floor(z / s.ts)) - s.oj;
  if (!s.inside(i, j)) return {-1, -1};
  const int kk = j * s.t.width + i;
  const int counts = s.corner(x, z, kk);
  const int type = s.choose_material(kk, x, z, gx, gy, counts);
  return {type, s.has_biome ? s.choose_biome(x, z, gx, gy) : 0};
}

}  // namespace keel::terrain
