// packages/materials/src/recipe.ts: an exemplar recombined into a new atlas from a seed, then finished as pixel art. `light` and
// the composite are Float32 as in the TS: stores round to float, arithmetic stays double.
#include <algorithm>
#include <cmath>
#include <limits>
#include <mutex>
#include <stdexcept>

#include "hues.hpp"
#include "keel/dmath.hpp"
#include "keel/js_math.hpp"
#include "keel/js_number.hpp"
#include "keel/js_seeded.hpp"
#include "keel/jsmath.hpp"
#include "keel/materials.hpp"

namespace keel::materials {

namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();

std::uint32_t name_seed(std::string_view name) {
  std::uint32_t h = 0x811c9dc5u;
  for (const char c : name) h = (h ^ static_cast<unsigned char>(c)) * 0x01000193u;
  return h;
}
int pick(const Rand& rand, const std::vector<int>& list) { return list[static_cast<std::size_t>(std::floor(rand() * static_cast<double>(list.size())))]; }

struct Plane {
  const ExemplarLayer* layer;
  Bytes source, out;
};

class Work {
 public:
  int n, columns, side;
  std::vector<Plane> planes;
  std::vector<int> from;
  Work(const MaterialExemplar& e, const ExemplarFamily& family) : n(e.pixels), columns(e.columns), side(n * columns), from(static_cast<std::size_t>(columns) * columns) {
    planes.reserve(family.layers.size());
    for (const ExemplarLayer& l : family.layers) {
      Bytes source = l.is_palette ? l.indices : upsample(l.values, samples_per_side(side, l.scale), l.scale, side);
      Bytes out = source;
      planes.push_back({&l, std::move(source), std::move(out)});
    }
    for (std::size_t i = 0; i < from.size(); i += 1) from[i] = static_cast<int>(i);
  }
  Plane& plane(std::string_view name) {
    for (Plane& p : planes)
      if (p.layer->name == name) return p;
    throw std::runtime_error("No such layer " + std::string(name) + ".");
  }
  std::vector<Plane*> moved(const std::optional<std::vector<std::string>>& names) {
    std::vector<Plane*> out;
    if (!names)
      for (Plane& p : planes) out.push_back(&p);
    else
      for (const std::string& n : *names) out.push_back(&plane(n));
    return out;
  }
  std::vector<float> light(const Plane& plane) const {
    if (!plane.layer->is_palette) {
      std::vector<float> out(256);
      for (int i = 0; i < 256; i += 1) out[i] = static_cast<float>(i);
      return out;
    }
    const Bytes& p = plane.layer->palette;
    std::vector<float> out(p.size() / 4);
    for (std::size_t i = 0; i < out.size(); i += 1) out[i] = static_cast<float>(luminance(p[i * 4], p[i * 4 + 1], p[i * 4 + 2]));
    return out;
  }
};

void copy_row(const Plane& plane, Plane& to, std::size_t from, std::size_t at, int count) { std::copy_n(plane.source.begin() + from, count, to.out.begin() + at); }

void copy_cell(Work& work, const std::vector<Plane*>& planes, int to, int from) {
  const int n = work.n, side = work.side, columns = work.columns;
  const int tx = (to % columns) * n, ty = to / columns * n, fx = (from % columns) * n, fy = from / columns * n;
  for (Plane* plane : planes)
    for (int y = 0; y < n; y += 1) copy_row(*plane, *plane, static_cast<std::size_t>(fy + y) * side + fx, static_cast<std::size_t>(ty + y) * side + tx, n);
  work.from[to] = from;
}

struct Plate {
  int x, y, length;
};

std::vector<Plate> plates(const Work& work, const Plane& base) {
  const int n = work.n, side = work.side, columns = work.columns;
  const std::vector<float> light = work.light(base);
  std::vector<Plate> found;
  for (int c = 0; c < columns; c += 1) {
    const int x0 = c * n, inner = std::max(1, n / 8);
    std::vector<double> rows(side);
    for (int y = 0; y < side; y += 1) {
      double s = 0;
      for (int x = x0 + inner; x < x0 + n - inner; x += 1) s += light[base.source[y * side + x]];
      rows[y] = s / (n - 2 * inner);
    }
    std::vector<double> sorted = rows;
    std::stable_sort(sorted.begin(), sorted.end());
    const double median = sorted[side >> 1];
    std::vector<int> cuts{0};
    for (int y = 1; y < side; y += 1) {
      const bool gap = rows[y] < median * 0.6 && rows[y - 1] >= median * 0.6;
      if (gap && y - cuts.back() >= n / 2.0 && side - y >= n / 2.0) cuts.push_back(y);
    }
    cuts.push_back(side);
    for (std::size_t i = 0; i + 1 < cuts.size(); i += 1) found.push_back({x0, cuts[i], cuts[i + 1] - cuts[i]});
  }
  return found;
}

void strips(Work& work, const Plane& base, const std::vector<Plane*>& planes, const Rand& rand, double band) {
  const int n = work.n, side = work.side, columns = work.columns;
  const std::vector<Plate> pool = plates(work, base);
  std::vector<int> every(pool.size());
  for (std::size_t i = 0; i < pool.size(); i += 1) every[i] = static_cast<int>(i);
  for (int c = 0; c < columns; c += 1) {
    const int tx = c * n;
    int y = 0, last = -1;
    bool first = true;
    while (y < side) {
      std::vector<int> near;
      for (int i = 0; i < static_cast<int>(pool.size()); i += 1)
        if (i != last && std::fabs(pool[i].y - y) <= band * n + n / 2.0) near.push_back(i);
      const int index = pick(rand, near.empty() ? every : near);
      const Plate& plate = pool[index];
      const int skip = first ? static_cast<int>(std::floor(rand() * plate.length * 0.7)) : 0;
      first = false;
      for (int r = skip; r < plate.length && y < side; r += 1, y += 1)
        for (Plane* plane : planes) copy_row(*plane, *plane, static_cast<std::size_t>(plate.y + r) * side + plate.x, static_cast<std::size_t>(y) * side + tx, n);
      last = index;
    }
  }
}

void cells(Work& work, const std::vector<Plane*>& planes, const Rand& rand, const std::optional<double>& band) {
  const int columns = work.columns, count = columns * columns;
  for (int to = 0; to < count; to += 1) {
    const int row = to / columns;
    std::vector<int> near;
    for (int i = 0; i < count; i += 1)
      if (!band || std::abs(i / columns - row) <= *band) near.push_back(i);
    copy_cell(work, planes, to, pick(rand, near));
  }
}

void quilt(Work& work, const Plane& base, const std::vector<Plane*>& planes, const Rand& rand, double share) {
  const int n = work.n, side = work.side, columns = work.columns;
  const std::vector<float> light = work.light(base);
  for (int to = 0; to < columns * columns; to += 1) {
    if (rand() >= share) continue;
    const int row = work.from[to] / columns;
    std::vector<int> near;
    for (int i = 0; i < columns * columns; i += 1)
      if (std::abs(i / columns - row) <= 1 && i != work.from[to]) near.push_back(i);
    const double draw = rand();
    // One cell a block has no second cell: the TS joins nothing there, having drawn all the same.
    if (near.empty()) continue;
    const int other = near[static_cast<std::size_t>(std::floor(draw * static_cast<double>(near.size())))];
    const int tx = (to % columns) * n, ty = to / columns * n, ox = (other % columns) * n, oy = other / columns * n;
    const int lo = std::max(1, n / 5), hi = n - 1 - lo, span = hi - lo + 1;
    const auto cost = [&](int x, int y) {
      const double a = light[base.out[(ty + y) * side + tx + x]], b = light[base.source[(oy + y) * side + ox + x]];
      return a + b + 2 * std::fabs(a - b);
    };
    std::vector<double> total(static_cast<std::size_t>(n) * span);
    std::vector<std::int8_t> step(static_cast<std::size_t>(n) * span);
    for (int x = 0; x < span; x += 1) total[x] = cost(lo + x, 0);
    for (int y = 1; y < n; y += 1) {
      for (int x = 0; x < span; x += 1) {
        double best = kInf;
        int move = 0;
        for (int d = -1; d <= 1; d += 1) {
          const int px = x + d;
          if (px < 0 || px >= span) continue;
          if (total[(y - 1) * span + px] < best) {
            best = total[(y - 1) * span + px];
            move = d;
          }
        }
        total[y * span + x] = best + cost(lo + x, y);
        step[y * span + x] = static_cast<std::int8_t>(move);
      }
    }
    int x = 0;
    for (int i = 1; i < span; i += 1)
      if (total[(n - 1) * span + i] < total[(n - 1) * span + x]) x = i;
    for (int y = n - 1; y >= 0; y -= 1) {
      const int seam = lo + x;
      for (Plane* plane : planes) copy_row(*plane, *plane, static_cast<std::size_t>(oy + y) * side + ox + seam, static_cast<std::size_t>(ty + y) * side + tx + seam, n - seam);
      x += step[y * span + x];
    }
  }
}

void lean(Work& work, Plane& plane, const Rand& rand, double share) {
  if (!plane.layer->is_palette) return;
  const int n = work.n, side = work.side, columns = work.columns, cell_count = columns * columns;
  const Bytes& p = plane.layer->palette;
  const std::vector<float> light = work.light(plane);
  const int colours = static_cast<int>(light.size());
  std::vector<Chroma> raw(cell_count);
  for (int c = 0; c < cell_count; c += 1) {
    double a = 0, b = 0;
    const int cx = (c % columns) * n, cy = c / columns * n;
    for (int y = 0; y < n; y += 1)
      for (int x = 0; x < n; x += 1) {
        const int i = plane.source[(cy + y) * side + cx + x] * 4;
        a += static_cast<int>(p[i]) - p[i + 1];
        b += static_cast<int>(p[i + 1]) - p[i + 2];
      }
    raw[c] = {a / (n * n), b / (n * n)};
  }
  std::vector<std::uint8_t> side_of;
  if (hue_split(cell_chroma(raw, columns), side_of) < 12) return;
  std::vector<std::array<double, 2>> use(colours, {0, 0});
  for (int c = 0; c < cell_count; c += 1) {
    const int cx = (c % columns) * n, cy = c / columns * n;
    for (int y = 0; y < n; y += 1)
      for (int x = 0; x < n; x += 1) use[plane.source[(cy + y) * side + cx + x]][side_of[c]] += 1;
  }
  std::vector<int> group(colours);
  for (int i = 0; i < colours; i += 1) group[i] = use[i][1] > use[i][0] ? 1 : 0;
  std::array<double, 2> total{0, 0};
  for (int s = 0; s < 2; s += 1)
    for (const auto& u : use) total[s] += u[s];
  std::vector<float> saturation(colours);
  for (int i = 0; i < colours; i += 1) saturation[i] = static_cast<float>(std::max({p[i * 4], p[i * 4 + 1], p[i * 4 + 2]}) - std::min({p[i * 4], p[i * 4 + 1], p[i * 4 + 2]}));
  std::vector<std::uint8_t> swap(colours);
  for (int i = 0; i < colours; i += 1) {
    int best = i;
    double best_d = kInf;
    for (int j = 0; j < colours; j += 1) {
      if (group[j] == group[i] || p[j * 4 + 3] != p[i * 4 + 3] || use[j][group[j]] < total[group[j]] * 0.004) continue;
      const double d = std::fabs(static_cast<double>(light[j]) - light[i]) + 0.5 * std::fabs(static_cast<double>(saturation[j]) - saturation[i]);
      if (d < best_d) {
        best_d = d;
        best = j;
      }
    }
    swap[i] = static_cast<std::uint8_t>(best);
  }
  for (int to = 0; to < cell_count; to += 1) {
    if (rand() >= share) continue;
    const int tx = (to % columns) * n, ty = to / columns * n;
    for (int y = 0; y < n; y += 1)
      for (int x = 0; x < n; x += 1) {
        std::uint8_t& v = plane.out[(ty + y) * side + tx + x];
        v = swap[v];
      }
  }
}

void paint(Work& work, Plane& plane, const Rand& rand, std::string_view painter, double share, double variance) {
  const int n = work.n, side = work.side, columns = work.columns;
  const std::vector<float> field = paint_material_field(painter, n, columns, rand, variance);
  const std::vector<float> light = work.light(plane);
  std::vector<int> order(light.size());
  for (std::size_t i = 0; i < order.size(); i += 1) order[i] = static_cast<int>(i);
  std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return light[a] < light[b]; });
  std::vector<double> counts(light.size(), 0);
  if (plane.layer->is_palette)
    for (const std::uint8_t i : plane.source) counts[i] += 1;
  std::vector<double> quantiles;
  double acc = 0;
  for (const int i : order) {
    acc += counts[i] / static_cast<double>(plane.source.size());
    quantiles.push_back(acc);
  }
  for (int to = 0; to < columns * columns; to += 1) {
    if (rand() >= share) continue;
    const int tx = (to % columns) * n, ty = to / columns * n;
    std::vector<int> pixels(static_cast<std::size_t>(n) * n);
    for (int p = 0; p < n * n; p += 1) pixels[p] = (ty + p / n) * side + tx + (p % n);
    if (plane.layer->is_palette) {
      std::stable_sort(pixels.begin(), pixels.end(), [&](int a, int b) { return field[a] < field[b]; });
      std::size_t k = 0;
      for (std::size_t rank = 0; rank < pixels.size(); rank += 1) {
        while (k < order.size() - 1 && (static_cast<double>(rank) + 0.5) / static_cast<double>(pixels.size()) > quantiles[k]) k += 1;
        plane.out[pixels[rank]] = static_cast<std::uint8_t>(order[k]);
      }
    } else {
      double lo = 255, hi = 0, flo = kInf, fhi = -kInf;
      for (const int at : pixels) {
        lo = js::min(lo, plane.out[at]);
        hi = js::max(hi, plane.out[at]);
        flo = js::min(flo, field[at]);
        fhi = js::max(fhi, field[at]);
      }
      for (const int at : pixels) plane.out[at] = static_cast<std::uint8_t>(jsmath::round(lo + ((static_cast<double>(field[at]) - flo) / js::max(1e-6, fhi - flo)) * (hi - lo)));
    }
  }
}

std::vector<float> composite(Work& work, const std::vector<Composite>& compose) {
  const std::size_t count = static_cast<std::size_t>(work.side) * work.side;
  std::vector<float> out(count * 4);
  for (const Composite& step : compose) {
    const Plane& plane = work.plane(step.layer);
    const double k = step.strength.value_or(1);
    const bool palette = plane.layer->is_palette;
    const Bytes& pal = plane.layer->palette;
    const double unit = palette ? 255 : 128;
    for (std::size_t i = 0; i < count; i += 1) {
      const std::size_t o = i * 4;
      double r, g, b, a;
      if (palette) {
        const std::size_t c = static_cast<std::size_t>(plane.out[i]) * 4;
        r = pal[c];
        g = pal[c + 1];
        b = pal[c + 2];
        a = pal[c + 3] / 255.0;
      } else {
        r = g = b = plane.out[i];
        a = 1;
      }
      if (step.blend == "base") {
        out[o] = static_cast<float>(r);
        out[o + 1] = static_cast<float>(g);
        out[o + 2] = static_cast<float>(b);
        out[o + 3] = static_cast<float>(a * 255);
        continue;
      }
      const auto mix = [&](double from, double to) { return static_cast<float>(from + (to - from) * k * a); };
      const double v0 = out[o], v1 = out[o + 1], v2 = out[o + 2];
      if (step.blend == "multiply") {
        out[o] = mix(v0, (v0 * r) / unit);
        out[o + 1] = mix(v1, (v1 * g) / unit);
        out[o + 2] = mix(v2, (v2 * b) / unit);
      } else if (step.blend == "screen") {
        out[o] = mix(v0, 255 - ((255 - v0) * (255 - r)) / 255);
        out[o + 1] = mix(v1, 255 - ((255 - v1) * (255 - g)) / 255);
        out[o + 2] = mix(v2, 255 - ((255 - v2) * (255 - b)) / 255);
      } else if (step.blend == "add") {
        out[o] = mix(v0, v0 + r);
        out[o + 1] = mix(v1, v1 + g);
        out[o + 2] = mix(v2, v2 + b);
      } else {
        out[o] = mix(v0, r);
        out[o + 1] = mix(v1, g);
        out[o + 2] = mix(v2, b);
        out[o + 3] = static_cast<float>(js::max(out[o + 3], a * k * 255));
      }
    }
  }
  return out;
}

std::vector<float> bayer(int size) {
  std::vector<double> m{0};
  for (int n = 1; n < size; n *= 2) {
    std::vector<double> next(static_cast<std::size_t>(4) * n * n);
    for (int y = 0; y < n; y += 1)
      for (int x = 0; x < n; x += 1) {
        const double v = 4 * m[y * n + x];
        next[y * 2 * n + x] = v;
        next[y * 2 * n + x + n] = v + 2;
        next[(y + n) * 2 * n + x] = v + 3;
        next[(y + n) * 2 * n + x + n] = v + 1;
      }
    m = std::move(next);
  }
  std::vector<float> out(m.size());
  for (std::size_t i = 0; i < m.size(); i += 1) out[i] = static_cast<float>((m[i] + 0.5) / (size * size));
  return out;
}

Bytes finish(const Work& work, const std::vector<float>& rgba, const Finish& f) {
  const int side = work.side, count = side * side, colours = static_cast<int>(f.palette.size() / 4);
  const Bytes& p = f.palette;
  double gap = 0;
  for (int i = 0; i < colours; i += 1) {
    double near = kInf;
    for (int j = 0; j < colours; j += 1)
      if (j != i) near = js::min(near, dhypot(static_cast<double>(p[i * 4]) - p[j * 4], static_cast<double>(p[i * 4 + 1]) - p[j * 4 + 1], static_cast<double>(p[i * 4 + 2]) - p[j * 4 + 2]));
    gap += near / colours;
  }
  const int size = f.dither == "bayer2" ? 2 : f.dither == "bayer4" ? 4 : f.dither == "bayer8" ? 8 : 0;
  const std::vector<float> map = size > 0 ? bayer(size) : std::vector<float>{0.5f};
  Bytes out(count);
  for (int i = 0; i < count; i += 1) {
    const int x = i % side, y = i / side;
    const double push = size > 0 ? (static_cast<double>(map[(y % size) * size + (x % size)]) - 0.5) * gap * f.amount : 0;
    int best = 0;
    double best_d = kInf;
    const double R = rgba[i * 4], G = rgba[i * 4 + 1], B = rgba[i * 4 + 2];
    for (int c = 0; c < colours; c += 1) {
      if ((p[c * 4 + 3] >= 128) != (rgba[i * 4 + 3] >= 128)) continue;
      const double d = jsmath::pow(R + push - p[c * 4], 2) + jsmath::pow(G + push - p[c * 4 + 1], 2) + jsmath::pow(B + push - p[c * 4 + 2], 2);
      if (d < best_d) {
        best_d = d;
        best = c;
      }
    }
    out[i] = static_cast<std::uint8_t>(best);
  }
  if (!f.clean) return out;
  Bytes cleaned = out;
  for (int y = 1; y < side - 1; y += 1)
    for (int x = 1; x < side - 1; x += 1) {
      const int i = y * side + x;
      const std::uint8_t l = out[i - 1], r = out[i + 1], u = out[i - side], d = out[i + side];
      if (l == r && r == u && u == d && l != out[i]) cleaned[i] = l;
    }
  return cleaned;
}

void check_options(const ExemplarAtlasOptions& o) {
  if (o.exemplar == nullptr) throw std::invalid_argument("Recombining takes an exemplar.");
  check_exemplar(*o.exemplar);
  if (o.size < 16 || o.size > 4096) throw std::range_error("A material atlas is 16..4096 texels wide.");
  if (!(o.variance >= 0 && o.variance <= 1)) throw std::range_error("Variance is 0..1.");
}

}  // namespace

Bytes upsample(std::span<const std::uint8_t> values, int samples, int scale, int side) {
  Bytes out(static_cast<std::size_t>(side) * side);
  for (int y = 0; y < side; y += 1) {
    const double gy = (y + 0.5) / scale - 0.5, iy = js::max(0, js::min(samples - 2, std::floor(gy))), fy = js::max(0, js::min(1, gy - iy));
    for (int x = 0; x < side; x += 1) {
      const double gx = (x + 0.5) / scale - 0.5, ix = js::max(0, js::min(samples - 2, std::floor(gx))), fx = js::max(0, js::min(1, gx - ix));
      const auto at = [&](double i, double j) { return static_cast<double>(values[static_cast<std::size_t>(j * samples + i)]); };
      const double top = at(ix, iy) + (at(ix + 1, iy) - at(ix, iy)) * fx, bottom = at(ix, iy + 1) + (at(ix + 1, iy + 1) - at(ix, iy + 1)) * fx;
      out[y * side + x] = static_cast<std::uint8_t>(jsmath::round(top + (bottom - top) * fy));
    }
  }
  return out;
}

Raster recombine_family(const ExemplarAtlasOptions& o, int f) {
  check_options(o);
  const MaterialExemplar& e = *o.exemplar;
  if (f < 0 || f >= static_cast<int>(e.families.size())) throw std::range_error("No such family in this exemplar.");
  const ExemplarFamily& family = e.families[f];
  const int side = e.pixels * e.columns;
  const auto amount = [&](double share) { return js::min(1, share * o.variance * 2); };
  const Rand rand = js::Seeded((js::to_uint32(o.seed) * 0x9e3779b1u) ^ name_seed(family.name));
  Work work(e, family);
  Plane& base = work.plane(family.compose[0].layer);
  if (o.variance > 0) {
    for (const MaterialLayer& step : family.recipe) {
      if (step.layer == "strips") strips(work, base, work.moved(step.layers), rand, step.band.value_or(1));
      else if (step.layer == "cells") cells(work, work.moved(step.layers), rand, step.band);
      else if (step.layer == "quilt") quilt(work, base, work.moved(step.layers), rand, amount(step.share));
      else if (step.layer == "lean") lean(work, step.target ? work.plane(*step.target) : base, rand, amount(step.share));
      else paint(work, step.target ? work.plane(*step.target) : base, rand, step.painter, amount(step.share), o.variance);
    }
  }
  const std::vector<float> rgba = composite(work, family.compose);
  Raster out{side, side, Bytes(static_cast<std::size_t>(side) * side * 4)};
  if (family.finish && !o.unfinished) {
    const Bytes snapped = finish(work, rgba, *family.finish);
    for (std::size_t i = 0; i < snapped.size(); i += 1) std::copy_n(family.finish->palette.begin() + snapped[i] * 4, 4, out.rgba.begin() + i * 4);
  } else {
    for (std::size_t i = 0; i < rgba.size(); i += 1) out.rgba[i] = static_cast<std::uint8_t>(js::max(0, js::min(255, jsmath::round(rgba[i]))));
  }
  return out;
}

ExemplarAtlasSteps::ExemplarAtlasSteps(ExemplarAtlasOptions options) : options_(std::move(options)) {
  check_options(options_);
  const MaterialExemplar& e = *options_.exemplar;
  side_ = e.pixels * e.columns;
  const int rows = (static_cast<int>(e.families.size()) + e.blocks - 1) / e.blocks;
  const int w = e.blocks * side_, h = rows * side_;
  art_ = {w, h, Bytes(static_cast<std::size_t>(w) * h * 4)};
}
bool ExemplarAtlasSteps::step() {
  const MaterialExemplar& e = *options_.exemplar;
  if (at_ >= e.families.size()) return false;
  const int f = static_cast<int>(at_);
  const Raster block = recombine_family(options_, f);
  const int bx = (f % e.blocks) * side_, by = f / e.blocks * side_;
  for (int y = 0; y < side_; y += 1) std::copy_n(block.rgba.begin() + static_cast<std::size_t>(y) * side_ * 4, static_cast<std::size_t>(side_) * 4, art_.rgba.begin() + (static_cast<std::size_t>(by + y) * art_.width + bx) * 4);
  at_ += 1;
  return at_ < e.families.size();
}
double ExemplarAtlasSteps::progress() const { return static_cast<double>(at_) / static_cast<double>(options_.exemplar->families.size()); }
MaterialAtlas ExemplarAtlasSteps::finish() {
  while (at_ < options_.exemplar->families.size()) step();
  const MaterialExemplar& e = *options_.exemplar;
  MaterialAtlas out;
  out.width = options_.size;
  out.height = static_cast<int>(jsmath::round((static_cast<double>(options_.size) * art_.height) / art_.width));
  out.rgba = resample_nearest(art_, out.width, out.height).rgba;
  for (const ExemplarFamily& f : e.families) out.families.push_back(f.name);
  out.columns = e.columns;
  out.blocks = e.blocks;
  out.pixels = e.pixels;
  out.art = std::move(art_);
  return out;
}

MaterialAtlas recombine_material_atlas(const ExemplarAtlasOptions& options) {
  ExemplarAtlasSteps steps(options);
  while (steps.step()) {
  }
  return steps.finish();
}

std::shared_ptr<const MaterialAtlas> shared_exemplar_atlas(const ExemplarAtlasOptions& o) {
  check_options(o);
  static std::mutex lock;
  static std::map<std::string, std::weak_ptr<const MaterialAtlas>> held;
  const Bytes encoded = encode_material_exemplar(*o.exemplar);
  std::string key(encoded.begin(), encoded.end());
  key += '|' + js::number_text(o.size) + '|' + js::number_text(o.seed) + '|' + js::number_text(o.variance) + (o.unfinished ? "|u" : "|f");
  {
    const std::lock_guard<std::mutex> guard(lock);
    if (auto hit = held[key].lock()) return hit;
  }
  auto made = std::make_shared<const MaterialAtlas>(recombine_material_atlas(o));
  const std::lock_guard<std::mutex> guard(lock);
  if (auto raced = held[key].lock()) return raced;
  held[key] = made;
  return made;
}

}  // namespace keel::materials
