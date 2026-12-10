// Foliage sprites as pixel art: packages/flora/src/sprites.ts. Red is the shade step, green the part, alpha drawn or empty, and rows
// run up from the root.
#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>
#include <numbers>
#include <stdexcept>

#include "keel/flora.hpp"
#include "keel/js_math.hpp"
#include "keel/js_seeded.hpp"
#include "keel/jsmath.hpp"
#include "keel/plain.hpp"

namespace keel::flora {
namespace {

constexpr int kLeaf = 0, kStem = 1, kBlossom = 2, kEye = 3;
constexpr double kPi = std::numbers::pi;
using Rand = std::function<double()>;

struct BladeLook {
  int thick = 1;
  bool tip = true;
};

class Sprite {
 public:
  Sprite(int width, int height) : w(width), h(height), data(static_cast<std::size_t>(width) * height * 4) {}
  void px(double x, double y, double shade, int role) {
    const double ix = jsmath::round(x), iy = jsmath::round(y);
    if (ix < 0 || iy < 0 || ix >= w || iy >= h) return;
    const std::size_t o = static_cast<std::size_t>(iy * w + ix) * 4;
    data[o] = static_cast<std::uint8_t>(js::max(0, js::min(3, shade)) * 85);
    data[o + 1] = static_cast<std::uint8_t>(role * 85);
    data[o + 3] = 255;
  }
  std::array<double, 2> blade(double x0, double length, double lean, double shade, int role, BladeLook look = {}) {
    const double steps = js::max(2, std::ceil(length * 1.5));
    double x = x0, y = 0;
    for (double i = 0; i <= steps; i += 1) {
      const double t = i / steps;
      x = x0 + lean * t * t;
      y = t * length;
      const double s = shade + (look.tip && t > 0.72 ? 1 : 0) - (t < 0.2 ? 1 : 0);
      px(x, y, s, role);
      if (look.thick > 1 && t < 0.45) px(x + 1, y, s - 1, role);
    }
    return {x, y};
  }
  void disc(double cx, double cy, int r, double shade, int role) {
    for (int y = -r; y <= r; y += 1)
      for (int x = -r; x <= r; x += 1) {
        if (x * x + y * y > r * r + r * 0.6) continue;
        const double s = shade + (y > 0 && x <= 0 ? 1 : 0) - (y < -r * 0.4 ? 1 : 0);
        px(cx + x, cy + y, s, role);
      }
  }
  int w, h;
  Bytes data;
};

double fl(double v) { return std::floor(v); }

void grass(Sprite& s, const Rand& r) {
  const double n = 5 + fl(r() * 4), W = s.w, H = s.h;
  for (double i = 0; i < n; i += 1) {
    const double x0 = W * 0.5 + (r() - 0.5) * W * 0.55;
    const double out = (x0 - W * 0.5) / (W * 0.5);
    const double length = H * (0.32 + r() * 0.36);
    const double lean = out * W * 0.3 + (r() - 0.5) * 3;
    const double shade = 1 + fl(r() * 2.4);
    s.blade(x0, length, lean, shade, kLeaf);
  }
}

void tall_grass(Sprite& s, const Rand& r) {
  const double n = 3 + fl(r() * 3), W = s.w, H = s.h;
  for (double i = 0; i < n; i += 1) {
    const double x0 = W * 0.5 + (r() - 0.5) * W * 0.4;
    const double length = H * (0.62 + r() * 0.36);
    const double lean = (x0 - W * 0.5) * 0.9 + (r() - 0.5) * 4;
    const double shade = 1 + fl(r() * 2);
    const auto [tx, ty] = s.blade(x0, length, lean, shade, kLeaf);
    if (r() < 0.55)
      for (int k = 0; k < 3; k += 1) s.px(tx + (k % 2), ty - k, 3 - (k == 2 ? 1 : 0), kStem);
  }
  for (int i = 0; i < 3; i += 1) {
    const double x = W * 0.5 + (r() - 0.5) * 6;
    const double lean = (r() - 0.5) * 6;
    s.blade(x, H * 0.25, lean, 1, kLeaf);
  }
}

void clover(Sprite& s, const Rand& r) {
  const double n = 2 + fl(r() * 3), W = s.w, H = s.h;
  for (double i = 0; i < n; i += 1) {
    const double cx = 3 + r() * (W - 6), top = 3 + r() * H * 0.22;
    s.blade(cx, top, (r() - 0.5) * 2, 0, kStem, {.tip = false});
    for (int k = 0; k < 3; k += 1) {
      const double a = kPi * 0.5 + (k - 1) * 2.1;
      s.disc(cx + jsmath::cos(a) * 1.6, top + jsmath::sin(a) * 1.4, 1, 2, kLeaf);
    }
    if (r() < 0.3) s.disc(cx, top + 2.5, 1, 2, kBlossom);
  }
}

void daisy(Sprite& s, const Rand& r) {
  const double n = 1 + fl(r() * 3), W = s.w, H = s.h;
  for (double i = 0; i < n; i += 1) {
    const double x0 = W * 0.5 + (r() - 0.5) * W * 0.45;
    const double length = H * (0.4 + r() * 0.42);
    const auto [tx, ty] = s.blade(x0, length, (r() - 0.5) * 4, 1, kStem, {.tip = false});
    for (int k = 0; k < 8; k += 1) {
      const double a = (k / 8.0) * kPi * 2;
      s.px(tx + jsmath::round(jsmath::cos(a) * 2), ty + jsmath::round(jsmath::sin(a) * 1.6), k < 4 ? 3 : 2, kBlossom);
    }
    s.px(tx, ty, 2, kEye);
  }
  grass(s, [&] { return r() * 0.6; });
}

void tulip(Sprite& s, const Rand& r) {
  const double n = 1 + fl(r() * 2), W = s.w, H = s.h;
  for (double i = 0; i < n; i += 1) {
    const double x0 = W * 0.5 + (r() - 0.5) * W * 0.4;
    const double length = H * (0.45 + r() * 0.35);
    const auto [tx, ty] = s.blade(x0, length, (r() - 0.5) * 3, 1, kStem, {.tip = false});
    for (int y = -2; y <= 1; y += 1)
      for (int x = -1; x <= 1; x += 1)
        if (!(y == 1 && x == 0)) s.px(tx + x, ty + y, x < 0 ? 3 : x > 0 ? 1 : 2, kBlossom);
    s.blade(x0, H * 0.35, -3 - r() * 2, 2, kLeaf);
    s.blade(x0, H * 0.3, 3 + r() * 2, 1, kLeaf);
  }
}

void bell(Sprite& s, const Rand& r) {
  const double W = s.w, H = s.h;
  const double x0 = W * 0.5 + (r() - 0.5) * 3;
  const double length = H * (0.6 + r() * 0.3);
  const auto [tx, ty] = s.blade(x0, length, (r() - 0.5) * 2, 1, kStem, {.tip = false});
  const double bells = 2 + fl(r() * 3);
  for (int k = 0; k < bells; k += 1) {
    const double by = ty - 1 - k * 3;
    const int side = k % 2 == 0 ? 1 : -1;
    s.px(tx + side, by, 1, kStem);
    for (int y = 0; y < 2; y += 1)
      for (int x = 0; x < 2; x += 1) s.px(tx + side * (2 + x), by - 1 - y, y == 0 ? 2 : 3, kBlossom);
  }
  s.blade(x0 - 1, H * 0.3, -4, 1, kLeaf);
  s.blade(x0 + 1, H * 0.26, 4, 2, kLeaf);
}

void wildflower(Sprite& s, const Rand& r) {
  const double n = 3 + fl(r() * 4), W = s.w, H = s.h;
  for (double i = 0; i < n; i += 1) {
    const double x0 = W * 0.5 + (r() - 0.5) * W * 0.6;
    const double length = H * (0.25 + r() * 0.5);
    const auto [tx, ty] = s.blade(x0, length, (r() - 0.5) * 6, 1, kStem, {.tip = false});
    s.px(tx, ty, 3, kBlossom);
    s.px(tx + 1, ty, 2, kBlossom);
    if (r() < 0.6) s.px(tx, ty + 1, 2, kBlossom);
  }
  grass(s, [&] { return r() * 0.7; });
}

void fern(Sprite& s, const Rand& r) {
  const double fronds = 3 + fl(r() * 3), W = s.w, H = s.h;
  for (int i = 0; i < fronds; i += 1) {
    const int side = i % 2 == 0 ? 1 : -1;
    const double reach = W * (0.25 + r() * 0.22) * side;
    const double length = H * (0.45 + r() * 0.4);
    const double steps = std::ceil(length * 1.2);
    for (int k = 0; k <= steps; k += 1) {
      const double t = k / steps;
      const double x = W * 0.5 + reach * t, y = length * jsmath::sin(t * kPi * 0.8);
      s.px(x, y, 1, kStem);
      if (k % 2 == 0 && t > 0.1) {
        const double l = js::max(1, jsmath::round((1 - t) * 3));
        for (int q = 1; q <= l; q += 1) {
          s.px(x, y + q, 2 + (q == l ? 1 : 0), kLeaf);
          s.px(x + side * q * 0.5, y - q, 1, kLeaf);
        }
      }
    }
  }
}

void sprout(Sprite& s, const Rand& r) {
  const double W = s.w, H = s.h;
  const double x0 = W * 0.5 + (r() - 0.5) * 4;
  const double length = H * (0.15 + r() * 0.15);
  const auto [tx, ty] = s.blade(x0, length, (r() - 0.5) * 2, 1, kStem, {.tip = false});
  s.disc(tx - 2, ty + 1, 1, 2, kLeaf);
  s.disc(tx + 2, ty + 1, 1, 3, kLeaf);
}

void reed(Sprite& s, const Rand& r) {
  const double n = 3 + fl(r() * 3), W = s.w, H = s.h;
  for (double i = 0; i < n; i += 1) {
    const double x0 = W * 0.5 + (r() - 0.5) * W * 0.35;
    const double length = H * (0.7 + r() * 0.28);
    const double lean = (r() - 0.5) * 2;
    const double shade = 1 + fl(r() * 2);
    const auto [tx, ty] = s.blade(x0, length, lean, shade, kLeaf, {.thick = 2});
    if (r() < 0.4)
      for (int k = 0; k < 4; k += 1) {
        s.px(tx, ty - k, 1, kBlossom);
        s.px(tx + 1, ty - k, 0, kBlossom);
      }
  }
}

void mushroom(Sprite& s, const Rand& r) {
  const double n = 1 + fl(r() * 3), W = s.w, H = s.h;
  for (double i = 0; i < n; i += 1) {
    const double cx = W * 0.5 + (r() - 0.5) * W * 0.5, h = 2 + fl(r() * H * 0.18);
    const int w = 2 + static_cast<int>(fl(r() * 2));
    for (int y = 0; y < h; y += 1) {
      s.px(cx, y, 3, kEye);
      s.px(cx + 1, y, 2, kEye);
    }
    for (int y = 0; y < 2; y += 1)
      for (int x = -w + y; x <= w - y; x += 1) s.px(cx + x, h + y, x < 0 ? 3 : x > 1 ? 1 : 2, kBlossom);
  }
}

using Painter = void (*)(Sprite&, const Rand&);
Painter painter(std::string_view kind) {
  static const std::map<std::string, Painter, std::less<>> all{{"grass", grass}, {"tall-grass", tall_grass}, {"clover", clover}, {"daisy", daisy}, {"tulip", tulip}, {"bell", bell}, {"wildflower", wildflower}, {"fern", fern}, {"sprout", sprout}, {"reed", reed}, {"mushroom", mushroom}};
  const auto it = all.find(kind);
  return it == all.end() ? nullptr : it->second;
}

const std::vector<std::string>& kinds_of(const AtlasOptions& o) { return o.kinds.empty() ? flora_kinds() : o.kinds; }

void check(const AtlasOptions& o) {
  const double w = o.cell[0], h = o.cell[1];
  if (w != std::floor(w) || h != std::floor(h) || w < 8 || h < 8 || w > 64 || h > 64) throw std::range_error("A foliage sprite is 8..64 pixels on a side.");
  if (o.variants != std::floor(o.variants) || o.variants < 1 || o.variants > 16) throw std::range_error("A foliage kind has 1..16 variants.");
  for (const std::string& k : kinds_of(o))
    if (painter(k) == nullptr) throw std::runtime_error("Unknown foliage kind " + k + ".");
}

}  // namespace

const std::vector<std::string>& flora_kinds() {
  static const std::vector<std::string> all{"grass", "tall-grass", "clover", "daisy", "tulip", "bell", "wildflower", "fern", "sprout", "reed", "mushroom"};
  return all;
}

Bytes paint_sprite(const AtlasOptions& o, int k, int variant) {
  check(o);
  Sprite sprite(static_cast<int>(o.cell[0]), static_cast<int>(o.cell[1]));
  const std::uint32_t mix = js::to_uint32(o.seed * 0x9e3779b1u) ^ js::to_uint32(k * 7919.0 + variant * 104729.0 + 1);
  js::Seeded seeded(static_cast<double>(static_cast<std::int32_t>(mix)));
  painter(kinds_of(o).at(k))(sprite, [&] { return seeded(); });
  return std::move(sprite.data);
}

FoliageAtlasSteps::FoliageAtlasSteps(AtlasOptions options) : options_(std::move(options)) {
  check(options_);
  const std::vector<std::string>& kinds = kinds_of(options_);
  const int w = static_cast<int>(options_.cell[0]), h = static_cast<int>(options_.cell[1]), variants = static_cast<int>(options_.variants);
  total_ = static_cast<int>(kinds.size()) * variants;
  const int cols = std::min(total_, 16);
  const int rows = cols == 0 ? 0 : static_cast<int>(std::ceil(static_cast<double>(total_) / cols));
  out_.width = cols * w;
  out_.height = rows * h;
  out_.rgba.assign(static_cast<std::size_t>(out_.width) * out_.height * 4, 0);
  out_.cell = {w, h};
  out_.cols = cols;
  out_.variants = variants;
  out_.kinds = kinds;
}

bool FoliageAtlasSteps::step() {
  if (at_ >= total_) return false;
  const int w = out_.cell[0], h = out_.cell[1], k = at_ / out_.variants, v = at_ % out_.variants;
  if (v == 0) out_.first[out_.kinds[k]] = at_;
  const Bytes sprite = paint_sprite(options_, k, v);
  const int ox = (at_ % out_.cols) * w, oy = at_ / out_.cols * h;
  for (int y = 0; y < h; y += 1) std::copy_n(sprite.begin() + static_cast<std::ptrdiff_t>(y) * w * 4, w * 4, out_.rgba.begin() + (static_cast<std::ptrdiff_t>(oy + y) * out_.width + ox) * 4);
  at_ += 1;
  return at_ < total_;
}

double FoliageAtlasSteps::progress() const { return total_ == 0 ? 1 : static_cast<double>(at_) / total_; }

FloraAtlas FoliageAtlasSteps::finish() {
  while (at_ < total_) step();
  return std::move(out_);
}

FloraAtlas paint_foliage_atlas(const AtlasOptions& options) { return FoliageAtlasSteps(options).finish(); }

std::shared_ptr<const FloraAtlas> shared_foliage_atlas(const AtlasOptions& options) {
  static std::mutex lock;
  static std::map<std::string, std::weak_ptr<const FloraAtlas>> held;
  PlainWriter key;
  for (const std::string& k : kinds_of(options)) key.text(k);
  key.value(options.variants);
  key.value(options.cell);
  key.value(options.seed);
  const Bytes bytes = key.take();
  const std::string text(bytes.begin(), bytes.end());
  const std::lock_guard guard(lock);
  std::shared_ptr<const FloraAtlas> had = held[text].lock();
  if (had != nullptr) return had;
  auto made = std::make_shared<const FloraAtlas>(paint_foliage_atlas(options));
  held[text] = made;
  return made;
}

Bytes save_foliage_atlas(const FloraAtlas& a) {
  PlainWriter w;
  w.value<std::int32_t>(a.width);
  w.value<std::int32_t>(a.height);
  w.array(a.rgba);
  w.value(a.cell);
  w.value<std::int32_t>(a.cols);
  w.value<std::int32_t>(a.variants);
  w.value<std::uint64_t>(a.kinds.size());
  for (const std::string& k : a.kinds) {
    w.text(k);
    w.value<std::int32_t>(a.first.at(k));
  }
  return w.take();
}

FloraAtlas load_foliage_atlas(std::span<const std::uint8_t> bytes) {
  PlainReader r(bytes);
  FloraAtlas a;
  a.width = r.value<std::int32_t>();
  a.height = r.value<std::int32_t>();
  a.rgba = r.array<std::uint8_t>();
  a.cell = r.value<std::array<int, 2>>();
  a.cols = r.value<std::int32_t>();
  a.variants = r.value<std::int32_t>();
  const auto kinds = r.value<std::uint64_t>();
  for (std::uint64_t i = 0; i < kinds; i += 1) {
    a.kinds.push_back(r.text());
    a.first[a.kinds.back()] = r.value<std::int32_t>();
  }
  return a;
}

int sprite_cell(const FloraAtlas& atlas, std::string_view kind, double variant) {
  const auto it = atlas.first.find(std::string(kind));
  if (it == atlas.first.end()) throw std::runtime_error("The foliage atlas has no " + std::string(kind) + ".");
  const double v = atlas.variants;
  return it->second + static_cast<int>(std::fmod(std::fmod(std::floor(variant), v) + v, v));
}

}  // namespace keel::flora
