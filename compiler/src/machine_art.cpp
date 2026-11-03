// The C++ twin of keel-modules' machine-art (modules/keel-web3/generative/machine-art). Each function here follows the
// TypeScript of the same name line for line, in whole numbers, so both give the same bits. Change them together, and
// rerun `molten art-check` against the module's cases.
#include "machine_art.hpp"

#include <algorithm>
#include <cstdio>
#include <limits>

namespace molten::art {

namespace {

const int kNes[64][3] = {
    {84, 84, 84}, {0, 30, 116}, {8, 16, 144}, {48, 0, 136}, {68, 0, 100}, {92, 0, 48}, {84, 4, 0}, {60, 24, 0},
    {32, 42, 0}, {8, 58, 0}, {0, 64, 0}, {0, 60, 0}, {0, 50, 60}, {0, 0, 0}, {0, 0, 0}, {0, 0, 0},
    {152, 150, 152}, {8, 76, 196}, {48, 50, 236}, {92, 30, 228}, {136, 20, 176}, {160, 20, 100}, {152, 34, 32}, {120, 60, 0},
    {84, 90, 0}, {40, 114, 0}, {8, 124, 0}, {0, 118, 40}, {0, 102, 120}, {0, 0, 0}, {0, 0, 0}, {0, 0, 0},
    {236, 238, 236}, {76, 154, 236}, {120, 124, 236}, {176, 98, 236}, {228, 84, 236}, {236, 88, 180}, {236, 106, 100}, {212, 136, 32},
    {160, 170, 0}, {116, 196, 0}, {76, 208, 32}, {56, 204, 108}, {56, 180, 204}, {60, 60, 60}, {0, 0, 0}, {0, 0, 0},
    {236, 238, 236}, {168, 204, 236}, {188, 188, 236}, {212, 178, 236}, {236, 174, 236}, {236, 174, 212}, {236, 180, 176}, {228, 196, 144},
    {204, 210, 120}, {180, 222, 120}, {168, 226, 144}, {152, 226, 180}, {160, 214, 228}, {160, 162, 160}, {0, 0, 0}, {0, 0, 0}};
const int kDmg[4][3] = {{224, 248, 208}, {136, 192, 112}, {52, 104, 86}, {8, 24, 32}};
const int kBlack = 0x0f, kWhite = 0x30;
const int kBayer[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};

int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
Rgb nes_rgb(int i) { return {kNes[i & 63][0], kNes[i & 63][1], kNes[i & 63][2]}; }

int distance(const Rgb& a, const Rgb& b) {
  int dr = a[0] - b[0], dg = a[1] - b[1], db = a[2] - b[2];
  return dr * dr * 2 + dg * dg * 4 + db * db * 3;
}

int at_or0(const std::vector<int>& s, int n, int x, int y) { return x < 0 || y < 0 || x >= n || y >= n ? 0 : s[size_t(y * n + x)]; }

}  // namespace

uint32_t hash3(int x, int y, int seed) {
  uint32_t h = uint32_t(x) * 374761393u + uint32_t(y) * 668265263u + uint32_t(seed) * 2246822519u;
  h = (h ^ (h >> 13)) * 1274126177u;
  return h ^ (h >> 16);
}

int bayer(int x, int y) { return kBayer[(y & 3) * 4 + (x & 3)]; }

std::string digest(const std::vector<int>& values) {
  uint32_t h = 2166136261u;
  for (int v : values) {
    uint32_t w = uint32_t(v);
    for (int b = 0; b < 4; b += 1) {
      h = (h ^ (w & 255u)) * 16777619u;
      w >>= 8;
    }
  }
  char out[16];
  std::snprintf(out, sizeof(out), "%08x", h);
  return out;
}

int nes_nearest(const Rgb& c, const std::vector<int>& rows) {
  int best = kBlack, far = distance(c, nes_rgb(kBlack));
  for (int row : rows) {
    for (int col = 0; col < 13; col += 1) {
      int d = distance(c, nes_rgb(row * 16 + col));
      if (d < far) {
        far = d;
        best = row * 16 + col;
      }
    }
  }
  return best;
}

int nes_column(const Rgb& c) {
  int best = 1, far = std::numeric_limits<int>::max();
  for (int row : {1, 2}) {
    for (int col = 1; col < 13; col += 1) {
      int d = distance(c, nes_rgb(row * 16 + col));
      if (d < far) {
        far = d;
        best = col;
      }
    }
  }
  return best;
}

int machine_code(const std::string& model, const Rgb& c) {
  int r = clampi(c[0], 0, 255), g = clampi(c[1], 0, 255), b = clampi(c[2], 0, 255);
  if (model == "rgb555") return (r >> 3) | ((g >> 3) << 5) | ((b >> 3) << 10);
  if (model == "sms") return (r >> 6) | ((g >> 6) << 2) | ((b >> 6) << 4);
  if (model == "gg") return (r >> 4) | ((g >> 4) << 4) | ((b >> 4) << 8);
  if (model == "nes") return nes_nearest({r, g, b}, {0, 1, 2, 3});
  if (model == "dmg") return 3 - (((r * 2 + g * 5 + b) >> 3) >> 6);
  return r | (g << 8) | (b << 16);
}

Rgb machine_rgb(const std::string& model, int code) {
  auto up5 = [](int v) { return (v << 3) | (v >> 2); };
  if (model == "rgb555") return {up5(code & 31), up5((code >> 5) & 31), up5((code >> 10) & 31)};
  if (model == "sms") return {(code & 3) * 85, ((code >> 2) & 3) * 85, ((code >> 4) & 3) * 85};
  if (model == "gg") return {(code & 15) * 17, ((code >> 4) & 15) * 17, ((code >> 8) & 15) * 17};
  if (model == "nes") return nes_rgb(code);
  if (model == "dmg") return {kDmg[code & 3][0], kDmg[code & 3][1], kDmg[code & 3][2]};
  return {code & 255, (code >> 8) & 255, (code >> 16) & 255};
}

Rgb shade(const Rgb& c, int num, int den, const Rgb& tint, int t) {
  Rgb out{};
  for (size_t k = 0; k < 3; k += 1) out[k] = clampi((((c[k] * num) / den) * (256 - t) + tint[k] * t) >> 8, 0, 255);
  return out;
}

std::vector<int> sprite_ramp(const std::string& model, const Design& d, const std::string& from) {
  Rgb dark = shade(d.hull, 50, 100, {20, 24, 60}, 60);
  Rgb accent = from == "trim" ? shade(d.trim, 1, 1, {255, 240, 220}, 50) : shade(d.glow, 1, 1, {255, 244, 210}, 110);
  if (model == "nes") {
    int body = nes_nearest(d.hull, {1, 2});
    int light = nes_nearest(accent, {2, 3});
    if (light == body) light = body + 16 <= 0x3c ? body + 16 : kWhite;
    return {kBlack, kBlack, body, light};
  }
  if (model == "dmg") return {0, 2, 1, 0};
  return {0, machine_code(model, dark), machine_code(model, d.hull), machine_code(model, accent)};
}

namespace {

std::vector<int> silhouette(const SpriteSamples& s, const SpriteRules& r) {
  int n = s.size;
  std::vector<int> raw(size_t(n * n));
  for (size_t i = 0; i < raw.size(); i += 1) raw[i] = s.cover[i] >= r.cover ? 1 : 0;
  std::vector<int> out = raw;
  for (int y = 0; y < n; y += 1) {
    for (int x = 0; x < n; x += 1) {
      int around = at_or0(raw, n, x - 1, y) + at_or0(raw, n, x + 1, y) + at_or0(raw, n, x, y - 1) + at_or0(raw, n, x, y + 1);
      size_t i = size_t(y * n + x);
      if (raw[i] == 1 && around == 0) out[i] = 0;
      if (raw[i] == 0 && around == 4) out[i] = 1;
    }
  }
  return out;
}

std::vector<int> tones(const SpriteSamples& s, const SpriteRules& r, const std::vector<int>& shape) {
  int n = s.size;
  std::vector<int> out(size_t(n * n), 0);
  for (int y = 0; y < n; y += 1) {
    for (int x = 0; x < n; x += 1) {
      size_t i = size_t(y * n + x);
      if (shape[i] == 0) {
        int near = at_or0(shape, n, x - 1, y) + at_or0(shape, n, x + 1, y) + at_or0(shape, n, x, y - 1) + at_or0(shape, n, x, y + 1);
        out[i] = r.outline == "outside" && near > 0 ? 1 : 0;
        continue;
      }
      int paint = s.paint[i], light = s.light[i];
      bool lit = at_or0(shape, n, x - 1, y) == 0 || at_or0(shape, n, x, y - 1) == 0;
      if (paint == kGlass || paint == kGlow) out[i] = 3;
      else if (paint == kTrim && r.accent == "trim") out[i] = 3;
      else if (paint == kTrim || paint == kDark || light < r.shadow) out[i] = 1;
      else if (lit && light >= r.rim) out[i] = 3;
      else out[i] = 2;
    }
  }
  return out;
}

}  // namespace

std::vector<int> pixel_sprite(const SpriteSamples& s, const SpriteRules& r) {
  int n = s.size;
  std::vector<int> shape = silhouette(s, r);
  std::vector<int> t = tones(s, r, shape);
  std::vector<int> out = t;
  for (int y = 0; y < n; y += 1) {
    for (int x = 0; x < n; x += 1) {
      size_t i = size_t(y * n + x);
      int p = s.paint[i];
      if (shape[i] == 0 || t[i] == 2 || p == kGlass || p == kGlow) continue;
      auto same = [&](int dx, int dy) { return at_or0(shape, n, x + dx, y + dy) == 1 && t[size_t((y + dy) * n + x + dx)] == 2; };
      if (same(-1, 0) && same(1, 0) && same(0, -1) && same(0, 1)) out[i] = 2;
    }
  }
  return out;
}

namespace {

int noise(int x, int y, int w, int h, int cell, int seed) {
  int cw = w / cell, ch = h / cell, gx = x / cell, gy = y / cell, fx = x - gx * cell, fy = y - gy * cell;
  auto at = [&](int i, int j) { return int(hash3(i % cw, j % ch, seed) & 255u); };
  int top = at(gx, gy) * (cell - fx) + at(gx + 1, gy) * fx;
  int bottom = at(gx, gy + 1) * (cell - fx) + at(gx + 1, gy + 1) * fx;
  return (top * (cell - fy) + bottom * fy) / (cell * cell);
}

std::vector<int> backdrop_pixels(const BackdropRules& r, int seed) {
  int w = r.width * 8, h = r.height * 8, span = 255 - r.floor;
  std::vector<int> out(size_t(w * h), 0);
  for (int y = 0; y < h; y += 1) {
    for (int x = 0; x < w; x += 1) {
      int field = (noise(x, y, w, h, 32, seed) * 2 + noise(x, y, w, h, 16, seed + 1)) / 3;
      int t = field - r.floor, tone = 0;
      if (t > 0 && span > 0) tone = std::min(2, ((t * 40) / span + bayer(x, y)) >> 4);
      uint32_t star = hash3(x, y, seed + 2) % uint32_t(r.stars);
      if (star == 0) tone = 3;
      else if (star == 1 && tone == 0) tone = 1;
      out[size_t(y * w + x)] = tone;
    }
  }
  return out;
}

int differ(const std::vector<int>& a, const std::vector<int>& b) {
  int n = 0;
  for (size_t i = 0; i < a.size(); i += 1) n += a[i] == b[i] ? 0 : 1;
  return n;
}

void fold(std::vector<std::vector<int>>& tiles, std::vector<int>& uses, std::vector<int>& map, int most) {
  while (int(tiles.size()) > most) {
    int drop = int(tiles.size()) - 1;
    for (int i = int(tiles.size()) - 1; i >= 1; i -= 1) {
      if (uses[size_t(i)] < uses[size_t(drop)]) drop = i;
    }
    int into = 0, best = 65;
    for (int i = 0; i < int(tiles.size()); i += 1) {
      int d = i == drop ? 65 : differ(tiles[size_t(i)], tiles[size_t(drop)]);
      if (d < best) {
        best = d;
        into = i;
      }
    }
    int to = into > drop ? into - 1 : into;
    for (int& m : map) {
      if (m == drop) m = to;
      else if (m > drop) m -= 1;
    }
    uses[size_t(into)] += uses[size_t(drop)];
    tiles.erase(tiles.begin() + drop);
    uses.erase(uses.begin() + drop);
  }
}

std::vector<int> attrs_of(const std::vector<int>& px, const BackdropRules& r, int seed) {
  int w = r.width * 8, cw = w / r.attr, ch = (r.height * 8) / r.attr;
  std::vector<int> out;
  for (int cy = 0; cy < ch; cy += 1) {
    for (int cx = 0; cx < cw; cx += 1) {
      int cloud = 0;
      for (int y = 0; y < r.attr; y += 1) {
        for (int x = 0; x < r.attr; x += 1) {
          int v = px[size_t((cy * r.attr + y) * w + cx * r.attr + x)];
          if (v == 1 || v == 2) cloud += 1;
        }
      }
      int pick = (noise(cx * r.attr, cy * r.attr, w, r.height * 8, 64, seed + 3) * r.nebulae) >> 8;
      out.push_back(cloud * 4 > r.attr && r.nebulae > 0 ? 1 + pick : 0);
    }
  }
  return out;
}

}  // namespace

Backdrop backdrop(const BackdropRules& r, int seed) {
  std::vector<int> px = backdrop_pixels(r, seed);
  int w = r.width * 8, cw = w / r.attr;
  Backdrop b;
  b.attrs = attrs_of(px, r, seed);
  for (size_t i = 0; i < px.size(); i += 1) {
    int cell = b.attrs[size_t((int(i) / w / r.attr) * cw + (int(i) % w) / r.attr)];
    if (cell == 0 && px[i] == 2) px[i] = 1;
  }
  std::vector<int> uses;
  for (int ty = 0; ty < r.height; ty += 1) {
    for (int tx = 0; tx < r.width; tx += 1) {
      std::vector<int> t;
      for (int y = 0; y < 8; y += 1) {
        for (int x = 0; x < 8; x += 1) t.push_back(px[size_t((ty * 8 + y) * w + tx * 8 + x)]);
      }
      auto hit = std::find(b.tiles.begin(), b.tiles.end(), t);
      int at = int(hit - b.tiles.begin());
      if (hit == b.tiles.end()) {
        b.tiles.push_back(t);
        uses.push_back(0);
      }
      uses[size_t(at)] += 1;
      b.map.push_back(at);
    }
  }
  fold(b.tiles, uses, b.map, r.tiles);
  return b;
}

std::vector<std::vector<int>> backdrop_ramps(const std::string& model, const Design& d, int nebulae) {
  const Rgb space{6, 6, 30}, dim{96, 100, 140}, star{248, 248, 248};
  const Rgb hues[3] = {d.trim, d.glow, d.hull};
  std::vector<std::vector<int>> out;
  if (model == "nes") out.push_back({kBlack, nes_nearest(dim, {0, 1}), nes_nearest(dim, {0, 1}), kWhite});
  else out.push_back({machine_code(model, space), machine_code(model, dim), machine_code(model, dim), machine_code(model, star)});
  for (int k = 0; k < nebulae; k += 1) {
    const Rgb& hue = hues[k % 3];
    Rgb deep = shade(hue, 30, 100, space, 90), mid = shade(hue, 62, 100, space, 40);
    if (model == "nes") {
      int column = nes_column(hue);
      out.push_back({kBlack, column, column + 16, kWhite});
    } else {
      out.push_back({machine_code(model, space), machine_code(model, deep), machine_code(model, mid), machine_code(model, star)});
    }
  }
  return out;
}

namespace {

Rgb paint_colour(int paint, const Design& d, int x, int y) {
  const Rgb white{255, 255, 255}, black{0, 0, 0};
  if (paint == kTrim) return ((x + y) >> 2) % 3 == 0 ? shade(d.trim, 55, 100, black, 0) : d.trim;
  if (paint == kGlass) return shade(d.glow, 30, 100, {20, 30, 70}, 140);
  if (paint == kGlow) return shade(d.glow, 1, 1, white, 90);
  // Dark parts carry the trim colour in shadow, as the recipe's own flat colours do: it's what makes a pirate red.
  if (paint == kDark) return shade(d.trim, 70, 100, black, 0);
  return d.hull;
}

Rgb plated(const Rgb& c, int x, int y, int panel, int seed) {
  const Rgb white{255, 255, 255}, black{0, 0, 0};
  if (panel <= 0) return c;
  int row = y / panel;
  int shift = int(hash3(row, 0, seed) % uint32_t(panel));
  int u = (x + shift) % panel, v = y % panel;
  if (v == 0 || u == 0) return shade(c, 62, 100, black, 0);
  if (v == 1 || u == 1) return shade(c, 112, 100, white, 0);
  if ((u == 2 || u == panel - 2) && (v == 2 || v == panel - 2)) return shade(c, 70, 100, black, 0);
  return c;
}

std::vector<Rgb> median_cut(const std::vector<Rgb>& colours, int count) {
  std::vector<std::vector<Rgb>> boxes;
  if (!colours.empty()) boxes.push_back(colours);
  auto widest = [](const std::vector<Rgb>& box, int& channel) {
    int best = -1;
    for (int c = 0; c < 3; c += 1) {
      int lo = 255, hi = 0;
      for (const Rgb& v : box) {
        lo = std::min(lo, v[size_t(c)]);
        hi = std::max(hi, v[size_t(c)]);
      }
      if (hi - lo > best) {
        best = hi - lo;
        channel = c;
      }
    }
    return best;
  };
  while (int(boxes.size()) < count) {
    int pick = -1, channel = 0, width = 0;
    for (size_t b = 0; b < boxes.size(); b += 1) {
      int c = 0, w = widest(boxes[b], c);
      if (w > width) {
        width = w;
        pick = int(b);
        channel = c;
      }
    }
    if (pick < 0) break;
    std::vector<Rgb>& box = boxes[size_t(pick)];
    auto key = [](const Rgb& v) { return v[0] * 65536 + v[1] * 256 + v[2]; };
    std::stable_sort(box.begin(), box.end(), [&](const Rgb& x, const Rgb& y) {
      int a = x[size_t(channel)], b = y[size_t(channel)];
      return a != b ? a < b : key(x) < key(y);
    });
    size_t half = box.size() >> 1;
    std::vector<Rgb> upper(box.begin() + long(half), box.end());
    box.resize(half);
    boxes.push_back(std::move(upper));
  }
  std::vector<Rgb> out;
  for (const auto& box : boxes) {
    long long sum[3] = {0, 0, 0};
    for (const Rgb& v : box) {
      for (size_t c = 0; c < 3; c += 1) sum[c] += v[c];
    }
    long long n = (long long)box.size();
    out.push_back({int(sum[0] / n), int(sum[1] / n), int(sum[2] / n)});
  }
  return out;
}

std::vector<int> map_to(const std::vector<Rgb>& pixels, int width, const std::vector<Rgb>& palette, int amount) {
  std::vector<int> out;
  for (size_t i = 0; i < pixels.size(); i += 1) {
    int d = ((bayer(int(i) % width, int(i) / width) - 8) * amount) >> 3;
    Rgb q{pixels[i][0] + d, pixels[i][1] + d, pixels[i][2] + d};
    int best = 0, far = std::numeric_limits<int>::max();
    for (size_t k = 0; k < palette.size(); k += 1) {
      int f = distance(q, palette[k]);
      if (f < far) {
        far = f;
        best = int(k);
      }
    }
    out.push_back(best);
  }
  return out;
}

}  // namespace

TexturePage texture_page(const std::vector<int>& paint, int width, const Design& d, int seed, const TextureRules& r) {
  std::vector<Rgb> full;
  for (size_t i = 0; i < paint.size(); i += 1) {
    int x = int(i) % width, y = int(i) / width, p = paint[i];
    Rgb base = paint_colour(p == 255 ? kHull : p, d, x, y);
    bool metal = p == 255 || p == kHull || p == kDark;
    Rgb c = metal ? plated(base, x, y, r.panel, seed) : base;
    int wander = r.grime > 0 ? int(hash3(x, y, seed + 7) % uint32_t(r.grime * 2 + 1)) - r.grime : 0;
    full.push_back({clampi(c[0] + wander, 0, 255), clampi(c[1] + wander, 0, 255), clampi(c[2] + wander, 0, 255)});
  }
  TexturePage page;
  page.palette = median_cut(full, r.colours);
  page.pixels = map_to(full, width, page.palette, r.dither);
  return page;
}

}  // namespace molten::art
