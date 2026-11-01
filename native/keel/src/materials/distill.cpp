// packages/materials/src/distill.ts: reads an exact sheet into an exemplar, and says what it is first.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <stdexcept>
#include <unordered_set>

#include "hues.hpp"
#include "keel/dmath.hpp"
#include "keel/js_math.hpp"
#include "keel/jsmath.hpp"
#include "keel/materials.hpp"

namespace keel::materials {

namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();

int to_int(double v) { return static_cast<int>(v); }

std::string to_hex(const std::array<double, 3>& c) {
  char text[8];
  std::snprintf(text, sizeof text, "#%02x%02x%02x", to_int(jsmath::round(c[0])), to_int(jsmath::round(c[1])), to_int(jsmath::round(c[2])));
  return text;
}

Raster crop(const Raster& image, int x0, int y0, int w, int h) {
  if (w < 0 || h < 0) throw std::range_error("Invalid typed array length.");
  Raster out{w, h, Bytes(static_cast<std::size_t>(w) * h * 4)};
  for (int y = 0; y < h; y += 1) std::copy_n(image.rgba.begin() + (static_cast<std::size_t>(y0 + y) * image.width + x0) * 4, static_cast<std::size_t>(w) * 4, out.rgba.begin() + static_cast<std::size_t>(y) * w * 4);
  return out;
}

Raster block_of(const Raster& image, int x0, int y0, int w, int h, double cell_texels) {
  Raster block = crop(image, x0, y0, w, h);
  const int depth = to_int(js::max(2, jsmath::round(cell_texels / 16)));
  const Raster inside = crop(block, 2 * depth, 2 * depth, w - 4 * depth, h - 4 * depth);
  const Bytes palette = quantize(inside.rgba, 48).palette;
  const auto stray = [&](std::size_t i) {
    double best = kInf;
    for (std::size_t c = 0; c < palette.size(); c += 4) {
      const double d[4] = {static_cast<double>(block.rgba[i]) - palette[c], static_cast<double>(block.rgba[i + 1]) - palette[c + 1], static_cast<double>(block.rgba[i + 2]) - palette[c + 2], static_cast<double>(block.rgba[i + 3]) - palette[c + 3]};
      best = js::min(best, dhypot(std::span<const double>(d)));
    }
    return best > 48;
  };
  const auto mend = [&](int x, int y, int fx, int fy) {
    const std::size_t i = (static_cast<std::size_t>(y) * w + x) * 4;
    if (stray(i)) std::copy_n(block.rgba.begin() + (static_cast<std::size_t>(fy) * w + fx) * 4, 4, block.rgba.begin() + i);
  };
  for (int d = 0; d < depth; d += 1) {
    for (int x = 0; x < w; x += 1) {
      mend(x, d, x, 2 * depth - d);
      mend(x, h - 1 - d, x, h - 1 - 2 * depth + d);
    }
    for (int y = 0; y < h; y += 1) {
      mend(d, y, 2 * depth - d, y);
      mend(w - 1 - d, y, w - 1 - 2 * depth + d, y);
    }
  }
  return block;
}

double step_at(const Raster& image, bool along_x, int at, int band) {
  std::array<std::array<double, 3>, 2> means{};
  const int bound = along_x ? image.width : image.height, other = along_x ? image.height : image.width;
  for (int m = 0; m < 2; m += 1) {
    const int from = m == 0 ? at - band : at;
    std::array<double, 3> sum{};
    double count = 0;
    for (int i = std::max(0, from); i < std::min(bound, from + band); i += 1) {
      for (int j = 0; j < other; j += 1) {
        const std::size_t o = (along_x ? static_cast<std::size_t>(j) * image.width + i : static_cast<std::size_t>(i) * image.width + j) * 4;
        for (int k = 0; k < 3; k += 1) sum[k] += image.rgba[o + k];
        count += 1;
      }
    }
    for (int k = 0; k < 3; k += 1) means[m][k] = sum[k] / count;
  }
  return dhypot(means[0][0] - means[1][0], means[0][1] - means[1][1], means[0][2] - means[1][2]);
}

int blocks_along(const Raster& image, bool along_x) {
  const double size = along_x ? image.width : image.height;
  int best = 1;
  for (int n = 2; n <= 4; n += 1) {
    const int band = to_int(js::max(1, std::floor(size / (2 * n))));
    double least = kInf;
    for (int k = 0; k < n - 1; k += 1) least = js::min(least, step_at(image, along_x, to_int(jsmath::round(((k + 1) * size) / n)), band));
    std::vector<double> middles;
    for (int k = 0; k < n; k += 1) middles.push_back(step_at(image, along_x, to_int(jsmath::round(((k + 0.5) * size) / n)), to_int(js::max(1, std::floor(band / 2.0)))));
    std::stable_sort(middles.begin(), middles.end());
    const double control = middles[middles.size() >> 1];
    if (least > js::max(24, control * 2.5)) best = n;
  }
  return best;
}

int cell_period(const Raster& block) {
  const auto profile = [&](bool along_x) {
    const int n = along_x ? block.width : block.height, other = along_x ? block.height : block.width;
    std::vector<double> out(n);
    for (int i = 0; i < n; i += 1) {
      double s = 0;
      for (int j = 0; j < other; j += 1) {
        const std::size_t o = (along_x ? static_cast<std::size_t>(j) * block.width + i : static_cast<std::size_t>(i) * block.width + j) * 4;
        s += luminance(block.rgba[o], block.rgba[o + 1], block.rgba[o + 2]);
      }
      out[i] = s / other;
    }
    const int k = std::max(2, n / 24);
    std::vector<double> high(n);
    for (int i = 0; i < n; i += 1) {
      double s = 0;
      int c = 0;
      for (int j = std::max(0, i - k); j <= std::min(n - 1, i + k); j += 1) {
        s += out[j];
        c += 1;
      }
      high[i] = out[i] - s / c;
    }
    return high;
  };
  const std::vector<double> px = profile(true), py = profile(false);
  const int n = std::min(block.width, block.height);
  const auto r = [&](int lag) {
    double s = 0, e = 0;
    for (const auto* p : {&px, &py})
      for (std::size_t i = 0; i + lag < p->size(); i += 1) {
        s += (*p)[i] * (*p)[i + lag];
        e += (*p)[i] * (*p)[i];
      }
    return s / js::max(1e-9, e);
  };
  std::vector<int> lags;
  std::vector<double> scores;
  double top = 0;
  for (int i = 0; i < std::max(0, n / 2 - 2); i += 1) {
    lags.push_back(i + 3);
    scores.push_back(r(i + 3));
    top = js::max(top, scores.back());
  }
  for (std::size_t i = 1; i + 1 < lags.size(); i += 1)
    if (scores[i] >= scores[i - 1] && scores[i] >= scores[i + 1] && scores[i] >= top * 0.6) return lags[i];
  return n;
}

std::optional<double> knee(const Raster& block, int columns) {
  const int most = std::max(4, std::min(64, block.width / columns));
  for (const int p : {4, 6, 8, 10, 12, 14, 16, 20, 24, 28, 32}) {
    if (p * 1.5 > most) continue;
    const int side = p * columns;
    const Raster back = resample_nearest(resample_area(block, side, side), block.width, block.height);
    double e = 0;
    for (std::size_t i = 0; i < block.rgba.size(); i += 4) e += std::fabs(luminance(block.rgba[i], block.rgba[i + 1], block.rgba[i + 2]) - luminance(back.rgba[i], back.rgba[i + 1], back.rgba[i + 2]));
    if (e / (static_cast<double>(block.width) * block.height) < 1.5) return p;
  }
  return std::nullopt;
}

std::vector<std::string> looks_like(const std::array<double, 3>& c) {
  const double r = c[0], g = c[1], b = c[2];
  const double l = luminance(r, g, b), max = js::max(r, g, b), min = js::min(r, g, b), sat = max == 0 ? 0 : (max - min) / max;
  if (l > 140 && sat < 0.25) return {"snow", "ice", "cloud", "plaster"};
  if (sat < 0.15) return l < 90 ? std::vector<std::string>{"stone", "slate", "metal"} : std::vector<std::string>{"stone", "concrete", "ash"};
  if (g >= r && g >= b) return {"foliage", "grass", "moss"};
  if (r > g && g > b && l < 70) return {"bark", "wood", "earth"};
  if (r > g * 1.4 && g > b) return {"autumn leaves", "fire", "clay", "brick"};
  if (r > g && b > g) return {"blossom", "petals", "crystal"};
  if (b >= r && b >= g) return {"water", "ice", "night sky"};
  return {"wood", "sand", "earth"};
}

std::vector<float> smooth_light(const Raster& block, double cell_texels) {
  const int w = block.width, h = block.height, r = to_int(js::max(1, jsmath::round(cell_texels / 3)));
  const double area = static_cast<double>(w) * h;
  std::vector<float> L(static_cast<std::size_t>(w) * h);
  double mean = 0;
  for (std::size_t i = 0; i < L.size(); i += 1) {
    L[i] = static_cast<float>(luminance(block.rgba[i * 4], block.rgba[i * 4 + 1], block.rgba[i * 4 + 2]));
    mean += static_cast<double>(L[i]) / area;
  }
  const auto blur = [&](const std::vector<float>& src, bool horizontal) {
    std::vector<float> out(src.size());
    for (int y = 0; y < h; y += 1)
      for (int x = 0; x < w; x += 1) {
        double s = 0;
        int c = 0;
        for (int d = -r; d <= r; d += 1) {
          const int X = horizontal ? x + d : x, Y = horizontal ? y : y + d;
          if (X < 0 || Y < 0 || X >= w || Y >= h) continue;
          s += src[Y * w + X];
          c += 1;
        }
        out[y * w + x] = static_cast<float>(s / c);
      }
    return out;
  };
  const std::vector<float> smooth = blur(blur(L, true), false);
  std::vector<float> light(smooth.size());
  for (std::size_t i = 0; i < smooth.size(); i += 1) light[i] = static_cast<float>(js::max(0.2, js::min(1.99, static_cast<double>(smooth[i]) / js::max(1, mean))));
  double over = 1;
  for (std::size_t i = 0; i < light.size(); i += 1) over = js::max(over, js::max(block.rgba[i * 4], block.rgba[i * 4 + 1], block.rgba[i * 4 + 2]) / static_cast<double>(light[i]) / 255);
  if (over == 1) return light;
  for (float& v : light) v = static_cast<float>(js::min(1.99, static_cast<double>(v) * over));
  return light;
}

BlockEvidence block_evidence(const Raster& art, int columns, int pixels, const std::vector<float>& light) {
  const int n = pixels, side = n * columns;
  const auto L = [&](int px, int py) {
    const std::size_t o = (static_cast<std::size_t>(py) * side + px) * 4;
    return luminance(art.rgba[o], art.rgba[o + 1], art.rgba[o + 2]);
  };
  std::vector<std::vector<int>> gap_rows;
  for (int c = 0; c < columns; c += 1) {
    const int inner = std::max(1, n / 8);
    std::vector<double> rows(side);
    for (int py = 0; py < side; py += 1) {
      double s = 0;
      for (int px = c * n + inner; px < c * n + n - inner; px += 1) s += L(px, py);
      rows[py] = s / (n - 2 * inner);
    }
    std::vector<double> sorted = rows;
    std::stable_sort(sorted.begin(), sorted.end());
    const double median = sorted[side >> 1];
    std::vector<int> found;
    for (int py = 1; py < side - n / 2.0; py += 1)
      if (rows[py] < median * 0.6 && rows[py - 1] >= median * 0.6) found.push_back(py);
    gap_rows.push_back(std::move(found));
  }
  const double reach = js::max(2, jsmath::round(n / 5.0));
  double gaps = 0, staggered = 0;
  for (int c = 0; c < columns; c += 1) {
    for (const int py : gap_rows[c]) {
      gaps += 1;
      bool alone = true;
      for (const int b : {c - 1, c + 1}) {
        if (b < 0 || b >= columns) continue;
        for (const int q : gap_rows[b])
          if (std::abs(q - py) <= reach) alone = false;
      }
      if (alone) staggered += 1;
    }
  }
  std::vector<double> row_light(columns);
  double overall = 0, row_max = -kInf, row_min = kInf;
  for (int r = 0; r < columns; r += 1) {
    double s = 0;
    for (int py = r * n; py < (r + 1) * n; py += 1)
      for (int px = 0; px < side; px += 1) s += L(px, py);
    row_light[r] = s / (static_cast<double>(n) * side);
  }
  for (const double v : row_light) {
    overall = overall + v;
    row_max = js::max(row_max, v);
    row_min = js::min(row_min, v);
  }
  overall /= columns;
  std::vector<Chroma> raw(static_cast<std::size_t>(columns) * columns);
  for (int c = 0; c < columns * columns; c += 1) {
    double a = 0, b = 0;
    for (int py = c / columns * n; py < (c / columns + 1) * n; py += 1)
      for (int px = (c % columns) * n; px < (c % columns + 1) * n; px += 1) {
        const std::size_t o = (static_cast<std::size_t>(py) * side + px) * 4;
        a += static_cast<int>(art.rgba[o]) - art.rgba[o + 1];
        b += static_cast<int>(art.rgba[o + 1]) - art.rgba[o + 2];
      }
    raw[c] = {a / (n * n), b / (n * n)};
  }
  std::vector<std::uint8_t> side_of;
  const double split = hue_split(cell_chroma(raw, columns), side_of);
  double rim = 0, middle = 0, rim_count = 0, middle_count = 0;
  for (int py = 0; py < side; py += 1)
    for (int px = 0; px < side; px += 1) {
      const int e = std::min({px % n, py % n, n - 1 - (px % n), n - 1 - (py % n)});
      if (e == 0) {
        rim += L(px, py);
        rim_count += 1;
      } else if (e >= n / 4.0) {
        middle += L(px, py);
        middle_count += 1;
      }
    }
  double lm = 0, lv = 0;
  const double count = static_cast<double>(light.size());
  for (const float v : light) lm += static_cast<double>(v) / count;
  for (const float v : light) lv += jsmath::pow(static_cast<double>(v) - lm, 2) / count;
  BlockEvidence out;
  out.staggeredGaps = gaps == 0 ? 0 : staggered / gaps;
  out.gaps = gaps;
  out.rowLightRange = (row_max - row_min) / js::max(1, overall);
  out.hueSplit = split;
  out.rimContrast = 1 - rim / rim_count / js::max(1, middle / middle_count);
  out.lightStrength = std::sqrt(lv) / js::max(1e-6, lm);
  return out;
}

ExemplarLayer palette_layer(const std::string& name, const Raster& image, const Raster& target, int columns, int pixels, const std::vector<int>& tries, const std::string& sample, int side, const Bytes* light) {
  const auto shown = [&](Raster r) {
    if (light == nullptr) return r;
    for (std::size_t i = 0; i < light->size(); i += 1)
      for (int k = 0; k < 3; k += 1) r.rgba[i * 4 + k] = static_cast<std::uint8_t>(js::min(255, jsmath::round((static_cast<double>(r.rgba[i * 4 + k]) * (*light)[i]) / 128)));
    return r;
  };
  Quantized kept = quantize(image.rgba, tries[0]);
  const MaterialLayout layout{1, columns, pixels, {name}};
  for (const int count : tries) {
    if (count != tries[0]) kept = quantize(image.rgba, count);
    const FamilyScore f = score_material(target, shown(palette_raster(kept.palette, kept.indices, image.width, image.height)), layout, kFidelityLimits).families[0];
    if (f.meanCell <= kFidelityLimits.meanCell * 0.75 && f.palette <= kFidelityLimits.palette * 0.75 && f.failures.empty()) break;
  }
  ExemplarLayer out;
  out.name = name;
  out.palette = kept.palette;
  out.indices = sample == "mode" && (image.width != side || image.height != side) ? sample_mode(kept.indices, image.width, image.height, side, side) : kept.indices;
  return out;
}

}  // namespace

SheetAnalysis analyze_material_sheet(const Raster& image, const AnalyzeOptions& options) {
  check_raster(image);
  double transparent_pixels = 0;
  for (std::size_t i = 3; i < image.rgba.size(); i += 4)
    if (image.rgba[i] < 250) transparent_pixels += 1;
  const bool transparent = transparent_pixels > static_cast<double>(image.width) * image.height * 0.05;
  const BlockGrid blocks = options.blocks ? *options.blocks : BlockGrid{blocks_along(image, true), blocks_along(image, false)};
  const int bw = image.width / blocks.x, bh = image.height / blocks.y, block_count = blocks.x * blocks.y;
  const auto block_at = [&](int b) { return std::array<int, 2>{(b % blocks.x) * bw, b / blocks.x * bh}; };
  std::vector<Raster> crops;
  for (int b = 0; b < block_count; b += 1) crops.push_back(crop(image, block_at(b)[0], block_at(b)[1], bw, bh));
  const int columns = options.columns ? *options.columns : to_int(js::max(1, jsmath::round(static_cast<double>(std::min(bw, bh)) / cell_period(crops[0]))));
  const double cell_texels = static_cast<double>(std::min(bw, bh)) / columns;
  if (!transparent)
    for (int b = 0; b < block_count; b += 1) crops[b] = block_of(image, block_at(b)[0], block_at(b)[1], bw, bh, cell_texels);
  SheetEvidence sheet;
  sheet.transparent = transparent;
  sheet.cellTexels = cell_texels;
  bool all = true;
  double highest = -kInf;
  for (const Raster& c : crops) {
    const std::optional<double> k = knee(c, columns);
    all = all && k.has_value();
    if (k) highest = js::max(highest, *k);
  }
  if (all) sheet.knee = highest;
  const int pixels = sheet.knee ? to_int(*sheet.knee) : to_int(js::max(4, js::min(24, std::floor(sheet.cellTexels / 1.5))));
  const int side = pixels * columns;
  std::unordered_set<int> seen;
  std::vector<BlockEvidence> evidence;
  for (const Raster& block : crops) {
    for (std::size_t i = 0; i < block.rgba.size() && seen.size() < 4096; i += 4) seen.insert((block.rgba[i] << 16) | (block.rgba[i + 1] << 8) | block.rgba[i + 2]);
    evidence.push_back(block_evidence(resample_area(block, side, side), columns, pixels, smooth_light(block, static_cast<double>(bw) / columns)));
  }
  MaterialPlan planned = plan_material(sheet, evidence);
  SheetAnalysis out;
  for (int b = 0; b < block_count; b += 1) {
    const Raster& block = crops[b];
    std::array<double, 3> mean{};
    for (int k = 0; k < 3; k += 1) {
      double s = 0;
      for (std::size_t i = k; i < block.rgba.size(); i += 4) s += block.rgba[i];
      mean[k] = s / (static_cast<double>(block.width) * block.height);
    }
    out.blockAnalyses.push_back({b, b % blocks.x, b / blocks.x, to_hex(mean), looks_like(mean), evidence[b], planned.fired.blocks[b]});
  }
  out.kind = transparent ? "sprite-sheet" : columns >= 2 ? "material-atlas" : "texture";
  out.width = image.width;
  out.height = image.height;
  out.blocks = blocks;
  out.columns = columns;
  out.evidence = sheet;
  out.rule = planned.fired.sheet;
  out.texelsPerArtPixel = static_cast<double>(bw) / side;
  out.colours = static_cast<int>(seen.size());
  out.plan = std::move(planned.plan);
  return out;
}

Distilled distill_material(const Raster& image, const DistillOptions& options) {
  check_raster(image);
  const BlockGrid blocks = options.blocks;
  const int columns = options.columns;
  const SheetPlan& plan = options.plan;
  if (static_cast<int>(options.names.size()) != blocks.x * blocks.y || plan.families.size() != options.names.size()) throw std::range_error("Name every block, one plan per block.");
  const int pixels = plan.pixels, side = pixels * columns;
  const int bw = image.width / blocks.x, bh = image.height / blocks.y;
  auto exemplar = std::make_shared<MaterialExemplar>();
  exemplar->pixels = pixels;
  exemplar->columns = columns;
  exemplar->blocks = blocks.x;
  std::vector<Raster> targets;
  for (int f = 0; f < static_cast<int>(options.names.size()); f += 1) {
    const FamilyPlan& fp = plan.families[f];
    const int x0 = (f % blocks.x) * bw, y0 = f / blocks.x * bh;
    const Raster block = plan.sample == "mode" ? crop(image, x0, y0, bw, bh) : block_of(image, x0, y0, bw, bh, static_cast<double>(std::min(bw, bh)) / columns);
    std::vector<ExemplarLayer> layers;
    Raster albedo = block;
    Raster art = resample_area(block, side, side);
    Bytes stored;
    targets.push_back(art);
    if (fp.lightLayer) {
      const std::vector<float> light = smooth_light(block, static_cast<double>(bw) / columns);
      Raster raw{block.width, block.height, Bytes(light.size() * 4)};
      for (std::size_t i = 0; i < raw.rgba.size(); i += 1) raw.rgba[i] = i % 4 == 3 ? 255 : static_cast<std::uint8_t>(jsmath::round(static_cast<double>(light[i >> 2]) * 128));
      const Raster light_art = resample_area(raw, side, side);
      const int samples = samples_per_side(side, fp.lightScale);
      ExemplarLayer layer;
      layer.name = "light";
      layer.is_palette = false;
      layer.scale = fp.lightScale;
      layer.values.resize(static_cast<std::size_t>(samples) * samples);
      for (int j = 0; j < samples; j += 1)
        for (int i = 0; i < samples; i += 1) {
          const int x = to_int(js::max(0, js::min(side - 1, jsmath::round((i + 0.5) * fp.lightScale - 0.5)))), y = to_int(js::max(0, js::min(side - 1, jsmath::round((j + 0.5) * fp.lightScale - 0.5))));
          layer.values[j * samples + i] = light_art.rgba[(static_cast<std::size_t>(y) * side + x) * 4];
        }
      stored = upsample(layer.values, samples, fp.lightScale, side);
      layers.push_back(std::move(layer));
      Bytes rgba(art.rgba.size());
      for (std::size_t i = 0; i < stored.size(); i += 1) {
        for (int k = 0; k < 3; k += 1) rgba[i * 4 + k] = static_cast<std::uint8_t>(js::min(255, jsmath::round((static_cast<double>(art.rgba[i * 4 + k]) * 128) / js::max(1, stored[i]))));
        rgba[i * 4 + 3] = art.rgba[i * 4 + 3];
      }
      art = {side, side, std::move(rgba)};
      albedo = art;
    }
    layers.insert(layers.begin(), palette_layer("albedo", plan.sample == "mean" ? art : albedo, targets[f], columns, pixels, fp.albedoColours, plan.sample, side, stored.empty() ? nullptr : &stored));
    exemplar->families.push_back({options.names[f], std::move(layers), fp.compose, fp.recipe, std::nullopt});
  }
  check_exemplar(*exemplar);
  ExemplarAtlasOptions recombine;
  recombine.exemplar = exemplar;
  recombine.variance = 0;
  recombine.size = blocks.x * side;
  const MaterialAtlas composite = recombine_material_atlas(recombine);
  auto finished = std::make_shared<MaterialExemplar>(*exemplar);
  for (int f = 0; f < static_cast<int>(options.names.size()); f += 1) {
    const FamilyPlan& fp = plan.families[f];
    if (!fp.finish) continue;
    const Raster art = crop(composite.art, (f % blocks.x) * side, f / blocks.x * side, side, side);
    ExemplarLayer layer = palette_layer("finish", art, art, columns, pixels, fp.finish->colours, "mean", side, nullptr);
    finished->families[f].finish = Finish{std::move(layer.palette), fp.finish->dither, fp.finish->amount, fp.finish->clean};
  }
  check_exemplar(*finished);
  const MaterialLayout layout{blocks.x, columns, pixels, options.names};
  Raster reference{blocks.x * side, blocks.y * side, Bytes(static_cast<std::size_t>(blocks.x) * blocks.y * side * side * 4)};
  for (int f = 0; f < static_cast<int>(targets.size()); f += 1)
    for (int y = 0; y < side; y += 1) std::copy_n(targets[f].rgba.begin() + static_cast<std::size_t>(y) * side * 4, static_cast<std::size_t>(side) * 4, reference.rgba.begin() + (static_cast<std::size_t>(f / blocks.x * side + y) * reference.width + (f % blocks.x) * side) * 4);
  Distilled out;
  out.fidelity = score_material(reference, composite.art, layout, kFidelityLimits);
  recombine.exemplar = finished;
  out.finished = score_material(reference, recombine_material_atlas(recombine).art, layout);
  out.exemplar = finished;
  return out;
}

}  // namespace keel::materials
