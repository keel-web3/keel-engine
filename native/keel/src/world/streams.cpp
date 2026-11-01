// packages/world/src/streams.ts, defaults.ts and rules.ts, in their order.
#include <cmath>
#include <limits>
#include <span>

#include "keel/camera.hpp"
#include "keel/dmath.hpp"
#include "keel/js_math.hpp"
#include "keel/targets.hpp"
#include "keel/world_settings.hpp"

namespace keel::world {
namespace {

constexpr std::uint32_t kBase = 0x10000;  // (core's sub(0): its words start here)

double clamp(double v, double a, double b) { return v < a ? a : v > b ? b : v; }
double smooth(double a, double b, double v) {
  const double t = clamp((v - a) / (b - a), 0, 1);
  return t * t * (3 - 2 * t);
}
constexpr std::string_view kRuleNames[kRules] = {"screen", "dither", "outline", "rampLength", "fov", "arm", "particleSize", "pattern"};
constexpr std::string_view kRuleKeys[kRules] = {"render.dither.screen", "render.dither.strength", "render.outline", "render.rampLength", "system.camera.fov", "system.camera.arm", "system.particles.size", "render.pattern"};
double& field(TargetRules& r, int rule) {
  double* fields[kRules] = {&r.screen, &r.dither, &r.outline, &r.ramp_length, &r.fov, &r.arm, &r.particle_size, &r.pattern};
  return *fields[rule];
}

}  // namespace

NamedStream::NamedStream(std::string_view seed, std::string name, double start) : cursor(start), name_(std::move(name)), roll_(derive_seed(seed, std::string_view(name_))) {}
double NamedStream::f() {
  const double at = cursor;
  cursor += 1;
  return roll_.at(kBase + static_cast<std::uint32_t>(at)) / 65536.0;
}
double NamedStream::between(double a, double b) { return a + (b - a) * f(); }
double NamedStream::int_(double a, double b) { return a + std::floor(f() * (b - a + 1)); }
std::size_t NamedStream::pick_index(std::size_t n) { return static_cast<std::size_t>(std::floor(f() * static_cast<double>(n))); }
bool NamedStream::chance(double p) { return f() < p; }
std::size_t NamedStream::weighted_index(std::span<const double> weights) {
  double total = 0;
  for (const double w : weights) total += w;
  double ticket = f() * total;
  for (std::size_t i = 0; i < weights.size(); ++i) {
    if (ticket < weights[i]) return i;
    ticket -= weights[i];
  }
  return weights.size() - 1;
}

Seed world_seed(std::string_view seed) {
  bool hex = seed.size() == 66 && seed[0] == '0' && (seed[1] == 'x');
  for (std::size_t i = 2; hex && i < 66; ++i) {
    const char c = seed[i];
    hex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
  }
  // (/^0x.../i takes "0X" as well.)
  if (seed.size() == 66 && seed[0] == '0' && seed[1] == 'X') {
    hex = true;
    for (std::size_t i = 2; hex && i < 66; ++i) {
      const char c = seed[i];
      hex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
    }
  }
  if (hex) {
    std::string out(seed);
    for (char& c : out)
      if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return out;
  }
  return derive_seed("keel-world", seed);
}

Value engine_defaults() {
  return Value(json::Object{
      {"render.palette", "default"}, {"render.dither.screen", "auto"}, {"render.dither.strength", "auto"}, {"render.outline", "auto"}, {"render.rampLength", "auto"}, {"render.pattern", "auto"},
      {"render.fx", Value(json::Array{})}, {"render.sun", Value(json::Array{0.35, 0.85, 0.25})}, {"render.waterY", 0}, {"render.fog", Value(json::Array{25, 110})},
      {"system.physics.gravity", 24}, {"system.physics.waterY", 0}, {"system.camera.mode", "auto"}, {"system.camera.fov", "auto"}, {"system.camera.arm", "auto"}, {"system.camera.cycle", 4},
      {"system.camera.frameTag", nullptr}, {"system.particles.max", 600}, {"system.particles.size", "auto"},
      {"show", true}, {"collide", true}, {"static", false}, {"material", nullptr}});
}

TargetRules target_rules(double width, double height) {
  TargetRules r;
  r.width = width;
  r.height = height;
  r.min = js::min(width, height);
  r.screen = r.min <= 48 ? 2 : r.min <= 128 ? 4 : 8;
  const TargetScreen scr = screen_for_target(width, height, "ordered");
  r.band = band_of(width, height);
  r.screen_id = scr.screen.id;
  r.steps = scr.screen.steps;
  r.dither = 0.9;
  r.pattern = 0.35 + 0.65 * smooth(28, 96, r.min);
  r.fov = camera::fov_for_target(width, height);
  r.arm = clamp(dpow(r.min / 128, 0.45), 0.55, 1);
  r.particle_size = clamp(dpow(r.min / 128, -0.35), 1, 1.8);
  r.outline = 1;
  r.ramp_length = ramp_budget(r.min);
  return r;
}

std::string_view name_of(Rule rule) { return kRuleNames[static_cast<int>(rule)]; }
std::string_view key_of(Rule rule) { return kRuleKeys[static_cast<int>(rule)]; }

ResolvedRules resolve_rules(const TargetRules& rules, const std::function<MaybeValue(std::string_view)>& get) {
  ResolvedRules out;
  out.rules = rules;
  for (int i = 0; i < kRules; ++i) {
    const MaybeValue v = get(kRuleKeys[i]);
    if (!v || v->is_null() || (v->is_string() && v->as_string() == "auto")) {
      out.from[static_cast<std::size_t>(i)] = "auto";
      continue;
    }
    out.from[static_cast<std::size_t>(i)] = std::string(kRuleKeys[i]);
    if (i == static_cast<int>(Rule::ramp_length) && v->is_string() && v->as_string() == "full") field(out.rules, i) = std::numeric_limits<double>::infinity();
    else if (v->is_number()) field(out.rules, i) = v->as_number();
    else {
      field(out.rules, i) = std::numeric_limits<double>::quiet_NaN();
      out.given[static_cast<std::size_t>(i)] = v;
    }
  }
  return out;
}

}  // namespace keel::world
