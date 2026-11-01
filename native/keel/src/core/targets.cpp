// packages/core/src/targets.ts.
#include "keel/targets.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <stdexcept>

#include "keel/colour.hpp"
#include "keel/js_math.hpp"

namespace keel {
namespace {

constexpr TargetProfile preset(std::string_view id, std::string_view label, std::string_view kind, int w, int h, int limit, int bits, int screen, std::string_view hardware = "") {
  return {id, label, kind, w, h, limit, bits, screen, screen ? 0.9 : 0, hardware};
}
constexpr TargetProfile kProfiles[] = {
    preset("native", "Original", "native", 128, 128, 65536, 8, 4),
    preset("8-bit", "8-bit style", "style", 256, 240, 16, 8, 2),
    preset("16-bit", "16-bit style", "style", 320, 240, 256, 5, 4),
    preset("32-bit", "32-bit style", "style", 512, 384, 32768, 5, 4),
    preset("64-bit", "64-bit style", "style", 640, 480, 65536, 8, 8),
    preset("game-boy", "Game Boy", "hardware", 160, 144, 4, 8, 2, "game-boy"),
    preset("game-boy-color", "Game Boy Color", "hardware", 160, 144, 32, 5, 2, "game-boy-color"),
    preset("chromatic", "ModRetro Chromatic", "hardware", 160, 144, 32, 5, 2, "game-boy-color"),
};

int byte(double n) {
  if (!std::isfinite(n)) throw std::range_error("Colour channels must be finite");
  return static_cast<int>(js::max(0.0, js::min(255.0, js_round(n))));
}
Rgb colour_of(const std::array<double, 3>& c) { return {byte(c[0]), byte(c[1]), byte(c[2])}; }
int key_of(const Rgb& c) { return (c[0] << 16) | (c[1] << 8) | c[2]; }
int light_of(const Rgb& c) { return c[0] * 299 + c[1] * 587 + c[2] * 114; }

struct Sample {
  Rgb c;
  long long count;
};
struct Box {
  std::vector<Sample> samples;
  int axis = 0;
  double score = -1;
};
long long total_of(const std::vector<Sample>& s) {
  long long n = 0;
  for (const Sample& x : s) n += x.count;
  return n;
}
Box box_of(std::vector<Sample> samples) {
  int axis = 0, range = -1;
  for (int a = 0; a < 3; ++a) {
    int lo = 255, hi = 0;
    for (const Sample& s : samples) {
      lo = std::min(lo, s.c[static_cast<std::size_t>(a)]);
      hi = std::max(hi, s.c[static_cast<std::size_t>(a)]);
    }
    if (hi - lo > range) {
      axis = a;
      range = hi - lo;
    }
  }
  Box b;
  b.axis = axis;
  b.score = samples.size() > 1 ? static_cast<double>(range) * static_cast<double>(total_of(samples)) : -1;
  b.samples = std::move(samples);
  return b;
}

// nearestColour over any three numbers: the mean of a box isn't whole, the palette's entries are.
template <class C>
std::size_t nearest(const C& c, std::span<const Rgb> palette) {
  if (palette.empty()) throw std::range_error("A palette must contain a colour");
  std::size_t best = 0;
  double distance = std::numeric_limits<double>::infinity();
  for (std::size_t i = 0; i < palette.size(); ++i) {
    const Rgb& p = palette[i];
    const double r = c[0] - p[0], g = c[1] - p[1], b = c[2] - p[2];
    const double d = r * r * 299 + g * g * 587 + b * b * 114;
    if (d < distance) {
      distance = d;
      best = i;
    }
  }
  return best;
}

}  // namespace

const TargetProfile& target_profile(std::string_view id) {
  const std::string name = id.size() <= 2 ? std::string(id) + "-bit" : std::string(id);
  for (const TargetProfile& p : kProfiles) {
    if (p.id == name) return p;
  }
  throw std::range_error("Unknown target: " + name);
}

int rgb555(const std::array<double, 3>& colour) {
  const Rgb c = colour_of(colour);
  const auto five = [](int v) { return static_cast<int>(js_round(v * 31 / 255.0)); };
  return five(c[0]) | (five(c[1]) << 5) | (five(c[2]) << 10);
}

Rgb from_rgb555(int word) {
  const auto eight = [](int v) { return static_cast<int>(js_round(v * 255 / 31.0)); };
  return {eight(word & 31), eight((word >> 5) & 31), eight((word >> 10) & 31)};
}

std::size_t nearest_colour(const Rgb& colour, std::span<const Rgb> palette) { return nearest(colour, palette); }

std::vector<Rgb> reduce_colours(std::span<const std::array<double, 3>> input, int limit) {
  if (limit < 1) throw std::range_error("Palette limit must be a positive integer");
  std::map<int, Sample> histogram;  // Ordered by key, which is the TypeScript's sort.
  for (const auto& raw : input) {
    const Rgb c = colour_of(raw);
    auto [it, fresh] = histogram.try_emplace(key_of(c), Sample{c, 0});
    ++it->second.count;
  }
  std::vector<Sample> samples;
  for (const auto& [k, s] : histogram) samples.push_back(s);
  std::vector<Rgb> out;
  if (samples.size() <= static_cast<std::size_t>(limit)) {
    for (const Sample& s : samples) out.push_back(s.c);
    return out;
  }
  std::vector<Box> boxes;
  boxes.push_back(box_of(samples));
  while (boxes.size() < static_cast<std::size_t>(limit)) {
    std::size_t selected = 0;
    for (std::size_t i = 1; i < boxes.size(); ++i) {
      if (boxes[i].score > boxes[selected].score) selected = i;
    }
    Box& b = boxes[selected];
    if (b.score < 0) break;
    const auto axis = static_cast<std::size_t>(b.axis);
    std::stable_sort(b.samples.begin(), b.samples.end(), [&](const Sample& a, const Sample& z) {
      return a.c[axis] != z.c[axis] ? a.c[axis] < z.c[axis] : key_of(a.c) < key_of(z.c);
    });
    const double half = static_cast<double>(total_of(b.samples)) / 2;
    double total = 0;
    std::size_t split = 0;
    do {
      total += static_cast<double>(b.samples[split++].count);
    } while (total < half && split < b.samples.size() - 1);
    std::vector<Sample> head(b.samples.begin(), b.samples.begin() + static_cast<std::ptrdiff_t>(split));
    std::vector<Sample> tail(b.samples.begin() + static_cast<std::ptrdiff_t>(split), b.samples.end());
    boxes[selected] = box_of(std::move(head));
    boxes.insert(boxes.begin() + static_cast<std::ptrdiff_t>(selected) + 1, box_of(std::move(tail)));
  }
  for (const Box& b : boxes) {
    const double weight = static_cast<double>(total_of(b.samples));
    std::array<double, 3> mean{0, 0, 0};
    std::vector<Rgb> colours;
    for (const Sample& s : b.samples) {
      for (std::size_t a = 0; a < 3; ++a) mean[a] = mean[a] + static_cast<double>(s.c[a]) * static_cast<double>(s.count) / weight;
      colours.push_back(s.c);
    }
    out.push_back(colours[nearest(mean, colours)]);
  }
  std::stable_sort(out.begin(), out.end(), [](const Rgb& a, const Rgb& b) {
    return light_of(a) != light_of(b) ? light_of(a) < light_of(b) : key_of(a) < key_of(b);
  });
  return out;
}

std::vector<Rgb> adapt_target_palette(std::span<const std::array<double, 3>> input, std::string_view target) {
  const TargetProfile& profile = target_profile(target);
  std::vector<Rgb> colours;
  std::vector<std::array<double, 3>> wide;
  for (const auto& c : input) {
    const Rgb rgb = colour_of(c);
    Rgb made;
    if (profile.hardware == "game-boy") {
      const int v = static_cast<int>(js_round(light_of(rgb) / 85000.0)) * 85;
      made = {v, v, v};
    } else {
      made = profile.channel_bits == 5 ? from_rgb555(rgb555({static_cast<double>(rgb[0]), static_cast<double>(rgb[1]), static_cast<double>(rgb[2])})) : rgb;
    }
    colours.push_back(made);
    wide.push_back({static_cast<double>(made[0]), static_cast<double>(made[1]), static_cast<double>(made[2])});
  }
  const std::vector<Rgb> palette = reduce_colours(wide, profile.palette_limit);
  std::map<int, Rgb> cache;
  for (const Rgb& c : palette) cache[key_of(c)] = c;
  std::vector<Rgb> out;
  for (const Rgb& c : colours) {
    auto it = cache.find(key_of(c));
    if (it == cache.end()) it = cache.emplace(key_of(c), palette[nearest_colour(c, palette)]).first;
    out.push_back(it->second);
  }
  return out;
}

double ramp_budget(double short_side) {
  constexpr std::array<std::array<double, 2>, 6> budget{{{24, 4}, {32, 5}, {48, 6}, {64, 8}, {96, 11}, {128, 14}}};
  for (const auto& [side, len] : budget)
    if (short_side <= side) return len;
  return std::numeric_limits<double>::infinity();
}

std::vector<std::size_t> ramp_indices_for_target(std::size_t len, double short_side) {
  const double budget = ramp_budget(short_side), length = static_cast<double>(len);
  const double keep = budget < length ? budget : length;
  std::vector<std::size_t> out;
  if (keep >= length) {
    for (std::size_t i = 0; i < len; ++i) out.push_back(i);
    return out;
  }
  if (keep <= 1) return {len - 1};
  for (double i = 0; i < keep; i += 1) out.push_back(static_cast<std::size_t>(js_round((i * (length - 1)) / (keep - 1))));
  return out;
}

}  // namespace keel
