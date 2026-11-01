// paint.ts: a district's look: the catalogue's materials painted for one district. road-safety.ts: terrain-aware roadside protection.
#include <algorithm>
#include <string>

#include "build.hpp"
#include "keel/colour.hpp"
#include "keel/dmath.hpp"

namespace keel {
namespace {

const std::array<std::string_view, 6> kWindowTypes{"punched", "tall", "ribbon", "curtain", "arched", "boarded"};
double q15(double v) { return js::max(0, js::min(15, js_round(v * 15))); }
double bucket(double v) { return js_round(v * 2) / 2; }

struct Ramp {
  double hue = 0, chroma = 0, light = 0, span = 0;
  std::string finish;
};
const FacadePattern kNone{"none", 1, 0, 4, 0};
FacadeLook role(const Ramp& m, const FacadePattern& pattern = kNone) { return {m.hue, m.chroma, m.light, m.span, m.finish, pattern}; }

FacadeLook lit_ink(bool warm, const DistrictLook& look) {
  return warm ? role({58 + 20 * look.warm, 0.11, 0.8, 0.25, "glow"}) : role({205 - 30 * look.warm, 0.05, 0.84, 0.2, "glow"});
}

struct Slotted {
  FacadePaint paint;
  std::optional<std::array<double, 4>> bloom;
};

Slotted slot_paint(const MaterialSpec& m, const DistrictLook& look, bool night, std::optional<double> hue, std::optional<double> next) {
  const bool lit = m.finish == "glow", wall = m.windows.has_value();
  Ramp base{hue.value_or(m.hue), wall ? m.chroma * (0.75 + 0.5 * look.wealth) * (1 - 0.4 * look.dirt) : m.chroma, wall ? m.light * (1 - 0.22 * look.dirt) : m.light, m.span, m.finish};
  Ramp shown = base;
  if (lit && !night) {
    shown.finish = "leather";
    shown.light = base.light * 0.55;
    shown.chroma = base.chroma * 0.6;
  }
  const std::optional<double> mirror = m.mirror && *m.mirror != 0 ? m.mirror : std::nullopt;
  const auto detail_of = [&]() -> std::optional<FacadeDetail> {
    if (!m.detail) return std::nullopt;
    FacadeDetail d = *m.detail;
    d.grime = js::min(1, d.grime.value_or(0.4) + 0.45 * look.dirt);
    return d;
  };
  if (m.windows) {
    const MaterialWindows& w = *m.windows;
    double type = -1;
    for (std::size_t i = 0; i < kWindowTypes.size(); ++i) {
      if (kWindowTypes[i] == w.type) type = static_cast<double>(i);
    }
    const FacadePattern pattern{"windows", night ? q15(w.share * look.share) : 0, type, q15(w.fill), 0};
    const FacadeLook ink = w.type == "boarded" ? role({50, 0.05, 0.42, 0.25, "matte"}) : lit_ink(w.warm, look);
    return {FacadePaint{role(base, pattern), ink, m.screen.value_or("bayer4"), m.dither.value_or(0.9), mirror, detail_of()}, std::nullopt};
  }
  if (m.pattern) {
    const FacadePattern pattern{m.pattern->kind, m.pattern->freq, m.pattern->angle, m.pattern->width, 0};
    const FacadeLook ink = role({next.value_or(base.hue + 150), 0.16, 0.62, 0.25, "matte"});
    return {FacadePaint{role(shown, pattern), ink, "bayer4", 0.4, std::nullopt, std::nullopt}, std::nullopt};
  }
  std::optional<FacadeLook> ink;
  if (m.detail_ink) ink = role({m.detail_ink->hue, m.detail_ink->chroma, m.detail_ink->light, m.detail_ink->span, m.detail_ink->finish});
  FacadePaint paint{role(shown), ink, lit ? "none" : m.screen.value_or("bayer4"), lit ? 0 : m.dither.value_or(0.8), mirror, detail_of()};
  std::optional<std::array<double, 4>> bloom;
  if (lit && night && m.bloom && *m.bloom != 0) {
    const RGB c = oklch(js::min(0.85, base.light + 0.05), base.chroma, base.hue);
    bloom = std::array<double, 4>{static_cast<double>(c[0]) / 255, static_cast<double>(c[1]) / 255, static_cast<double>(c[2]) / 255, *m.bloom};
  }
  return {std::move(paint), bloom};
}

FacadeLayer layer_paint(const std::array<std::optional<MaterialSpec>, 32>& materials, const DistrictLook& look, bool night) {
  FacadeLayer out;
  const std::size_t n = look.hues.size();
  std::size_t ni = 0;
  for (std::size_t i = 0; i < 32; ++i) {
    if (!materials[i]) continue;
    const MaterialSpec& m = *materials[i];
    const std::optional<double> hue = m.neon && n ? std::optional<double>(look.hues[ni % n]) : std::nullopt;
    const std::optional<double> next = n ? std::optional<double>(look.hues[(ni + 1) % n]) : std::nullopt;
    if (m.neon) ni += 1;
    Slotted p = slot_paint(m, look, night, hue, next);
    out.paint[i] = std::move(p.paint);
    if (p.bloom) {
      for (std::size_t k = 0; k < 4; ++k) out.bloom[i * 4 + k] = static_cast<float>((*p.bloom)[k]);
    }
  }
  return out;
}

}  // namespace

DistrictLook look_of(const Catalogue& cat, const District& district, double variant) {
  const auto& specs = cat.looks[static_cast<std::size_t>(district.kind)];
  const double count = static_cast<double>(specs.size());
  const LookSpec& spec = specs[static_cast<std::size_t>(std::fmod(std::fmod(variant, count) + count, count))];
  const double n = static_cast<double>(district.hues.size());
  std::vector<double> hues;
  std::string hue_text;
  for (std::size_t i = 0; i < district.hues.size(); ++i) {
    hues.push_back(district.hues[static_cast<std::size_t>(std::fmod(static_cast<double>(i) + variant, n))]);
    if (i) hue_text += ".";
    hue_text += arch::num(hues.back());
  }
  const double wealth = bucket(district.wealth), dirt = bucket(js::min(1, spec.dirt + district.decay));
  DistrictLook look;
  look.key = cat.version + "|" + std::string(name_of(district.kind)) + "|" + arch::num(std::fmod(variant, count)) + "|" + hue_text + "|" + arch::num(wealth) + "|" + arch::num(dirt);
  look.kind = district.kind;
  look.hues = std::move(hues);
  look.share = spec.share;
  look.warm = spec.warm;
  look.dirt = dirt;
  look.wealth = wealth;
  return look;
}

double block_variant(const Catalogue& cat, std::string_view seed, const District& district, int block) {
  return std::floor(Draws(seed, "looks").u("variant", block) * static_cast<double>(cat.looks[static_cast<std::size_t>(district.kind)].size()));
}

FacadeLayer district_paint(const Catalogue& cat, const DistrictLook& look, bool night) { return layer_paint(cat.materials, look, night); }
FacadeLayer street_paint(const StreetCatalogue& sc, const DistrictLook& look, bool night) { return layer_paint(sc.materials, look, night); }

std::optional<GuardSpec> road_protection(double drop, double curve, bool major) {
  if (!std::isfinite(drop + curve) || drop < 1.2 || (drop < 3 && std::fabs(curve) < .018)) return std::nullopt;
  if (major || drop > 12) return GuardSpec{GuardMaterial::concrete, 1.05, 1400000, 2600, false};
  if (drop > 4 || std::fabs(curve) > .055) return GuardSpec{GuardMaterial::steel, .85, 320000, 180, true};
  return GuardSpec{GuardMaterial::timber, .75, 75000, 85, true};
}

std::vector<RoadGuard> road_guards(std::span<const double> x, std::span<const double> z, std::span<const double> y, std::span<const double> half, const std::function<double(double, double)>& ground, bool major,
                                   const std::function<bool(double, double, double)>& clear) {
  std::vector<RoadGuard> out;
  const int count_x = static_cast<int>(x.size());
  for (int i = 0; i + 1 < count_x; i++) {
    const std::size_t at = static_cast<std::size_t>(i);
    const double dx = x[at + 1] - x[at], dz = z[at + 1] - z[at], len = dhypot(dx, dz);
    if (len < .01) continue;
    const std::size_t a = static_cast<std::size_t>(std::max(0, i - 1)), b = static_cast<std::size_t>(std::min(count_x - 1, i + 2));
    const double before = datan2(dx, dz), after = datan2(x[b] - x[a], z[b] - z[a]);
    const double curve = datan2(dsin(before - after), dcos(before - after)) * 2 / len;
    const double hw = half.size() == 1 ? half[0] : js::max(half[at], half[at + 1]);
    const double count = std::ceil(len / 4), span = len / count, nx = dz / len, nz = -dx / len;
    for (double k = 0; k < count; k++) {
      for (double side : {-1.0, 1.0}) {
        const double t = (k + .5) / count, cx = x[at] + dx * t, cz = z[at] + dz * t, cy = y[at] + (y[at + 1] - y[at]) * t;
        const auto below = [&](double off) { return cy - ground(cx + nx * side * (hw + off), cz + nz * side * (hw + off)); };
        const double b5 = below(5), b10 = below(10), b18 = below(18);
        const double drop = js::max(b5, b10, b18);
        const auto spec = road_protection(drop, curve, major);
        if (!spec) continue;
        const double gx = cx + nx * side * (hw + .65), gz = cz + nz * side * (hw + .65);
        bool ok = true;
        if (clear) {
          for (double q : {-.5, 0.0, .5}) {
            if (!clear(gx + dx / len * span * q, gz + dz / len * span * q, cy)) {
              ok = false;
              break;
            }
          }
        }
        if (!ok) continue;
        RoadGuard g;
        static_cast<GuardSpec&>(g) = *spec;
        g.x = gx;
        g.z = gz;
        g.y = cy;
        g.yaw = before;
        g.hw = spec->material == GuardMaterial::concrete ? .25 : .13;
        g.hd = span / 2 + .05;
        out.push_back(g);
      }
    }
  }
  return out;
}

}  // namespace keel
