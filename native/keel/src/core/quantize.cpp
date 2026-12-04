// packages/core/src/quantize.ts and depth-dither.ts.
#include "keel/quantize.hpp"

#include <cmath>
#include <string>
#include <utility>

#include "keel/colour.hpp"
#include "keel/dmath.hpp"
#include "keel/hash.hpp"
#include "keel/js_math.hpp"
#include "keel/jsmath.hpp"

namespace keel {
namespace {

constexpr double kTau = 3.141592653589793 * 2;
constexpr int kBayer4Q[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};

int cycle(int i, int len, double x, double y, double t) {
  const double w = jsmath::sin(kTau * (t + x * 0.09 + y * 0.05));
  const int j = i + (w > 0.5 ? 1 : w < -0.5 ? -1 : 0);
  return j < 0 ? 0 : j >= len ? len - 1 : j;
}

/** The toe: near-black stays black, so a coarse screen never peppers the dark. */
double toe(double raw) { return raw < 0.035 ? 0 : jsmath::pow((raw - 0.035) / 0.965, 1.15); }

std::span<const float> ramp_lums(std::span<const float> lums, const RampSlot& ramp) {
  return lums.subspan(static_cast<std::size_t>(ramp.base), static_cast<std::size_t>(ramp.len));
}

using Weighted = std::vector<std::pair<ScreenId, double>>;
struct Rule {
  Weighted screens;
  int steps = 0;
  double contrast = 1;
  std::optional<std::array<double, 2>> gamma;
  double flat = 0;
};

using enum ScreenId;
const Rule kRules[3][10] = {
    {{{{bayer8, 3}, {bayer4, 2}, {ign, 1}}},
     {{{bayer4, 3}, {bayer8, 2}}, 1, 1.08},
     {{{lines, 2}, {diagonal, 2}, {bayer4, 1}}},
     {{{bayer4, 2}, {bayer8, 2}, {halftone, 1}}},
     {{{stipple, 3}, {ign, 1}, {bayer8, 1}}},
     {{{bayer8, 2}, {bayer4, 2}}, 0, 1, std::array<double, 2>{0.95, 1.05}},
     {{{bayer8, 2}, {bayer4, 1}}},
     {{{halftone, 3}, {bayer4, 1}}},
     {{{bayer8, 1}}},
     {{{stipple, 1}}}},
    {{{{bayer8, 2}, {bayer4, 1}}},
     {{{bayer4, 2}, {bayer8, 1}}},
     {{{bayer4, 3}, {lines, 1}}},
     {{{bayer4, 2}, {bayer8, 3}}},
     {{{stipple, 2}, {bayer8, 1}, {ign, 1}}},
     {{{bayer4, 2}, {stipple, 1}}},
     {{{bayer8, 2}, {bayer4, 1}}},
     {{{halftone, 2}, {bayer4, 1}}},
     {{{bayer8, 2}, {stipple, 1}}},
     {{{stipple, 2}, {bayer8, 1}}}},
    {{{{bayer8, 1}}, 0, 1, std::nullopt, 2},
     {{{bayer8, 1}}, 0, 1, std::nullopt, 2},
     {{{bayer8, 2}, {stipple, 1}}, 0, 1, std::nullopt, 2},
     {{{bayer8, 2}, {stipple, 1}}, 0, 1, std::nullopt, 2},
     {{{stipple, 2}, {bayer8, 1}}, 0, 1, std::nullopt, 2},
     {{{bayer8, 2}, {stipple, 1}}, 0, 1, std::nullopt, 2},
     {{{bayer8, 1}}, 0, 1, std::nullopt, 2},
     {{{bayer8, 2}, {halftone, 1}}, 0, 1, std::nullopt, 2},
     {{{bayer8, 4}, {stipple, 1}, {ign, 1}}, 0, 1, std::nullopt, 1},
     {{{bayer8, 3}, {stipple, 1}}}}};
const Weighted kShadeScreens = {{diagonal, 3}, {hatch, 1}};
constexpr double kShadeGamma = 1.15;

bool shade_same(MaterialFamily f) {
  using enum MaterialFamily;
  return f == glow || f == glass || f == metal || f == smooth || f == sky || f == fog;
}

ScreenId pick(const Weighted& list, Mulberry32& r, double variety, std::span<const ScreenId> avoid = {}) {
  Weighted pool;
  for (const auto& item : list) {
    bool ok = true;
    for (const ScreenId a : avoid) ok = ok && (a == item.first || screen_pair(a, item.first) > 0);
    if (ok) pool.push_back(item);
  }
  if (pool.empty()) pool = list;
  if (variety == 0 || pool.size() == 1) return pool[0].first;
  double sum = 0;
  for (std::size_t i = 0; i < pool.size(); ++i) {
    if (i) pool[i].second *= variety;
    sum += pool[i].second;
  }
  double t = r.next() * sum;
  for (const auto& [id, x] : pool) {
    if (t < x) return id;
    t -= x;
  }
  return pool.back().first;
}

void apply(RoleScreen& out, const RoleOverride& o) {
  if (o.id) out.id = *o.id;
  if (o.steps) out.steps = static_cast<int>(js_round(*o.steps));
  if (o.bias) out.bias = static_cast<int>(*o.bias);
  if (o.scale) out.scale = *o.scale;
  if (o.contrast) out.contrast = *o.contrast;
  if (o.pivot) out.pivot = *o.pivot;
  if (o.gamma) out.gamma = *o.gamma;
  if (o.flat) out.flat = *o.flat;
  if (o.solid) out.solid = *o.solid;
  if (o.phase) out.phase = *o.phase;
}

bool has(std::string_view m, std::initializer_list<std::string_view> words) {
  for (const std::string_view w : words) {
    if (m.find(w) != std::string_view::npos) return true;
  }
  return false;
}

}  // namespace

double bayer4q(int index) { return (kBayer4Q[index] + 0.5) / 16; }

int accent_code(int accent, double share) {
  const int ink = accent == 2 ? 2 : accent ? 1 : 0;
  if (!ink || share < 0 || share >= 0.97) return ink;
  return ink | (static_cast<int>(js::max(1.0, js::min(15.0, js_round(share * 16)))) << 2);
}

std::vector<float> lums_of(std::span<const std::optional<std::array<double, 3>>> colours) {
  const auto lin = [](double v) {
    v /= 255;
    return v <= 0.04045 ? v / 12.92 : jsmath::pow((v + 0.055) / 1.055, 2.4);
  };
  std::vector<float> out;
  for (const auto& c : colours) {
    if (!c) {
      out.push_back(0);
      continue;
    }
    const double R = lin((*c)[0]), G = lin((*c)[1]), B = lin((*c)[2]);
    const double L = 0.2104542553 * dcbrt(0.4122214708 * R + 0.5363325363 * G + 0.0514459929 * B) +
                     0.793617785 * dcbrt(0.2119034982 * R + 0.6806995451 * G + 0.1073969566 * B) -
                     0.0040720468 * dcbrt(0.0883024619 * R + 0.2817188376 * G + 0.6299787005 * B);
    out.push_back(static_cast<float>(L));
  }
  return out;
}

void quantize(const QuantizerSpec& spec, const QuantizeInput& buf, std::optional<Region> region, std::span<std::uint8_t> out, double t) {
  const Region r = region.value_or(Region{0, 0, spec.width - 1, spec.height - 1});
  for (int y = r[1]; y <= r[3]; ++y) {
    for (int x = r[0]; x <= r[2]; ++x) {
      const auto k = static_cast<std::size_t>(y * spec.width + x);
      const double L = toe(buf.light[k]);
      const int layer = buf.layer[k];
      const LayerScreen& screen = buf.halo[k] ? spec.halo : spec.screens[static_cast<std::size_t>(layer)];
      const int a = buf.accent[k];
      if ((a & 3) && L > 0.14 && (a < 4 || (a >> 2) / 16.0 > bayer4q((y & 3) * 4 + (x & 3)))) {
        const RampSlot& ar = (a & 3) == 2 ? spec.ramps.accent2 : spec.ramps.accent;
        const int i = screen_index((L - 0.14) / 0.86, x, y, screen, ar.len, ramp_lums(spec.lums, ar));
        out[k] = static_cast<std::uint8_t>(ar.base + (buf.cyc[k] || (layer == 4 && a) ? cycle(i, ar.len, x, y, t) : i));
      } else {
        const RampSlot& ramp = layer == 0 ? spec.ramps.outside : spec.ramps.key;
        const int i = screen_index(L, x, y, screen, ramp.len, ramp_lums(spec.lums, ramp));
        out[k] = static_cast<std::uint8_t>(ramp.base + (buf.cyc[k] ? cycle(i, ramp.len, x, y, t) : i));
      }
    }
  }
}

std::string_view name_of(DepthBand band) { constexpr std::string_view n[3] = {"near", "mid", "far"}; return n[static_cast<int>(band)]; }
std::string_view name_of(MaterialFamily family) {
  constexpr std::string_view n[10] = {"glass", "metal", "wood", "stone", "cloth", "organic", "smooth", "glow", "sky", "fog"};
  return n[static_cast<int>(family)];
}
std::string_view name_of(LightSide side) { constexpr std::string_view n[3] = {"lit", "shade", "edge"}; return n[static_cast<int>(side)]; }

MaterialFamily family_of_material(std::string_view material, bool is_glass, bool is_liquid, bool is_glow) {
  using enum MaterialFamily;
  if (is_glow) return MaterialFamily::glow;
  if (is_glass || is_liquid) return MaterialFamily::glass;
  std::string lower(material);
  for (char& c : lower) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
  }
  const std::string_view m = lower;
  static const std::map<std::string_view, MaterialFamily> kNamed = {
      {"glass", MaterialFamily::glass}, {"crystal", MaterialFamily::glass}, {"smoked", MaterialFamily::glass}, {"ice", MaterialFamily::glass},
      {"liquid", MaterialFamily::glass}, {"clear", MaterialFamily::glass}, {"frosted", MaterialFamily::glass},
      {"chrome", metal}, {"brass", metal}, {"steel", metal}, {"aluminium", metal}, {"copper", metal}, {"gunmetal", metal}, {"disc", metal},
      {"wood", wood}, {"walnut", wood}, {"oak", wood}, {"bamboo", wood}, {"cork", wood},
      {"plastic", smooth}, {"ceramic", smooth}, {"porcelain", smooth},
      {"stone", stone}, {"marble", stone}, {"terracotta", stone}, {"obsidian", stone}, {"enamel", stone}, {"soil", stone}, {"sand", stone},
      {"cloth", cloth}, {"linen", cloth}, {"velvet", cloth}, {"litcloth", cloth}, {"foam", cloth}, {"memfoam", cloth}, {"blackfur", cloth}, {"feathers", cloth},
      {"glow", MaterialFamily::glow}, {"led", MaterialFamily::glow}, {"ember", MaterialFamily::glow}, {"neon", MaterialFamily::glow},
      {"glowlinen", MaterialFamily::glow}, {"screen", MaterialFamily::glow}, {"lcd", MaterialFamily::glow},
      {"wax", organic}, {"plant", organic}, {"leather", organic}, {"maw", organic}, {"gum", organic}, {"rubber", organic}, {"paper", organic}, {"pcb", organic}};
  if (const auto it = kNamed.find(m); it != kNamed.end()) return it->second;
  if (has(m, {"glass", "crystal", "ice", "liquid", "water", "clear", "frost"})) return MaterialFamily::glass;
  if (has(m, {"chrome", "brass", "steel", "iron", "metal", "copper", "gold", "silver", "alumin", "tin"})) return metal;
  if (has(m, {"wood", "oak", "walnut", "pine", "bamboo", "cork", "bark"})) return wood;
  if (has(m, {"plastic", "ceramic", "porcelain"})) return smooth;
  if (has(m, {"stone", "marble", "brick", "clay", "terracotta", "soil", "sand", "bone"})) return stone;
  if (has(m, {"cloth", "linen", "velvet", "wool", "felt", "silk", "cotton", "fur", "foam"})) return cloth;
  if (has(m, {"glow", "led", "ember", "neon", "flame", "fire", "lamp", "screen", "lcd"})) return MaterialFamily::glow;
  return organic;
}

DepthPlan::DepthPlan(DepthSpec spec) : spec_(std::move(spec)) {
  spec_.variety = js::max(0.0, js::min(1.0, spec_.variety));
  steps_[0] = spec_.near_steps.value_or(7);
  steps_[1] = spec_.mid_steps.value_or(6);
  steps_[2] = spec_.far_steps ? *spec_.far_steps : static_cast<int>(js::max(3.0, steps_[1] - 1.0));
  Mulberry32 r(fnv1a32(spec_.seed + "|far/sky"));
  sky_ = pick(kRules[2][static_cast<int>(MaterialFamily::sky)].screens, r, spec_.variety);
}

RoleScreen DepthPlan::make(const RoleKey& k) const {
  const auto band = static_cast<int>(k.band);
  const auto family = static_cast<int>(k.family);
  const bool far = k.band == DepthBand::far_band, sky = k.family == MaterialFamily::sky;
  const std::string role = std::string(name_of(k.band)) + "/" + std::string(name_of(k.family));
  const Rule& rule = kRules[band][family];
  Mulberry32 r(fnv1a32(spec_.seed + "|" + role));
  std::string why = std::string(name_of(k.band)) + " " + std::string(name_of(k.family)) + " " + std::string(name_of(k.side));
  const ScreenId avoid[1] = {sky_};
  ScreenId id = far && sky ? sky_ : pick(rule.screens, r, spec_.variety, far ? std::span<const ScreenId>{} : std::span<const ScreenId>(avoid));
  double gamma = 1;
  if (rule.gamma) gamma = (*rule.gamma)[0] + ((*rule.gamma)[1] - (*rule.gamma)[0]) * (spec_.variety != 0 ? r.next() : 0.5);
  std::array<double, 2> phase{0, 0};
  if ((id == stipple || id == ign || id == lines || id == diagonal || id == hatch || id == weave) && spec_.variety != 0) {
    phase[0] = std::floor(r.next() * 64);
    phase[1] = std::floor(r.next() * 64);
  }
  RoleScreen out;
  out.id = id;
  out.steps = static_cast<int>(js::max(2.0, steps_[static_cast<std::size_t>(band)] + static_cast<double>(rule.steps)));
  out.bias = spec_.bias[static_cast<std::size_t>(band)];
  out.contrast = spec_.aerial ? rule.contrast : 1;
  out.gamma = gamma;
  out.phase = phase;
  out.flat = spec_.aerial ? rule.flat : 0;
  if (k.side == LightSide::shade && spec_.shade != ShadeRule::off && !far && !shade_same(k.family)) {
    if (spec_.shade == ShadeRule::hatch) {
      Mulberry32 rs(fnv1a32(spec_.seed + "|" + role + "/shade"));
      Weighted list;
      for (const auto& item : kShadeScreens) {
        if (item.first != out.id) list.push_back(item);
      }
      const ScreenId shun[2] = {out.id, sky_};
      out.id = pick(list, rs, spec_.variety, shun);
      why += ", shade hatch";
    } else {
      out.gamma *= kShadeGamma;
      why += ", shade denser";
    }
  }
  if (k.side == LightSide::edge && spec_.edge && k.band == DepthBand::near_band) {
    out.solid = true;
    why += ", solid edge";
  }
  const DepthOverrides& ov = spec_.overrides;
  const auto over = [&](const std::optional<RoleOverride>& o, const std::string& tag) {
    if (!o) return;
    apply(out, *o);
    why += ", " + tag;
  };
  over(ov.all, "all");
  over(ov.bands[static_cast<std::size_t>(band)], "bands." + std::string(name_of(k.band)));
  over(ov.families[static_cast<std::size_t>(family)], "families." + std::string(name_of(k.family)));
  over(ov.sides[static_cast<std::size_t>(k.side)], "sides." + std::string(name_of(k.side)));
  if (k.object) {
    if (const auto it = ov.objects.find(*k.object); it != ov.objects.end()) {
      apply(out, it->second);
      why += ", objects." + *k.object;
    }
    if (k.part) {
      const std::string key = *k.object + "/" + *k.part;
      if (const auto it = ov.parts.find(key); it != ov.parts.end()) {
        apply(out, it->second);
        why += ", parts." + key;
      }
    }
  }
  out.steps = static_cast<int>(js::max(2.0, out.steps));
  out.scale = js::max(1.0, js_round(out.scale));
  out.why = why;
  return out;
}

int DepthPlan::index(const RoleKey& key) {
  const DepthOverrides& ov = spec_.overrides;
  const bool has_object = key.object && ov.objects.contains(*key.object);
  const bool has_part = key.object && key.part && ov.parts.contains(*key.object + "/" + *key.part);
  RoleKey k = key;
  k.part = has_part ? key.part : std::nullopt;
  k.object = has_object || has_part ? key.object : std::nullopt;
  const std::string s = std::string(name_of(k.band)) + "|" + std::string(name_of(k.family)) + "|" + std::string(name_of(k.side)) + "|" + k.object.value_or("") + "|" + k.part.value_or("");
  if (const auto it = keys_.find(s); it != keys_.end()) return it->second;
  if (table_.size() >= 255) return 0;
  const int i = static_cast<int>(table_.size());
  table_.push_back(make(k));
  made_.push_back(k);
  keys_.emplace(s, i);
  return i;
}

const RoleKey* DepthPlan::key_of(int index) const {
  return index >= 0 && static_cast<std::size_t>(index) < made_.size() ? &made_[static_cast<std::size_t>(index)] : nullptr;
}

int solid_index(double light, const LayerScreen& screen, int ramp_len) {
  const int steps = screen.steps;
  const double q = js_round((light < 0 ? 0 : light > 1 ? 1 : light) * (steps - 1));
  const double at = js_round((q / (steps - 1)) * (ramp_len - 1 - screen.bias)) + (q > 0 ? screen.bias : 0);
  return at < 0 ? 0 : at >= ramp_len ? ramp_len - 1 : static_cast<int>(at);
}

void depth_quantize(const DepthQuantizerSpec& spec, const QuantizeInput& buf, std::optional<Region> region, std::span<std::uint8_t> out, double t,
                    std::span<const std::uint8_t> role, std::span<const std::int8_t> phx, std::span<const std::int8_t> phy) {
  const std::vector<RoleScreen>& table = spec.plan->table();
  const Region r = region.value_or(Region{0, 0, spec.width - 1, spec.height - 1});
  for (int y = r[1]; y <= r[3]; ++y) {
    for (int xs = r[0]; xs <= r[2]; ++xs) {
      const auto k = static_cast<std::size_t>(y * spec.width + xs);
      const RoleScreen& R = role[k] < table.size() ? table[role[k]] : table[0];
      const int bx = xs - (phx.empty() ? 0 : phx[k]), by = y - (phy.empty() ? 0 : phy[k]);
      const int x = static_cast<int>(std::floor((bx + R.phase[0]) / R.scale)), yy = static_cast<int>(std::floor((by + R.phase[1]) / R.scale));
      double L = toe(buf.light[k]);
      const double L0 = L;
      if (R.contrast != 1 && L > 0) L = js::max(0.0, R.pivot + (L - R.pivot) * R.contrast);
      if (R.gamma != 1 && L > 0) L = jsmath::pow(js::min(1.0, L), R.gamma);
      double Lf = L;
      if (R.flat > 0 && !buf.halo[k] && L > 0) {
        const double v = js::min(1.0, L) * (R.steps - 1), b = std::floor(v);
        Lf = (b + js::min(1.0, js::max(0.0, (v - b - 0.5) * (1 + R.flat) + 0.5))) / (R.steps - 1);
      }
      const int layer = buf.layer[k];
      const LayerScreen& screen = buf.halo[k] ? spec.halo : R;
      const auto at = [&](double light, const RampSlot& ramp) {
        return R.solid && !buf.halo[k] ? solid_index(light, R, ramp.len) : screen_index(light, x, yy, screen, ramp.len, ramp_lums(spec.lums, ramp));
      };
      const int a = buf.accent[k];
      if ((a & 3) && L0 > 0.14 && L > 0.14 && (a < 4 || (a >> 2) / 16.0 > bayer4q((by & 3) * 4 + (bx & 3)))) {
        const RampSlot& ar = (a & 3) == 2 ? spec.ramps.accent2 : spec.ramps.accent;
        const int i = at((L - 0.14) / 0.86, ar);
        out[k] = static_cast<std::uint8_t>(ar.base + (buf.cyc[k] || (layer == 4 && a) ? cycle(i, ar.len, bx, by, t) : i));
      } else {
        const RampSlot& ramp = layer == 0 ? spec.ramps.outside : spec.ramps.key;
        const int i = at(Lf, ramp);
        out[k] = static_cast<std::uint8_t>(ramp.base + (buf.cyc[k] ? cycle(i, ramp.len, bx, by, t) : i));
      }
    }
  }
}

}  // namespace keel
