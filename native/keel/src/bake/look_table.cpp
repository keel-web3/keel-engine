// keel/look_table.hpp: @keel-engine/bake looks.ts in the TypeScript's own order of operations. JavaScript's number-to-integer
// conversions are spelled out where the TypeScript leans on them (ToInt32 inside `|` and `<<`, ToUint32 when a row lands in a
// Uint32Array), and its string cache keys become tuples that are equal exactly when the strings are.
#include "keel/look_table.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>

namespace keel {
namespace {

/** ECMAScript ToUint32: truncate toward zero, modulo 2^32 (NaN and infinities: 0). */
std::uint32_t to_uint32(double v) {
  if (!std::isfinite(v)) return 0;
  const double t = std::trunc(v);
  const double m = std::fmod(t, 4294967296.0);
  return static_cast<std::uint32_t>(static_cast<std::int64_t>(m < 0 ? m + 4294967296.0 : m));
}
/** ECMAScript ToInt32. */
std::int32_t to_int32(double v) { return static_cast<std::int32_t>(to_uint32(v)); }

/** A number as a cache key: equal exactly when JavaScript's String(x) is (so -0 is 0, and every NaN is one NaN). */
double key_number(double v) {
  if (v != v) return std::numeric_limits<double>::lowest();
  return v == 0 ? 0.0 : v;
}

constexpr const char* kPatterns[] = {"none", "stripes", "bands", "spots", "checks", "camo", "gradient", "trim", "windows"};
constexpr const char* kScreens[] = {"style", "none", "bayer2", "bayer4", "bayer8", "chunky", "lines", "diagonal", "hatch", "ign", "checker", "weave", "halftone", "coarseDot"};
constexpr const char* kSheens[] = {"none", "side", "top", "glass"};
constexpr const char* kWalls[] = {"none", "brick", "panel", "corrugated", "siding", "stucco", "glass", "stone", "barrier"};
constexpr const char* kFinishes[] = {"matte", "cloth", "leather", "metal", "glow"};
constexpr const char* kRoles[] = {"skin", "fur", "furAlt", "hair", "cloth", "clothAlt", "accent", "dark", "blush", "eye", "primary", "secondary", "trim", "detail", "glow", "metal"};

template <typename E, std::size_t N>
std::optional<E> named(const char* const (&names)[N], std::string_view s) {
  for (std::size_t i = 0; i < N; i++)
    if (s == names[i]) return static_cast<E>(i);
  return std::nullopt;
}

// looks.ts FALLBACK: when a look hasn't got the role a slot wants, the nearest it has (keel/entity's material fallback).
std::optional<LookRole> fallback(LookRole r) {
  using R = LookRole;
  switch (r) {
    case R::fur_alt: return R::fur;
    case R::skin: return R::fur;
    case R::fur: return R::skin;
    case R::cloth_alt: return R::cloth;
    case R::cloth: return R::primary;
    case R::primary: return R::cloth;
    case R::secondary: return R::cloth_alt;
    case R::accent: return R::trim;
    case R::trim: return R::accent;
    case R::detail: return R::dark;
    case R::metal: return R::detail;
    case R::glow: return R::accent;
    case R::hair: return R::dark;
    case R::blush: return R::fur;
    case R::eye: return R::dark;
    case R::dark: return R::eye;
  }
  return std::nullopt;
}

std::optional<LookRole> role_in(const Look& look, LookRole role) {
  std::optional<LookRole> r = role;
  for (int i = 0; i < 6 && r; i++) {
    if (look.roles.count(*r)) return r;
    r = fallback(*r);
  }
  if (!look.order.empty()) return look.order.front();
  return std::nullopt;
}

std::optional<SlotPaint> paint_of(const Look& look, LookRole role) {
  const auto x = role_in(look, role);
  if (!x) return std::nullopt;
  const RoleLook& rl = look.roles.at(*x);
  SlotPaint p;
  p.look = rl;
  auto ink = look.pattern_ink.find(*x);
  if (rl.pattern.kind != PatternKind::none && ink != look.pattern_ink.end())
    if (const auto at = role_in(look, ink->second)) p.ink = look.roles.at(*at);
  return p;
}

}  // namespace

std::optional<PatternKind> pattern_named(std::string_view s) { return named<PatternKind>(kPatterns, s); }
std::optional<PaintScreen> paint_screen_named(std::string_view s) { return named<PaintScreen>(kScreens, s); }
std::optional<PaintSheen> paint_sheen_named(std::string_view s) { return named<PaintSheen>(kSheens, s); }
std::optional<WallMaterial> wall_material_named(std::string_view s) { return named<WallMaterial>(kWalls, s); }
std::optional<LookFinish> look_finish_named(std::string_view s) { return named<LookFinish>(kFinishes, s); }
std::optional<LookRole> look_role_named(std::string_view s) { return named<LookRole>(kRoles, s); }

LayerPaint paint_slots(const Look& look, const std::vector<std::optional<LookRole>>& slot_roles, const Look* worn, int worn_from) {
  LayerPaint out(kLookSlots);
  for (int s = 0; s < kLookSlots; s++) {
    if (static_cast<std::size_t>(s) >= slot_roles.size() || !slot_roles[static_cast<std::size_t>(s)]) continue;
    out[static_cast<std::size_t>(s)] = paint_of(s >= worn_from && worn ? *worn : look, *slot_roles[static_cast<std::size_t>(s)]);
  }
  return out;
}

LayerPaint paint_roles(const Look& look) {
  LayerPaint out(kLookSlots);
  for (LookRole r : look.order) out[static_cast<std::size_t>(r)] = paint_of(look, r);
  return out;
}

std::uint32_t wall_detail_bits(const std::optional<WallDetail>& d) {
  const int m = d ? static_cast<int>(d->material) : 0;
  if (!d || m == 0) return 0;
  auto q = [](const std::optional<double>& v, double dflt) { return static_cast<std::uint32_t>(std::max(0.0, std::min(15.0, js_round(v.value_or(dflt) * 15)))); };
  const double scales[4] = {1, 2, 0.5, 4};
  int scale = 0;
  for (int i = 0; i < 4; i++)
    if (scales[i] == d->scale) {
      scale = i;
      break;
    }
  return static_cast<std::uint32_t>(m) | (q(d->grime, 0.4) << 4) | (q(d->foot, 0.6) << 8) | (d->edge ? 1u << 12 : 0u) | (static_cast<std::uint32_t>(scale) << 13);
}

// ---------------------------------------------------------------- the table

LookTable::LookTable(int ramp_length) : ramp_length_(ramp_length), atlas_(static_cast<std::size_t>(kDecalAtlas) * 16 * 4, 0) {}

LookTable::RampKey LookTable::ramp_key(const RoleLook& r) const {
  // `${hue}/${round(chroma * 100)}/${round(light * 100)}/${round(span * 100)}/${finish}/${len}`
  return {key_number(r.hue), key_number(js_round(r.chroma * 100)), key_number(js_round(r.light * 100)), key_number(js_round(r.span * 100)), static_cast<int>(r.finish), ramp_length_};
}

int LookTable::ramp_of(const RoleLook& r) {
  const RampKey key = ramp_key(r);
  auto it = ramps_.find(key);
  if (it != ramps_.end()) return it->second;
  const int base = static_cast<int>(colours_.size() / 3);
  for (const RGB& c : ramp_colours(RoleRamp{r.hue, r.chroma, r.light, r.span, r.finish}, ramp_length_))
    for (int ch = 0; ch < 3; ch++) colours_.push_back(static_cast<std::uint8_t>(c[static_cast<std::size_t>(ch)]));
  ramps_.emplace(key, base);
  return base;
}

std::array<int, 2> LookTable::decal_of(const Decal& d) {
  // (Kept by content: FNV-1a over the texels, as the TypeScript's key.)
  std::uint32_t h = 0x811c9dc5u;
  for (std::uint8_t b : d.texels) h = (h ^ b) * 0x01000193u;
  const auto key = std::make_tuple(d.width, d.height, h);
  if (auto it = decal_at_.find(key); it != decal_at_.end()) return it->second;
  const int w = std::min(kDecalAtlas, d.width);
  if (shelf_x_ + w > kDecalAtlas) shelf_x_ = 0, shelf_y_ += shelf_h_, shelf_h_ = 0;
  while (shelf_y_ + d.height > atlas_rows_) {
    atlas_.resize(static_cast<std::size_t>(kDecalAtlas) * static_cast<std::size_t>(atlas_rows_) * 2 * 4, 0);
    atlas_rows_ *= 2;
  }
  for (int y = 0; y < d.height; y++)
    std::memcpy(&atlas_[(static_cast<std::size_t>(shelf_y_ + y) * kDecalAtlas + static_cast<std::size_t>(shelf_x_)) * 4],
                &d.texels[static_cast<std::size_t>(y) * static_cast<std::size_t>(d.width) * 4], static_cast<std::size_t>(w) * 4);
  const std::array<int, 2> at{shelf_x_, shelf_y_};
  shelf_x_ += w;
  shelf_h_ = std::max(shelf_h_, d.height);
  decal_at_.emplace(key, at);
  return at;
}

int LookTable::place_of(const SlotDecal& sd) {
  const auto [ax, ay] = decal_of(sd.decal);
  auto q = [](double v) { return static_cast<std::uint32_t>(js_round(std::max(0.0, std::min(1.0, v)) * 65535)); };
  std::uint32_t inks[4];
  for (std::size_t i = 0; i < 4; i++) {
    const RoleLook* r = i < sd.inks.size() ? &sd.inks[i] : !sd.inks.empty() ? &sd.inks[0] : nullptr;
    inks[i] = r ? static_cast<std::uint32_t>(ramp_of(*r)) : 0;
  }
  std::vector<std::uint32_t> row = {static_cast<std::uint32_t>(ax), static_cast<std::uint32_t>(ay), static_cast<std::uint32_t>(std::min(kDecalAtlas, sd.decal.width)),
                                    static_cast<std::uint32_t>(sd.decal.height), q(sd.rect[0]), q(sd.rect[1]), q(sd.rect[2]), q(sd.rect[3]),
                                    inks[0], inks[1], inks[2], inks[3], (sd.flip_u ? 1u : 0u) | (sd.flip_v ? 2u : 0u), 0, 0, 0};
  auto it = places_.find(row);
  if (it != places_.end()) return it->second;
  const int i = static_cast<int>(place_rows_.size() / 16);
  place_rows_.insert(place_rows_.end(), row.begin(), row.end());
  places_.emplace(std::move(row), i);
  return i;
}

int LookTable::paint_of_slot(const SlotPaint& p) {
  const RoleLook& x = p.look;
  const PatternLook& pt = x.pattern;
  const int screen = static_cast<int>(p.screen);
  const int reach = p.dither ? static_cast<int>(js_round(std::max(0.0, std::min(2.0, *p.dither)) * 32)) + 1 : 0;
  const int sheen = static_cast<int>(p.sheen);
  // (A decal's inks take their ramps BEFORE the paint's own: the TypeScript places it first.)
  const int place = p.decal ? place_of(*p.decal) + 1 : 0;
  const int mirror = static_cast<int>(std::max(0.0, std::min(15.0, js_round(p.mirror.value_or(0) * 15))));
  const int body = p.body_space ? 1 : 0;
  const std::uint32_t detail = wall_detail_bits(p.detail);
  const PaintKey key{ramp_key(x), static_cast<int>(pt.kind), key_number(pt.freq), key_number(pt.angle), key_number(pt.width), key_number(pt.shift),
                     p.ink ? std::optional<RampKey>(ramp_key(*p.ink)) : std::nullopt, screen, reach, sheen, place, mirror, body, detail};
  if (auto it = paints_.find(key); it != paints_.end()) return it->second;
  const int i = static_cast<int>(paint_rows_.size() / 8);
  // texel 0: ramp base, ramp length | finish << 8, pattern word, shift + 8; texel 1: ink base, ink length, screen word, flags.
  const std::uint32_t base = static_cast<std::uint32_t>(ramp_of(x));
  const std::uint32_t length = static_cast<std::uint32_t>(to_int32(ramp_length_) | (static_cast<std::int32_t>(x.finish) << 8));
  const std::uint32_t pattern = static_cast<std::uint32_t>(static_cast<std::int32_t>(pt.kind) | (to_int32(pt.freq) << 4) | (to_int32(pt.angle) << 8) | (to_int32(pt.width) << 12) |
                                                           static_cast<std::int32_t>(detail << 16));
  const std::uint32_t ink_base = p.ink ? static_cast<std::uint32_t>(ramp_of(*p.ink)) : 0;
  paint_rows_.insert(paint_rows_.end(), {base, length, pattern, to_uint32(pt.shift + 8), ink_base, p.ink ? static_cast<std::uint32_t>(ramp_length_) : 0u,
                                         static_cast<std::uint32_t>(screen | (reach << 8) | (body << 16) | (mirror << 17)),
                                         static_cast<std::uint32_t>(1 | (sheen << 1) | (place << 4))});
  paints_.emplace(key, i);
  return i;
}

int LookTable::add(const LayerPaint& paint) {
  if (paint.size() > static_cast<std::size_t>(kLookSlots)) throw std::invalid_argument(std::to_string(paint.size()) + " slots: at most 32.");
  std::vector<std::uint32_t> row(kLookSlots, 0);
  for (std::size_t s = 0; s < paint.size(); s++)
    if (paint[s]) row[s] = static_cast<std::uint32_t>(paint_of_slot(*paint[s]) + 1);
  if (auto it = looks_.find(row); it != looks_.end()) return it->second;
  const int index = static_cast<int>(rows_.size());
  rows_.push_back(row);
  looks_.emplace(std::move(row), index);
  version_++;
  return index;
}

int LookTable::ramp(const RoleLook& role) { return ramp_of(role); }

LookTextures::Rgba8 LookTable::palette() const {
  const int n = std::max(1, colours());
  LookTextures::Rgba8 t;
  t.width = n <= kPaletteRow ? n : kPaletteRow;
  t.height = (n + kPaletteRow - 1) / kPaletteRow;
  t.rgba.assign(static_cast<std::size_t>(t.width) * static_cast<std::size_t>(t.height) * 4, 0);
  for (int i = 0; i < colours(); i++) {
    for (int c = 0; c < 3; c++) t.rgba[static_cast<std::size_t>(i * 4 + c)] = colours_[static_cast<std::size_t>(i * 3 + c)];
    t.rgba[static_cast<std::size_t>(i * 4 + 3)] = 255;
  }
  return t;
}

LookTextures::Words LookTable::texture() const {
  LookTextures::Words t;
  t.width = kLooksPerRow * kLookTexels;
  t.height = std::max(1, (count() + kLooksPerRow - 1) / kLooksPerRow);
  t.data.assign(static_cast<std::size_t>(t.width) * static_cast<std::size_t>(t.height) * 4, 0);
  for (int i = 0; i < count(); i++) {
    const std::size_t at = (static_cast<std::size_t>(i / kLooksPerRow) * static_cast<std::size_t>(t.width) + static_cast<std::size_t>(i % kLooksPerRow) * kLookTexels) * 4;
    std::copy(rows_[static_cast<std::size_t>(i)].begin(), rows_[static_cast<std::size_t>(i)].end(), t.data.begin() + static_cast<long>(at));
  }
  return t;
}

LookTextures::Words LookTable::paint_texture() const {
  const int n = std::max(1, paints());
  LookTextures::Words t;
  t.width = kPaintsPerRow * 2;
  t.height = (n + kPaintsPerRow - 1) / kPaintsPerRow;
  t.data.assign(static_cast<std::size_t>(t.width) * static_cast<std::size_t>(t.height) * 4, 0);
  std::copy(paint_rows_.begin(), paint_rows_.end(), t.data.begin());
  return t;
}

LookTextures::Words LookTable::place_texture() const {
  const int n = std::max(1, placements());
  LookTextures::Words t;
  t.width = kPlacesPerRow * 4;
  t.height = (n + kPlacesPerRow - 1) / kPlacesPerRow;
  t.data.assign(static_cast<std::size_t>(t.width) * static_cast<std::size_t>(t.height) * 4, 0);
  std::copy(place_rows_.begin(), place_rows_.end(), t.data.begin());
  return t;
}

LookTextures::Rgba8 LookTable::decal_texture() const {
  LookTextures::Rgba8 t;
  t.width = kDecalAtlas;
  t.height = std::max(1, shelf_y_ + shelf_h_);
  t.rgba.assign(atlas_.begin(), atlas_.begin() + static_cast<long>(static_cast<std::size_t>(kDecalAtlas) * static_cast<std::size_t>(t.height) * 4));
  return t;
}

}  // namespace keel
