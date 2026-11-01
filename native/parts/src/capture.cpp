// keel/capture: exportGameBoyBackground, an image to real per-tile constraints: resize, per-tile palettes, tile dedupe, the decoded preview.
// Past the limit of unique tiles it returns 0, and JavaScript refuses with its own message. Median cut and nearest colour are core's.
#include "keel/jsmath.hpp"
#include "keel/targets.hpp"
#include "kp.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <map>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace {
using keel::Rgb;
using Colours = std::vector<Rgb>;
using Doubles = std::array<double, 3>;

int key(const Rgb& c) { return (c[0] << 16) | (c[1] << 8) | c[2]; }
Colours ordered(Colours c) {
  std::stable_sort(c.begin(), c.end(), [](const Rgb& a, const Rgb& b) { return key(a) < key(b); });
  return c;
}
std::string signature(const Colours& colours) {
  std::string s;
  for (std::size_t i = 0; i < colours.size(); i += 1) {
    if (i) s += ',';
    s += std::to_string(key(colours[i]));
  }
  return s;
}
double distance(const Rgb& a, const Rgb& b) {
  const int r = a[0] - b[0], g = a[1] - b[1], d = a[2] - b[2];
  return r * r * 299.0 + g * g * 587.0 + d * d * 114.0;
}
Colours reduced(std::span<const Rgb> colours, int limit) {
  std::vector<Doubles> in;
  in.reserve(colours.size());
  for (const Rgb& c : colours) in.push_back({double(c[0]), double(c[1]), double(c[2])});
  return keel::reduce_colours(in, limit);
}
int word_of(const Rgb& c) { return keel::rgb555({double(c[0]), double(c[1]), double(c[2])}); }

struct Candidate {
  Colours colours;
  std::vector<double> weights;
  double count = 0;
  std::string id;
};

// When exact packing needs more than eight slots, spend them on the biggest remaining error.
std::vector<Colours> choose_palettes(const std::vector<const Candidate*>& candidates) {
  const std::size_t n = candidates.size();
  std::vector<double> errors(n * n);
  for (std::size_t t = 0; t < n; t += 1) {
    const Candidate& tile = *candidates[t];
    for (std::size_t p = 0; p < n; p += 1) {
      const Colours& pal = candidates[p]->colours;
      double sum = 0;
      for (std::size_t i = 0; i < tile.colours.size(); i += 1) sum += distance(tile.colours[i], pal[keel::nearest_colour(tile.colours[i], pal)]) * tile.weights[i];
      errors[t * n + p] = sum;
    }
  }
  std::vector<double> best(n, std::numeric_limits<double>::infinity());
  std::vector<std::size_t> selected;
  for (std::size_t slot = 0; slot < std::min<std::size_t>(8, n); slot += 1) {
    std::ptrdiff_t winner = -1;
    double total = std::numeric_limits<double>::infinity();
    for (std::size_t p = 0; p < n; p += 1) {
      if (std::find(selected.begin(), selected.end(), p) != selected.end()) continue;
      double error = 0;
      for (std::size_t t = 0; t < n; t += 1) error += std::min(best[t], errors[t * n + p]);
      if (error < total) { total = error; winner = static_cast<std::ptrdiff_t>(p); }
    }
    if (winner < 0) break;
    selected.push_back(static_cast<std::size_t>(winner));
    for (std::size_t t = 0; t < n; t += 1) best[t] = std::min(best[t], errors[t * n + winner]);
    if (total == 0) break;
  }
  std::vector<Colours> out;
  for (const std::size_t i : selected) out.push_back(candidates[i]->colours);
  return out;
}

std::vector<Rgb> resized(const std::uint8_t* rgba, int iw, int ih, int width, int height, bool stretch, const Rgb& bg) {
  const double scale = std::min(double(width) / iw, double(height) / ih);
  const int w = stretch ? width : std::max(1, static_cast<int>(keel::jsmath::round(iw * scale)));
  const int h = stretch ? height : std::max(1, static_cast<int>(keel::jsmath::round(ih * scale)));
  const int left = static_cast<int>(std::floor((width - w) / 2.0)), top = static_cast<int>(std::floor((height - h) / 2.0));
  std::vector<Rgb> out(static_cast<std::size_t>(width) * height);
  for (int row = 0; row < height; row += 1) {
    for (int col = 0; col < width; col += 1) {
      const int x = col - left, y = row - top;
      Rgb& to = out[static_cast<std::size_t>(row) * width + col];
      if (x < 0 || y < 0 || x >= w || y >= h) { to = bg; continue; }
      const int sx = static_cast<int>(std::min<std::int64_t>(iw - 1, std::int64_t(x) * iw / w));
      const int sy = static_cast<int>(std::min<std::int64_t>(ih - 1, std::int64_t(y) * ih / h));
      const std::uint8_t* p = rgba + (std::int64_t(sy) * iw + sx) * 4;
      const int alpha = p[3];
      // Math.round((v * a + bg * (255 - a)) / 255): no value lands on a half.
      for (int a = 0; a < 3; a += 1) to[a] = (2 * (p[a] * alpha + bg[a] * (255 - alpha)) + 255) / 510;
    }
  }
  return out;
}

using Tile = std::array<Rgb, 64>;

std::vector<Colours> palettes_for(const std::vector<Tile>& tiles) {
  std::unordered_map<std::string, std::size_t> ids;
  std::vector<Candidate> candidates;
  for (const Tile& tile : tiles) {
    Colours colours = ordered(reduced(tile, 4));
    std::string id = signature(colours);
    const auto [it, fresh] = ids.try_emplace(id, candidates.size());
    if (fresh) {
      Candidate c;
      c.weights.assign(colours.size(), 0);
      c.colours = std::move(colours);
      c.id = std::move(id);
      candidates.push_back(std::move(c));
    }
    Candidate& candidate = candidates[it->second];
    candidate.count += 1;
    for (const Rgb& c : tile) candidate.weights[keel::nearest_colour(c, candidate.colours)] += 1;
  }
  std::vector<const Candidate*> by_use;
  for (const Candidate& c : candidates) by_use.push_back(&c);
  std::vector<const Candidate*> by_id = by_use;
  std::sort(by_use.begin(), by_use.end(), [](const Candidate* a, const Candidate* b) { return a->count != b->count ? a->count > b->count : a->id < b->id; });
  std::sort(by_id.begin(), by_id.end(), [](const Candidate* a, const Candidate* b) { return a->id < b->id; });

  std::vector<Colours> list;
  bool overflow = false;
  for (const Candidate* candidate : by_use) {
    bool merged = false;
    for (Colours& pal : list) {
      Colours both = pal;
      both.insert(both.end(), candidate->colours.begin(), candidate->colours.end());
      Colours join = reduced(both, 8);
      if (join.size() <= 4) { pal = ordered(std::move(join)); merged = true; break; }
    }
    if (!merged) {
      if (list.size() < 8) list.push_back(candidate->colours); else overflow = true;
    }
  }
  if (overflow) list = choose_palettes(by_id);
  for (Colours& pal : list) pal.resize(4, pal[0]);
  return list;
}

using Bytes = std::vector<std::uint8_t>;

/** The result's bytes: tile count, palette count and changed pixels as three u32s, then tiles, tilemap, attributes, palettes, preview. False past the tile limit. */
bool run(const std::uint8_t* rgba, int iw, int ih, int width, int height, bool mono, bool stretch, const Rgb& bg, Bytes& out) {
  const std::vector<Rgb> source = resized(rgba, iw, ih, width, height, stretch, bg);
  std::vector<Rgb> pixels = source;
  if (!mono) for (Rgb& c : pixels) c = keel::from_rgb555(word_of(c));
  const int map_width = width / 8, map_height = height / 8, count = map_width * map_height;
  std::vector<Tile> tiles(static_cast<std::size_t>(count));
  for (int ty = 0; ty < map_height; ty += 1) {
    for (int tx = 0; tx < map_width; tx += 1) {
      Tile& tile = tiles[ty * map_width + tx];
      for (int y = 0; y < 8; y += 1) for (int x = 0; x < 8; x += 1) tile[y * 8 + x] = pixels[static_cast<std::size_t>(ty * 8 + y) * width + tx * 8 + x];
    }
  }
  const std::vector<Colours> palettes = mono ? std::vector<Colours>{{{255, 255, 255}, {170, 170, 170}, {85, 85, 85}, {0, 0, 0}}} : palettes_for(tiles);

  Bytes tilemap(count), attributes(count);
  std::vector<std::array<std::uint8_t, 16>> unique;
  std::map<std::array<std::uint8_t, 16>, int> ids;
  std::array<int, 64> indices{}, selected_indices{};
  for (int t = 0; t < count; t += 1) {
    const Tile& tile = tiles[t];
    int selected = 0;
    double best = std::numeric_limits<double>::infinity();
    for (std::size_t p = 0; p < palettes.size(); p += 1) {
      const Colours& pal = palettes[p];
      double error = 0;
      for (int i = 0; i < 64; i += 1) {
        indices[i] = static_cast<int>(keel::nearest_colour(tile[i], pal));
        error += distance(tile[i], pal[indices[i]]);
      }
      if (error < best) { best = error; selected = static_cast<int>(p); selected_indices = indices; }
    }
    std::array<std::uint8_t, 16> data{};
    for (int y = 0; y < 8; y += 1) {
      for (int x = 0; x < 8; x += 1) {
        const int index = selected_indices[y * 8 + x];
        data[y * 2] |= (index & 1) << (7 - x);
        data[y * 2 + 1] |= (index >> 1) << (7 - x);
      }
    }
    const auto [it, fresh] = ids.try_emplace(data, static_cast<int>(unique.size()));
    if (fresh) {
      if (unique.size() >= (mono ? 256u : 512u)) return false;
      unique.push_back(data);
    }
    const int number = it->second;
    tilemap[t] = number & 255;
    attributes[t] = selected | (number >= 256 ? 8 : 0);
  }

  const std::size_t palette_bytes = mono ? 0 : palettes.size() * 8, preview_bytes = static_cast<std::size_t>(width) * height * 4;
  out.assign(12 + unique.size() * 16 + count * 2 + palette_bytes + preview_bytes, 0);
  std::uint8_t* to = out.data() + 12;
  for (const auto& data : unique) { std::memcpy(to, data.data(), 16); to += 16; }
  std::memcpy(to, tilemap.data(), count); to += count;
  std::memcpy(to, attributes.data(), count); to += count;
  if (!mono) {
    for (const Colours& pal : palettes) {
      for (const Rgb& c : pal) { const int word = word_of(c); *to++ = word & 255; *to++ = word >> 8; }
    }
  }
  std::uint32_t changed = 0;
  // Decode the output, not an intermediate quantized image.
  for (int ty = 0; ty < map_height; ty += 1) {
    for (int tx = 0; tx < map_width; tx += 1) {
      const int t = ty * map_width + tx, attr = attributes[t], bank = attr & 8 ? 1 : 0;
      const auto& data = unique[tilemap[t] + bank * 256];
      const Colours& pal = palettes[attr & 7];
      for (int y = 0; y < 8; y += 1) {
        for (int x = 0; x < 8; x += 1) {
          const int shift = 7 - x, index = ((data[y * 2] >> shift) & 1) | (((data[y * 2 + 1] >> shift) & 1) << 1);
          const Rgb& c = pal[index];
          const std::size_t i = static_cast<std::size_t>(ty * 8 + y) * width + tx * 8 + x;
          to[i * 4] = c[0]; to[i * 4 + 1] = c[1]; to[i * 4 + 2] = c[2]; to[i * 4 + 3] = 255;
          if (key(c) != key(source[i])) changed += 1;
        }
      }
    }
  }
  const std::uint32_t head[3] = {static_cast<std::uint32_t>(unique.size()), static_cast<std::uint32_t>(palettes.size()), changed};
  std::memcpy(out.data(), head, sizeof head);
  return true;
}

struct Held { Bytes rgba; int iw, ih, width, height; bool mono, stretch; Rgb bg; } held;
}  // namespace

KP_EXPORT int kp_gb_export(const std::uint8_t* rgba, int iw, int ih, int width, int height, int mono, int stretch, int r, int g, int b) {
  KP_GUARD(
      Bytes out;
      if (!run(rgba, iw, ih, width, height, mono != 0, stretch != 0, {r, g, b}, out)) return 0;
      kp::out(out);)
}
KP_EXPORT void kp_gb_prepare(const std::uint8_t* rgba, int iw, int ih, int width, int height, int mono, int stretch, int r, int g, int b) {
  held.rgba.assign(rgba, rgba + static_cast<std::size_t>(iw) * ih * 4);
  held.iw = iw; held.ih = ih; held.width = width; held.height = height;
  held.mono = mono != 0; held.stretch = stretch != 0; held.bg = {r, g, b};
}
KP_EXPORT std::size_t kp_gb_repeat(int n) {
  std::size_t sum = 0;
  Bytes out;
  for (int i = 0; i < n; i += 1) {
    // One byte changes each turn, or the compiler lifts the work out of the loop.
    held.rgba[0] ^= static_cast<std::uint8_t>(i & 1);
    if (run(held.rgba.data(), held.iw, held.ih, held.width, held.height, held.mono, held.stretch, held.bg, out)) sum += out.size() + out[12];
  }
  return sum;
}
