// keel/bake's portrait.ts. Host Math throughout, so jsmath; the order of everything is the picture.
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <unordered_set>

#include "keel/bake_portrait.hpp"
#include "keel/bake_shapes.hpp"
#include "keel/colour.hpp"
#include "keel/dmath.hpp"
#include "keel/js_math.hpp"
#include "keel/jsmath.hpp"
#include "keel/rng.hpp"

namespace keel {
namespace {

using Pic = std::vector<std::uint32_t>;
constexpr double inf = std::numeric_limits<double>::infinity();
constexpr double pi = 3.141592653589793;
template <class T>
std::size_t z(T i) { return static_cast<std::size_t>(i); }

const int S_HEAD = body_slot("head"), S_SNOUT = body_slot("snout"), S_EYE = body_slot("eye"), S_NOSE = body_slot("nose"), WORN_TRIM = body_slot("worn.trim");
const std::array<int, 10> HEAD{body_slot("head"), body_slot("snout"), body_slot("nose"), body_slot("eye"), body_slot("ear"), body_slot("innerEar"), body_slot("hair"), body_slot("brow"), body_slot("antler"), body_slot("hood")};
bool in_head(int t) { return std::find(HEAD.begin(), HEAD.end(), t) != HEAD.end(); }
bool in_core(int t) { return t == S_HEAD || t == S_SNOUT || t == S_NOSE || t == S_EYE || t == body_slot("brow"); }

/** ECMAScript ToInt32, as `| 0` does it. */
std::int32_t i32(double x) {
  if (!std::isfinite(x)) return 0;
  double m = std::fmod(std::trunc(x), 4294967296.0);
  if (m < 0) m += 4294967296.0;
  return static_cast<std::int32_t>(static_cast<std::uint32_t>(m));
}
constexpr std::array<int, 16> BAYER4{0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
double bayer4(int x, int y) { return (BAYER4[z((y & 3) * 4 + (x & 3))] + 0.5) / 16; }
double fract(double x) { return x - std::floor(x); }
double hash12(double x, double y) { return fract(jsmath::sin(x * 127.1 + y * 311.7) * 43758.5453); }
double vnoise(double x, double y) {
  const double ix = std::floor(x), iy = std::floor(y);
  double fx = x - ix, fy = y - iy;
  fx = fx * fx * (3 - 2 * fx);
  fy = fy * fy * (3 - 2 * fy);
  const double a = hash12(ix, iy), b = hash12(ix + 1, iy), c = hash12(ix, iy + 1), d = hash12(ix + 1, iy + 1);
  return (a + (b - a) * fx) + ((c + (d - c) * fx) - (a + (b - a) * fx)) * fy;
}
double finish_of(int f, double s) { return f == 1 ? 0.08 + 0.9 * s : f == 2 ? jsmath::pow(js::max(s, 0.0), 0.9) : f == 3 ? js::max(0.0, js::min(1.0, (s - 0.42) * 1.9 + 0.5)) : f == 4 ? 0.45 + 0.6 * s : s; }
double marks_of(int kind, double u, double v, double freq, double ang, double w) {
  if (kind == 1) {
    const double a = ang * 0.3926991;
    return fract((u * jsmath::cos(a) + v * jsmath::sin(a) * 0.5) * freq * 2) < w ? 1 : 0;
  }
  if (kind == 2) return fract(v * freq) < w ? 1 : 0;
  if (kind == 3) {
    const double gx = u * freq * 4, gy = v * freq * 2, cx = std::floor(gx), cy = std::floor(gy), fx = fract(gx) - 0.5, fy = fract(gy) - 0.5;
    return hash12(cx, cy) > 0.4 && dhypot(fx, fy) < w * 0.7 ? 1 : 0;
  }
  if (kind == 4) return std::fmod(std::floor(u * freq * 4) + std::floor(v * freq * 2), 2) == 0 ? 0 : 1;
  if (kind == 5) return vnoise(u * (freq * 4 + 3), v * (freq * 2 + 2)) >= 1 - w * 0.9 ? 1 : 0;
  if (kind == 7) return v < w * 0.08 || v > 1 - w * 0.08 ? 1 : 0;
  return 0;
}
std::uint32_t chan(double c) { return static_cast<std::uint32_t>(i32(js::max(0.0, js::min(255.0, js_round(c))))); }
std::uint32_t word(double r, double g, double b) { return (255u << 24) | (chan(b) << 16) | (chan(g) << 8) | chan(r); }
int R(std::uint32_t c) { return static_cast<int>(c & 255); }
int G(std::uint32_t c) { return static_cast<int>((c >> 8) & 255); }
int B(std::uint32_t c) { return static_cast<int>((c >> 16) & 255); }
std::uint32_t mix(std::uint32_t c, std::uint32_t d, double t) { return word(R(c) + (R(d) - R(c)) * t, G(c) + (G(d) - G(c)) * t, B(c) + (B(d) - B(c)) * t); }
double lum(std::uint32_t c) { return 0.3 * R(c) + 0.59 * G(c) + 0.11 * B(c); }

std::uint32_t mix32(std::uint32_t a) {
  std::uint32_t x = a;
  x = (x ^ (x >> 16)) * 0x7feb352du;
  x = (x ^ (x >> 15)) * 0x846ca68bu;
  return x ^ (x >> 16);
}
double rnd(std::uint32_t a, double b, double c = 0) { return mix32(mix32(mix32(a) ^ static_cast<std::uint32_t>(i32(b))) ^ static_cast<std::uint32_t>(i32(c))) / 4294967296.0; }
std::uint32_t str_hash(std::string_view s) {
  std::uint32_t h = 0x811c9dc5u;
  for (const char16_t c : utf16_units(s)) h = (h ^ c) * 0x01000193u;
  return h;
}

struct Crop {
  int x0 = 0, y0 = 0;
};
int rint(double x) { return static_cast<int>(js_round(x)); }

Crop crop_of(const PortraitSubject& s, const PortraitSprite& sp, int w, int h) {
  const int sw = sp.w, sh = sp.h;
  const auto& rgba = sp.rgba;
  const auto at = [&](int x, int y) { return rgba[z(y * sw + x) * 4]; };
  if (s.kind != PortraitKind::unit) {
    int x0 = sw, y0 = sh, x1 = -1, y1 = -1;
    for (int y = 0; y < sh; y += 1) for (int x = 0; x < sw; x += 1) {
      const std::size_t i = z(y * sw + x) * 4;
      if ((rgba[i] & 63) || rgba[i + 3] >= 128) {
        x0 = std::min(x0, x);
        x1 = std::max(x1, x);
        y0 = std::min(y0, y);
        y1 = std::max(y1, y);
      }
    }
    if (x1 < 0) return {0, 0};
    return {rint((x0 + x1 + 1) / 2.0 - w / 2.0), rint((y0 + y1 + 1) / 2.0 - h / 2.0) + 1};
  }
  int hx0 = sw, hy0 = sh, hx1 = -1, hy1 = -1, n = 0;
  double sx = 0;
  for (int y = 0; y < sh; y += 1) for (int x = 0; x < sw; x += 1) {
    const int t = at(x, y) & 63;
    if (!t || !in_core(t - 1)) continue;
    n += 1;
    sx += x;
    hx0 = std::min(hx0, x);
    hx1 = std::max(hx1, x);
    hy0 = std::min(hy0, y);
    hy1 = std::max(hy1, y);
  }
  if (!n) {
    int top = sh, m = 0;
    double cx = 0;
    for (int y = 0; y < sh && top == sh; y += 1) for (int x = 0; x < sw; x += 1) if (at(x, y) & 63) {
      top = y;
      break;
    }
    for (int y = top; y < js::min(static_cast<double>(sh), top + h * 0.6); y += 1) for (int x = 0; x < sw; x += 1) if (at(x, y) & 63) {
      cx += x;
      m += 1;
    }
    return {rint((m ? cx / m : sw / 2.0) - w / 2.0), top - 3};
  }
  // What's worn above the head stays in the frame, within half a head.
  int top = hy0;
  const int reach = std::max(2, rint((hy1 - hy0) * 0.5));
  for (int y = std::max(0, hy0 - reach); y < hy0; y += 1) {
    bool any = false;
    for (int x = hx0; x <= hx1; x += 1) if (at(x, y) & 63) {
      any = true;
      break;
    }
    if (any) {
      top = y;
      break;
    }
  }
  return {rint(sx / n - w / 2.0), top - std::max(3, rint(h * 0.09))};
}

PortraitSprite window_of(const PortraitSprite& sp, const Crop& c, int w, int h) {
  PortraitSprite out{w, h, std::vector<std::uint8_t>(z(w) * h * 4, 0)};
  for (int y = 0; y < h; y += 1) {
    const int sy = y + c.y0;
    if (sy < 0 || sy >= sp.h) continue;
    for (int x = 0; x < w; x += 1) {
      const int sx = x + c.x0;
      if (sx < 0 || sx >= sp.w) continue;
      const std::size_t i = z(sy * sp.w + sx) * 4, o = z(y * w + x) * 4;
      for (std::size_t b = 0; b < 4; b += 1) out.rgba[o + b] = sp.rgba[i + b];
    }
  }
  return out;
}

/** The painter of one sheet: what its closures share. */
struct Painter {
  int w, h;
  bool plain;
  const std::vector<std::uint8_t>& fins;

  std::vector<int> eyes_of(Pic& pic, const PortraitSprite& win) const {
    const auto is_eye = [&](int i) { return (win.rgba[z(i) * 4] & 63) - 1 == S_EYE; };
    std::vector<std::uint8_t> seen(z(w) * h, 0);
    std::vector<int> out;
    for (int i = 0; i < w * h; i += 1) {
      if (seen[z(i)] || !is_eye(i) || !pic[z(i)]) continue;
      std::vector<int> cluster, stack{i};
      seen[z(i)] = 1;
      while (!stack.empty()) {
        const int j = stack.back();
        stack.pop_back();
        cluster.push_back(j);
        const int x = j % w, y = j / w;
        static constexpr int steps[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        for (const auto& st : steps) {
          const int X = x + st[0], Y = y + st[1], q = Y * w + X;
          if (X >= 0 && Y >= 0 && X < w && Y < h && !seen[z(q)] && is_eye(q) && pic[z(q)]) {
            seen[z(q)] = 1;
            stack.push_back(q);
          }
        }
      }
      std::uint32_t dark = pic[z(cluster[0])];
      for (const int j : cluster) if (lum(pic[z(j)]) < lum(dark)) dark = pic[z(j)];
      if (cluster.size() < 4) {
        // Palette-true: the pupil its own darkest entry, the glint the picture's lightest.
        std::uint32_t glint = dark;
        for (int q = 0; q < w * h; q += 1) if (pic[z(q)] && lum(pic[z(q)]) > lum(glint)) glint = pic[z(q)];
        double cx = 0, cy = 0;
        for (const int j : cluster) {
          cx += j % w;
          cy += j / w;
        }
        const int n = static_cast<int>(cluster.size());
        const int ax = rint(cx / n - 0.25), ay = rint(cy / n - 0.25);
        static constexpr int quad[4][2] = {{0, 0}, {1, 0}, {0, 1}, {1, 1}};
        for (const auto& q2 : quad) {
          const int X = ax + q2[0], Y = ay + q2[1], q = Y * w + X;
          if (X < 0 || Y < 0 || X >= w || Y >= h || !pic[z(q)]) continue;
          pic[z(q)] = q2[0] == 0 && q2[1] == 0 ? glint : dark;
          if (std::find(cluster.begin(), cluster.end(), q) == cluster.end()) cluster.push_back(q);
        }
      }
      out.insert(out.end(), cluster.begin(), cluster.end());
    }
    return out;
  }

  std::vector<int> drawn_eyes(Pic& pic, const PortraitSprite& win) const {
    int x0 = w, x1 = -1, y0 = h, y1 = -1;
    for (int y = 0; y < h; y += 1) for (int x = 0; x < w; x += 1) {
      if ((win.rgba[z(y * w + x) * 4] & 63) - 1 == S_HEAD) {
        x0 = std::min(x0, x);
        x1 = std::max(x1, x);
        y0 = std::min(y0, y);
        y1 = std::max(y1, y);
      }
    }
    if (x1 < 0 || x1 - x0 < 6) return {};
    std::uint32_t dark = 0, light = 0;
    for (int i = 0; i < w * h; i += 1) {
      const std::uint32_t c = pic[z(i)];
      if (!c) continue;
      if (!dark || lum(c) < lum(dark)) dark = c;
      if (!light || lum(c) > lum(light)) light = c;
    }
    const double cx = (x0 + x1) / 2.0;
    const int ey = rint(y0 + (y1 - y0) * 0.45), dx = std::max(2, rint((x1 - x0) * 0.2));
    std::vector<int> out;
    for (const int ex : {rint(cx - dx - 1), rint(cx + dx - 1)}) {
      static constexpr int quad[4][2] = {{0, 0}, {1, 0}, {0, 1}, {1, 1}};
      for (const auto& q : quad) {
        const int X = ex + q[0], Y = ey + q[1], i = Y * w + X;
        if (X < 0 || Y < 0 || X >= w || Y >= h || (win.rgba[z(i) * 4] & 63) - 1 != S_HEAD) continue;
        pic[z(i)] = q[0] == 0 && q[1] == 0 ? light : dark;
        out.push_back(i);
      }
    }
    return out;
  }

  Pic close_eyes(const Pic& pic, const std::vector<int>& list) const {
    Pic out = pic;
    if (plain || list.empty()) return out;
    const std::unordered_set<int> eye(list.begin(), list.end());
    std::map<int, int> lowest;
    std::uint32_t darkest = pic[z(list[0])];
    for (const int i : list) if (lum(pic[z(i)]) < lum(darkest)) darkest = pic[z(i)];
    for (const int i : list) {
      const int x = i % w, y = i / w;
      std::uint32_t lid = 0;
      for (int yy = y - 1; yy >= std::max(0, y - 5); yy -= 1) {
        const int j = yy * w + x;
        if (pic[z(j)] && !eye.count(j)) {
          lid = pic[z(j)];
          break;
        }
      }
      out[z(i)] = lid ? lid : darkest;
      const auto had = lowest.find(x);
      if ((had == lowest.end() ? -1 : had->second) < y) lowest[x] = y;
    }
    for (const auto& [x, y] : lowest) out[z(y * w + x)] = darkest;  // the lash
    return out;
  }

  struct Mouth {
    std::vector<int> mouth, visor, eyes_fallback;
  };
  Mouth mouth_of(const PortraitSprite& win) const {
    const auto at = [&](int i) { return i < 0 || i >= w * h ? -1 : (win.rgba[z(i) * 4] & 63) - 1; };
    int hx0 = w, hx1 = -1, hy0 = h, hy1 = -1, en = 0, sx0 = w, sx1 = -1, sn = 0, head_n = 0, worn_n = 0;
    double ex = 0, ey = 0;
    for (int y = 0; y < h; y += 1) for (int x = 0; x < w; x += 1) {
      const int t = at(y * w + x);
      if (t < 0) continue;
      if (in_head(t)) {
        hx0 = std::min(hx0, x);
        hx1 = std::max(hx1, x);
        hy0 = std::min(hy0, y);
        hy1 = std::max(hy1, y);
      }
      if (t == S_HEAD) head_n += 1;
      if (t >= worn_slot && y <= hy1 + 1) worn_n += 1;
      if (t == S_EYE) {
        ex += x;
        ey += y;
        en += 1;
      }
      if (t == S_SNOUT || t == S_NOSE) {
        sx0 = std::min(sx0, x);
        sx1 = std::max(sx1, x);
        sn += 1;
      }
    }
    Mouth o;
    if (hx1 < 0) return o;
    // A covered head: its glow lines are the visor that flickers when it talks.
    if (worn_n > head_n * 1.5) for (int y = hy0; y <= hy1; y += 1) for (int x = hx0; x <= hx1; x += 1) {
      const int i = y * w + x;
      if (at(i) == WORN_TRIM || fins[z(i)] == 4) o.visor.push_back(i);
    }
    int nose_low = -1;
    if (sn >= 4) for (int y = 0; y < h; y += 1) for (int x = sx0; x <= sx1; x += 1) {
      const int t = at(y * w + x);
      if (t == S_SNOUT || t == S_NOSE) nose_low = std::max(nose_low, y);
    }
    if (sn >= 4 && sx1 - sx0 + 1 >= 5) {
      const int span = sx1 - sx0 + 1;
      const int trim = std::min(static_cast<int>(std::floor(span * 0.15)), std::max(0, static_cast<int>(std::floor((span - 9) / 2.0))));
      const int a = sx0 + trim, b = sx1 - trim;
      for (int x = a; x <= b; x += 1) {
        int low = -1;
        for (int y = 0; y < h; y += 1) {
          const int t = at(y * w + x);
          if (t == S_SNOUT || t == S_NOSE) low = y;
        }
        if (low >= 0) o.mouth.push_back(low * w + x);
      }
    } else {
      const int cx = en ? rint(ex / en) : rint((hx0 + hx1) / 2.0);
      const double eye_y = en ? ey / en : hy0 + (hy1 - hy0) * 0.45;
      const int my = std::max(rint(eye_y + (hy1 - eye_y) * 0.55), nose_low >= 0 ? nose_low + 2 : -1);
      const int half = std::max(3, rint((hx1 - hx0 + 1) * 0.27));
      for (int x = cx - half; x <= cx + half; x += 1) {
        const int i = my * w + x;
        if (x >= 0 && x < w && my >= 0 && my < h && (in_head(at(i)) || (x >= hx0 && x <= hx1 && at(i) >= 0))) o.mouth.push_back(i);
      }
      if (!en) {
        const int y = rint(eye_y);
        for (const int dx : {-half - 1, half + 1}) {
          const int i = y * w + cx + dx;
          if (in_head(at(i))) o.eyes_fallback.push_back(i);
        }
      }
    }
    return o;
  }
};

}  // namespace

std::span<const int> head_slots() { return HEAD; }

std::optional<PortraitHead> head_of(std::span<const BakeCapsule> capsules) {
  std::array<double, 3> lo{inf, inf, inf}, hi{-inf, -inf, -inf};
  int n = 0;
  for (const BakeCapsule& c : capsules) {
    if (!in_core(c.mat)) continue;
    for (const V3d* p : {&c.a, &c.b}) for (std::size_t i = 0; i < 3; i += 1) {
      lo[i] = js::min(lo[i], (*p)[i] - c.r);
      hi[i] = js::max(hi[i], (*p)[i] + c.r);
    }
    n += 1;
  }
  if (!n) return std::nullopt;
  // Its radius as a portrait sees it: across and up.
  return PortraitHead{{(lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, (lo[2] + hi[2]) / 2}, js::max(0.05, js::max(hi[0] - lo[0], hi[1] - lo[1]) / 2)};
}

PortraitPlan portrait_plan(const PortraitSubject& subject, int w, int h) {
  const DesignSpec& d = subject.spec;
  const std::string style = subject.style.value_or("indexed");
  const auto find = [&](std::string_view name) -> const ClipSpec* {
    for (const ClipSpec& c : d.clips) if (c.name == name) return &c;
    return nullptr;
  };
  const std::string clip_name = subject.clip ? *subject.clip : subject.kind == PortraitKind::unit && find("idle") ? std::string("idle") : d.clips[0].name;
  const ClipSpec* found = find(clip_name);
  const ClipSpec& clip = found ? *found : d.clips[0];
  PortraitPlan p;
  double k = 0;
  if (subject.kind == PortraitKind::unit) {
    p.pitch = 0.2;
    p.dirs = d.symmetric ? 1 : 16;
    p.views = p.dirs == 1 ? std::vector<int>{0} : subject.quadruped ? std::vector<int>{1, 0, 2} : std::vector<int>{1, 15, 2};
    k = subject.head ? (head_share * h) / (2 * subject.head->r) : (1.25 * h) / js::max(0.2, d.height * jsmath::cos(p.pitch) + 2 * d.radius * jsmath::sin(p.pitch));
    p.frames = clip.frames > 2 ? std::vector<int>{0, clip.frames / 2} : std::vector<int>{0};
  } else {
    p.pitch = 0.55;
    p.dirs = d.symmetric ? 1 : 8;
    p.views = {p.dirs == 1 ? 0 : 1};
    k = 1.35 * js::min((w - 6) / js::max(0.2, 2 * d.radius), (h - 6) / js::max(0.2, d.height * jsmath::cos(p.pitch) + 2 * d.radius * jsmath::sin(p.pitch)));
    p.frames = {0};
  }
  p.k = js_round(js::max(4.0, js::min(240.0, k)) * 100) / 100;
  const SpriteBox box = sprite_box(d.height, d.radius, p.k, p.pitch);
  const auto job = [&](const std::string& c, int frame, int dir) {
    SpriteJob j;
    j.key = "portrait|" + sprite_key(d.key, c, frame, dir, p.dirs, p.k, p.pitch, style);
    j.design = d.key;
    j.clip = c;
    j.frame = frame;
    j.direction = dir;
    j.angle = (static_cast<double>(dir) / p.dirs) * pi * 2;
    j.w = box.w;
    j.h = box.h;
    j.pixels_per_metre = p.k;
    j.pitch = p.pitch;
    j.style = style;
    p.jobs.push_back(std::move(j));
  };
  for (const int v : p.views) for (const int f : p.frames) job(clip.name, f, v);
  if (subject.stage) if (const ClipSpec* st = find(*subject.stage)) for (int f = 0; f < st->frames; f += 1) job(st->name, f, p.views[0]);
  p.clip = clip.name;
  return p;
}

PortraitTextures textures_of(const LookTable& table) {
  const LookTextures::Words t = table.texture();
  return {t.data, table.paint_texture().data, t.width, table.palette().rgba};
}

std::vector<std::uint32_t> paint_indexed(const PortraitSprite& sprite, int look, const PortraitTextures& T, const PaintOptions& o) {
  const int w = sprite.w, h = sprite.h;
  const auto& rgba = sprite.rgba;
  Pic out(z(w) * h, 0);
  std::fill(o.finishes.begin(), o.finishes.end(), std::uint8_t{255});
  const bool plain = look < 0;
  const int row = plain ? 0 : look / kLooksPerRow, col = plain ? 0 : look % kLooksPerRow;
  const std::size_t look_at = (z(row) * T.look_w + z(col) * kLookTexels) * 4;
  const auto pal = [&](int i) {
    const std::size_t a = z(i) * 4;
    return word(T.palette[a], T.palette[a + 1], T.palette[a + 2]);
  };
  for (int y = 0; y < h; y += 1) for (int x = 0; x < w; x += 1) {
    const std::size_t i = z(y * w + x) * 4;
    const int r = rgba[i];
    if (plain) {
      if (rgba[i + 3] >= 128) out[z(y * w + x)] = word(r, rgba[i + 1], rgba[i + 2]);
      continue;
    }
    const int s = r & 63;
    if (!s) continue;
    const std::size_t pat = look_at + z(s - 1);
    const std::uint32_t p = pat < T.looks.size() ? T.looks[pat] : 0;
    if (!p) continue;
    const std::size_t q = z(p - 1) * 8;
    std::uint32_t base = T.paints[q];
    double len = js::max(1.0, static_cast<double>(T.paints[q + 1] & 255));
    const int fin = static_cast<int>((T.paints[q + 1] >> 8) & 255);
    const double t = finish_of(fin, rgba[i + 1] / 255.0);
    const std::uint32_t pz = T.paints[q + 2];
    const int kind = static_cast<int>(pz & 15);
    double xv = t * (len - 1);
    const double u = rgba[i + 2] / 255.0, v = rgba[i + 3] / 255.0;
    if (kind == 6) xv += (0.5 - v) * 2 * (static_cast<double>(T.paints[q + 3]) - 8);
    else if (kind > 0 && marks_of(kind, u, v, (pz >> 4) & 15, (pz >> 8) & 15, ((pz >> 12) & 15) / 8.0) > 0.5) {
      if (T.paints[q + 5] > 0) {
        base = T.paints[q + 4];
        len = js::max(1.0, static_cast<double>(T.paints[q + 5]));
        xv = t * (len - 1);
      } else xv += static_cast<double>(T.paints[q + 3]) - 8;
    }
    xv += (bayer4(x + o.ox, y + o.oy) - 0.5) * o.dither;
    double idx = js::max(0.0, js::min(len - 1, std::floor(xv + 0.5)));
    if (r & 128) idx = js::max(0.0, idx - o.outline);
    out[z(y * w + x)] = pal(static_cast<int>(base + static_cast<std::uint32_t>(idx)));
    if (!o.finishes.empty()) o.finishes[z(y * w + x)] = static_cast<std::uint8_t>(fin);
  }
  return out;
}

Portraits::Portraits(std::function<PortraitTextures()> textures, int w, int h) : textures_(std::move(textures)), w_(w), h_(h) {}

const PortraitPlan& Portraits::plan_of(const PortraitSubject& s) {
  const std::string id = std::to_string(static_cast<int>(s.kind)) + "|" + s.spec.key + "|" + s.stage.value_or("") + "|" + (s.quadruped ? "1" : "0");
  auto at = plans_.find(id);
  if (at == plans_.end()) at = plans_.emplace(id, portrait_plan(s, w_, h_)).first;
  return at->second;
}

std::vector<SpriteJob> Portraits::need(const PortraitSubject& s) {
  std::vector<SpriteJob> out;
  for (const SpriteJob& j : plan_of(s).jobs) if (!sprites_.count(j.key) && !asked_.count(j.key)) {
    asked_.insert(j.key);
    out.push_back(j);
  }
  return out;
}
bool Portraits::offer(std::string_view key, const PortraitSprite& sprite) {
  if (key.substr(0, 9) != "portrait|") return false;
  sprites_.try_emplace(std::string(key), sprite);
  return true;
}
bool Portraits::ready(const PortraitSubject& s) {
  for (const SpriteJob& j : plan_of(s).jobs) if (!sprites_.count(j.key)) return false;
  return true;
}
void Portraits::forget(const PortraitSubject& s) {
  for (const SpriteJob& j : plan_of(s).jobs) if (!sprites_.count(j.key)) asked_.erase(j.key);
}
std::shared_ptr<const PortraitSheet> Portraits::sheet(const PortraitSubject& s, int look) {
  const PortraitPlan& plan = plan_of(s);
  if (!ready(s)) return nullptr;
  const std::string id = std::to_string(static_cast<int>(s.kind)) + "|" + s.spec.key + "|" + s.stage.value_or("") + "|" + std::to_string(look) + "|" + (s.hero ? "1" : "0");
  auto at = sheets_.find(id);
  if (at == sheets_.end()) at = sheets_.emplace(id, make_sheet(s, look, plan)).first;
  return at->second;
}

std::shared_ptr<const PortraitSheet> Portraits::make_sheet(const PortraitSubject& s, int look, const PortraitPlan& P) {
  const int w = w_, h = h_;
  const PortraitTextures T = textures_();
  const bool plain = s.kind == PortraitKind::prop || look < 0;
  auto sheet = std::make_shared<PortraitSheet>();
  std::uint32_t dark = 0xff0a0608u, light = 0xffe8f4ffu;
  double sum_r = 0, sum_g = 0, sum_b = 0, dark_l = inf, light_l = -inf;
  int count = 0;
  std::vector<std::uint8_t> fins(z(w) * h);
  PaintOptions paint;
  paint.finishes = fins;
  const Painter pa{w, h, plain, fins};
  const auto job_at = [&](int dir, int f) -> const SpriteJob& {
    for (const SpriteJob& j : P.jobs) if (j.direction == dir && j.clip == P.clip && j.frame == f) return j;
    throw std::range_error("A portrait's plan has no such job.");
  };
  for (const int dir : P.views) {
    const Crop crop = crop_of(s, sprites_.find(job_at(dir, P.frames[0]).key)->second, w, h);
    PortraitView view;
    std::vector<int> eyes, mouth, lights, metal, visor, body, vents;
    for (std::size_t fi = 0; fi < P.frames.size(); fi += 1) {
      const PortraitSprite win = window_of(sprites_.find(job_at(dir, P.frames[fi]).key)->second, crop, w, h);
      Pic pic = paint_indexed(win, plain ? -1 : look, T, paint);
      std::vector<int> eye_set;
      if (s.kind == PortraitKind::unit && !plain) eye_set = pa.eyes_of(pic, win);
      if (s.kind == PortraitKind::unit && !plain && eye_set.empty()) eye_set = pa.drawn_eyes(pic, win);
      view.frames.push_back(pic);
      if (fi > 0) {
        view.closed.push_back(pa.close_eyes(pic, eye_set));
        continue;
      }
      eyes = eye_set;
      // Masks from the first breath.
      for (int i = 0; i < w * h; i += 1) {
        const std::uint32_t c = pic[z(i)];
        if (!c) continue;
        body.push_back(i);
        const double L = lum(c);
        sum_r += R(c);
        sum_g += G(c);
        sum_b += B(c);
        count += 1;
        if (L < dark_l) {
          dark_l = L;
          dark = c;
        }
        if (L > light_l) {
          light_l = L;
          light = c;
        }
        if (plain) continue;
        if (fins[z(i)] == 4) lights.push_back(i);
        else if (fins[z(i)] == 3) metal.push_back(i);
      }
      if (s.kind == PortraitKind::unit) {
        Painter::Mouth m = pa.mouth_of(win);
        mouth = m.mouth;
        visor = m.visor;
        if (eyes.empty()) eyes = m.eyes_fallback;
      } else {
        // Vents: the highest painted pixel of three columns spread over its top.
        std::vector<std::array<int, 2>> cols, picked;
        for (int x = 0; x < w; x += 1) for (int y = 0; y < h; y += 1) if (pic[z(y * w + x)]) {
          cols.push_back({x, y});
          break;
        }
        std::stable_sort(cols.begin(), cols.end(), [](const auto& a, const auto& b) { return a[1] < b[1]; });
        for (const auto& c : cols) {
          bool apart = true;
          for (const auto& p : picked) if (!(std::abs(p[0] - c[0]) > w / 6.0)) apart = false;
          if (apart) picked.push_back(c);
          if (picked.size() >= 3) break;
        }
        for (const auto& c : picked) vents.push_back(c[1] * w + c[0]);
        // No glow-finished pixels: its brightest few become the running lights.
        if (lights.empty() && !body.empty()) {
          int k = 0;
          for (const int i : body) if (lum(pic[z(i)]) > light_l * 0.82) {
            if (k % 3 == 0 && lights.size() < 40) lights.push_back(i);
            k += 1;
          }
        }
      }
      view.closed.push_back(pa.close_eyes(pic, eyes));
    }
    const auto ints = [](const std::vector<int>& a) { return std::vector<std::int32_t>(a.begin(), a.end()); };
    view.eyes = ints(eyes);
    view.mouth = ints(mouth);
    view.lights = ints(lights);
    view.metal = ints(metal);
    view.visor = ints(visor);
    view.vents = ints(vents);
    view.body = ints(body);
    sheet->views.push_back(std::move(view));
  }
  // Construction stages, painted in the same frame as the centre view.
  if (s.stage) {
    const SpriteJob* first = nullptr;
    for (const SpriteJob& j : P.jobs) if (j.direction == P.views[0] && j.clip == P.clip) {
      first = &j;
      break;
    }
    const Crop crop = crop_of(s, sprites_.find(first->key)->second, w, h);
    PaintOptions none;
    for (const SpriteJob& j : P.jobs) if (j.clip == *s.stage) {
      const auto sp = sprites_.find(j.key);
      if (sp != sprites_.end()) sheet->stages.push_back(paint_indexed(window_of(sp->second, crop, w, h), plain ? -1 : look, T, none));
    }
  }
  sheet->key = s.spec.key + "|" + std::to_string(look);
  sheet->kind = s.kind;
  sheet->hero = s.hero;
  sheet->w = w;
  sheet->h = h;
  sheet->dark = dark;
  sheet->light = light;
  sheet->mean = count ? word(sum_r / count, sum_g / count, sum_b / count) : 0xff404040u;
  sheet->seed = str_hash(s.spec.key);
  return sheet;
}

void draw_portrait(const PortraitSheet& sheet, const PortraitState& state, std::span<std::uint32_t> out) {
  const int w = sheet.w, h = sheet.h;
  const double t = state.t;
  const std::uint32_t seed = sheet.seed ^ mix32(static_cast<std::uint32_t>(i32(state.seed)));
  const auto& team = state.team;
  const double hp = js::max(0.0, js::min(1.0, state.hp01.value_or(1)));
  const double tick = std::floor(t * 12);  // effects step 12 times a second: pixel art, not a smear
  const auto at = [&](int i) -> std::uint32_t& { return out[z(i)]; };

  const bool hero = sheet.hero;
  for (int y = 0; y < h; y += 1) for (int x = 0; x < w; x += 1) {
    const int e = std::min({x, y, w - 1 - x, h - 1 - y});
    const double v = 0.1 + 0.08 * (1 - static_cast<double>(y) / h) + js::min(0.06, e * 0.008);
    const double sheen = hero && std::fmod(x + y + static_cast<double>(i32(tick) >> 1), 11) == 0 ? 0.07 : 0;
    const double k = v + sheen + (hero ? 0.04 : 0);
    at(y * w + x) = word(team[0] * k + 6, team[1] * k + 6, team[2] * k + 9);
  }
  if (sheet.kind != PortraitKind::unit) {
    const int gy = rint(h * 0.86);
    for (int x = 0; x < w; x += 1) at(gy * w + x) = mix(at(gy * w + x), 0xff000000u, 0.35);
  }

  const auto& views = sheet.views;
  std::size_t vi = 0;
  if (sheet.kind == PortraitKind::unit && views.size() > 1) {
    // A glance every 4-7 s, 0.7 s long, one way or the other.
    const double period = 4 + rnd(seed, 1) * 3;
    const double n = std::floor(t / period), ph = t - n * period;
    if (ph < 0.7) vi = 1 + z(std::floor(rnd(seed, n, 2) * static_cast<double>(views.size() - 1)));
  }
  const PortraitView& V = views[vi];
  const double breath_at = V.frames.size() > 1 ? std::fmod(std::floor(t / 0.9 + rnd(seed, 3)), static_cast<double>(V.frames.size())) : 0;
  if (breath_at < 0) throw std::range_error("A portrait's clock starts at 0.");
  const std::size_t breath = z(breath_at);
  const bool talking = state.talk && *state.talk >= 0 && *state.talk < state.talk_for.value_or(0.7);
  // Blink every 2.5-5 s for 0.13 s.
  const double bp = 2.5 + rnd(seed, 4) * 2.5, bn = std::floor(t / bp);
  const bool blink = sheet.kind == PortraitKind::unit && t - bn * bp < 0.13 + (rnd(seed, bn, 5) < 0.2 ? 0.2 : 0);
  const std::vector<std::uint32_t>* picture = blink ? &V.closed[breath] : &V.frames[breath];
  const bool staged = state.stage && *state.stage >= 0;
  if (sheet.kind == PortraitKind::building && staged && !sheet.stages.empty()) picture = &sheet.stages[z(js::min(static_cast<double>(sheet.stages.size() - 1), *state.stage))];
  const std::vector<std::uint32_t>& pic = *picture;
  const auto p = [&](int i) { return pic[z(i)]; };
  for (int i = 0; i < w * h; i += 1) if (p(i)) at(i) = p(i);
  // A dark rim round the figure.
  const std::uint32_t rim = mix(sheet.dark, 0xff000000u, 0.5);
  for (int y = 0; y < h; y += 1) for (int x = 0; x < w; x += 1) {
    const int i = y * w + x;
    if (p(i)) continue;
    if ((x > 0 && p(i - 1)) || (x < w - 1 && p(i + 1)) || (y > 0 && p(i - w)) || (y < h - 1 && p(i + w))) at(i) = rim;
  }
  const bool complete = !staged;

  if (sheet.kind == PortraitKind::unit) {
    if (talking) {
      const double syl = std::floor(*state.talk * 11);
      const bool open = rnd(seed, syl, 7) < 0.62;
      if (!V.visor.empty()) {
        if (open) for (const int i : V.visor) at(i) = mix(at(i), sheet.light, 0.6);
        for (const int i : V.eyes) if (open) at(i) = mix(at(i), sheet.light, 0.7);
      } else if (!V.mouth.empty()) {
        for (const int i : V.mouth) at(i) = mix(at(i), sheet.dark, open ? 0.9 : 0.35);
        if (open) {
          // The jaw drops: the face below the mouth line is redrawn from rows up, and the gap is dark.
          const int rows = rnd(seed, syl, 8) < 0.5 ? 3 : 2, drop = rows == 3 ? 3 : 2;
          int x0 = w, x1 = -1, my = 0;
          for (const int i : V.mouth) {
            const int x = i % w;
            x0 = std::min(x0, x);
            x1 = std::max(x1, x);
            my = i / w;
          }
          const std::vector<std::uint32_t> src(out.begin(), out.end());
          for (int x = x0; x <= x1; x += 1) {
            int chin = my;
            for (int y = my + 1; y < std::min(h, my + 12); y += 1) {
              if (p(y * w + x)) chin = y;
              else break;
            }
            for (int y = std::min(h - 1, chin + drop); y > my; y -= 1) {
              const int from = y - drop;
              if (from > my && p(from * w + x)) at(y * w + x) = src[z(from * w + x)];
            }
            for (int r = 1; r <= rows; r += 1) {
              const int j = (my + r) * w + x;
              if (my + r < h && (p(j) || p(j - w))) at(j) = sheet.dark;
            }
          }
        }
      } else if (open) for (const int i : V.eyes) at(i) = mix(at(i), sheet.light, 0.6);
    }
  } else {
    const bool working = state.working && complete;
    for (std::size_t k = 0; k < V.lights.size(); k += 1) {
      const int i = V.lights[k];
      const double ph = working ? (std::fmod(tick + static_cast<double>(k), 6) < 3 ? 1 : 0.1) : 0.5 + 0.5 * jsmath::sin(t * 2.2 + static_cast<double>(k % 5));
      at(i) = mix(at(i), sheet.light, 0.55 * ph);
    }
    if (!V.metal.empty()) {
      const double period = working ? 1.1 : 3.4;
      const double band = (std::fmod(t, period) / period) * (w + 16) - 8;
      for (const int i : V.metal) {
        const int x = i % w, y = i / w;
        const double d = std::fabs(x + y * 0.3 - band);
        if (d < 2.2) at(i) = mix(at(i), sheet.light, d < 1 ? 0.55 : 0.3);
      }
    }
    const int puffs = hp < 0.33 ? 5 : working || hp < 0.66 ? 3 : 1;
    const double smoke_dark = hp < 0.33 ? 0.72 : 0.3;
    for (int v = 0; v < static_cast<int>(V.vents.size()) && complete; v += 1) {
      const int vi2 = V.vents[z(v)], vx = vi2 % w, vy = vi2 / w;
      for (int q = 0; q < puffs; q += 1) {
        const double life = 1.6, age = std::fmod(t + q * (life / puffs) + v * 0.37, life) / life;
        const double dr = rnd(seed, v, 9);
        const int px = rint(vx + jsmath::sin((t + q) * 1.7 + v) * 1.5 + age * 3 * (dr - 0.3));
        const int py = rint(vy - 1 - age * 14);
        const int r = 1 + static_cast<int>(std::floor(age * 2.4));
        const std::uint32_t col = mix(mix(0xff9aa0a8u, 0xff202226u, smoke_dark), at(std::max(0, std::min(h - 1, py)) * w + std::max(0, std::min(w - 1, px))), age * 0.6);
        for (int dy = -r; dy <= r; dy += 1) for (int dx = -r; dx <= r; dx += 1) {
          if (dx * dx + dy * dy > r * r + 0.5) continue;
          const int X = px + dx, Y = py + dy;
          if (X < 0 || Y < 1 || X >= w || Y >= h - 1) continue;
          if (((X + Y + i32(tick)) & 1) == 0 && age > 0.55) continue;  // thinning as it rises: dithered, never blended
          at(Y * w + X) = col;
        }
      }
    }
    const double body_n = static_cast<double>(V.body.size());
    if (working || !complete) {
      for (int k = 0; k < 4; k += 1) {
        if (V.body.empty()) continue;
        const int pick = V.body[z(std::floor(rnd(seed, tick, 20 + k) * body_n))];
        const int y = pick / w;
        if (!complete ? rnd(seed, tick, 30 + k) < 0.5 : y > h * 0.45) at(pick) = rnd(seed, tick, 40 + k) < 0.5 ? 0xff60f0ffu : 0xffffffffu;
      }
    }
    if (hp < 0.66 && !V.body.empty()) {
      const int cracks = hp < 0.33 ? 6 : 3;
      for (int c = 0; c < cracks; c += 1) {
        int i = V.body[z(std::floor(rnd(seed, c, 50) * body_n))];
        int x = i % w, y = i / w;
        for (int s = 0; s < 7; s += 1) {
          i = y * w + x;
          if (x < 0 || y < 0 || x >= w || y >= h || !p(i)) break;
          at(i) = sheet.dark;
          x += rnd(seed, c, 60 + s) < 0.5 ? -1 : 1;
          y += rnd(seed, c, 70 + s) < 0.7 ? 1 : 0;
        }
      }
    }
    if (hp < 0.33 && !V.body.empty()) {
      for (int k = 0; k < 14; k += 1) {
        const int pick = V.body[z(std::floor(rnd(seed, i32(tick) >> 1, 80 + k) * body_n))];
        const int y = pick / w, up = pick - w, up2 = pick - 2 * w;
        const double hot = rnd(seed, tick, 90 + k);
        const std::uint32_t col = hot < 0.4 ? 0xff2a7cffu : hot < 0.75 ? 0xff30c0ffu : 0xff90f0ffu;
        if (y > 1) {
          at(pick) = col;
          if (up >= 0 && !p(up)) at(up) = col;
          if (hot < 0.3 && up2 >= 0) at(up2) = 0xff1a50e0u;
        }
      }
    }
  }

  // Signal: noise as it's hurt: speckle, torn rows, a rolling bar.
  const double hurt = 1 - hp;
  if (hurt > 0.34) {
    const double bleed_rows = (hurt - 0.34) * 0.9;
    const int s = 1 + static_cast<int>(std::floor(hurt * 2.5));
    for (int y = 0; y < h; y += 1) {
      if (rnd(seed, tick, 200 + y) >= bleed_rows) continue;
      const std::vector<std::uint32_t> row(out.begin() + y * w, out.begin() + y * w + w);
      for (int x = 0; x < w; x += 1) {
        const std::uint32_t a = row[z(std::max(0, x - s))], c = row[z(x)], b = row[z(std::min(w - 1, x + s))];
        at(y * w + x) = word(R(a), G(c), B(b));
      }
    }
    const int drops = static_cast<int>(std::floor((hurt - 0.34) * 14));
    for (int k = 0; k < drops; k += 1) {
      const int y = static_cast<int>(std::floor(rnd(seed, tick, 300 + k) * h)), x0 = static_cast<int>(std::floor(rnd(seed, tick, 400 + k) * w));
      const int len = 3 + static_cast<int>(std::floor(rnd(seed, tick, 500 + k) * (w / 3.0)));
      for (int x = x0; x < std::min(w, x0 + len); x += 1) at(y * w + x) = mix(at(y * w + x), 0xff000000u, 0.55);
    }
  }
  if (hurt > 0.55 && rnd(seed, tick, 101) < hurt * 0.6) {
    const int y0 = static_cast<int>(std::floor(rnd(seed, tick, 102) * h)), rows = 2 + static_cast<int>(std::floor(rnd(seed, tick, 103) * 6));
    const int shift = (rnd(seed, tick, 104) < 0.5 ? -1 : 1) * (1 + static_cast<int>(std::floor(hurt * 4)));
    for (int y = y0; y < std::min(h, y0 + rows); y += 1) {
      const std::vector<std::uint32_t> row(out.begin() + y * w, out.begin() + y * w + w);
      for (int x = 0; x < w; x += 1) at(y * w + x) = row[z((((x - shift) % w) + w) % w)];
    }
  }
  if (hurt > 0.45) {
    const int by = static_cast<int>(std::floor(std::fmod(t * 18, h + 10) - 5));
    for (int y = by; y < by + 3; y += 1) if (y >= 0 && y < h) for (int x = 0; x < w; x += 1) at(y * w + x) = mix(at(y * w + x), 0xffffffffu, 0.18);
  }
  const double fl = js::max(0.0, js::min(1.0, state.flash.value_or(0)));
  if (fl > 0) {
    const double k = fl > 0.7 ? 0.75 : fl * 0.6;
    for (int i = 0; i < w * h; i += 1) at(i) = mix(at(i), 0xffe8f0ffu, k);
  }
  // The glass: every other row a shade darker.
  for (int y = 1; y < h; y += 2) for (int x = 0; x < w; x += 1) {
    const std::uint32_t c = at(y * w + x);
    at(y * w + x) = (c & 0xff000000u) | (((c & 0xfefefeu) >> 1) + ((c & 0xfcfcfcu) >> 2));
  }
  if (hero) {
    const std::uint32_t gold = 0xff3cc8f0u, deep = 0xff1a6a9au;
    for (int x = 0; x < w; x += 1) {
      at(x) = gold;
      at((h - 1) * w + x) = gold;
      if (x % 2 == 0) {
        at(w + x) = deep;
        at((h - 2) * w + x) = deep;
      }
    }
    for (int y = 0; y < h; y += 1) {
      at(y * w) = gold;
      at(y * w + w - 1) = gold;
    }
    const int corners[4][2] = {{1, 1}, {w - 2, 1}, {1, h - 2}, {w - 2, h - 2}};
    for (const auto& c : corners) for (int d = 0; d < 5; d += 1) {
      const int sx = c[0] == 1 ? 1 : -1, sy = c[1] == 1 ? 1 : -1;
      at(c[1] * w + c[0] + d * sx) = gold;
      at((c[1] + d * sy) * w + c[0]) = gold;
    }
    const int sx = w - 7, sy = 3;
    static constexpr int star[7][2] = {{0, 0}, {1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {-1, 1}};
    for (const auto& d : star) at((sy + 1 + d[1]) * w + sx + d[0]) = gold;
  }
}

double portrait_distance(std::span<const std::uint32_t> a, std::span<const std::uint32_t> b, const std::optional<PortraitMasks>& masks, int shift, int w) {
  if (shift > 0) {
    const int h = static_cast<int>(a.size()) / w;
    double best = inf;
    std::vector<std::uint32_t> sb(b.size());
    std::vector<std::uint8_t> sm(masks ? b.size() : 0);
    for (int dy = -shift; dy <= shift; dy += 1) for (int dx = -shift; dx <= shift; dx += 1) {
      std::fill(sb.begin(), sb.end(), 0u);
      std::fill(sm.begin(), sm.end(), std::uint8_t{0});
      for (int y = 0; y < h; y += 1) for (int x = 0; x < w; x += 1) {
        const int X = x - dx, Y = y - dy;
        if (X < 0 || Y < 0 || X >= w || Y >= h) continue;
        sb[z(y * w + x)] = b[z(Y * w + X)];
        if (masks) sm[z(y * w + x)] = masks->b[z(Y * w + X)];
      }
      best = js::min(best, portrait_distance(a, sb, masks ? std::optional<PortraitMasks>(PortraitMasks{masks->a, sm}) : std::nullopt));
    }
    return best;
  }
  const std::size_t n = std::min(a.size(), b.size());
  double diff = 0;
  int m = 0, inter = 0, uni = 0;
  for (std::size_t i = 0; i < n; i += 1) {
    const bool ma = masks ? masks->a[i] > 0 : true, mb = masks ? masks->b[i] > 0 : true;
    if (ma && mb) inter += 1;
    if (ma || mb) {
      uni += 1;
      const std::uint32_t x = a[i], y = b[i];
      diff += (std::abs(R(x) - R(y)) + std::abs(G(x) - G(y)) + std::abs(B(x) - B(y))) / 765.0;
      m += 1;
    }
  }
  const double colour = m ? diff / m : 0, shape = uni ? 1 - static_cast<double>(inter) / uni : 0;
  return masks ? (colour + shape) / 2 : colour;
}

std::vector<std::uint8_t> portrait_mask(const PortraitSheet& sheet, int view) {
  const auto& pic = sheet.views[z(view)].frames[0];
  std::vector<std::uint8_t> out(pic.size());
  for (std::size_t i = 0; i < pic.size(); i += 1) out[i] = pic[i] ? 1 : 0;
  return out;
}

}  // namespace keel
