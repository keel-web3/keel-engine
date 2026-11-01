// packages/worldgen/src/crawl-themes.ts.
#include <cmath>

#include "keel/dmath.hpp"
#include "keel/worldgen_crawl.hpp"
#include "worldgen_private.hpp"

namespace keel::worldgen {

using detail::at;

namespace {

Rgb3 rgb_of(const Value& v) { return {v[std::size_t{0}].as_number(), v[std::size_t{1}].as_number(), v[std::size_t{2}].as_number()}; }

}  // namespace

CrawlTheme crawl_theme_of(const Value& v) {
  CrawlTheme t;
  t.json = v;
  t.id = v["id"].as_string();
  t.title = v["title"].as_string();
  t.profile = v["profile"].as_string();
  t.liquid = v["liquid"].as_string();
  const Value& wall = v["wall"];
  t.wall_style = static_cast<int>(wall["style"].as_number());
  t.wall_height = {wall["height"][std::size_t{0}].as_number(), wall["height"][std::size_t{1}].as_number()};
  t.wall_thickness = wall["thickness"].as_number();
  t.wall_rough = wall["rough"].as_number();
  t.floor_style = static_cast<int>(v["floor"]["style"].as_number());
  t.floor_corridor = static_cast<int>(v["floor"]["corridor"].as_number());
  for (const auto& [name, r] : v["ramps"].as_object()) t.ramps[name] = {r["h"].as_number(), r["c"].as_number(), {r["L"][std::size_t{0}].as_number(), r["L"][std::size_t{1}].as_number()}, detail::opt_number(&r, "shift")};
  t.ambient = rgb_of(v["ambient"]);
  t.remembered = v["remembered"].as_number();
  for (const auto& [name, l] : v["lights"].as_object()) t.lights[name] = {rgb_of(l["colour"]), l["radius"].as_number(), l["strength"].as_number(), l["flicker"].as_number(), l["speed"].as_number()};
  const Value& abyss = v["abyss"];
  t.abyss_depth = abyss["depth"].as_number();
  t.abyss_fog = rgb_of(abyss["fog"]);
  if (!abyss["glow"].is_null()) t.abyss_glow = rgb_of(abyss["glow"]);
  t.abyss_mist = abyss["mist"].as_number();
  for (const auto& [name, weight] : v["rooms"].as_object()) t.rooms.emplace_back(name, weight.as_number());
  const Value& d = v["decor"];
  t.decor = {d["moss"].as_number(), d["cracks"].as_number(), d["puddles"].as_number(), d["stains"].as_number(), d["grates"].as_number(), d["niches"].as_number(), d["ivy"].as_number(), d["lavaCracks"].as_number(), d["broken"].as_number(), d["shafts"].as_number()};
  t.air_ambient = v["air"]["ambient"].as_string();
  t.air_fire = v["air"]["fire"].as_bool();
  t.torch_every = v["torchEvery"].as_number();
  return t;
}

const Value& to_json(const CrawlTheme& t) { return t.json; }

const std::map<std::string, CrawlTheme, std::less<>>& crawl_themes() {
  static const std::map<std::string, CrawlTheme, std::less<>> list = [] {
    std::map<std::string, CrawlTheme, std::less<>> out;
    for (std::size_t i = 0; i < detail::kCrawlThemeTexts; ++i) {
      CrawlTheme t = crawl_theme_of(json::parse(detail::kCrawlThemeText[i]));
      std::string id = t.id;
      out.emplace(std::move(id), std::move(t));
    }
    return out;
  }();
  return list;
}

const CrawlTheme& crawl_theme(std::string_view id) {
  const auto it = crawl_themes().find(id);
  return it == crawl_themes().end() ? crawl_themes().find("crypt")->second : it->second;
}

std::vector<RGB> crawl_ramp(const RampSpec& r, int n) {
  std::vector<RGB> out;
  for (int i = 0; i < n; ++i) {
    const double t = static_cast<double>(i) / (n - 1);
    const double Lt = r.L[0] + (r.L[1] - r.L[0]) * t;
    const double C = r.c * (0.55 + 0.45 * dsin(kPi * (0.12 + 0.76 * t)));
    out.push_back(oklch(Lt, C, r.h + r.shift.value_or(0) * (0.5 - t) * -1));
  }
  return out;
}

CrawlPalette crawl_palette(const CrawlTheme& theme) {
  CrawlPalette p;
  p.width = RAMP_LENGTH;
  p.height = static_cast<int>(CRAWL_RAMPS.size());
  p.rgba.assign(at(p.width * p.height * 4), 0);
  int row = 0;
  for (const std::string_view name : CRAWL_RAMPS) {
    const std::vector<RGB> ramp = crawl_ramp(theme.ramps.find(name)->second);
    for (int i = 0; i < p.width; ++i)
      for (int c = 0; c < 4; ++c) p.rgba[at((row * p.width + i) * 4 + c)] = static_cast<std::uint8_t>(c < 3 ? ramp[at(i)][at(c)] : 255);
    row += 1;
  }
  return p;
}

}  // namespace keel::worldgen
