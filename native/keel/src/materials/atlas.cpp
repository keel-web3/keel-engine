// packages/materials/src/atlas.ts: bark, leaves, blossom and snow painted from a seed. Fields are Float32 as in the TS: stores
// round to float, arithmetic stays double. Host maths through keel::jsmath; every draw keeps the TS's order.
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <mutex>
#include <stdexcept>

#include "keel/dmath.hpp"
#include "keel/js_math.hpp"
#include "keel/js_number.hpp"
#include "keel/js_seeded.hpp"
#include "keel/jsmath.hpp"
#include "keel/materials.hpp"
#include "keel/plain.hpp"

namespace keel::materials {

namespace {

constexpr double kPi = 3.141592653589793;
using RGB = std::array<double, 3>;

RGB rgb(const std::string& hex) {
  const auto digit = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; };
  bool ok = hex.size() == 7 && hex[0] == '#';
  int n = 0;
  for (std::size_t i = 1; ok && i < 7; i += 1) {
    ok = digit(hex[i]) >= 0;
    n = n * 16 + digit(hex[i]);
  }
  if (!ok) throw std::invalid_argument("A material colour is #rrggbb, not " + hex + ".");
  return {static_cast<double>((n >> 16) & 255), static_cast<double>((n >> 8) & 255), static_cast<double>(n & 255)};
}

double clamp01(double t) { return t < 0 ? 0 : t > 1 ? 1 : t; }
double smooth(double a, double b, double t) {
  const double x = clamp01((t - a) / (b - a));
  return x * x * (3 - 2 * x);
}
double fract(double t) { return t - std::floor(t); }

using Knots = std::vector<std::array<double, 2>>;
double knots(const Knots& table, double t) {
  std::size_t i = 1;
  while (i < table.size() - 1 && t > table[i][0]) i += 1;
  const auto& a = table[i - 1];
  const auto& b = table[i];
  return a[1] + (b[1] - a[1]) * clamp01((t - a[0]) / (b[0] - a[0]));
}

class Noise {
 public:
  Noise(const Rand& rand, int size) : size_(size), grid_((size + 1) * (size + 1)) {
    for (double& v : grid_) v = rand();
  }
  double operator()(double x, double y) const {
    const double gx = clamp01(x) * size_, gy = clamp01(y) * size_;
    const int ix = static_cast<int>(js::min(size_ - 1, std::floor(gx))), iy = static_cast<int>(js::min(size_ - 1, std::floor(gy)));
    const double fx = gx - ix, fy = gy - iy;
    const double sx = fx * fx * (3 - 2 * fx), sy = fy * fy * (3 - 2 * fy);
    const auto at = [&](int i, int j) { return grid_[j * (size_ + 1) + i]; };
    const double top = at(ix, iy) + (at(ix + 1, iy) - at(ix, iy)) * sx;
    const double bottom = at(ix, iy + 1) + (at(ix + 1, iy + 1) - at(ix, iy + 1)) * sx;
    return top + (bottom - top) * sy;
  }

 private:
  int size_;
  std::vector<double> grid_;
};

struct Block {
  int n, columns, side;
  std::vector<float> field, lean;
  Block(int n_, int columns_) : n(n_), columns(columns_), side(n_ * columns_), field(side * side), lean(side * side) {}
  bool inside(int x, int y) const { return x >= 0 && y >= 0 && x < side && y < side; }
};

void shade_rows(Block& block, const Knots& table) {
  for (int y = 0; y < block.side; y += 1) {
    const double f = knots(table, (y + 0.5) / block.side);
    for (int x = 0; x < block.side; x += 1) block.field[y * block.side + x] = static_cast<float>(block.field[y * block.side + x] * f);
  }
}

const Knots kPlate = {{0, 0.34}, {0.07, 0.6}, {0.28, 0.86}, {0.6, 0.74}, {0.72, 0.52}, {0.92, 0.4}, {1, 0.06}};

void bark(Block& block, const Rand& rand, double variance) {
  const int n = block.n, side = block.side;
  auto& field = block.field;
  const Noise grain(rand, 24);
  for (int c = 0; c < block.columns; c += 1) {
    const int x0 = c * n;
    double y0 = -std::floor(rand() * n * 1.4);
    while (y0 < side) {
      const double length = jsmath::round(n * (1 + rand() * (1 + variance)));
      const double y1 = y0 + length;
      const double gain = 1 + (rand() - 0.5) * 0.24 * (0.5 + variance);
      struct Furrow {
        double x, from, to;
      };
      std::vector<Furrow> furrows;
      const int count = 2 + static_cast<int>(std::floor(rand() * 2.2));
      for (int k = 0; k < count; k += 1) {
        const double x = 2 + jsmath::round(((k + 0.5 + (rand() - 0.5) * 0.6) / count) * (n - 5));
        const double reach = jsmath::round(length * (0.45 + rand() * 0.55));
        if (rand() < 0.6) furrows.push_back({x, y0 + 1, y0 + 1 + reach});
        else furrows.push_back({x, y1 - 1 - reach, y1 - 1});
      }
      for (double y = js::max(0, y0); y < js::min(side, y1); y += 1) {
        const double along = (y - y0) / length;
        std::vector<double> open;
        for (const Furrow& f : furrows)
          if (y >= f.from && y < f.to) open.push_back(f.x);
        std::stable_sort(open.begin(), open.end());
        std::vector<double> walls{0};
        walls.insert(walls.end(), open.begin(), open.end());
        walls.push_back(n - 1);
        for (int x = 0; x < n; x += 1) {
          double t = knots(kPlate, static_cast<double>(x) / (n - 1)) * gain;
          if (std::find(open.begin(), open.end(), x) != open.end()) t *= 0.42;
          else {
            std::size_t w = 0;
            while (x > walls[w + 1]) w += 1;
            const double a = walls[w], b = walls[w + 1], r = (x - a) / js::max(1, b - a);
            t *= 0.82 + 0.36 * jsmath::sin(kPi * js::min(1, r * 1.25)) * (1 - 0.35 * r);
          }
          if (y == y0) t *= 0.15;
          else if (y == y0 + 1) t *= x > 0 && x < n - 1 ? 1.12 : 0.6;
          else if (y == y1 - 1) t *= 0.72;
          t *= 1 - 0.12 * along;
          t += (grain(static_cast<double>(x0 + x) / side, (y / side) * 0.35) - 0.5) * 0.14;
          field[static_cast<int>(y) * side + x0 + x] = static_cast<float>(t);
        }
      }
      y0 = y1;
    }
  }
  shade_rows(block, {{0, 1.16}, {0.17, 1}, {0.8, 1}, {1, 0.8}});
}

struct Leaflet {
  double x, y, along, across, angle, lobes, tone;
};
struct LeafAt {
  double edge, lit;
  bool rib;
};
LeafAt leaflet(const Leaflet& l, double x, double y) {
  const double dx = x - l.x, dy = y - l.y;
  const double c = jsmath::cos(l.angle), s = jsmath::sin(l.angle);
  const double a = (dx * c + dy * s) / l.along, b = (-dx * s + dy * c) / l.across;
  const double r = dhypot(a, b), theta = jsmath::atan2(b, a);
  const double outline = 1 + 0.1 * jsmath::cos(theta * l.lobes) - 0.12 * js::max(0, -a);
  return {r - outline, clamp01(0.5 - ((dx + dy) / (l.along + l.across)) * 0.9), std::fabs(b * l.across) < 0.55 && a < 0.7};
}

void leaves(Block& block, const Rand& rand, double variance, double size, const std::function<double(const Rand&)>& lean) {
  const int n = block.n, side = block.side;
  auto& field = block.field;
  Bytes cover(static_cast<std::size_t>(side) * side);
  const Noise ground(rand, block.columns * 3);
  std::vector<double> cell_lean;
  for (int cell = 0; cell < block.columns * block.columns; cell += 1) cell_lean.push_back(lean(rand));
  for (int y = 0; y < side; y += 1) {
    for (int x = 0; x < side; x += 1) {
      const double v = (y % n + 0.5) / n;
      const int edge = std::min({x % n, y % n, n - 1 - (x % n), n - 1 - (y % n)});
      const double rim = 0.25 + 0.75 * smooth(-0.5, 2.5, edge);
      field[y * side + x] = static_cast<float>(rim * (0.4 + 0.08 * (1 - v) + (ground(static_cast<double>(x) / side, static_cast<double>(y) / side) - 0.5) * 0.16));
      block.lean[y * side + x] = static_cast<float>(cell_lean[y / n * block.columns + x / n]);
    }
  }
  struct Rosette {
    double x, y, r, lean;
  };
  std::vector<Rosette> rosettes;
  for (int cell = 0; cell < block.columns * block.columns; cell += 1) {
    const int cx = (cell % block.columns) * n, cy = cell / block.columns * n;
    const double r = n * size * (1 + (rand() - 0.5) * 0.3 * (0.5 + variance));
    const double px = cx + n * (0.5 + (rand() - 0.5) * 0.2);
    const double py = cy + n * (0.46 + (rand() - 0.5) * 0.14);
    rosettes.push_back({px, py, r, cell_lean[cell]});
    if (rand() < 0.12 + variance * 0.2) {
      const bool right = rand() < 0.5;
      const double qx = cx + (right ? n : n * (0.3 + rand() * 0.4));
      const double qy = cy + (right ? n * (0.3 + rand() * 0.5) : n);
      rosettes.push_back({qx, qy, r * 0.62, cell_lean[cell]});
    }
  }
  for (const Rosette& rosette : rosettes) {
    const int count = 5 + static_cast<int>(std::floor(rand() * 3));
    const double turn = rand() * kPi * 2;
    std::vector<Leaflet> list;
    for (int i = 0; i < count; i += 1) {
      const double angle = turn + (static_cast<double>(i) / count) * kPi * 2 + (rand() - 0.5) * 0.5;
      const double reach = rosette.r * (0.52 + rand() * 0.12);
      Leaflet l{};
      l.x = rosette.x + jsmath::cos(angle) * reach;
      l.y = rosette.y + jsmath::sin(angle) * reach;
      l.along = rosette.r * (0.52 + rand() * 0.1);
      l.across = rosette.r * (0.42 + rand() * 0.08);
      l.angle = angle;
      l.lobes = 5 + std::floor(rand() * 2);
      l.tone = 0.84 + rand() * 0.16;
      list.push_back(l);
    }
    std::stable_sort(list.begin(), list.end(), [](const Leaflet& a, const Leaflet& b) { return a.y < b.y; });
    const double reach_max = rosette.r * 1.3;
    list.push_back({rosette.x, rosette.y, rosette.r * 0.32, rosette.r * 0.32, 0, 5, 0.95});
    for (const Leaflet& l : list) {
      for (double y = std::floor(rosette.y - reach_max); y <= rosette.y + reach_max; y += 1) {
        for (double x = std::floor(rosette.x - reach_max); x <= rosette.x + reach_max; x += 1) {
          if (!block.inside(static_cast<int>(x), static_cast<int>(y))) continue;
          const LeafAt at = leaflet(l, x + 0.5, y + 0.5);
          if (at.edge > 0) continue;
          const std::size_t i = static_cast<std::size_t>(y) * side + static_cast<std::size_t>(x);
          const double outline = at.edge > -0.2 ? 0.7 : 1;
          field[i] = static_cast<float>((0.6 + 0.4 * at.lit) * l.tone * outline * (at.rib ? 0.88 : 1) + 0.25);
          block.lean[i] = static_cast<float>(rosette.lean);
          cover[i] = 1;
        }
      }
    }
  }
  for (int y = side - 1; y > 0; y -= 1) {
    for (int x = side - 1; x > 0; x -= 1) {
      const int i = y * side + x;
      if (cover[i] == 0 && cover[i - side - 1] == 1) field[i] = static_cast<float>(field[i] * 0.7);
    }
  }
}

void snow(Block& block, const Rand& rand, double variance) {
  const int n = block.n, side = block.side;
  auto& field = block.field;
  const Noise drift(rand, block.columns * 2);
  for (int cell = 0; cell < block.columns * block.columns; cell += 1) {
    const int cx = (cell % block.columns) * n, cy = cell / block.columns * n;
    const double hx = 0.5 + (rand() - 0.5) * 0.1 * (0.5 + variance);
    const double hy = 0.42 + (rand() - 0.5) * 0.1;
    const double gain = 1 + (rand() - 0.5) * 0.1 * (0.5 + variance);
    const double phase = rand() * 6;
    const double spacing = 4.5 + rand() * 1.5;
    std::array<std::array<double, 2>, 4> lumps{};
    for (auto& l : lumps) {
      l[0] = rand() * kPi * 2;
      l[1] = 0.025 + rand() * 0.035 * (0.5 + variance);
    }
    for (int y = 0; y < n; y += 1) {
      for (int x = 0; x < n; x += 1) {
        const double u = (x + 0.5) / n, v = (y + 0.5) / n;
        const double angle = jsmath::atan2(v - hy, u - hx);
        double lump = 0;
        for (int k = 0; k < 4; k += 1) lump = lump + lumps[k][1] * jsmath::sin(angle * (k + 2) + lumps[k][0]);
        const double d = jsmath::pow(std::fabs(u - hx) / 0.6, 2.4) + jsmath::pow(std::fabs(v - hy) / (v < hy ? 0.55 : 0.92), 2.4) + lump;
        const double pillow = (0.36 + 0.64 * jsmath::pow(smooth(0, 1, 1 - d), 0.85)) * (0.86 + 0.14 * smooth(0, 0.3, v)) * (1 - 0.2 * smooth(0.35, 1, v));
        const double crease = fract((x * 0.6 - (n - y) + phase) / spacing);
        const double wind = crease < 0.2 ? -0.05 : crease < 0.4 ? 0.02 : 0;
        const int X = cx + x, Y = cy + y;
        field[Y * side + X] = static_cast<float>((pillow + wind * smooth(0.3, 0.7, pillow)) * gain + (drift(static_cast<double>(X) / side, static_cast<double>(Y) / side) - 0.5) * 0.06);
      }
    }
  }
  shade_rows(block, {{0, 1}, {0.3, 0.98}, {0.6, 0.9}, {0.72, 0.62}, {1, 0.48}});
}

std::function<double(const Rand&)> leaning(double share) {
  return [share](const Rand& rand) { return rand() < share ? 0.7 + rand() * 0.3 : rand() * 0.3; };
}

bool has_painter(std::string_view family) {
  const auto& all = material_families();
  return std::find(all.begin(), all.end(), family) != all.end();
}
void run_painter(std::string_view family, Block& block, const Rand& rand, double variance) {
  if (family == "bark") bark(block, rand, variance);
  else if (family == "foliage") leaves(block, rand, variance, 0.44, leaning(0.4));
  else if (family == "autumn") leaves(block, rand, variance, 0.47, leaning(0.25 + variance * 0.1));
  else if (family == "blossom") leaves(block, rand, variance, 0.42, leaning(0.35));
  else if (family == "snow") snow(block, rand, variance);
  else throw std::runtime_error("Unknown material family " + std::string(family) + ".");
}

void colour(const Block& block, const std::vector<RGB>& ramp, const std::vector<RGB>& accent, Bytes& out, int width, int ox, int oy, const std::vector<float>& cell_gain) {
  const int side = block.side, count = side * side;
  std::vector<std::uint32_t> order(count);
  std::vector<float> value(count);
  for (int i = 0; i < count; i += 1) {
    order[i] = i;
    value[i] = static_cast<float>(block.field[i] * static_cast<double>(cell_gain[i / side / block.n * block.columns + (i % side) / block.n]));
  }
  std::sort(order.begin(), order.end(), [&](std::uint32_t a, std::uint32_t b) { return value[a] != value[b] ? value[a] < value[b] : a < b; });
  const auto at = [](const std::vector<RGB>& r, double pos, int k) {
    const double p = clamp01(pos) * static_cast<double>(r.size()) - 0.5;
    const int i = static_cast<int>(js::max(0, js::min(static_cast<double>(r.size()) - 2, std::floor(p))));
    const double f = clamp01(p - i);
    return r[i][k] + (r[i + 1][k] - r[i][k]) * f;
  };
  for (int rank = 0; rank < count; rank += 1) {
    const int i = static_cast<int>(order[rank]);
    const double pos = (rank + 0.5) / count, w = block.lean[i];
    const int o = ((oy + i / side) * width + ox + (i % side)) * 3;
    for (int k = 0; k < 3; k += 1) out[o + k] = static_cast<std::uint8_t>(jsmath::round(at(ramp, pos, k) * (1 - w) + at(accent, pos, k) * w));
  }
}

void check_options(const MaterialAtlasOptions& o) {
  if (o.families.empty()) throw std::range_error("A material atlas paints at least one family.");
  for (const std::string& f : o.families)
    if (!has_painter(f)) throw std::runtime_error("Unknown material family " + f + ".");
  if (o.columns < 1 || o.columns > 16) throw std::range_error("A family block is 1..16 cells a side.");
  if (o.pixels < 8 || o.pixels > 64) throw std::range_error("A cell is 8..64 art pixels a side.");
  if (o.size < 16 || o.size > 4096) throw std::range_error("A material atlas is 16..4096 texels wide.");
  if (!(o.variance >= 0 && o.variance <= 1)) throw std::range_error("Variance is 0..1.");
}

int blocks_for(std::size_t families) { return static_cast<int>(std::ceil(std::sqrt(static_cast<double>(families)))); }

Bytes paint_block(const MaterialAtlasOptions& o, int f) {
  const std::string& family = o.families[f];
  const auto own = o.palettes.find(family);
  const MaterialPalette& palette = own != o.palettes.end() ? own->second : material_palette(family);
  if (palette.ramp.size() < 2) throw std::range_error("The " + family + " ramp needs 2 or more colours.");
  std::vector<RGB> ramp, accent;
  for (const std::string& c : palette.ramp) ramp.push_back(rgb(c));
  for (const std::string& c : palette.accent ? *palette.accent : palette.ramp) accent.push_back(rgb(c));
  const std::uint32_t mix = js::to_uint32(o.seed) * 0x9e3779b1u ^ (static_cast<std::uint32_t>(f + 1) * 0x85ebca6bu);
  const Rand rand = js::Seeded(mix);
  Block block(o.pixels, o.columns);
  run_painter(family, block, rand, o.variance);
  std::vector<float> cell_gain(static_cast<std::size_t>(o.columns) * o.columns);
  for (float& g : cell_gain) g = static_cast<float>(1 + (rand() - 0.5) * 0.16 * o.variance);
  Bytes rgb_block(static_cast<std::size_t>(block.side) * block.side * 3);
  colour(block, ramp, accent, rgb_block, block.side, 0, 0, cell_gain);
  return rgb_block;
}

std::string options_key(const MaterialAtlasOptions& o) {
  std::string key;
  for (const std::string& f : o.families) key += f + ",";
  key += '|' + js::number_text(o.columns) + '|' + js::number_text(o.pixels) + '|' + js::number_text(o.size) + '|' + js::number_text(o.seed) + '|' + js::number_text(o.variance);
  for (const auto& [name, p] : o.palettes) {
    key += '|' + name + ':';
    for (const std::string& c : p.ramp) key += c;
    if (p.accent) {
      key += '/';
      for (const std::string& c : *p.accent) key += c;
    }
  }
  return key;
}

void write_raster(PlainWriter& w, const Raster& r) {
  w.value<std::int32_t>(r.width);
  w.value<std::int32_t>(r.height);
  w.array(r.rgba);
}
Raster read_raster(PlainReader& r) {
  Raster out;
  out.width = r.value<std::int32_t>();
  out.height = r.value<std::int32_t>();
  out.rgba = r.array<std::uint8_t>();
  return out;
}

}  // namespace

const std::vector<std::string>& material_families() {
  static const std::vector<std::string> all{"bark", "foliage", "autumn", "blossom", "snow"};
  return all;
}

const MaterialPalette& material_palette(std::string_view family) {
  static const std::map<std::string, MaterialPalette, std::less<>> all{
      {"bark", {{"#0d0c0d", "#171412", "#1d1815", "#221c18", "#271f1a", "#2c231d", "#322720", "#392c23", "#413227", "#4b392c", "#584233", "#6c513e"}, std::nullopt}},
      {"foliage", {{"#0e220b", "#1b310d", "#243b0e", "#2c4410", "#344e12", "#3d5815", "#476319", "#516f1d", "#5d7b20", "#6b8923", "#7b9727", "#92ab31"}, std::vector<std::string>{"#081a0c", "#102610", "#152d13", "#193315", "#1e3a18", "#24411c", "#2b4a20", "#325425", "#3b5e2b", "#446930", "#53782e", "#7b982d"}}},
      {"autumn", {{"#301406", "#481d07", "#572406", "#642a08", "#712f08", "#7d3609", "#8c3e0b", "#9c480d", "#ae5310", "#be5f12", "#d06c14", "#e2821c"}, std::vector<std::string>{"#2b1009", "#3b140c", "#46170e", "#50190f", "#5b1b11", "#661e13", "#732315", "#812619", "#8f2a1b", "#9f2f1d", "#ac3521", "#c04226"}}},
      {"blossom", {{"#2a0f1a", "#3d1626", "#4e1e31", "#5f283d", "#70334a", "#823f58", "#944c67", "#a65b77", "#b86c88", "#c97f9a", "#d995ad", "#e8b0c4"}, std::vector<std::string>{"#2c1424", "#401d33", "#522741", "#63324f", "#743e5e", "#864b6d", "#98597d", "#aa698e", "#bb7a9f", "#cb8eb1", "#dba4c3", "#ebc0d7"}}},
      {"snow", {{"#1f3140", "#3a5165", "#546c82", "#6e879e", "#8a9fb5", "#a2b3c5", "#b6c3d1", "#c7d0dc", "#d4dae3", "#dee2e8", "#e5e7ec", "#ededf0"}, std::nullopt}},
  };
  const auto it = all.find(family);
  if (it == all.end()) throw std::runtime_error("Unknown material family " + std::string(family) + ".");
  return it->second;
}

std::vector<float> paint_material_field(std::string_view family, int pixels, int columns, const Rand& rand, double variance) {
  Block block(pixels, columns);
  run_painter(family, block, rand, variance);
  return std::move(block.field);
}

Raster paint_family(const MaterialAtlasOptions& options, int f) {
  check_options(options);
  if (f < 0 || f >= static_cast<int>(options.families.size())) throw std::range_error("No such family in these options.");
  const Bytes block = paint_block(options, f);
  const int side = options.pixels * options.columns;
  Raster out{side, side, Bytes(block.size() / 3 * 4)};
  for (std::size_t i = 0; i < block.size() / 3; i += 1) {
    std::copy_n(block.begin() + i * 3, 3, out.rgba.begin() + i * 4);
    out.rgba[i * 4 + 3] = 255;
  }
  return out;
}

Raster paint_cell(const MaterialAtlasOptions& options, int f, int c) {
  const Raster block = paint_family(options, f);
  const int n = options.pixels, x0 = (c % options.columns) * n, y0 = c / options.columns * n;
  Raster out{n, n, Bytes(static_cast<std::size_t>(n) * n * 4)};
  for (int y = 0; y < n; y += 1) std::copy_n(block.rgba.begin() + (static_cast<std::size_t>(y0 + y) * block.width + x0) * 4, static_cast<std::size_t>(n) * 4, out.rgba.begin() + static_cast<std::size_t>(y) * n * 4);
  return out;
}

MaterialAtlasSteps::MaterialAtlasSteps(MaterialAtlasOptions options) : options_(std::move(options)) {
  check_options(options_);
  const int blocks = blocks_for(options_.families.size()), rows = (static_cast<int>(options_.families.size()) + blocks - 1) / blocks;
  side_ = options_.columns * options_.pixels;
  art_w_ = blocks * side_;
  art_h_ = rows * side_;
  out_.families = options_.families;
  out_.columns = options_.columns;
  out_.blocks = blocks;
  out_.pixels = options_.pixels;
  out_.art = {art_w_, art_h_, Bytes(static_cast<std::size_t>(art_w_) * art_h_ * 4)};
  // An unused block is opaque black: the TS writes alpha everywhere.
  for (std::size_t i = 3; i < out_.art.rgba.size(); i += 4) out_.art.rgba[i] = 255;
}
bool MaterialAtlasSteps::step() {
  if (at_ >= static_cast<int>(options_.families.size())) return false;
  const Raster block = paint_family(options_, at_);
  const int bx = (at_ % out_.blocks) * side_, by = at_ / out_.blocks * side_;
  for (int y = 0; y < side_; y += 1) std::copy_n(block.rgba.begin() + static_cast<std::size_t>(y) * side_ * 4, static_cast<std::size_t>(side_) * 4, out_.art.rgba.begin() + (static_cast<std::size_t>(by + y) * art_w_ + bx) * 4);
  at_ += 1;
  return at_ < static_cast<int>(options_.families.size());
}
double MaterialAtlasSteps::progress() const { return static_cast<double>(at_) / static_cast<double>(options_.families.size()); }
MaterialAtlas MaterialAtlasSteps::finish() {
  while (at_ < static_cast<int>(options_.families.size())) step();
  const int width = options_.size, height = static_cast<int>(jsmath::round((static_cast<double>(options_.size) * art_h_) / art_w_));
  out_.width = width;
  out_.height = height;
  out_.rgba = resample_nearest(out_.art, width, height).rgba;
  return std::move(out_);
}

MaterialAtlas paint_procedural_atlas(const MaterialAtlasOptions& options) {
  MaterialAtlasSteps steps(options);
  while (steps.step()) {
  }
  return steps.finish();
}

CellRegion material_cell(const MaterialAtlas& atlas, std::string_view family, double variant) {
  const auto it = std::find(atlas.families.begin(), atlas.families.end(), family);
  if (it == atlas.families.end()) throw std::runtime_error("The material atlas has no " + std::string(family) + ".");
  const int f = static_cast<int>(it - atlas.families.begin());
  const int cells = atlas.columns * atlas.columns;
  const int slot = static_cast<int>(std::fmod(std::fmod(std::floor(variant), cells) + cells, cells));
  const int rows = (static_cast<int>(atlas.families.size()) + atlas.blocks - 1) / atlas.blocks;
  const double w = 1.0 / (atlas.blocks * atlas.columns), h = 1.0 / (rows * atlas.columns);
  return {((f % atlas.blocks) * atlas.columns + (slot % atlas.columns)) * w, (f / atlas.blocks * atlas.columns + slot / atlas.columns) * h, w, h};
}

Raster cell_art(const MaterialAtlas& atlas, std::string_view family, double variant) {
  const CellRegion c = material_cell(atlas, family, variant);
  const int n = atlas.pixels, x0 = static_cast<int>(jsmath::round(c.x * atlas.art.width)), y0 = static_cast<int>(jsmath::round(c.y * atlas.art.height));
  Raster out{n, n, Bytes(static_cast<std::size_t>(n) * n * 4)};
  for (int y = 0; y < n; y += 1) std::copy_n(atlas.art.rgba.begin() + (static_cast<std::size_t>(y0 + y) * atlas.art.width + x0) * 4, static_cast<std::size_t>(n) * 4, out.rgba.begin() + static_cast<std::size_t>(y) * n * 4);
  return out;
}

std::shared_ptr<const MaterialAtlas> shared_procedural_atlas(const MaterialAtlasOptions& options) {
  static std::mutex lock;
  static std::map<std::string, std::weak_ptr<const MaterialAtlas>> held;
  const std::string key = options_key(options);
  {
    const std::lock_guard<std::mutex> guard(lock);
    if (auto hit = held[key].lock()) return hit;
  }
  auto made = std::make_shared<const MaterialAtlas>(paint_procedural_atlas(options));
  const std::lock_guard<std::mutex> guard(lock);
  if (auto raced = held[key].lock()) return raced;
  held[key] = made;
  return made;
}

Bytes save_atlas(const MaterialAtlas& atlas) {
  PlainWriter w;
  w.value<std::int32_t>(atlas.width);
  w.value<std::int32_t>(atlas.height);
  w.array(atlas.rgba);
  w.value<std::uint64_t>(atlas.families.size());
  for (const std::string& f : atlas.families) w.text(f);
  w.value<std::int32_t>(atlas.columns);
  w.value<std::int32_t>(atlas.blocks);
  w.value<std::int32_t>(atlas.pixels);
  write_raster(w, atlas.art);
  return w.take();
}

MaterialAtlas load_atlas(std::span<const std::uint8_t> bytes) {
  PlainReader r(bytes);
  MaterialAtlas a;
  a.width = r.value<std::int32_t>();
  a.height = r.value<std::int32_t>();
  a.rgba = r.array<std::uint8_t>();
  const auto n = r.value<std::uint64_t>();
  for (std::uint64_t i = 0; i < n; i += 1) a.families.push_back(r.text());
  a.columns = r.value<std::int32_t>();
  a.blocks = r.value<std::int32_t>();
  a.pixels = r.value<std::int32_t>();
  a.art = read_raster(r);
  return a;
}

std::vector<MaterialPart> material_parts(const MaterialAtlas& atlas) {
  std::vector<MaterialPart> out;
  const int cells = atlas.columns * atlas.columns;
  for (int f = 0; f < static_cast<int>(atlas.families.size()); f += 1) {
    out.push_back({atlas.families[f], "family", f, f, -1});
    for (int c = 0; c < cells; c += 1) out.push_back({atlas.families[f] + ".cell[" + std::to_string(c) + "]", "cell", f * cells + c, f, c});
  }
  return out;
}

}  // namespace keel::materials
