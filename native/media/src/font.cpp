// Fonts through stb_truetype v1.26 (third_party/stb): TrueType and OpenType CFF outlines, rasterised as 1-bit bitmaps,
// alpha or signed distance fields, and shelf-packed into one atlas. Deterministic: glyphs in code order, packed tallest
// first with ties by code, into the smallest power-of-two square that holds them.
#pragma STDC FP_CONTRACT OFF
#include <algorithm>
#include <cmath>
#include <cstring>

#include "../include/keel/media.hpp"

#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wextra"
#pragma GCC diagnostic ignored "-Wpedantic"
#elif defined(_MSC_VER)
#pragma warning(push, 0)
#endif
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "../third_party/stb/stb_truetype.h"
#if defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#elif defined(_MSC_VER)
#pragma warning(pop)
#endif

namespace keel::media {

namespace {

bool has_table(const uint8_t* d, std::size_t n, const char* tag) {
  if (n < 12) return false;
  int tables = (d[4] << 8) | d[5];
  for (int i = 0; i < tables; i += 1) {
    std::size_t at = 12 + std::size_t(i) * 16;
    if (at + 16 > n) return false;
    if (std::memcmp(d + at, tag, 4) == 0) return true;
  }
  return false;
}

bool open_font(const std::vector<uint8_t>& bytes, stbtt_fontinfo& info, std::string& error) {
  if (!is_font(bytes.data(), bytes.size())) {
    error = "not a TrueType or OpenType font (a collection, WOFF or WOFF2 isn't read: convert it to .ttf or .otf)";
    return false;
  }
  if (stbtt_InitFont(&info, bytes.data(), 0) == 0) {
    error = "its tables don't read as a font: no cmap, head, hhea or hmtx, or broken outlines";
    return false;
  }
  return true;
}

std::string name_of(const stbtt_fontinfo& info) {
  int len = 0;
  const char* s = stbtt_GetFontNameString(&info, &len, STBTT_PLATFORM_ID_MICROSOFT, STBTT_MS_EID_UNICODE_BMP, STBTT_MS_LANG_ENGLISH, 1);
  std::string out;
  if (s != nullptr) {
    for (int i = 0; i + 1 < len; i += 2) {
      int c = (uint8_t(s[i]) << 8) | uint8_t(s[i + 1]);
      out += c >= 32 && c < 127 ? char(c) : '?';
    }
    return out;
  }
  s = stbtt_GetFontNameString(&info, &len, STBTT_PLATFORM_ID_MAC, STBTT_MAC_EID_ROMAN, STBTT_MAC_LANG_ENGLISH, 1);
  if (s != nullptr)
    for (int i = 0; i < len; i += 1) out += uint8_t(s[i]) >= 32 && uint8_t(s[i]) < 127 ? s[i] : '?';
  return out;
}

std::string quote(const std::string& s) {
  std::string out = "\"";
  for (char c : s) {
    if (c == '"' || c == '\\') out += '\\';
    out += c;
  }
  return out + "\"";
}

}  // namespace

bool is_font(const uint8_t* d, std::size_t n) {
  if (n < 12) return false;
  return (d[0] == 0 && d[1] == 1 && d[2] == 0 && d[3] == 0) || std::memcmp(d, "OTTO", 4) == 0 || std::memcmp(d, "true", 4) == 0;
}

bool font_facts(const std::vector<uint8_t>& bytes, FontFacts& out, std::string& error) {
  stbtt_fontinfo info;
  if (!open_font(bytes, info, error)) return false;
  out = FontFacts{};
  out.format = has_table(bytes.data(), bytes.size(), "CFF ") ? "otf" : "ttf";
  out.family = name_of(info);
  out.glyphs = info.numGlyphs;
  int head = int(stbtt__find_table(info.data, uint32_t(info.fontstart), "head"));
  out.units_per_em = head != 0 ? ttUSHORT(info.data + head + 18) : 0;
  stbtt_GetFontVMetrics(&info, &out.ascent, &out.descent, &out.line_gap);
  return true;
}

bool font_atlas(const std::vector<std::vector<uint8_t>>& fonts, const std::vector<int>& codes_in, int px, const std::string& mode, int spread, Atlas& out, std::string& error) {
  if (fonts.empty()) {
    error = "no font";
    return false;
  }
  if (px < 4 || px > 256) {
    error = "a size of " + std::to_string(px) + " px: it takes 4 to 256";
    return false;
  }
  if (mode != "bitmap" && mode != "alpha" && mode != "sdf") {
    error = "mode " + mode + ": it's bitmap, alpha or sdf";
    return false;
  }
  std::vector<stbtt_fontinfo> infos(fonts.size());
  for (std::size_t i = 0; i < fonts.size(); i += 1) {
    if (!open_font(fonts[i], infos[i], error)) {
      if (i > 0) error = "fallback " + std::to_string(i) + ": " + error;
      return false;
    }
  }
  std::vector<int> codes = codes_in;
  std::sort(codes.begin(), codes.end());
  codes.erase(std::unique(codes.begin(), codes.end()), codes.end());
  out = Atlas{};
  out.mode = mode, out.size = px, out.spread = mode == "sdf" ? std::max(1, spread) : 0;
  const float scale0 = stbtt_ScaleForPixelHeight(&infos[0], float(px));
  int a = 0, d = 0, g = 0;
  stbtt_GetFontVMetrics(&infos[0], &a, &d, &g);
  out.ascent = int(std::lround(a * scale0)), out.descent = int(std::lround(d * scale0)), out.line_gap = int(std::lround(g * scale0));

  struct Cell {
    Glyph glyph;
    std::vector<uint8_t> alpha;
  };
  std::vector<Cell> cells;
  for (int code : codes) {
    Cell c;
    c.glyph.code = code, c.glyph.font = -1;
    int index = 0;
    for (std::size_t f = 0; f < infos.size() && c.glyph.font < 0; f += 1) {
      index = stbtt_FindGlyphIndex(&infos[f], code);
      if (index != 0) c.glyph.font = int(f);
    }
    if (c.glyph.font < 0) {
      cells.push_back(std::move(c));
      continue;
    }
    const stbtt_fontinfo& info = infos[std::size_t(c.glyph.font)];
    const float scale = stbtt_ScaleForPixelHeight(&info, float(px));
    int advance = 0, bearing = 0;
    stbtt_GetGlyphHMetrics(&info, index, &advance, &bearing);
    c.glyph.advance = int(std::lround(advance * scale));
    int w = 0, h = 0, xo = 0, yo = 0;
    unsigned char* bits = nullptr;
    if (mode == "sdf") {
      bits = stbtt_GetGlyphSDF(&info, scale, index, out.spread, 128, 128.0f / float(out.spread), &w, &h, &xo, &yo);
    } else {
      bits = stbtt_GetGlyphBitmap(&info, 0, scale, index, &w, &h, &xo, &yo);
    }
    if (bits != nullptr && w > 0 && h > 0) {
      c.alpha.assign(bits, bits + std::size_t(w) * std::size_t(h));
      if (mode == "bitmap")
        for (uint8_t& v : c.alpha) v = v >= 128 ? 255 : 0;
      c.glyph.w = w, c.glyph.h = h, c.glyph.xoff = xo, c.glyph.yoff = yo;
    }
    if (bits != nullptr) stbtt_FreeBitmap(bits, nullptr);
    cells.push_back(std::move(c));
  }

  // Shelves, tallest first, one pixel apart.
  std::vector<std::size_t> order(cells.size());
  for (std::size_t i = 0; i < order.size(); i += 1) order[i] = i;
  std::stable_sort(order.begin(), order.end(), [&](std::size_t x, std::size_t y) { return cells[x].glyph.h > cells[y].glyph.h; });
  int side = 16;
  for (;; side *= 2) {
    int x = 1, y = 1, shelf = 0;
    bool fits = side <= 8192;
    for (std::size_t i : order) {
      Glyph& gl = cells[i].glyph;
      if (gl.w == 0) continue;
      if (gl.w + 2 > side) {
        fits = false;
        break;
      }
      if (x + gl.w + 1 > side) x = 1, y += shelf + 1, shelf = 0;
      gl.x = x, gl.y = y;
      x += gl.w + 1, shelf = std::max(shelf, gl.h);
    }
    if (fits && y + shelf + 1 <= side) break;
    if (side > 8192) {
      error = "these glyphs don't fit an 8192 px atlas";
      return false;
    }
  }
  out.image.width = side, out.image.height = side;
  out.image.rgba.assign(std::size_t(side) * std::size_t(side) * 4, 0);
  for (std::size_t p = 0; p < out.image.rgba.size(); p += 4) out.image.rgba[p] = out.image.rgba[p + 1] = out.image.rgba[p + 2] = 255;
  for (Cell& c : cells) {
    for (int y = 0; y < c.glyph.h; y += 1)
      for (int x = 0; x < c.glyph.w; x += 1)
        out.image.rgba[((std::size_t(c.glyph.y + y) * std::size_t(side)) + std::size_t(c.glyph.x + x)) * 4 + 3] = c.alpha[std::size_t(y) * std::size_t(c.glyph.w) + std::size_t(x)];
    out.glyphs.push_back(c.glyph);
  }
  return true;
}

std::string font_json(const Atlas& a, const FontFacts& f) {
  std::string out = "{\"schema\":\"keel-font@1\",\"family\":" + quote(f.family) + ",\"format\":" + quote(f.format) + ",\"size\":" + std::to_string(a.size) + ",\"mode\":" + quote(a.mode) +
                    ",\"spread\":" + std::to_string(a.spread) + ",\"ascent\":" + std::to_string(a.ascent) + ",\"descent\":" + std::to_string(a.descent) + ",\"lineGap\":" + std::to_string(a.line_gap) +
                    ",\"atlas\":[" + std::to_string(a.image.width) + "," + std::to_string(a.image.height) + "],\"columns\":[\"code\",\"x\",\"y\",\"w\",\"h\",\"xoff\",\"yoff\",\"advance\",\"font\"],\"glyphs\":[";
  bool first = true;
  for (const Glyph& g : a.glyphs) {
    out += std::string(first ? "" : ",") + "[" + std::to_string(g.code) + "," + std::to_string(g.x) + "," + std::to_string(g.y) + "," + std::to_string(g.w) + "," + std::to_string(g.h) + "," +
           std::to_string(g.xoff) + "," + std::to_string(g.yoff) + "," + std::to_string(g.advance) + "," + std::to_string(g.font) + "]";
    first = false;
  }
  return out + "]}";
}

}  // namespace keel::media
