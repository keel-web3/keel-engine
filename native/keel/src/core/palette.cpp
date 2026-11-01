// packages/core/src/palette.ts, in its order. cmax's memo isn't kept: its answer depends only on its key.
#include <algorithm>
#include <cmath>
#include <limits>
#include <set>

#include "keel/dmath.hpp"
#include "keel/js_math.hpp"
#include "keel/jsmath.hpp"
#include "keel/noise.hpp"
#include "keel/palette.hpp"

namespace keel {
namespace {

using Lab = std::array<double, 3>;
using Tone = std::array<double, 3>;
struct Anchor {
  double anchor, cut;
};
constexpr Anchor kShadow{285, 105}, kLight{85, 305}, kCool{195, 15};
constexpr double kChromaRef = 0.15, kNearBlack = 0.08, kMaxStep = 0.1, kMinApart = 0.012;

double clamp(double v, double a, double b) { return v < a ? a : v > b ? b : v; }
double mix(double a, double b, double t) { return a + (b - a) * t; }
double smooth_up(double x) {
  const double t = clamp(x, 0, 1);
  return t * t * (3 - 2 * t);
}
double toward(double h, Anchor a) {
  const double w = hue_wrap(h - a.cut);
  return hue_wrap(a.anchor - a.cut) - w;
}
double hue_at(const std::vector<double>& stops, double s) {
  if (stops.size() == 1) return stops[0];
  const double x = s * static_cast<double>(stops.size() - 1);
  const auto i = static_cast<std::size_t>(js::min(std::floor(x), static_cast<double>(stops.size()) - 2));
  return mix(stops[i], stops[i + 1], x - static_cast<double>(i));
}
Tone own_tone(const RampSpec& r, double s) {
  const double L = mix(r.lift, r.top, jsmath::pow(s, r.gamma));
  double H = hue_at(r.hues, s);
  const double d = toward(H, s < 0.5 ? kShadow : r.cool_top ? kCool : kLight);
  const double reach = r.shift * std::fabs(s - 0.5) * 2 * (std::fabs(d) < 30 ? 0.5 : 1);
  H += (d > 0 ? 1 : d < 0 ? -1 : 0) * js::min(reach, std::fabs(d));
  const double Cs = r.chroma * jsmath::sin(kPi * jsmath::pow(clamp(s * 0.9 + 0.06, 0, 1), 0.85));
  const double floor_ = s < 0.5 ? 0 : 0.6 * smooth_up((s - 0.5) / 0.2) * (r.chroma / kChromaRef);
  return {L, js::min(0.97 * cmax(L, H), js::max(Cs, floor_ * cmax(L, H))), H};
}
struct Laid {
  const RampSpec& spec;
  int len;
  bool room;
  const RampSpec* bridge_to;
};
Tone tone_at(const Laid& r, double s) {
  const Tone own = own_tone(r.spec, s);
  if (!r.bridge_to || s >= 0.25) return own;
  const RampSpec& k = *r.bridge_to;
  const double sk = jsmath::pow(clamp((own[0] - k.lift) / js::max(1e-6, k.top - k.lift), 0, 1), 1 / k.gamma);
  const Tone room = own_tone(k, sk);
  const double w = mix(0.5, 1, s / 0.25);
  const double turn = std::fmod(std::fmod(own[2] - room[2], 360) + 540, 360) - 180;
  return {own[0], mix(room[1], own[1], w), room[2] + turn * w};
}
Lab lab_of(const RGB& rgb) {
  const auto lin = [](int v) {
    const double c = v / 255.0;
    return c <= 0.04045 ? c / 12.92 : jsmath::pow((c + 0.055) / 1.055, 2.4);
  };
  const double R = lin(rgb[0]), G = lin(rgb[1]), B = lin(rgb[2]);
  const double l = jsmath::cbrt(0.4122214708 * R + 0.5363325363 * G + 0.0514459929 * B);
  const double m = jsmath::cbrt(0.2119034982 * R + 0.6806995451 * G + 0.1073969566 * B);
  const double q = jsmath::cbrt(0.0883024619 * R + 0.2817188376 * G + 0.6299787005 * B);
  return {0.2104542553 * l + 0.793617785 * m - 0.0040720468 * q, 1.9779984951 * l - 2.428592205 * m + 0.4505937099 * q, 0.0259040371 * l + 0.7827717662 * m - 0.808675766 * q};
}
double d_lab(const Lab& a, const Lab& b) { return dhypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }
Lab lab_of_tone(const Tone& t) { return lab_of(oklch(t[0], t[1], t[2])); }

std::vector<double> stops_of(const Laid& r) {
  const auto n = static_cast<std::size_t>(r.len);
  std::vector<double> even(n);
  for (int i = 0; i < r.len; ++i) even[static_cast<std::size_t>(i)] = r.len == 1 ? 0.5 : static_cast<double>(i) / (r.len - 1);
  if (r.len < 3) return even;
  std::vector<Lab> labs;
  for (const double s : even) labs.push_back(lab_of_tone(tone_at(r, s)));
  double worst = 0;
  for (std::size_t i = 1; i < labs.size(); ++i) worst = js::max(worst, d_lab(labs[i - 1], labs[i]));
  if (worst <= kMaxStep) return even;
  constexpr int K = 96;
  std::vector<double> arc{0};
  Lab prev = lab_of_tone(tone_at(r, 0));
  for (int k = 1; k <= K; ++k) {
    const Lab c = lab_of_tone(tone_at(r, static_cast<double>(k) / K));
    arc.push_back(arc[static_cast<std::size_t>(k - 1)] + d_lab(prev, c));
    prev = c;
  }
  const double total = arc[K], span = js::min(total, kMaxStep * 0.98 * (r.len - 1)), from = r.room ? 0 : total - span;
  const auto s_at = [&](double a) {
    int k = 1;
    while (k < K && arc[static_cast<std::size_t>(k)] < a) ++k;
    const double lo = arc[static_cast<std::size_t>(k - 1)], hi = arc[static_cast<std::size_t>(k)];
    return (k - 1 + (a - lo) / js::max(1e-9, hi - lo)) / K;
  };
  std::vector<double> out(n);
  for (int i = 0; i < r.len; ++i) out[static_cast<std::size_t>(i)] = s_at(from + (span * i) / (r.len - 1));
  return out;
}

std::vector<RGB> build_ramp(const Laid& r) {
  std::vector<RGB> out;
  const bool darks = r.room && r.len > 4;
  const double dark = 0.12 + clamp((r.spec.lift - 0.04) / 0.05, 0, 1) * 0.02;
  double last = 0;
  int i = 0;
  for (const double s : stops_of(r)) {
    const Tone t = tone_at(r, s);
    double L = t[0];
    const double C = t[1], H = t[2];
    if (darks) L = i == 0 ? js::min(L, kNearBlack) : js::max(L, i == 1 ? dark : last + 0.02);
    last = L;
    out.push_back(oklch(L, js::min(C, 0.97 * cmax(L, H)), H));
    ++i;
  }
  return out;
}

struct Slot {
  RampName name;
  int base, len;
};
std::vector<Slot> layout_of(const PaletteRamps& r) {
  if (r.outside) return {{RampName::outside, 0, 10}, {RampName::key, 10, 12}, {RampName::accent, 22, 9}};
  if (r.accent2) return {{RampName::key, 0, 18}, {RampName::accent, 18, 7}, {RampName::accent2, 25, 6}};
  return {{RampName::key, 0, 22}, {RampName::accent, 22, 9}};
}
const RampSpec& spec_of(const PaletteRamps& r, RampName n) {
  switch (n) {
    case RampName::key: return r.key;
    case RampName::accent: return r.accent;
    case RampName::outside: return *r.outside;
    case RampName::accent2: return *r.accent2;
  }
  return r.key;
}
Laid laid(const PaletteRamps& r, const Slot& s) {
  const bool accent = s.name == RampName::accent || s.name == RampName::accent2;
  return {spec_of(r, s.name), s.len, s.name == RampName::key || s.name == RampName::outside, accent ? &r.key : nullptr};
}

RampSpec ramp(Stream& S, std::vector<double> hues) {
  RampSpec r;
  r.hues = std::move(hues);
  r.chroma = S.between(0.11, 0.19);
  r.lift = S.between(0.04, 0.09);
  r.top = S.between(0.94, 0.985);
  r.gamma = S.between(1.0, 1.35);
  r.shift = S.between(6, 20);
  return r;
}
RampSpec accent_ramp(Stream& S, double hue) {
  RampSpec r;
  r.hues = {hue - 6, hue + 6};
  r.chroma = S.between(0.15, 0.23);
  r.lift = 0.32;
  r.top = 0.96;
  r.gamma = 0.9;
  r.shift = 4;
  return r;
}
double sign(Stream& S) {
  const std::array<double, 2> ways{-1, 1};
  return S.pick(ways);
}
PaletteRamps scheme_ramps(int scheme, Stream& S, double h) {
  PaletteRamps out;
  switch (scheme) {
    case 0: {  // Monochrome. (An override is an argument: it draws before the ramp does.)
      out.key = ramp(S, {h - 4, h + 4});
      const double at = h + S.between(-10, 10), chroma = S.between(0.18, 0.25);
      out.accent = accent_ramp(S, at);
      out.accent.chroma = chroma;
      break;
    }
    case 1: {  // Nocturne
      out.key = ramp(S, {h - 9, h + 9});
      out.accent = accent_ramp(S, h + 180 + S.between(-35, 35));
      break;
    }
    case 2: {  // Duotone
      const double way = sign(S), d = way * S.between(45, 85);
      out.key = ramp(S, {h - d / 2, h + d / 2});
      out.accent = accent_ramp(S, h + 180 + S.between(-25, 25));
      break;
    }
    case 3: {  // Split
      out.key = ramp(S, {h - 12, h + 12});
      const double way = sign(S), by = S.between(125, 155);
      out.accent = accent_ramp(S, h + way * by);
      break;
    }
    case 4: {  // Triad
      const double dir = sign(S);
      out.key = ramp(S, {h, h + dir * 120});
      out.accent = accent_ramp(S, h - dir * 120 + S.between(-15, 15));
      break;
    }
    case 5: {  // Two Worlds
      const double inside = h + 180 + S.between(-40, 40), chroma = S.between(0.12, 0.2);
      RampSpec o = ramp(S, {h - 10, h + 10});
      o.chroma = chroma;
      o.top = 0.9;
      out.outside = std::move(o);
      out.key = ramp(S, {inside - 12, inside + 12});
      const double way = sign(S), by = S.between(25, 60);
      out.accent = accent_ramp(S, inside + way * by);
      break;
    }
    case 6: {  // Neon Noir
      const double chroma = S.between(0.025, 0.05);
      out.key = ramp(S, {h - 5, h + 5});
      out.key.chroma = chroma;
      out.key.shift = 4;
      const std::array<double, 4> turns{0, 150, 180, 210};
      out.accent = accent_ramp(S, h + S.pick(turns));
      out.accent.chroma = 0.3;
      out.accent.lift = 0.4;
      break;
    }
    case 7: {  // Spectrum
      const double way = sign(S), span = way * S.between(150, 220), chroma = S.between(0.13, 0.18);
      out.key = ramp(S, {h, h + span / 3, h + (span * 2) / 3, h + span});
      out.key.chroma = chroma;
      out.accent = accent_ramp(S, h + span / 2 + 180);
      break;
    }
    default: {  // Prism
      const double chroma = S.between(0.13, 0.17);
      out.key = ramp(S, {h, h + 90, h + 180, h + 270, h + 360});
      out.key.chroma = chroma;
      out.key.shift = 0;
      out.accent = accent_ramp(S, h + 45);
      out.accent.chroma = 0.12;
      break;
    }
  }
  return out;
}

const std::array<std::pair<std::string_view, double>, 9> kSchemes{{{"Monochrome", 3}, {"Nocturne", 9}, {"Duotone", 5}, {"Split", 3}, {"Triad", 3}, {"Two Worlds", 7.5}, {"Neon Noir", 2}, {"Spectrum", 1.5}, {"Prism", 0.6}}};

}  // namespace

double hue_wrap(double h) { return std::fmod(std::fmod(h, 360) + 360, 360); }

double cmax(double L, double hue_deg) {
  const double h = (js_round(hue_wrap(hue_deg)) * kPi) / 180;
  const double l = js_round(L * 400) / 400;
  const double ch = jsmath::cos(h), sh = jsmath::sin(h);
  double lo = 0, hi = 0.4;
  for (int step = 0; step < 12; ++step) {
    const double mid = (lo + hi) / 2;
    if (in_gamut(oklab_to_linear(l, mid * ch, mid * sh))) lo = mid;
    else hi = mid;
  }
  return lo;
}

std::string hue_name(double deg) {
  static const std::array<std::pair<double, const char*>, 20> names{{{0, "Rose"}, {18, "Crimson"}, {38, "Vermilion"}, {55, "Ember"}, {72, "Amber"}, {90, "Gold"}, {108, "Chartreuse"}, {128, "Moss"}, {150, "Jade"}, {172, "Viridian"}, {192, "Teal"}, {212, "Cyan"}, {232, "Azure"}, {250, "Cobalt"}, {268, "Ultramarine"}, {285, "Indigo"}, {302, "Violet"}, {322, "Orchid"}, {342, "Magenta"}, {360, "Rose"}}};
  const double h = hue_wrap(deg);
  std::string best = "Rose";
  double gap = 999;
  for (const auto& [at, name] : names) {
    if (std::fabs(at - h) < gap) {
      gap = std::fabs(at - h);
      best = name;
    }
  }
  return best;
}

std::vector<RGB> palette_ramp(const PaletteRamps& ramps, RampName name) {
  for (const Slot& s : layout_of(ramps)) {
    if (s.name == name) return build_ramp(laid(ramps, s));
  }
  return {};
}

Palette build_palette(const PaletteRamps& ramps) {
  std::vector<RGB> colours(kPaletteTable);
  std::array<bool, kPaletteTable> filled{};
  Palette p;
  for (const Slot& s : layout_of(ramps)) {
    int i = s.base;
    for (const RGB& c : build_ramp(laid(ramps, s))) {
      colours[static_cast<std::size_t>(i)] = c;
      filled[static_cast<std::size_t>(i)] = true;
      ++i;
    }
    const RampSlot slot{s.base, s.len};
    switch (s.name) {
      case RampName::key: p.key = slot; break;
      case RampName::accent: p.accent = slot; break;
      case RampName::outside: p.outside = slot; break;
      case RampName::accent2: p.accent2 = slot; break;
    }
  }
  std::vector<std::optional<Lab>> labs(kPaletteTable);
  for (int i = 0; i < kPaletteTable; ++i) {
    if (i != kPaletteTransparent && filled[static_cast<std::size_t>(i)]) labs[static_cast<std::size_t>(i)] = lab_of(colours[static_cast<std::size_t>(i)]);
  }
  for (const std::optional<RampSlot>& rp : {std::optional<RampSlot>(p.accent), p.accent2}) {
    if (!rp) continue;
    for (int i = rp->base; i < rp->base + rp->len; ++i) {
      for (int tries = 0; tries < 6; ++tries) {
        int near = -1;
        double nd = std::numeric_limits<double>::infinity();
        const Lab here = *labs[static_cast<std::size_t>(i)];
        for (int j = 0; j < kPaletteTable; ++j) {
          const auto& q = labs[static_cast<std::size_t>(j)];
          if (q && j != i) {
            const double d = d_lab(here, *q);
            if (d < nd) {
              nd = d;
              near = j;
            }
          }
        }
        if (nd >= kMinApart) break;
        const Lab other = *labs[static_cast<std::size_t>(near)];
        const Lab away{here[0] - other[0], here[1] - other[1], here[2] - other[2]};
        double len = dhypot(away[0], away[1], away[2]);
        if (len == 0 || std::isnan(len)) len = 1;
        const Lab dir = len > 1e-6 ? Lab{away[0] / len, away[1] / len, away[2] / len} : Lab{1, 0, 0};
        const double by = kMinApart - nd + 0.002;
        const auto lin = oklab_to_linear(here[0] + dir[0] * by, here[1] + dir[1] * by, here[2] + dir[2] * by);
        const RGB c{encode_srgb(lin[0]), encode_srgb(lin[1]), encode_srgb(lin[2])};
        colours[static_cast<std::size_t>(i)] = c;
        labs[static_cast<std::size_t>(i)] = lab_of(c);
      }
    }
  }
  colours[kPaletteTransparent] = {0, 0, 0};
  p.colours = std::move(colours);
  return p;
}

int hue_count(const PaletteRamps& ramps) {
  std::set<double> bins;
  const auto add = [&](const RampSpec& r) {
    if (r.chroma < 0.04) return;
    const double a = r.hues.front(), b = r.hues.back();
    const double steps = js::max(1.0, std::ceil(std::fabs(b - a) / 15));
    for (double i = 0; i <= steps; i += 1) bins.insert(std::floor(hue_wrap(mix(a, b, i / steps)) / 30));
  };
  add(ramps.key);
  add(ramps.accent);
  if (ramps.outside) add(*ramps.outside);
  if (ramps.accent2) add(*ramps.accent2);
  return static_cast<int>(bins.size());
}

Harmony make_palette(Stream& S, const PaletteForce& force) {
  const double h0 = S.between(230, 285), h1 = S.between(285, 340), h2 = S.between(150, 230), h3 = S.between(0, 60), h4 = S.between(60, 150);
  const std::array<std::pair<double, double>, 5> hues{{{h0, 5}, {h1, 3}, {h2, 3}, {h3, 2}, {h4, 1}}};
  double hue = S.weighted(hues);
  std::array<std::pair<int, double>, 9> weights;
  for (int i = 0; i < 9; ++i) weights[static_cast<std::size_t>(i)] = {i, kSchemes[static_cast<std::size_t>(i)].second};
  int scheme = S.weighted(weights);
  if (force.hue) hue = *force.hue;
  if (force.scheme && !force.scheme->empty()) {
    for (int i = 0; i < 9; ++i) {
      if (kSchemes[static_cast<std::size_t>(i)].first == *force.scheme) scheme = i;
    }
  }
  PaletteRamps ramps = scheme_ramps(scheme, S, hue);
  if (!ramps.outside && scheme != 0 && S.chance(0.45)) {
    const double way = sign(S), by = S.between(70, 140), chroma = S.between(0.16, 0.26);
    ramps.accent2 = accent_ramp(S, ramps.accent.hues[0] + way * by);
    ramps.accent2->chroma = chroma;
  }
  if (scheme != 6 && scheme != 8) {
    for (RampSpec* a : {&ramps.accent, ramps.accent2 ? &*ramps.accent2 : nullptr}) {
      if (a) a->chroma = js::min(0.23, ramps.key.chroma * (1.3 + 0.5 * hash2(js_round(a->hues[0] * 64), 2029, 7)));
    }
  }
  for (RampSpec* r : {&ramps.key, ramps.outside ? &*ramps.outside : nullptr}) {
    if (!r) continue;
    const double h = hue_wrap(r->hues[0]);
    if (h >= 200 && h <= 290 && hash2(js_round(r->hues[0] * 64), 2011, 7) < 0.4) r->cool_top = true;
  }
  Harmony out;
  out.scheme = std::string(kSchemes[static_cast<std::size_t>(scheme)].first);
  out.hue = hue;
  out.hues = hue_count(ramps);
  std::vector<std::string> names;
  if (ramps.outside) names.push_back(hue_name(ramps.outside->hues[0]));
  names.push_back(hue_name(ramps.key.hues[0]));
  const double tail = ramps.key.hues.back();
  if (std::fabs(tail - ramps.key.hues[0]) >= 40 && hue_name(tail) != names.back()) names.push_back(hue_name(tail));
  out.accent_name = hue_name(ramps.accent.hues[0]);
  if (scheme == 8) {
    out.name = "Prism";
  } else {
    if (std::find(names.begin(), names.end(), out.accent_name) == names.end()) names.push_back(out.accent_name);
    std::vector<std::string> seen;
    for (const std::string& n : names) {
      if (std::find(seen.begin(), seen.end(), n) != seen.end()) continue;
      if (!seen.empty()) out.name += " / ";
      out.name += n;
      seen.push_back(n);
    }
  }
  out.ramps = std::move(ramps);
  return out;
}

}  // namespace keel
