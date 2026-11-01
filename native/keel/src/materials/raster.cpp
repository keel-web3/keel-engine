// packages/materials/src/raster.ts: area resampling, median cut, modes. No canvas and no shared state.
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <vector>

#include "keel/js_math.hpp"
#include "keel/jsmath.hpp"
#include "keel/materials.hpp"

namespace keel::materials {

double luminance(double r, double g, double b) { return 0.299 * r + 0.587 * g + 0.114 * b; }

void check_raster(const Raster& image) {
  if (image.width < 1 || image.height < 1 || static_cast<double>(image.width) * image.height > 16777216) throw std::range_error("A raster is 1..16M pixels.");
  if (image.rgba.size() != static_cast<std::size_t>(image.width) * image.height * 4) throw std::range_error("A raster's RGBA length must be width x height x 4.");
}

namespace {

struct Weights {
  std::vector<int> start;
  std::vector<std::vector<double>> taps;
};
Weights weights(int from, int to) {
  const double scale = static_cast<double>(from) / to;
  Weights out;
  out.start.resize(to);
  out.taps.reserve(to);
  for (int i = 0; i < to; i += 1) {
    const double a = i * scale, b = (i + 1) * scale;
    const int first = static_cast<int>(std::floor(a)), last = static_cast<int>(js::min(from - 1, std::ceil(b) - 1));
    std::vector<double> w(last - first + 1);
    for (int s = first; s <= last; s += 1) w[s - first] = (js::min(b, s + 1) - js::max(a, s)) / scale;
    out.start[i] = first;
    out.taps.push_back(std::move(w));
  }
  return out;
}

}  // namespace

Raster resample_area(const Raster& image, int width, int height) {
  check_raster(image);
  const Weights wx = weights(image.width, width), wy = weights(image.height, height);
  std::vector<double> rows(static_cast<std::size_t>(image.height) * width * 4);
  for (int y = 0; y < image.height; y += 1) {
    for (int x = 0; x < width; x += 1) {
      const auto& taps = wx.taps[x];
      const int s0 = wx.start[x];
      for (int k = 0; k < 4; k += 1) {
        double sum = 0;
        for (std::size_t t = 0; t < taps.size(); t += 1) sum += taps[t] * image.rgba[(y * image.width + s0 + t) * 4 + k];
        rows[(y * width + x) * 4 + k] = sum;
      }
    }
  }
  Raster out{width, height, Bytes(static_cast<std::size_t>(width) * height * 4)};
  for (int y = 0; y < height; y += 1) {
    const auto& taps = wy.taps[y];
    const int s0 = wy.start[y];
    for (int x = 0; x < width; x += 1) {
      for (int k = 0; k < 4; k += 1) {
        double sum = 0;
        for (std::size_t t = 0; t < taps.size(); t += 1) sum += taps[t] * rows[((s0 + t) * width + x) * 4 + k];
        out.rgba[(y * width + x) * 4 + k] = static_cast<std::uint8_t>(jsmath::round(sum));
      }
    }
  }
  return out;
}

Raster resample_nearest(const Raster& image, int width, int height) {
  Raster out{width, height, Bytes(static_cast<std::size_t>(width) * height * 4)};
  for (int y = 0; y < height; y += 1) {
    const int sy = std::min<long long>(image.height - 1, static_cast<long long>(y) * image.height / height);
    for (int x = 0; x < width; x += 1) {
      const int sx = std::min<long long>(image.width - 1, static_cast<long long>(x) * image.width / width);
      std::copy_n(image.rgba.begin() + (static_cast<std::size_t>(sy) * image.width + sx) * 4, 4, out.rgba.begin() + (static_cast<std::size_t>(y) * width + x) * 4);
    }
  }
  return out;
}

Quantized quantize(std::span<const std::uint8_t> rgba, int colours) {
  const int count = static_cast<int>(rgba.size() / 4);
  std::vector<int> clear, solid;
  for (int i = 0; i < count; i += 1) (rgba[i * 4 + 3] < 128 ? clear : solid).push_back(i);
  struct Box {
    std::vector<int> pixels;
    double error = 0;
    int channel = 0;
  };
  const auto box = [&](std::vector<int> pixels) {
    double error = 0;
    int channel = 0, widest = -1;
    for (int k = 0; k < 3; k += 1) {
      double sum = 0, sq = 0;
      int lo = 255, hi = 0;
      for (const int p : pixels) {
        const int v = rgba[p * 4 + k];
        sum += v;
        sq += static_cast<double>(v) * v;
        if (v < lo) lo = v;
        if (v > hi) hi = v;
      }
      error += sq - (sum * sum) / static_cast<double>(pixels.size());
      if (hi - lo > widest) {
        widest = hi - lo;
        channel = k;
      }
    }
    return Box{std::move(pixels), widest > 0 ? error : 0, channel};
  };
  std::vector<Box> boxes;
  if (!solid.empty()) boxes.push_back(box(solid));
  const int room = std::max(1, colours - (clear.empty() ? 0 : 1));
  while (!boxes.empty() && static_cast<int>(boxes.size()) < room) {
    std::size_t pick = 0;
    for (std::size_t i = 0; i < boxes.size(); i += 1)
      if (boxes[i].error > boxes[pick].error) pick = i;
    if (boxes[pick].error <= 0 || boxes[pick].pixels.size() < 2) break;
    std::vector<int> pixels = std::move(boxes[pick].pixels);
    const int channel = boxes[pick].channel;
    std::sort(pixels.begin(), pixels.end(), [&](int a, int b) {
      const int d = static_cast<int>(rgba[a * 4 + channel]) - rgba[b * 4 + channel];
      return d != 0 ? d < 0 : a < b;
    });
    const std::size_t mid = pixels.size() >> 1;
    Box left = box(std::vector<int>(pixels.begin(), pixels.begin() + mid)), right = box(std::vector<int>(pixels.begin() + mid, pixels.end()));
    boxes[pick] = std::move(left);
    boxes.insert(boxes.begin() + pick + 1, std::move(right));
  }
  std::vector<std::array<double, 3>> means;
  for (const Box& b : boxes) {
    std::array<double, 3> m{};
    for (int k = 0; k < 3; k += 1) {
      double s = 0;
      for (const int p : b.pixels) s += rgba[p * 4 + k];
      m[k] = jsmath::round(s / static_cast<double>(b.pixels.size()));
    }
    means.push_back(m);
  }
  std::stable_sort(means.begin(), means.end(), [](const auto& a, const auto& b) { return luminance(a[0], a[1], a[2]) < luminance(b[0], b[1], b[2]); });
  Quantized out;
  if (!clear.empty()) out.palette.insert(out.palette.end(), {0, 0, 0, 0});
  for (const auto& m : means) out.palette.insert(out.palette.end(), {static_cast<std::uint8_t>(m[0]), static_cast<std::uint8_t>(m[1]), static_cast<std::uint8_t>(m[2]), 255});
  out.indices.assign(count, 0);
  const int entries = static_cast<int>(out.palette.size() / 4), first = clear.empty() ? 0 : 1;
  for (const int p : solid) {
    int best = first;
    double best_d = std::numeric_limits<double>::infinity();
    for (int c = first; c < entries; c += 1) {
      const int dr = static_cast<int>(rgba[p * 4]) - out.palette[c * 4], dg = static_cast<int>(rgba[p * 4 + 1]) - out.palette[c * 4 + 1], db = static_cast<int>(rgba[p * 4 + 2]) - out.palette[c * 4 + 2];
      const double d = dr * dr + dg * dg + db * db;
      if (d < best_d) {
        best_d = d;
        best = c;
      }
    }
    out.indices[p] = static_cast<std::uint8_t>(best);
  }
  return out;
}

Bytes sample_mode(std::span<const std::uint8_t> indices, int width, int height, int to_width, int to_height) {
  Bytes out(static_cast<std::size_t>(to_width) * to_height);
  std::vector<std::uint32_t> counts(256, 0);
  for (int y = 0; y < to_height; y += 1) {
    const int y0 = static_cast<long long>(y) * height / to_height, y1 = std::max<long long>(y0 + 1, (static_cast<long long>(y) + 1) * height / to_height);
    for (int x = 0; x < to_width; x += 1) {
      const int x0 = static_cast<long long>(x) * width / to_width, x1 = std::max<long long>(x0 + 1, (static_cast<long long>(x) + 1) * width / to_width);
      int best = 0;
      std::uint32_t most = 0;
      for (int sy = y0; sy < y1; sy += 1)
        for (int sx = x0; sx < x1; sx += 1) {
          const int i = indices[sy * width + sx];
          const std::uint32_t c = ++counts[i];
          if (c > most || (c == most && i < best)) {
            most = c;
            best = i;
          }
        }
      for (int sy = y0; sy < y1; sy += 1)
        for (int sx = x0; sx < x1; sx += 1) counts[indices[sy * width + sx]] = 0;
      out[y * to_width + x] = static_cast<std::uint8_t>(best);
    }
  }
  return out;
}

Raster palette_raster(std::span<const std::uint8_t> palette, std::span<const std::uint8_t> indices, int width, int height) {
  Raster out{width, height, Bytes(static_cast<std::size_t>(width) * height * 4)};
  for (std::size_t i = 0; i < static_cast<std::size_t>(width) * height; i += 1) std::copy_n(palette.begin() + indices[i] * 4, 4, out.rgba.begin() + i * 4);
  return out;
}

}  // namespace keel::materials
