// packages/tiles/src/atlas.ts: every tile of a system, painted or cut from an artist's sheet. Host maths through keel::jsmath.
#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>
#include <stdexcept>

#include "keel/js_math.hpp"
#include "keel/js_number.hpp"
#include "keel/js_seeded.hpp"
#include "keel/jsmath.hpp"
#include "keel/plain.hpp"
#include "keel/tiles.hpp"

namespace keel::tiles {

namespace {

constexpr double kPi = 3.141592653589793;

double hash(double n) {
  std::uint32_t h = (js::to_uint32(n) ^ 0x9e3779b9u) * 0x85ebca6bu;
  h ^= h >> 13;
  h = h * 0xc2b2ae35u;
  return (h ^ (h >> 16)) / 4294967296.0;
}

struct Wave {
  double a, fu, fw, pu, pw;
};
struct EdgeNoise {
  std::array<Wave, 3> waves{};
  double norm = 0;
  explicit EdgeNoise(double seed) {
    for (int k = 0; k < 3; k += 1) {
      waves[k] = {1 / (k + 1.5), static_cast<double>(k + 1), static_cast<double>((k % 2) + 1), hash(seed * 7 + k) * kPi * 2, hash(seed * 13 + k + 5) * kPi * 2};
      norm = norm + waves[k].a;
    }
  }
  double operator()(double u, double w) const {
    double s = 0;
    for (const Wave& v : waves) s = s + v.a * jsmath::sin(kPi * 2 * v.fu * u + v.pu) * jsmath::cos(kPi * 2 * v.fw * w + v.pw);
    return s / norm;
  }
};

struct Field {
  bool dual;
  double round;
  std::array<double, 4> c{};
  std::array<double, 9> nb{};
  double operator()(double u, double w) const {
    if (dual) {
      const double x = js::min(1, js::max(0, u)), y = js::min(1, js::max(0, w));
      const double sx = x * x * (3 - 2 * x) * round + x * (1 - round), sy = y * y * (3 - 2 * y) * round + y * (1 - round);
      return (c[0] * (1 - sx) + c[1] * sx) * (1 - sy) + (c[2] * (1 - sx) + c[3] * sx) * sy;
    }
    const double cx = js::min(1.999, js::max(0, u + 0.5)), cz = js::min(1.999, js::max(0, w + 0.5));
    const int i = static_cast<int>(std::floor(cx)), j = static_cast<int>(std::floor(cz));
    double fx = cx - i, fz = cz - j;
    fx = fx * fx * (3 - 2 * fx) * round + fx * (1 - round);
    fz = fz * fz * (3 - 2 * fz) * round + fz * (1 - round);
    const auto m = [&](int col, int row_from_south) { return nb[(2 - row_from_south) * 3 + col]; };
    return (m(i, j) * (1 - fx) + m(i + 1, j) * fx) * (1 - fz) + (m(i, j + 1) * (1 - fx) + m(i + 1, j + 1) * fx) * fz;
  }
};

Field tile_field(std::string_view system, int index, double round) {
  Field f{system == "dual16", round};
  if (f.dual) {
    f.c = {(index & 4) != 0 ? 1.0 : 0.0, (index & 2) != 0 ? 1.0 : 0.0, (index & 8) != 0 ? 1.0 : 0.0, (index & 1) != 0 ? 1.0 : 0.0};
    return f;
  }
  const auto nb = tile_neighbourhood(system, index);
  for (int i = 0; i < 9; i += 1) f.nb[i] = nb[i] ? 1 : 0;
  return f;
}

void check_tile(const PaintOptions& o) {
  if (o.tile < 4 || o.tile > 64) throw std::range_error("A painted tile is 4..64 texels.");
}

}  // namespace

Bytes paint_tile(std::string_view system, int index, const PaintOptions& o) {
  check_tile(o);
  const SystemTiles shape = system_tiles(system);
  if (index < 0 || index >= shape.count) throw std::range_error("No such tile in this system.");
  const int tile = o.tile;
  const EdgeNoise noise(o.seed);
  const Field field = tile_field(system, index, o.round);
  const auto inside = [&](int px, int py) {
    const double u = (px + 0.5) / tile, w = 1 - (py + 0.5) / tile;
    return field(u, w) + noise(u, w) * o.rough + o.grow > 0.5;
  };
  Bytes rgba(static_cast<std::size_t>(tile) * tile * 4);
  for (int py = 0; py < tile; py += 1) {
    for (int px = 0; px < tile; px += 1) {
      const std::size_t at = (static_cast<std::size_t>(py) * tile + px) * 4;
      if (inside(px, py)) {
        rgba[at] = !o.rim ? 128 : !inside(px, py - 1) ? 255 : !inside(px, py + 1) ? 0 : 128;
        rgba[at + 3] = 255;
      } else {
        bool shaded = false;
        for (int d = 1; d <= o.shadow && !shaded; d += 1) shaded = inside(px, py - d);
        rgba[at] = shaded ? 0 : 128;
      }
    }
  }
  return rgba;
}

TileAtlasSteps::TileAtlasSteps(std::string_view system, PaintOptions options) : options_(options) {
  check_tile(options_);
  const SystemTiles shape = system_tiles(system);
  count_ = shape.count;
  out_.system = std::string(system);
  out_.tile = options_.tile;
  out_.cols = shape.cols;
  out_.rows = (shape.count + shape.cols - 1) / shape.cols;
  out_.variants = 1;
  out_.width = out_.cols * options_.tile;
  out_.height = out_.rows * options_.tile;
  out_.rgba.resize(static_cast<std::size_t>(out_.width) * out_.height * 4);
  out_.mode = "shade";
}
bool TileAtlasSteps::step() {
  if (at_ >= count_) return false;
  const Bytes tile = paint_tile(out_.system, at_, options_);
  const int t = options_.tile, ox = (at_ % out_.cols) * t, oy = at_ / out_.cols * t;
  for (int y = 0; y < t; y += 1) std::copy_n(tile.begin() + static_cast<std::size_t>(y) * t * 4, static_cast<std::size_t>(t) * 4, out_.rgba.begin() + (static_cast<std::size_t>(oy + y) * out_.width + ox) * 4);
  at_ += 1;
  return at_ < count_;
}
double TileAtlasSteps::progress() const { return static_cast<double>(at_) / count_; }
TileAtlas TileAtlasSteps::finish() {
  while (at_ < count_) step();
  return std::move(out_);
}

TileAtlas paint_tile_atlas(std::string_view system, const PaintOptions& options) {
  TileAtlasSteps steps(system, options);
  return steps.finish();
}

std::shared_ptr<const TileAtlas> shared_tile_atlas(std::string_view system, const PaintOptions& o) {
  static std::mutex lock;
  static std::map<std::string, std::weak_ptr<const TileAtlas>> held;
  std::string key(system);
  for (const double v : {static_cast<double>(o.tile), o.seed, o.rough, o.grow, o.round, o.rim ? 1.0 : 0.0, o.shadow}) key += '|' + js::number_text(v);
  {
    const std::lock_guard<std::mutex> guard(lock);
    if (auto hit = held[key].lock()) return hit;
  }
  auto made = std::make_shared<const TileAtlas>(paint_tile_atlas(system, o));
  const std::lock_guard<std::mutex> guard(lock);
  if (auto raced = held[key].lock()) return raced;
  held[key] = made;
  return made;
}

Bytes save_tile_atlas(const TileAtlas& a) {
  PlainWriter w;
  w.text(a.system);
  for (const int v : {a.tile, a.cols, a.rows, a.variants, a.width, a.height}) w.value<std::int32_t>(v);
  w.array(a.rgba);
  w.text(a.mode);
  return w.take();
}

TileAtlas load_tile_atlas(std::span<const std::uint8_t> bytes) {
  PlainReader r(bytes);
  TileAtlas a;
  a.system = r.text();
  for (int* v : {&a.tile, &a.cols, &a.rows, &a.variants, &a.width, &a.height}) *v = r.value<std::int32_t>();
  a.rgba = r.array<std::uint8_t>();
  a.mode = r.text();
  return a;
}

std::array<int, 2> a2_quarter(int q, bool edge_v, bool edge_h, bool diag) {
  struct Row {
    std::array<int, 2> outer, v_edge, h_edge, inner, centre;
  };
  static const std::array<Row, 4> T{{{{0, 2}, {2, 2}, {0, 4}, {2, 0}, {2, 4}}, {{3, 2}, {1, 2}, {3, 4}, {3, 0}, {1, 4}}, {{0, 5}, {2, 5}, {0, 3}, {2, 1}, {2, 3}}, {{3, 5}, {1, 5}, {3, 3}, {3, 1}, {1, 3}}}};
  const Row& t = T[q];
  if (!edge_v && !edge_h) return t.outer;
  if (!edge_v && edge_h) return t.v_edge;
  if (edge_v && !edge_h) return t.h_edge;
  return diag ? t.centre : t.inner;
}

TileAtlas import_tile_atlas(const AtlasImage& image, const SheetSpec& spec) {
  const double T = spec.tile;
  if (std::floor(T) != T || T < 2 || T > 256) throw std::range_error("A sheet tile is 2..256 texels.");
  if (image.rgba.size() != static_cast<std::size_t>(image.width) * image.height * 4) throw std::runtime_error("The sheet's pixels do not match its size.");
  const bool a2 = spec.layout == "rpgmaker-a2";
  // (The TS's quarter pieces of an odd tile run past its atlas and throw.)
  if (a2 && std::fmod(T, 2) != 0) throw std::range_error("offset is out of bounds");
  const std::string system = a2 ? "blob47" : spec.layout;
  const SystemTiles shape = system_tiles(system);
  const int count = shape.count, cols = shape.cols, rows = (count + cols - 1) / cols;
  const int variants = static_cast<int>(js::max(1, std::floor(spec.variants)));
  const double ax = spec.at[0], ay = spec.at[1];
  const int width = static_cast<int>(cols * T), height = static_cast<int>(rows * T * variants);
  Bytes rgba(static_cast<std::size_t>(width) * height * 4);
  const auto copy = [&](double sx, double sy, double dx, double dy, double w, double h) {
    if (sx < 0 || sy < 0 || sx + w > image.width || sy + h > image.height) throw std::range_error("The sheet is too small for its layout.");
    for (double y = 0; y < h; y += 1) {
      const auto from = static_cast<std::size_t>(((sy + y) * image.width + sx) * 4), to = static_cast<std::size_t>(((sy + y) * image.width + sx + w) * 4);
      const auto at = static_cast<std::size_t>(((dy + y) * width + dx) * 4);
      std::copy(image.rgba.begin() + from, image.rgba.begin() + to, rgba.begin() + at);
    }
  };
  const int block_w = a2 ? 2 : cols;
  for (int v = 0; v < variants; v += 1) {
    const double bx = (ax + v * block_w) * T, by = ay * T;
    for (int index = 0; index < count; index += 1) {
      const double dx = (index % cols) * T, dy = (index / cols + v * rows) * T;
      if (a2) {
        const int m = blob47()[index];
        const auto bit = [&](int k) { return (m & (1 << k)) != 0; };
        const double h = T / 2;
        const std::array<std::array<bool, 3>, 4> quads{{{bit(0), bit(6), bit(7)}, {bit(0), bit(2), bit(1)}, {bit(4), bit(6), bit(5)}, {bit(4), bit(2), bit(3)}}};
        for (int q = 0; q < 4; q += 1) {
          const auto qp = a2_quarter(q, quads[q][0], quads[q][1], quads[q][2]);
          copy(bx + qp[0] * h, by + qp[1] * h, dx + (q % 2) * h, dy + (q / 2) * h, h, h);
        }
      } else {
        const int from = index < static_cast<int>(spec.order.size()) ? spec.order[index] : index;
        copy(bx + (from % cols) * T, by + (from / cols) * T, dx, dy, T, T);
      }
    }
  }
  return {system, static_cast<int>(T), cols, rows, variants, width, height, std::move(rgba), "color"};
}

}  // namespace keel::tiles
