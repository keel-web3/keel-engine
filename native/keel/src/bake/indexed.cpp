// packages/bake/src/indexed.ts (CPU half), depth.ts, sway.ts.
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

#include "keel/bake_indexed.hpp"
#include "keel/colour.hpp"
#include "keel/dmath.hpp"
#include "keel/js_math.hpp"
#include "keel/jsmath.hpp"

namespace keel {
namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
double dot(const V3d& a, const V3d& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
V3d diff(const V3d& a, const V3d& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }

}  // namespace

int encode_height(double texels) { return static_cast<int>(js::min(65535, 1 + js_round(js::max(0, texels) * kHeightSteps))); }
double decode_height(int value) { return value == 0 ? kNaN : static_cast<double>(value - 1) / kHeightSteps; }
int height_at(std::span<const std::uint8_t> plane, std::size_t i) { return (plane[i * 2] << 8) | plane[i * 2 + 1]; }

std::array<std::uint8_t, 4> encode_texel(const Texel& t) {
  if (!(t.slot >= 0 && t.slot < kSlots)) throw std::range_error("Slot " + std::to_string(t.slot) + ": 0.." + std::to_string(kSlots - 1) + ".");
  const auto byte = [](double x) { return static_cast<std::uint8_t>(js::max(0, js::min(255, js_round(x)))); };
  return {static_cast<std::uint8_t>((t.slot + 1) | (t.behind ? 64 : 0) | (t.edge ? 128 : 0)), byte(t.shade), byte(t.u), byte(t.v)};
}

std::optional<Texel> decode_texel(int r, int g, int b, int a) {
  const int s = r & 63;
  if (!s) return std::nullopt;
  return Texel{s - 1, (r & 128) != 0, (r & 64) != 0, static_cast<double>(g), static_cast<double>(b), static_cast<double>(a)};
}

BakeWorld slot_world(const BakeWorld& world) {
  BakeWorld out = world;
  const auto m = [](int mat) { return kSlotMat + std::max(0, std::min(kSlots - 1, mat)); };
  for (BakeCapsule& c : out.capsules) c.mat = m(c.mat);
  for (BakeBox& b : out.boxes) b.mat = m(b.mat);
  for (BakeBox& b : out.wedges) b.mat = m(b.mat);
  return out;
}

BakedSprite trim_indexed(std::string key, std::span<const std::uint8_t> src, int src_width, int sx, int sy, int w, int h, double ox, double oy, bool top_down, std::span<const std::uint8_t> heights) {
  const auto row_at = [&](int i) { return top_down ? sy + i : sy + h - 1 - i; };
  const auto at = [](std::span<const std::uint8_t> a, std::size_t o) -> int { return o < a.size() ? a[o] : 0; };
  int x0 = w, y0 = h, x1 = -1, y1 = -1;
  for (int i = 0; i < h; i += 1) {
    std::size_t o = static_cast<std::size_t>(row_at(i) * src_width + sx) * 4;
    for (int x = 0; x < w; x += 1, o += 4) {
      if (!(at(src, o) & 128)) continue;
      if (x < x0) x0 = x;
      if (x > x1) x1 = x;
      if (i < y0) y0 = i;
      y1 = i;
    }
  }
  BakedSprite out;
  out.key = std::move(key);
  if (x1 < 0) {
    out.w = 1;
    out.h = 1;
    out.ax = ox;
    out.ay = oy;
    out.rgba.assign(4, 0);
    return out;
  }
  const int tw = x1 - x0 + 1, th = y1 - y0 + 1;
  out.w = tw;
  out.h = th;
  out.ax = ox - x0;
  out.ay = oy - y0;
  out.rgba.assign(static_cast<std::size_t>(tw) * th * 4, 0);
  const bool plane = !heights.empty();
  if (plane) out.heights.emplace(static_cast<std::size_t>(tw) * th * 2, std::uint8_t{0});
  for (int i = 0; i < th; i += 1) {
    std::size_t o = static_cast<std::size_t>(row_at(y0 + i) * src_width + sx + x0) * 4, d = static_cast<std::size_t>(i) * tw * 4;
    for (int x = 0; x < tw; x += 1, o += 4, d += 4) {
      const int r = at(src, o);
      if (!(r & 128)) continue;
      const int slot = std::max(0, std::min(kSlots - 1, (r & 31) - kSlotMat));
      out.rgba[d] = static_cast<std::uint8_t>((slot + 1) | (r & 32 ? 64 : 0) | (r & 64 ? 128 : 0));
      out.rgba[d + 1] = static_cast<std::uint8_t>(at(src, o + 1));
      out.rgba[d + 2] = static_cast<std::uint8_t>(at(src, o + 2));
      out.rgba[d + 3] = static_cast<std::uint8_t>(at(src, o + 3));
      if (plane) {
        const std::size_t p = (static_cast<std::size_t>(i) * tw + x) * 2;
        (*out.heights)[p] = static_cast<std::uint8_t>(at(heights, o));
        (*out.heights)[p + 1] = static_cast<std::uint8_t>(at(heights, o + 1));
      }
    }
  }
  return out;
}

std::string_view sprite_depth_glsl() {
  return R"GLSL(
// Depth sprites (keel/bake depth.ts): the depth of the point a texel shows, from its pixel and its height.
float spriteTexelDepth(float anchorDepth, float anchorB, float fragB, float y, float cp, float sp, float kappa) {
  return anchorDepth + (cp * (fragB - anchorB) - kappa * y) / max(sp, 0.05);
})GLSL";
}

double depth_kappa(DepthAxis axis, double cp) { return axis == DepthAxis::view ? 1 : cp * cp; }

double point_depth(const PixelView& view, const V3d& p, DepthAxis axis) {
  const V3d& f = view.forward;
  const V3d& c = view.center;
  if (axis == DepthAxis::view) return dot(diff(p, c), f);
  const double cp = view.up[1];
  const double hx = f[0] / js::max(cp, 1e-6), hz = f[2] / js::max(cp, 1e-6);
  return cp * (p[0] * hx + p[2] * hz) - dot(c, f);
}

double anchor_b(const PixelView& view, const V3d& p) { return dot(diff(p, view.center), view.up); }
double row_b(const PixelView& view, double row) { return (view.height / 2 - row) / view.pixels_per_metre; }

double texel_depth(const PixelView& view, const V3d& p, double row, double y, DepthAxis axis, std::optional<double> anchor_depth) {
  const double depth0 = anchor_depth ? *anchor_depth : point_depth(view, p, axis);
  const double cp = view.up[1], sp = -view.forward[1];
  return depth0 + (cp * (row_b(view, row) - anchor_b(view, p)) - depth_kappa(axis, cp) * y) / js::max(sp, 0.05);
}

V3d pixel_point(const PixelView& view, double px, double py, double y) {
  const V3d &right = view.right, &up = view.up, &forward = view.forward, &c = view.center;
  const double k = view.pixels_per_metre, a = (px - view.width / 2) / k, b = (view.height / 2 - py) / k;
  const V3d o{c[0] + right[0] * a + up[0] * b, c[1] + right[1] * a + up[1] * b, c[2] + right[2] * a + up[2] * b};
  const double t = forward[1] == 0 ? 0 : (y - o[1]) / forward[1];
  return {o[0] + forward[0] * t, y, o[2] + forward[2] * t};
}

std::array<double, 2> anchor_pixel(const PixelView& view, const V3d& p) {
  const V3d d = diff(p, view.center);
  return {std::floor(view.width / 2 + dot(d, view.right) * view.pixels_per_metre + 0.5), std::floor(view.height / 2 - dot(d, view.up) * view.pixels_per_metre + 0.5)};
}

std::array<double, 4> sprite_rect(const PixelView& view, const PickSprite& s) {
  const auto [x, y] = anchor_pixel(view, s.at);
  const double sc = s.scale;
  const double x0 = x - std::floor(s.ax * sc + 0.5), y0 = y - std::floor(s.ay * sc + 0.5);
  return {x0, y0, x0 + std::floor(s.w * sc + 0.5), y0 + std::floor(s.h * sc + 0.5)};
}

std::optional<SpriteTexel> sprite_texel_at(const PixelView& view, const PickSprite& s, double px, double py, DepthAxis axis) {
  const auto [x0, y0, x1, y1] = sprite_rect(view, s);
  if (px < x0 || py < y0 || px >= x1 || py >= y1) return std::nullopt;
  const double sc = s.scale;
  const double tx = js::min(s.w - 1, std::floor(((px + 0.5 - x0) / (x1 - x0)) * s.w)), ty = js::min(s.h - 1, std::floor(((py + 0.5 - y0) / (y1 - y0)) * s.h));
  const auto texel = static_cast<std::size_t>(ty * s.w + tx), o = texel * 4;
  const bool on = !s.indexed ? s.rgba[o + 3] >= 128 : (s.rgba[o] & 63) != 0;
  if (!on) return std::nullopt;
  const int hv = !s.heights.empty() ? height_at(s.heights, texel) : 0;
  const double y = hv ? (decode_height(hv) * sc) / view.pixels_per_metre : kNaN;
  const double depth = std::isnan(y) ? point_depth(view, s.at, axis) : texel_depth(view, s.at, py + 0.5, y, axis);
  return SpriteTexel{tx, ty, y, depth};
}

int pick_sprite(const PixelView& view, std::span<const PickSprite> sprites, double px, double py, DepthAxis axis, const std::function<bool(double)>& hidden_by) {
  int best = -1;
  double bd = kInf;
  for (std::size_t i = 0; i < sprites.size(); i += 1) {
    const auto t = sprite_texel_at(view, sprites[i], std::floor(px), std::floor(py), axis);
    if (t && t->depth < bd && !(hidden_by && hidden_by(t->depth))) {
      bd = t->depth;
      best = static_cast<int>(i);
    }
  }
  return best;
}

Bounds design_bounds(const BakeWorld& world) { return world_bounds(world); }

Bounds placed_bounds(const Bounds& b, const V3d& at, double yaw) {
  const double c = dcos(yaw), s = dsin(yaw);
  double x0 = kInf, z0 = kInf, x1 = -kInf, z1 = -kInf;
  for (const double lx : {b[0], b[3]}) {
    for (const double lz : {b[2], b[5]}) {
      const double x = lx * c + lz * s, z = -lx * s + lz * c;
      x0 = js::min(x0, x);
      x1 = js::max(x1, x);
      z0 = js::min(z0, z);
      z1 = js::max(z1, z);
    }
  }
  return {at[0] + x0, at[1] + b[1], at[2] + z0, at[0] + x1, at[1] + b[4], at[2] + z1};
}

std::array<double, 4> bounds_rect(const PixelView& view, const Bounds& b) {
  double x0 = kInf, y0 = kInf, x1 = -kInf, y1 = -kInf;
  for (const double x : {b[0], b[3]}) {
    for (const double y : {b[1], b[4]}) {
      for (const double z : {b[2], b[5]}) {
        const V3d p = view.project({x, y, z});
        x0 = js::min(x0, p[0]);
        x1 = js::max(x1, p[0]);
        y0 = js::min(y0, p[1]);
        y1 = js::max(y1, p[1]);
      }
    }
  }
  return {x0, y0, x1, y1};
}

std::span<const OcclusionLayer> occlusion_layers() {
  static constexpr OcclusionLayer layers[] = {
      {"ground", DepthTest::less_equal, true, LayerSort::none},   {"decals", DepthTest::less_equal, false, LayerSort::none},
      {"objects", DepthTest::less_equal, true, LayerSort::none},  {"translucent", DepthTest::less_equal, false, LayerSort::back_to_front},
      {"through", DepthTest::greater, false, LayerSort::none},    {"overlays", DepthTest::none, false, LayerSort::none},
      {"fog", DepthTest::none, false, LayerSort::none},           {"ui", DepthTest::none, false, LayerSort::none},
  };
  return layers;
}

const OcclusionLayer& layer_of(std::string_view name) {
  for (const OcclusionLayer& l : occlusion_layers()) if (l.name == name) return l;
  throw std::range_error("No layer " + std::string(name));
}

bool SwayInstances::push(double x, double y, double z, double u0, double v0, double w, double h, double ax, double ay, double layer, double look, double bias, double scale, double sway, double lean) {
  if (count >= capacity) return false;
  float* d = &data[static_cast<std::size_t>(count) * kSwayInstanceFloats];
  const double row[16] = {x, y, z, u0, v0, w, h, ax, ay, layer, look, bias, scale, 0, sway, lean};
  for (int i = 0; i < 16; i += 1) d[i] = static_cast<float>(row[i]);
  count += 1;
  return true;
}

double pack_sway(const SwayLike& sway, double height_px, double px_per_metre) {
  const double top = height_px / px_per_metre;
  const double amp = js::max(0, js::min(255, js_round(sway.amp * height_px * 4)));
  const double from = js::max(0, js::min(31, js_round((top > 0 ? js::min(1, sway.from / top) : 0) * 31)));
  const double bend = js::max(0, js::min(15, js_round(sway.bend * 4)));
  const double hz = js::max(0, js::min(127, js_round(sway.hz * 32)));
  return amp + from * 256 + bend * 8192 + hz * 131072;
}

UnpackedSway unpack_sway(double p) {
  return {std::fmod(p, 256) / 4, std::fmod(std::floor(p / 256), 32) / 31, std::fmod(std::floor(p / 8192), 16) / 4, std::floor(p / 131072) / 32};
}

double sway_signal_of(double t, double hz, double phase) {
  return jsmath::sin(2 * kPi * (hz * t + phase)) + 0.35 * jsmath::sin(2 * kPi * (2.3 * hz * t + 1.7 * phase));
}

double sway_shift_packed(double row_up, double height_px, double packed, double t, double phase, double gust, double lean) {
  const UnpackedSway s = unpack_sway(packed);
  const double f = height_px > 0 ? row_up / height_px : 0;
  const double w = f <= s.from || s.from >= 1 ? 0 : jsmath::pow(js::min(1, (f - s.from) / (1 - s.from)), s.bend);
  const double v = js_round((s.amp_px * sway_signal_of(t, s.hz, phase) * gust + lean) * w);
  return v == 0 || std::isnan(v) ? 0 : v;
}

}  // namespace keel
