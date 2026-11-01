// keel/decal: a text decal's texels, and an RGBA picture as an image doc's texels. Inks go through core's oklch, whose Math.* is keel::jsmath's here.
#include <algorithm>
#include <array>
#include <utility>
#include <cmath>
#include <limits>
#include <vector>

#include "keel/dmath.hpp"
#include "keel/jsmath.hpp"
#include "kp.hpp"

namespace {

using Lab = std::array<double, 3>;
namespace jm = keel::jsmath;

constexpr int STYLE_PLATE = 1, STYLE_OUTLINE = 2, STYLE_SHADOW = 4, STYLE_SLANT = 8, LINE_BREAK = 63, LIT = 230;
constexpr std::uint8_t BIG[64][7] = {
    {0, 0, 0, 0, 0, 0, 0},
    {14, 17, 17, 31, 17, 17, 17},
    {30, 17, 17, 30, 17, 17, 30},
    {14, 17, 16, 16, 16, 17, 14},
    {30, 17, 17, 17, 17, 17, 30},
    {31, 16, 16, 30, 16, 16, 31},
    {31, 16, 16, 30, 16, 16, 16},
    {14, 17, 16, 23, 17, 17, 15},
    {17, 17, 17, 31, 17, 17, 17},
    {14, 4, 4, 4, 4, 4, 14},
    {7, 2, 2, 2, 2, 18, 12},
    {17, 18, 20, 24, 20, 18, 17},
    {16, 16, 16, 16, 16, 16, 31},
    {17, 27, 21, 21, 17, 17, 17},
    {17, 17, 25, 21, 19, 17, 17},
    {14, 17, 17, 17, 17, 17, 14},
    {30, 17, 17, 30, 16, 16, 16},
    {14, 17, 17, 17, 21, 18, 13},
    {30, 17, 17, 30, 20, 18, 17},
    {15, 16, 16, 14, 1, 1, 30},
    {31, 4, 4, 4, 4, 4, 4},
    {17, 17, 17, 17, 17, 17, 14},
    {17, 17, 17, 17, 17, 10, 4},
    {17, 17, 17, 21, 21, 21, 10},
    {17, 17, 10, 4, 10, 17, 17},
    {17, 17, 10, 4, 4, 4, 4},
    {31, 1, 2, 4, 8, 16, 31},
    {14, 17, 19, 21, 25, 17, 14},
    {4, 12, 4, 4, 4, 4, 14},
    {14, 17, 1, 2, 4, 8, 31},
    {30, 1, 1, 14, 1, 1, 30},
    {2, 6, 10, 18, 31, 2, 2},
    {31, 16, 30, 1, 1, 17, 14},
    {6, 8, 16, 30, 17, 17, 14},
    {31, 1, 2, 4, 8, 8, 8},
    {14, 17, 17, 14, 17, 17, 14},
    {14, 17, 17, 15, 1, 2, 12},
    {0, 0, 0, 0, 0, 12, 12},
    {0, 0, 0, 0, 12, 4, 8},
    {4, 4, 4, 4, 4, 0, 4},
    {14, 17, 1, 2, 4, 0, 4},
    {0, 0, 0, 31, 0, 0, 0},
    {0, 4, 4, 31, 4, 4, 0},
    {12, 18, 20, 8, 21, 18, 13},
    {4, 4, 8, 0, 0, 0, 0},
    {0, 12, 12, 0, 12, 12, 0},
    {1, 1, 2, 4, 8, 16, 16},
    {10, 10, 31, 10, 31, 10, 10},
    {4, 15, 20, 14, 5, 30, 4},
    {24, 25, 2, 4, 8, 19, 3},
    {14, 17, 23, 21, 23, 16, 14},
    {0, 4, 21, 14, 21, 4, 0},
    {2, 4, 8, 8, 8, 4, 2},
    {8, 4, 2, 2, 2, 4, 8},
    {10, 10, 0, 0, 0, 0, 0},
    {0, 0, 31, 0, 31, 0, 0},
    {0, 0, 0, 0, 0, 0, 31},
    {2, 4, 8, 16, 8, 4, 2},
    {8, 4, 2, 1, 2, 4, 8},
    {0, 12, 12, 0, 12, 4, 8},
    {0, 10, 31, 31, 14, 4, 0},
    {4, 4, 31, 14, 14, 27, 17},
    {2, 4, 8, 31, 2, 4, 8},
    {0, 0, 0, 0, 0, 0, 0}};
constexpr std::uint8_t SMALL[64][5] = {
    {0, 0, 0, 0, 0},
    {2, 5, 7, 5, 5},
    {6, 5, 6, 5, 6},
    {3, 4, 4, 4, 3},
    {6, 5, 5, 5, 6},
    {7, 4, 6, 4, 7},
    {7, 4, 6, 4, 4},
    {3, 4, 5, 5, 3},
    {5, 5, 7, 5, 5},
    {7, 2, 2, 2, 7},
    {1, 1, 1, 5, 2},
    {5, 5, 6, 5, 5},
    {4, 4, 4, 4, 7},
    {5, 7, 7, 5, 5},
    {6, 5, 5, 5, 5},
    {2, 5, 5, 5, 2},
    {6, 5, 6, 4, 4},
    {2, 5, 5, 6, 3},
    {6, 5, 6, 5, 5},
    {3, 4, 2, 1, 6},
    {7, 2, 2, 2, 2},
    {5, 5, 5, 5, 7},
    {5, 5, 5, 5, 2},
    {5, 5, 7, 7, 5},
    {5, 5, 2, 5, 5},
    {5, 5, 2, 2, 2},
    {7, 1, 2, 4, 7},
    {7, 5, 5, 5, 7},
    {2, 6, 2, 2, 7},
    {6, 1, 2, 4, 7},
    {6, 1, 2, 1, 6},
    {5, 5, 7, 1, 1},
    {7, 4, 6, 1, 6},
    {3, 4, 7, 5, 7},
    {7, 1, 2, 2, 2},
    {7, 5, 7, 5, 7},
    {7, 5, 7, 1, 6},
    {0, 0, 0, 0, 2},
    {0, 0, 0, 2, 4},
    {2, 2, 2, 0, 2},
    {6, 1, 2, 0, 2},
    {0, 0, 7, 0, 0},
    {0, 2, 7, 2, 0},
    {2, 5, 2, 5, 3},
    {2, 2, 0, 0, 0},
    {0, 2, 0, 2, 0},
    {1, 1, 2, 4, 4},
    {5, 7, 5, 7, 5},
    {3, 6, 2, 3, 6},
    {5, 1, 2, 4, 5},
    {7, 5, 7, 4, 7},
    {5, 2, 7, 2, 5},
    {1, 2, 2, 2, 1},
    {4, 2, 2, 2, 4},
    {5, 5, 0, 0, 0},
    {0, 7, 0, 7, 0},
    {0, 0, 0, 0, 7},
    {1, 2, 4, 2, 1},
    {4, 2, 1, 2, 4},
    {0, 2, 0, 2, 4},
    {0, 5, 7, 7, 2},
    {2, 7, 2, 5, 5},
    {1, 2, 7, 2, 4},
    {0, 0, 0, 0, 0}};
constexpr int BAYER[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};

int raster_w = 0, raster_h = 0;
std::vector<std::uint8_t> texels, mask, ink;

/** rasterize's text path. Glyphs are checked by the glue: 0..63. */
void rasterize(const std::uint8_t* glyphs, int count, int font, int style, int s, int n) {
  const int cols = font == 0 ? 5 : 3, rows = font == 0 ? 7 : 5;
  const auto bits_of = [font](int g, int ry) -> int { return font == 0 ? BIG[g][ry] : SMALL[g][ry]; };
  std::vector<std::pair<int, int>> lines(1, {0, 0});
  for (int i = 0; i < count; i += 1) {
    if (glyphs[i] == LINE_BREAK) lines.emplace_back(i + 1, 0);
    else lines.back().second += 1;
  }
  const int slant = style & STYLE_SLANT ? 1 : 0;
  const int pad = (style & (STYLE_PLATE | STYLE_OUTLINE | STYLE_SHADOW) ? 2 : 0) * s;
  int widest = 1;
  for (const auto& l : lines) widest = std::max(widest, l.second);
  const int w = (widest * (cols + 1) - 1) * s + 2 * pad + slant * rows * s;
  const int h = (static_cast<int>(lines.size()) * (rows + 2) - 2) * s + 2 * pad;
  const int textInk = 1, plateInk = n, outlineInk = std::min(2, n), shadowInk = std::min(3, n);
  const auto area = static_cast<std::size_t>(w) * h;
  mask.assign(area, 0);
  for (int li = 0; li < static_cast<int>(lines.size()); li += 1) {
    const int start = lines[static_cast<std::size_t>(li)].first, len = lines[static_cast<std::size_t>(li)].second;
    const int x0 = pad + ((widest - len) * (cols + 1) * s) / 2, y0 = pad + li * (rows + 2) * s;
    for (int gi = 0; gi < len; gi += 1) {
      const int g = glyphs[start + gi];
      for (int ry = 0; ry < rows; ry += 1) {
        const int bits = bits_of(g, ry);
        for (int rx = 0; rx < cols; rx += 1) {
          if (!(bits & (1 << (cols - 1 - rx)))) continue;
          const int sx = x0 + (gi * (cols + 1) + rx) * s + slant * (rows - 1 - ry) * s, sy = y0 + ry * s;
          for (int yy = 0; yy < s; yy += 1) for (int xx = 0; xx < s; xx += 1) mask[static_cast<std::size_t>((sy + yy) * w + sx + xx)] = 1;
        }
      }
    }
  }
  ink.assign(area, style & STYLE_PLATE && n > 1 ? static_cast<std::uint8_t>(plateInk) : 0);
  const auto near = [&](int x, int y, int dx, int dy) {
    const int X = x + dx, Y = y + dy;
    return X >= 0 && Y >= 0 && X < w && Y < h && mask[static_cast<std::size_t>(Y * w + X)] == 1;
  };
  for (int y = 0; y < h; y += 1) for (int x = 0; x < w; x += 1) {
    const auto at = static_cast<std::size_t>(y * w + x);
    if (mask[at]) continue;
    if (style & STYLE_SHADOW && n > 1 && near(x, y, -s, -s)) ink[at] = static_cast<std::uint8_t>(shadowInk);
    if (style & STYLE_OUTLINE && n > 1 && (near(x, y, 1, 0) || near(x, y, -1, 0) || near(x, y, 0, 1) || near(x, y, 0, -1))) ink[at] = static_cast<std::uint8_t>(outlineInk);
  }
  for (std::size_t i = 0; i < area; i += 1) if (mask[i]) ink[i] = textInk;
  texels.assign(area * 4, 0);
  for (std::size_t i = 0; i < area; i += 1) {
    if (!ink[i]) continue;
    texels[i * 4] = ink[i]; texels[i * 4 + 1] = 128; texels[i * 4 + 2] = LIT; texels[i * 4 + 3] = 255;
  }
  raster_w = w;
  raster_h = h;
}

Lab to_lab(double r8, double g8, double b8) {
  const auto lin = [](double v) { const double c = v / 255; return c <= 0.04045 ? c / 12.92 : keel::dpow((c + 0.055) / 1.055, 2.4); };
  const double r = lin(r8), g = lin(g8), b = lin(b8);
  const double l = keel::dcbrt(0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b), m = keel::dcbrt(0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b), s = keel::dcbrt(0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b);
  return {0.2104542553 * l + 0.793617785 * m - 0.0040720468 * s, 1.9779984951 * l - 2.428592205 * m + 0.4505937099 * s, 0.0259040371 * l + 0.7827717662 * m - 0.808675766 * s};
}

// ---- core's palette.ts oklch, with V8's own Math.
Lab oklab_to_linear(double L, double a, double b) {
  const double l_ = L + 0.3963377774 * a + 0.2158037573 * b;
  const double m_ = L - 0.1055613458 * a - 0.0638541728 * b;
  const double s_ = L - 0.0894841775 * a - 1.291485548 * b;
  const double l = jm::pow(l_, 3), m = jm::pow(m_, 3), s = jm::pow(s_, 3);
  return {4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s, -1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s, -0.0041960863 * l - 0.7034186147 * m + 1.707614701 * s};
}
inline bool in_gamut(const Lab& c) { return c[0] >= -0.0005 && c[0] <= 1.0005 && c[1] >= -0.0005 && c[1] <= 1.0005 && c[2] >= -0.0005 && c[2] <= 1.0005; }
inline double clamp01(double v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
double encode(double c) {
  const double v = clamp01(c);
  return jm::round(255 * (v <= 0.0031308 ? 12.92 * v : 1.055 * jm::pow(v, 1 / 2.4) - 0.055));
}
Lab oklch(double L, double C, double hueDeg) {
  const double h = (hueDeg * keel::kPi) / 180;
  Lab rgb = oklab_to_linear(L, C * jm::cos(h), C * jm::sin(h));
  if (!in_gamut(rgb)) {
    double lo = 0, hi = C;
    for (int step = 0; step < 18; step += 1) {
      const double mid = (lo + hi) / 2;
      if (in_gamut(oklab_to_linear(L, mid * jm::cos(h), mid * jm::sin(h)))) lo = mid;
      else hi = mid;
    }
    rgb = oklab_to_linear(L, lo * jm::cos(h), lo * jm::sin(h));
  }
  return {encode(rgb[0]), encode(rgb[1]), encode(rgb[2])};
}

std::vector<Lab> lab_of(const double* inks, int n) {
  std::vector<Lab> lab;
  for (int i = 0; i < n; i += 1) {
    const Lab c = oklch(inks[i * 3], inks[i * 3 + 1], inks[i * 3 + 2]);
    lab.push_back(to_lab(c[0], c[1], c[2]));
  }
  return lab;
}

void image_texels(const std::uint8_t* rgba, double w, double h, const std::vector<Lab>& lab, int tw, int th, std::uint8_t* out) {
  for (int y = 0; y < th; y += 1) for (int x = 0; x < tw; x += 1) {
    const auto from = static_cast<std::size_t>((std::floor((y * h) / th) * w + std::floor((x * w) / tw)) * 4);
    out[y * tw + x] = 0;
    if (rgba[from + 3] <= BAYER[(y % 4) * 4 + (x % 4)] * 16) continue;
    const Lab p = to_lab(rgba[from], rgba[from + 1], rgba[from + 2]);
    int bi = 0;
    double bd = std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i < lab.size(); i += 1) {
      const Lab& q = lab[i];
      const double d0 = p[0] - q[0], d1 = p[1] - q[1], d2 = p[2] - q[2];
      const double e = d0 * d0 * 0.5 + d1 * d1 + d2 * d2;
      if (e < bd) { bd = e; bi = static_cast<int>(i); }
    }
    out[y * tw + x] = static_cast<std::uint8_t>(bi + 1);
  }
}

std::vector<std::uint8_t> held_glyphs, held_rgba, held_out;
std::vector<Lab> held_lab;
int held_font = 0, held_style = 0, held_scale = 1, held_n = 1, held_w = 0, held_h = 0, held_tw = 0, held_th = 0;

}  // namespace

KP_EXPORT void kp_rasterize(const std::uint8_t* glyphs, int count, int font, int style, int scale, int inks) {
  rasterize(glyphs, count, font, style, scale, inks);
  kp::out(texels);
}
KP_EXPORT int kp_raster_width() { return raster_w; }
KP_EXPORT int kp_raster_height() { return raster_h; }
KP_EXPORT void kp_rasterize_prepare(const std::uint8_t* glyphs, int count, int font, int style, int scale, int inks) {
  held_glyphs.assign(glyphs, glyphs + count);
  held_font = font; held_style = style; held_scale = scale; held_n = inks;
}
/** The first letter changes each turn, or the compiler could lift the work out of the loop. */
KP_EXPORT double kp_rasterize_repeat(int n) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) {
    held_glyphs[0] = static_cast<std::uint8_t>(1 + (i % 26));
    rasterize(held_glyphs.data(), static_cast<int>(held_glyphs.size()), held_font, held_style, held_scale, held_n);
    sum += texels[texels.size() / 2];
  }
  return sum;
}

KP_EXPORT void kp_image_texels(const std::uint8_t* rgba, double w, double h, const double* inks, int n, int tw, int th) {
  std::vector<std::uint8_t> out(static_cast<std::size_t>(tw) * th);
  image_texels(rgba, w, h, lab_of(inks, n), tw, th, out.data());
  kp::out(out);
}
KP_EXPORT void kp_image_prepare(const std::uint8_t* rgba, int w, int h, const double* inks, int n, int tw, int th) {
  held_rgba.assign(rgba, rgba + static_cast<std::size_t>(w) * h * 4);
  held_lab = lab_of(inks, n);
  held_w = w; held_h = h; held_tw = tw; held_th = th;
  held_out.resize(static_cast<std::size_t>(tw) * th);
}
KP_EXPORT double kp_image_repeat(int n) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) {
    held_rgba[0] = static_cast<std::uint8_t>(i);
    image_texels(held_rgba.data(), held_w, held_h, held_lab, held_tw, held_th, held_out.data());
    sum += held_out[held_out.size() / 2];
  }
  return sum;
}
