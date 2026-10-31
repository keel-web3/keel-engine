// packages/bake/src/plan.ts: what to draw once at load.
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <unordered_set>

#include "keel/colour.hpp"
#include "keel/dmath.hpp"
#include "keel/sprite_store.hpp"

namespace keel {

std::string js_string(double x) {
  if (std::isnan(x)) return "NaN";
  if (std::isinf(x)) return x > 0 ? "Infinity" : "-Infinity";
  return json::number_text(x);
}

std::string js_to_fixed(double x, int digits) {
  if (!std::isfinite(x) || std::fabs(x) >= 1e21) return js_string(x);
  const bool negative = x < 0;
  // The exact decimal expansion (a double's has at most 1074 places), rounded by hand: ties go up, as the specification's
  // "pick the larger n" does, where printf would go to even.
  char exact[1500];
  std::snprintf(exact, sizeof exact, "%.1074f", std::fabs(x));
  std::string text = exact;
  const std::size_t dot = text.find('.');
  const bool up = text[dot + 1 + static_cast<std::size_t>(digits)] >= '5';
  text.resize(dot + 1 + static_cast<std::size_t>(digits));
  if (digits == 0) text.pop_back();
  if (up) {
    std::size_t i = text.size();
    for (;;) {
      if (i == 0) { text.insert(text.begin(), '1'); break; }
      i -= 1;
      if (text[i] == '.') continue;
      if (text[i] == '9') { text[i] = '0'; continue; }
      text[i] += 1;
      break;
    }
  }
  return negative ? "-" + text : text;
}

SpriteBox sprite_box(double height, double radius, double pixels_per_metre, double pitch) {
  return {static_cast<int>(std::ceil(2 * radius * pixels_per_metre)) + 2, static_cast<int>(std::ceil((height * dcos(pitch) + 2 * radius * dsin(pitch)) * pixels_per_metre)) + 2};
}

std::string sprite_key(std::string_view design, std::string_view clip, int frame, int dir, int dirs, double pixels_per_metre, double pitch, std::string_view style) {
  std::string k(design);
  k += '|';
  k += clip;
  k += '|' + std::to_string(frame) + '|' + std::to_string(dir) + '/' + std::to_string(dirs) + '|' + js_string(pixels_per_metre) + '|' + js_to_fixed(pitch, 4) + '|';
  k += style;
  return k;
}

BakePlan plan_bake(std::span<const DesignSpec> designs, const BakeOptions& o) {
  if (!(o.pixels_per_metre > 0)) throw std::range_error("pixelsPerMetre must be positive.");
  BakePlan plan;
  std::unordered_set<std::string> seen;
  for (const DesignSpec& d : designs) {
    if (!seen.insert(d.key).second) continue;  // two units of one design share every sprite
    const int dirs = d.symmetric ? 1 : o.directions;
    const SpriteBox box = sprite_box(d.height, d.radius, o.pixels_per_metre, o.pitch);
    int n = 0;
    for (const ClipSpec& clip : d.clips) {
      for (int frame = 0; frame < clip.frames; frame += 1) {
        for (int dir = 0; dir < dirs; dir += 1) {
          const double angle = (static_cast<double>(dir) / dirs) * kPi * 2;
          plan.sprites.push_back({sprite_key(d.key, clip.name, frame, dir, dirs, o.pixels_per_metre, o.pitch, o.style), d.key, clip.name, frame, dir, angle, box.w, box.h, o.pixels_per_metre, o.pitch, o.style});
          n += 1;
        }
      }
    }
    plan.per_design.emplace_back(d.key, n);
  }
  return plan;
}

int direction_for(double yaw, double camera_yaw, int directions) {
  const double rel = yaw - (camera_yaw + kPi);
  const double t = std::fmod(std::fmod(rel / (kPi * 2), 1) + 1, 1);
  return static_cast<int>(std::fmod(js_round(t * directions), directions));
}

}  // namespace keel
