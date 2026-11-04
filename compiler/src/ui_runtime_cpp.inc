R"UI(// molten_ui.hpp: the UI layer (M17). Written by molten for a game on the layer. Do not edit.
// A screen is built each frame into a ScreenDoc tree (nodes with ids), laid out and painted here, apart from the game's own
// pass: on the screen, on a panel placed in the world, or on a panel the game draws on a surface. What the player does to it
// (focus, scroll, a popup shut, a dialog's reveal) is kept here, never in the game's tables: a widget changes the game only
// by firing an action. Every pixel is integer maths, so the TS layer paints the same bytes.
#pragma once
#define MOLTEN_UI_LAYER 1  // The app draws the layer: keel/platform/ui_overlay.hpp.
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

/*KIT-CODE*/namespace mol_ui {

inline int64_t fdiv(int64_t a, int64_t b) {
  int64_t q = a / b;
  if (a % b != 0 && ((a < 0) != (b < 0))) q -= 1;
  return q;
}
inline int64_t isqrt(int64_t n) {
  if (n <= 0) return 0;
  int64_t s = int64_t(std::sqrt(double(n)));
  while (s * s > n) s -= 1;
  while ((s + 1) * (s + 1) <= n) s += 1;
  return s;
}
inline int64_t clampi(int64_t v, int64_t lo, int64_t hi) { return v < lo ? lo : v > hi ? hi : v; }

// The node types, as a ScreenDoc names them.
enum Type : int { SCREEN, TITLE, NOTE, TEXT, ALERT, BUTTON, BAR, PANEL, SCROLL, MENU, POPUP, DIALOG, HUD, INVENTORY, SLOT, CHAT, SUBTITLE, TOOLTIP, TABLE, LIST, ROW, CELL, LINE };
inline const char* type_name(int t) {
  static const char* const names[] = {"screen", "title", "note", "text", "alert", "button", "bar", "panel", "scroll", "menu", "popup", "dialog", "hud", "inventory", "slot", "chat", "subtitle", "tooltip", "table", "list", "row", "cell", "line"};
  return t >= 0 && t <= LINE ? names[t] : "node";
}
enum Target : int { ON_SCREEN, ON_WORLD, ON_PANEL };
inline const char* target_name(int t) { return t == ON_WORLD ? "world" : t == ON_PANEL ? "panel" : "screen"; }
enum Anchor : int { TOP_LEFT, TOP, TOP_RIGHT, LEFT, MIDDLE, RIGHT, BOTTOM_LEFT, BOTTOM, BOTTOM_RIGHT };
enum Input : int { IN_UP, IN_DOWN, IN_LEFT, IN_RIGHT, IN_CONFIRM, IN_BACK, IN_POINT, IN_NONE };
inline int input_of(const std::string& s) {
  static const char* const names[] = {"up", "down", "left", "right", "confirm", "back", "point"};
  for (int i = 0; i < 7; i += 1) {
    if (s == names[i]) return i;
  }
  return IN_NONE;
}

// A skin: the game's `theme`, overridden by `style` lines below a block. Colours are 0xRRGGBB, or 0xAARRGGBB with alpha;
// sizes are in layer units, a 720th of the window's height.
struct Theme {
  int64_t v[19] = {0xe8eef6, 0x93a1b5, 0x161d2a, 0x25324a, 0xffb347, 0x6fdc8c, 0xff6b6b, 0x3a4a66, 0xa0000000, 8, 12, 6, 2, 22, 34, 16, 0, 0, 0};
};
enum Key : int { INK, DIM, SURFACE, RAISED, ACCENT, GOOD, BAD, LINE_COLOUR, SHADE, GAP, PAD, RADIUS, BORDER, TEXT_SIZE, TITLE_SIZE, SMALL_SIZE, OUTLINE, SHADOW, KEYS };
inline int key_of(const std::string& s) {
  static const char* const names[] = {"ink", "dim", "surface", "raised", "accent", "good", "bad", "line", "shade", "gap", "pad", "radius", "border", "text", "title", "small", "outline", "shadow"};
  for (int i = 0; i < KEYS; i += 1) {
    if (s == names[i]) return i;
  }
  return -1;
}

struct Rgba {
  int r = 0, g = 0, b = 0, a = 0;
};
inline Rgba colour(int64_t c) {
  Rgba out;
  out.r = int((c >> 16) & 255), out.g = int((c >> 8) & 255), out.b = int(c & 255);
  out.a = c > 0xffffff ? int((c >> 24) & 255) : 255;
  return out;
}

// A picture: premultiplied RGBA, row 0 at the top.
struct Image {
  int w = 0, h = 0;
  std::vector<uint8_t> px;
  void size(int width, int height) {
    w = width, h = height;
    px.assign(size_t(w) * size_t(h) * 4, 0);
  }
};

struct Clip {
  int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
};

// Puts colour c over pixel (x, y) at coverage k (0..16).
inline void put(Image& img, const Clip& clip, int x, int y, const Rgba& c, int k) {
  if (k <= 0 || x < clip.x0 || y < clip.y0 || x >= clip.x1 || y >= clip.y1) return;
  const int a = (c.a * (k > 16 ? 16 : k) + 8) >> 4;
  if (a == 0) return;
  uint8_t* p = &img.px[(size_t(y) * size_t(img.w) + size_t(x)) * 4];
  const int keep = 255 - a;
  p[0] = uint8_t((c.r * a + p[0] * keep + 127) / 255);
  p[1] = uint8_t((c.g * a + p[1] * keep + 127) / 255);
  p[2] = uint8_t((c.b * a + p[2] * keep + 127) / 255);
  p[3] = uint8_t((255 * a + p[3] * keep + 127) / 255);
}

// The signed distance, in 16ths of a pixel, from pixel (x, y)'s middle to a rounded rect's edge: below 0 inside.
inline int64_t rect_distance(int x, int y, int x0, int y0, int x1, int y1, int r) {
  const int64_t px = int64_t(x) * 16 + 8, py = int64_t(y) * 16 + 8;
  const int64_t cx = int64_t(x0 + x1) * 8, cy = int64_t(y0 + y1) * 8;
  const int64_t hx = int64_t(x1 - x0) * 8, hy = int64_t(y1 - y0) * 8;
  const int64_t rr = std::min<int64_t>(int64_t(r) * 16, std::min(hx, hy));
  const int64_t qx = (px > cx ? px - cx : cx - px) - (hx - rr), qy = (py > cy ? py - cy : cy - py) - (hy - rr);
  if (qx > 0 && qy > 0) return isqrt(qx * qx + qy * qy) - rr;
  return std::max(qx, qy) - rr;
}

inline void fill_rect(Image& img, const Clip& clip, int x0, int y0, int x1, int y1, int r, const Rgba& c) {
  if (x1 <= x0 || y1 <= y0) return;
  for (int y = std::max(y0, clip.y0); y < std::min(y1, clip.y1); y += 1) {
    for (int x = std::max(x0, clip.x0); x < std::min(x1, clip.x1); x += 1) put(img, clip, x, y, c, int(clampi(8 - rect_distance(x, y, x0, y0, x1, y1, r), 0, 16)));
  }
}

// A frame: its border in `line`, then its fill inside it.
inline void frame(Image& img, const Clip& clip, int x0, int y0, int x1, int y1, int r, int border, const Rgba& fill, const Rgba& line) {
  if (x1 <= x0 || y1 <= y0) return;
  const int ir = std::max(0, r - border);
  for (int y = std::max(y0, clip.y0); y < std::min(y1, clip.y1); y += 1) {
    for (int x = std::max(x0, clip.x0); x < std::min(x1, clip.x1); x += 1) {
      const int outer = int(clampi(8 - rect_distance(x, y, x0, y0, x1, y1, r), 0, 16));
      const int inner = border > 0 ? int(clampi(8 - rect_distance(x, y, x0 + border, y0 + border, x1 - border, y1 - border, ir), 0, 16)) : outer;
      if (outer - inner > 0) put(img, clip, x, y, line, outer - inner);
      put(img, clip, x, y, fill, inner);
    }
  }
}

// --- The font: polylines on a 16-unit cap grid (ui_font.inc), drawn as capsules at any size. ---

static const short kFont[] = {)UI" MOLTEN_UI_FONT R"UI(};

struct Glyph {
  int advance = 0;
  std::vector<std::vector<int>> paths;  // flags, then x,y pairs
};

inline const std::map<int, Glyph>& font() {
  static std::map<int, Glyph> glyphs = [] {
    std::map<int, Glyph> out;
    const size_t n = sizeof kFont / sizeof kFont[0];
    size_t i = 0;
    while (i + 2 < n) {
      Glyph g;
      const int code = kFont[i], paths = kFont[i + 2];
      g.advance = kFont[i + 1];
      i += 3;
      for (int p = 0; p < paths; p += 1) {
        std::vector<int> path = {kFont[i]};
        const int points = kFont[i + 1];
        i += 2;
        for (int k = 0; k < points * 2; k += 1) path.push_back(kFont[i + size_t(k)]);
        i += size_t(points) * 2;
        g.paths.push_back(std::move(path));
      }
      out[code] = std::move(g);
    }
    return out;
  }();
  return glyphs;
}

inline std::vector<int> codes_of(const std::string& s) {
  std::vector<int> out;
  for (size_t i = 0; i < s.size();) {
    const unsigned char c = static_cast<unsigned char>(s[i]);
    int code = c, more = 0;
    if (c >= 0xf0) code = c & 7, more = 3;
    else if (c >= 0xe0) code = c & 15, more = 2;
    else if (c >= 0xc0) code = c & 31, more = 1;
    i += 1;
    for (int k = 0; k < more && i < s.size(); k += 1, i += 1) code = (code << 6) | (static_cast<unsigned char>(s[i]) & 63);
    out.push_back(code);
  }
  return out;
}
inline const Glyph& glyph(int code) {
  const auto& f = font();
  auto it = f.find(code);
  if (it == f.end()) it = f.find(63);
  return it->second;
}

// A glyph at size s (the line's height in pixels): units become 16ths of a pixel as u * s * 2 / 3.
inline int64_t unit(int64_t u, int s) { return fdiv(u * s * 2, 3); }

// Text width in 16ths of a pixel.
inline int64_t width_sub(const std::vector<int>& codes, size_t from, size_t to, int s) {
  int64_t units = 0;
  for (size_t i = from; i < to; i += 1) units += glyph(codes[i]).advance;
  return unit(units, s);
}
inline int text_width(const std::string& text, int s) {
  const std::vector<int> c = codes_of(text);
  return int(fdiv(width_sub(c, 0, c.size(), s) + 15, 16));
}

// One glyph's coverage, rasterised from its strokes, cached by everything that changes it.
struct Raster {
  int x = 0, y = 0, w = 0, h = 0;
  std::vector<uint8_t> k;
};
inline const Raster& raster(int code, int s, int weight, int phase) {
  const int xphase = phase / 16, yphase = phase % 16;
  static std::map<std::pair<int64_t, int64_t>, Raster> cache;
  const std::pair<int64_t, int64_t> key = {int64_t(code) * 4096 + phase, int64_t(s) * 4096 + weight};
  auto found = cache.find(key);
  if (found != cache.end()) return found->second;
  Raster& r = cache[key];
  const Glyph& g = glyph(code);
  const int64_t hw = int64_t(weight) * s / 48;  // half the stroke, in 16ths
  int64_t lo_x = 1 << 30, lo_y = 1 << 30, hi_x = -(1 << 30), hi_y = -(1 << 30);
  std::vector<std::vector<int64_t>> pts;  // in 16ths, y down from the baseline, x from the pen
  for (const std::vector<int>& path : g.paths) {
    std::vector<int64_t> p;
    for (size_t i = 1; i + 1 < path.size(); i += 2) {
      const int64_t x = xphase + unit(path[i], s), y = yphase - unit(path[i + 1], s);
      p.push_back(x), p.push_back(y);
      lo_x = std::min(lo_x, x), hi_x = std::max(hi_x, x), lo_y = std::min(lo_y, y), hi_y = std::max(hi_y, y);
    }
    pts.push_back(std::move(p));
  }
  if (pts.empty()) return r;
  r.x = int(fdiv(lo_x - hw - 16, 16)), r.y = int(fdiv(lo_y - hw - 16, 16));
  r.w = int(fdiv(hi_x + hw + 16, 16)) - r.x + 1, r.h = int(fdiv(hi_y + hw + 16, 16)) - r.y + 1;
  std::vector<int64_t> best(size_t(r.w) * size_t(r.h), int64_t(1) << 40);
  std::vector<uint8_t> inside(size_t(r.w) * size_t(r.h), 0);
  for (size_t pi = 0; pi < pts.size(); pi += 1) {
    const std::vector<int64_t>& p = pts[pi];
    const int flags = g.paths[pi][0];
    const size_t n = p.size() / 2;
    const size_t segs = n == 1 ? 1 : (flags & 1) ? n : n - 1;
    for (size_t si = 0; si < segs; si += 1) {
      const int64_t ax = p[si * 2], ay = p[si * 2 + 1], bx = p[((si + 1) % n) * 2], by = p[((si + 1) % n) * 2 + 1];
      const int64_t dx = bx - ax, dy = by - ay, l2 = dx * dx + dy * dy;
      const int x0 = int(fdiv(std::min(ax, bx) - hw - 16, 16)), x1 = int(fdiv(std::max(ax, bx) + hw + 16, 16));
      const int y0 = int(fdiv(std::min(ay, by) - hw - 16, 16)), y1 = int(fdiv(std::max(ay, by) + hw + 16, 16));
      for (int y = y0; y <= y1; y += 1) {
        for (int x = x0; x <= x1; x += 1) {
          const int64_t qx = int64_t(x) * 16 + 8 - ax, qy = int64_t(y) * 16 + 8 - ay;
          const int64_t t = qx * dx + qy * dy;
          int64_t d2;
          if (l2 == 0 || t <= 0) d2 = qx * qx + qy * qy;
          else if (t >= l2) d2 = (qx - dx) * (qx - dx) + (qy - dy) * (qy - dy);
          else {
            const int64_t c = qx * dy - qy * dx;
            d2 = c * c / l2;
          }
          int64_t& b = best[size_t(y - r.y) * size_t(r.w) + size_t(x - r.x)];
          if (d2 < b) b = d2;
        }
      }
    }
    // A filled path: even-odd, tested at each pixel's middle.
    if ((flags & 2) && n >= 3) {
      for (int y = 0; y < r.h; y += 1) {
        const int64_t py = int64_t(y + r.y) * 16 + 8;
        for (int x = 0; x < r.w; x += 1) {
          const int64_t px = int64_t(x + r.x) * 16 + 8;
          bool in = false;
          for (size_t i = 0, j = n - 1; i < n; j = i, i += 1) {
            const int64_t ax = p[i * 2], ay = p[i * 2 + 1], bx = p[j * 2], by = p[j * 2 + 1];
            if ((ay > py) == (by > py)) continue;
            // Left of the crossing: (px - ax) * (by - ay) < (py - ay) * (bx - ax), the sign turned by by - ay.
            const int64_t lhs = (px - ax) * (by - ay), rhs = (py - ay) * (bx - ax);
            if (by > ay ? lhs < rhs : lhs > rhs) in = !in;
          }
          if (in) inside[size_t(y) * size_t(r.w) + size_t(x)] = 1;
        }
      }
    }
  }
  r.k.assign(best.size(), 0);
  for (size_t i = 0; i < best.size(); i += 1) {
    const int64_t d = isqrt(best[i]);
    int64_t k = clampi(hw + 8 - d, 0, 16);
    if (inside[i]) k = 16;
    r.k[i] = uint8_t(k);
  }
  return r;
}

// Draws one line of text with its left at x (pixels) and its top at y; s is the line's height. extra widens the strokes.
inline void draw_line(Image& img, const Clip& clip, int x, int y, const std::string& text, int s, int weight, const Rgba& c, size_t limit = std::string::npos) {
  const std::vector<int> codes = codes_of(text);
  const int64_t baseline = int64_t(y) * 16 + unit(19, s);
  int64_t units = 0;
  for (size_t i = 0; i < codes.size() && i < limit; i += 1) {
    const Glyph& g = glyph(codes[i]);
    const int64_t pen = int64_t(x) * 16 + unit(units, s);
    units += g.advance;
    if (g.paths.empty()) continue;
    const int64_t whole = fdiv(pen, 16), phase = pen - whole * 16;
    const int64_t base = fdiv(baseline, 16), drop = baseline - base * 16;
    const Raster& r = raster(codes[i], s, weight, int(phase * 16 + drop));
    for (int yy = 0; yy < r.h; yy += 1) {
      for (int xx = 0; xx < r.w; xx += 1) {
        const int k = r.k[size_t(yy) * size_t(r.w) + size_t(xx)];
        if (k > 0) put(img, clip, int(whole) + r.x + xx, int(base) + r.y + yy, c, k);
      }
    }
  }
}

// Greedy wrapping at spaces to `width` pixels; a word longer than the line is broken where it must be.
inline std::vector<std::string> wrap(const std::string& text, int s, int width) {
  std::vector<std::string> lines;
  size_t start = 0;
  while (true) {
    size_t end = text.find('\n', start);
    const std::string para = text.substr(start, end == std::string::npos ? std::string::npos : end - start);
    const std::vector<int> codes = codes_of(para);
    std::vector<size_t> bytes = {0};  // where each code point starts in para
    for (size_t i = 0; i < para.size(); i += 1) {
      if ((static_cast<unsigned char>(para[i]) & 0xc0) != 0x80 && i != 0) bytes.push_back(i);
    }
    bytes.push_back(para.size());
    size_t from = 0;
    if (codes.empty()) lines.push_back("");
    while (from < codes.size()) {
      size_t to = from, cut = from;
      while (to < codes.size() && width_sub(codes, from, to + 1, s) <= int64_t(width) * 16) {
        to += 1;
        if (to < codes.size() && codes[to] == 32) cut = to;
      }
      if (to >= codes.size()) cut = codes.size();
      else if (cut == from) cut = std::max(from + 1, to);
      lines.push_back(para.substr(bytes[from], bytes[cut] - bytes[from]));
      from = cut;
      while (from < codes.size() && codes[from] == 32) from += 1;
    }
    if (end == std::string::npos) break;
    start = end + 1;
  }
  return lines;
}

// A number as JSON: whole numbers plainly, others as the shortest text that reads back the same (as JS writes them).
inline std::string number(double v) {
  if (v == std::floor(v) && std::fabs(v) < 9e15) return std::to_string(int64_t(v));
  char b[40];
  const auto r = std::to_chars(b, b + sizeof b, v);
  return std::string(b, r.ptr);
}

// --- The ScreenDoc: what this frame's screens hold. ---

struct On {
  int input = IN_NONE;
  std::string action, value;
};

struct Node {
  int type = TEXT, parent = -1, theme = 0, count = 0;
  std::string id, text, label, action, value;
  double amount = 0, top = 0;
  bool enabled = true, back = false;
  std::vector<int> kids;
  std::vector<On> ons;
  // Laid out, in the target's pixels.
  int x = 0, y = 0, w = 0, h = 0, from = 0, shown = 0;
  std::vector<std::string> lines;
  bool placed = false;
};

struct Screen {
  std::string name, panel;
  int target = ON_SCREEN, anchor = MIDDLE, root = -1, size_w = 0, size_h = 0;
  double at[3] = {0, 0, 0}, width = 0;
};

struct Fired {
  std::string action, value;
};

class Layer {
 public:
  Theme theme;
  std::vector<Node> nodes;
  std::vector<Screen> screens;
  // What the player did, kept across frames and never in the game's tables.
  std::string focus, hover;
  std::map<std::string, int> scrolled;
  std::set<std::string> shut;
  std::map<std::string, int64_t> since;
  int64_t ticks = 0;
  bool hidden = false;  // the editor's `ui off`: nothing is drawn, everything else holds
  int laid_w = 0, laid_h = 0;

  /*KIT-STATE*/Layer() = default;
  explicit Layer(Theme t) : theme(t) {}

  // --- Building: the generated screens call these each frame. ---
  void begin() {
    nodes.clear(), screens.clear(), stack_.clear();
    themes_.assign(1, theme);
    laid_w = laid_h = 0;
  }
  void screen(const std::string& name, int target, int anchor, const std::string& panel, double x, double y, double z, double width, int size_w, int size_h) {
    Screen s;
    s.name = name, s.target = target, s.anchor = anchor, s.panel = panel, s.at[0] = x, s.at[1] = y, s.at[2] = z, s.width = width;
    s.size_w = size_w, s.size_h = size_h;
    s.root = add(SCREEN, name);
    screens.push_back(s);
    stack_.push_back(s.root);
  }
  void end_screen() { stack_.clear(); }
  void open(int type, const std::string& id, int count = 0) {
    const int n = add(type, id);
    nodes[size_t(n)].count = count;
    stack_.push_back(n);
  }
  void close() {
    if (stack_.size() > 1) stack_.pop_back();
  }
  void text(int type, const std::string& id, const std::string& value, const std::string& label = "") {
    const int n = add(type, id);
    nodes[size_t(n)].text = value, nodes[size_t(n)].label = label;
  }
  void bar(const std::string& id, const std::string& label, double amount, double top) {
    const int n = add(BAR, id);
    nodes[size_t(n)].label = label, nodes[size_t(n)].amount = amount, nodes[size_t(n)].top = top;
  }
  void button(int type, const std::string& id, const std::string& label, bool enabled, bool back, const std::string& action, const std::string& value) {
    const int n = add(type, id);
    Node& b = nodes[size_t(n)];
    b.label = label, b.enabled = enabled, b.back = back, b.action = action, b.value = value;
  }
  void on(int input, const std::string& action, const std::string& value) {
    if (!stack_.empty()) nodes[size_t(stack_.back())].ons.push_back({input, action, value});
  }
  void style(int key, int64_t value) {
    if (stack_.empty() || key < 0 || key >= KEYS) return;
    Node& n = nodes[size_t(stack_.back())];
    Theme t = themes_[size_t(n.theme)];
    t.v[key] = value;
    themes_.push_back(t);
    n.theme = int(themes_.size()) - 1;
  }
  // After the screens: what's gone lets go of its popups shut, its reveals and its scroll.
  void end() {
    std::set<std::string> here;
    for (const Node& n : nodes) here.insert(n.id);
    for (auto it = shut.begin(); it != shut.end();) it = here.count(*it) ? std::next(it) : shut.erase(it);
    // When each dialog and alert first showed what it shows now: a dialog's new line reveals again, an alert's fades again.
    std::map<std::string, int64_t> kept_since;
    for (size_t i = 0; i < nodes.size(); i += 1) {
      if (nodes[i].type != DIALOG && nodes[i].type != ALERT) continue;
      const std::string key = reveal_key(int(i));
      auto it = since.find(key);
      kept_since[key] = it == since.end() ? ticks : it->second;
    }
    since = std::move(kept_since);
    const std::vector<int> f = focus_list(scope());
    bool kept = false;
    for (int i : f) kept = kept || nodes[size_t(i)].id == focus;
    if (!kept) focus = f.empty() ? "" : nodes[size_t(f[0])].id;
  }
  void tick() { ticks += 1; }

  // --- Input, before the game: what the widgets fire. ---
  std::vector<Fired> route(int input, int px = 0, int py = 0) {
    std::vector<Fired> out;
    const int top = scope();
    if (top < 0) return out;
    std::vector<int> f = focus_list(top);
    int at = find(focus);
    if (input == IN_POINT) {
      at = -1;
      for (int i : f) {
        const Node& n = nodes[size_t(i)];
        if (n.placed && px >= n.x && py >= n.y && px < n.x + n.w && py < n.y + n.h) at = i;
      }
      if (at < 0) return out;
      focus = nodes[size_t(at)].id;
      input = IN_CONFIRM;
    }
    // A game's own `on INPUT = action`, from the focused widget out to its screen.
    for (int n = at >= 0 ? at : top; n >= 0; n = nodes[size_t(n)].parent) {
      for (const On& o : nodes[size_t(n)].ons) {
        if (o.input == input) return {{o.action, o.value}};
      }
      if (n == top) break;
    }
    const int pos = int(std::find(f.begin(), f.end(), at) - f.begin());
    const int grid = at >= 0 ? up_to(at, INVENTORY) : -1;
    if (input == IN_UP || input == IN_DOWN || input == IN_LEFT || input == IN_RIGHT) {
      if (f.empty()) {
        const int s = first_of(top, SCROLL) >= 0 ? first_of(top, SCROLL) : first_of(top, CHAT);
        if (s >= 0 && (input == IN_UP || input == IN_DOWN)) scrolled[nodes[size_t(s)].id] = std::max(0, scrolled[nodes[size_t(s)].id] + (input == IN_UP ? -1 : 1));
        return s >= 0 ? out : screen_ons(input, top);
      }
      int next = pos;
      if (grid >= 0) {
        const int cols = nodes[size_t(grid)].count > 0 ? nodes[size_t(grid)].count : 4;
        std::vector<int> slots;
        for (int i : f) {
          if (up_to(i, INVENTORY) == grid) slots.push_back(i);
        }
        const int k = int(std::find(slots.begin(), slots.end(), at) - slots.begin());
        int to = k + (input == IN_LEFT ? -1 : input == IN_RIGHT ? 1 : input == IN_UP ? -cols : cols);
        if (to < 0 || to >= int(slots.size())) {
          // Off the grid's top or bottom: on to what's before or after it.
          if (input == IN_UP && to < 0) next = int(std::find(f.begin(), f.end(), slots.front()) - f.begin()) - 1;
          else if (input == IN_DOWN && to >= int(slots.size())) next = int(std::find(f.begin(), f.end(), slots.back()) - f.begin()) + 1;
          else to = k;
          if (input == IN_UP || input == IN_DOWN) {
            if (next < 0 || next >= int(f.size())) next = pos;
          } else {
            next = int(std::find(f.begin(), f.end(), slots[size_t(to)]) - f.begin());
          }
        } else {
          next = int(std::find(f.begin(), f.end(), slots[size_t(to)]) - f.begin());
        }
      } else if (input == IN_UP || input == IN_DOWN) {
        const int n = int(f.size());
        next = pos >= n ? 0 : (pos + (input == IN_UP ? n - 1 : 1)) % n;
      }
      focus = nodes[size_t(f[size_t(next)])].id;
      keep_in_view(f[size_t(next)]);
      return out;
    }
    if (input == IN_CONFIRM) {
      const int d = at >= 0 ? up_to(at, DIALOG) : (nodes[size_t(top)].type == DIALOG ? top : -1);
      if (d >= 0 && !revealed(d)) {
        since[reveal_key(d)] = ticks - 100000;
        return out;
      }
      if (at < 0) return screen_ons(input, top);
      if (nodes[size_t(at)].enabled && !nodes[size_t(at)].action.empty()) out.push_back({nodes[size_t(at)].action, nodes[size_t(at)].value});
      return out;
    }
    if (input == IN_BACK) {
      for (int i : f) {
        if (nodes[size_t(i)].back && nodes[size_t(i)].enabled && !nodes[size_t(i)].action.empty()) return {{nodes[size_t(i)].action, nodes[size_t(i)].value}};
      }
      if (nodes[size_t(top)].type == POPUP || nodes[size_t(top)].type == DIALOG) {
        shut.insert(nodes[size_t(top)].id);
        focus.clear();
        return out;
      }
      return screen_ons(input, top);
    }
    return out;
  }

  // What nothing in scope took: a screen's own `on` lines, the last screen's first, while no popup or dialog is open.
  std::vector<Fired> screen_ons(int input, int top) const {
    if (nodes[size_t(top)].type == POPUP || nodes[size_t(top)].type == DIALOG) return {};
    for (size_t k = screens.size(); k-- > 0;) {
      for (const On& o : nodes[size_t(screens[k].root)].ons) {
        if (o.input == input) return {{o.action, o.value}};
      }
    }
    return {};
  }

  // The widget that takes input: the last popup or dialog still open, else the last screen with something to focus.
  int scope() const {
    int found = -1;
    for (size_t i = 0; i < nodes.size(); i += 1) {
      if ((nodes[i].type == POPUP || nodes[i].type == DIALOG) && !shut.count(nodes[i].id) && !shut_above(int(i))) found = int(i);
    }
    if (found >= 0) return found;
    for (const Screen& s : screens) {
      if (!focusables(s.root).empty()) found = s.root;
    }
    if (found >= 0) return found;
    return screens.empty() ? -1 : screens.back().root;
  }
  // What up and down walk: an open popup's or dialog's own, else every screen's, in the order they're built.
  std::vector<int> focus_list(int top) const {
    if (top >= 0 && (nodes[size_t(top)].type == POPUP || nodes[size_t(top)].type == DIALOG)) return focusables(top);
    std::vector<int> out;
    for (const Screen& s : screens) {
      const std::vector<int> f = focusables(s.root);
      out.insert(out.end(), f.begin(), f.end());
    }
    return out;
  }
  std::vector<int> focusables(int under) const {
    std::vector<int> out;
    if (under >= 0) walk(under, under, out);
    return out;
  }
  int find(const std::string& id) const {
    for (size_t i = 0; i < nodes.size(); i += 1) {
      if (nodes[i].id == id) return int(i);
    }
    return -1;
  }
  std::string reveal_key(int n) const {
    const Node& d = nodes[size_t(n)];
    std::string key = d.id + "\n" + (d.type == ALERT ? d.text : "");
    for (int k : d.kids) {
      if (d.type == DIALOG && nodes[size_t(k)].type == TEXT) key += nodes[size_t(k)].text + "\n";
    }
    return key;
  }
  int dialog_shown(int d) const {
    auto it = since.find(reveal_key(d));
    return it == since.end() ? 0 : int(std::min<int64_t>(100000, (ticks - it->second) * 2));
  }
  bool revealed(int d) const {
    size_t chars = 0;
    for (int k : nodes[size_t(d)].kids) {
      if (nodes[size_t(k)].type == TEXT) chars += codes_of(nodes[size_t(k)].text).size();
    }
    return size_t(dialog_shown(d)) >= chars;
  }

  // --- Layout and paint. ---
  // The screens on the window, at its size: everything placed in its pixels, for paint, pointing and the editor.
  void layout(int width, int height) {
    laid_w = width, laid_h = height;
    for (Node& n : nodes) n.placed = false;
    for (const Screen& s : screens) {
      if (s.target == ON_SCREEN) place_screen(s, width, height, height, 720);
    }
  }
  void draw(Image& img) {
    if (img.w != laid_w || img.h != laid_h) layout(img.w, img.h);
    if (hidden) return;
    const Clip all{0, 0, img.w, img.h};
    for (const Screen& s : screens) {
      if (s.target == ON_SCREEN) paint_screen(img, all, s, img.h, 720);
    }
  }
  // A world or panel screen at `height` pixels high (its own width follows its size), into its own picture.
  bool draw_panel(const std::string& name, Image& img, int height) {
    for (const Screen& s : screens) {
      if (s.name != name || s.target == ON_SCREEN) continue;
      const int sw = s.size_w > 0 ? s.size_w : 400, sh = s.size_h > 0 ? s.size_h : 240;
      const int w = std::max(1, int(int64_t(sw) * height / sh));
      img.size(w, height);
      for (Node& n : nodes) {
        if (root_of(int(&n - nodes.data())) == s.root) n.placed = false;
      }
      place_screen(s, w, height, height, sh);
      if (!hidden) paint_screen(img, Clip{0, 0, w, height}, s, height, sh);
      return true;
    }
    return false;
  }
  int root_of(int n) const {
    while (n >= 0 && nodes[size_t(n)].parent >= 0) n = nodes[size_t(n)].parent;
    return n;
  }
  const Screen* screen_of(int n) const {
    const int r = root_of(n);
    for (const Screen& s : screens) {
      if (s.root == r) return &s;
    }
    return nullptr;
  }

  // For the editor and agents: each widget laid out on the window (screen) or on its panel, by id. Call after layout or a
  // draw_panel, so the rects are this frame's.
  std::string elements_json() const {
    std::string out = "[";
    for (size_t i = 0; i < nodes.size(); i += 1) {
      const Node& n = nodes[i];
      const Screen* s = screen_of(int(i));
      if (s == nullptr) continue;
      out += std::string(out.size() > 1 ? "," : "") + "{\"id\":" + quote("ui:" + n.id) + ",\"type\":\"" + type_name(n.type) + "\",\"screen\":" + quote(s->name) + ",\"on\":\"" + target_name(s->target) + "\"";
      out += ",\"placed\":" + std::string(n.placed ? "true" : "false") + ",\"rect\":[" + std::to_string(n.x) + "," + std::to_string(n.y) + "," + std::to_string(n.w) + "," + std::to_string(n.h) + "]";
      out += ",\"focus\":" + std::string(!n.id.empty() && n.id == focus ? "true" : "false");
      out += ",\"parent\":" + (n.parent >= 0 ? quote("ui:" + nodes[size_t(n.parent)].id) : std::string("null"));
      out += ",\"text\":" + quote(n.type == BUTTON || n.type == SLOT || n.type == BAR ? n.label : n.text);
      if (!n.action.empty()) out += ",\"action\":" + quote(n.action) + ",\"value\":" + (n.value.empty() ? std::string("{}") : n.value);
      out += "}";
    }
    return out + "]";
  }
  // Each screen as a ScreenDoc (keel-ui-screen@1): its node tree, ids, text and bindings, as packages/ui's ScreenDoc holds one.
  // A generated widget set (M18) can be keyed by this doc's digest and built from it again.
  std::string doc_json() const {
    std::string out = "[";
    for (const Screen& s : screens) out += std::string(out.size() > 1 ? "," : "") + "{\"schema\":\"keel-ui-screen@1\",\"screen\":" + quote(s.name) + ",\"layer\":\"" + target_name(s.target) + "\",\"root\":" + node_json(s.root)/*KIT-DOC*/ + "}";
    return out + "]";
  }
  static std::string quote(const std::string& t) {
    std::string out = "\"";
    for (const char c : t) {
      if (c == '"' || c == '\\') out += '\\', out += c;
      else if (c == '\n') out += "\\n";
      else if (static_cast<unsigned char>(c) < 32) out += ' ';
      else out += c;
    }
    return out + "\"";
  }

 private:
  std::string node_json(int n) const {
    const Node& d = nodes[size_t(n)];
    std::string out = "{\"type\":\"" + std::string(type_name(d.type)) + "\",\"id\":" + quote(d.id);
    if (!d.text.empty()) out += ",\"text\":" + quote(d.text);
    if (!d.label.empty()) out += ",\"label\":" + quote(d.label);
    if (d.type == BAR) out += ",\"value\":" + number_text(d.amount) + ",\"max\":" + number_text(d.top);
    if (!d.action.empty()) out += ",\"action\":" + quote(d.action) + ",\"args\":" + (d.value.empty() ? std::string("{}") : d.value);
    if (!d.enabled) out += ",\"enabled\":false";
    if (d.back) out += ",\"back\":true";
    if (d.count > 0) out += ",\"count\":" + std::to_string(d.count);
    if (!d.kids.empty()) {
      out += ",\"children\":[";
      for (size_t i = 0; i < d.kids.size(); i += 1) out += (i > 0 ? "," : "") + node_json(d.kids[i]);
      out += "]";
    }
    return out + "}";
  }
  static std::string number_text(double v) { return number(v); }
  std::vector<int> stack_;
  std::vector<Theme> themes_;
  int64_t num_ = 1, den_ = 1;

  int add(int type, const std::string& id) {
    Node n;
    n.type = type, n.id = id;
    n.parent = stack_.empty() ? -1 : stack_.back();
    n.theme = n.parent >= 0 ? nodes[size_t(n.parent)].theme : 0;
    nodes.push_back(n);
    const int at = int(nodes.size()) - 1;
    if (n.parent >= 0) nodes[size_t(n.parent)].kids.push_back(at);
    return at;
  }
  bool shut_above(int n) const {
    for (int p = nodes[size_t(n)].parent; p >= 0; p = nodes[size_t(p)].parent) {
      if ((nodes[size_t(p)].type == POPUP || nodes[size_t(p)].type == DIALOG) && shut.count(nodes[size_t(p)].id)) return true;
    }
    return false;
  }
  void walk(int n, int top, std::vector<int>& out) const {
    const Node& d = nodes[size_t(n)];
    if (n != top && (d.type == POPUP || d.type == DIALOG)) return;  // its own scope
    if ((d.type == BUTTON || d.type == SLOT) && d.enabled && !d.action.empty()) out.push_back(n);
    for (int k : d.kids) walk(k, top, out);
  }
  int up_to(int n, int type) const {
    for (; n >= 0; n = nodes[size_t(n)].parent) {
      if (nodes[size_t(n)].type == type) return n;
    }
    return -1;
  }
  int first_of(int n, int type) const {
    if (nodes[size_t(n)].type == type) return n;
    for (int k : nodes[size_t(n)].kids) {
      const int f = first_of(k, type);
      if (f >= 0) return f;
    }
    return -1;
  }
  void keep_in_view(int n) {
    const int s = up_to(n, SCROLL);
    if (s < 0) return;
    const Node& sc = nodes[size_t(s)];
    int child = n;
    while (nodes[size_t(child)].parent != s) child = nodes[size_t(child)].parent;
    const int idx = int(std::find(sc.kids.begin(), sc.kids.end(), child) - sc.kids.begin());
    const int rows = sc.count > 0 ? sc.count : 4;
    int& off = scrolled[sc.id];
    if (idx < off) off = idx;
    if (idx >= off + rows) off = idx - rows + 1;
  }

  const Theme& th(const Node& n) const { return themes_[size_t(n.theme)]; }
  int px(int64_t du) const { return int(fdiv(du * num_, den_)); }
  int size_of(const Node& n, int key) const { return std::max<int>(6, px(th(n).v[key])); }
  int font_of(const Node& n) const {
    if (n.type == TITLE) return size_of(n, TITLE_SIZE);
    if (n.type == NOTE || n.type == TOOLTIP || n.type == CELL || n.type == SLOT || n.type == BAR) return size_of(n, SMALL_SIZE);
    return size_of(n, TEXT_SIZE);
  }
  static int weight_of(const Node& n) { return n.type == TITLE ? 44 : n.type == BUTTON ? 36 : 30; }
  static bool framed(int t) { return t == PANEL || t == MENU || t == POPUP || t == DIALOG || t == SCROLL || t == INVENTORY || t == TABLE || t == CHAT || t == ALERT || t == SUBTITLE; }
  // A screen of its own words and buttons (an old `screen`, a menu) sits on a panel; a HUD's bars and corners don't.
  bool framed_node(const Node& d) const {
    if (d.type != SCREEN) return framed(d.type);
    for (int k : d.kids) {
      const int t = nodes[size_t(k)].type;
      if (t == TITLE || t == NOTE || t == TEXT || t == BUTTON || t == TABLE || t == LIST) return true;
    }
    return false;
  }
  static bool overlay(int t) { return t == POPUP || t == DIALOG || t == ALERT || t == SUBTITLE || t == TOOLTIP; }
  static bool stretches(int t) { return t == TITLE || t == BUTTON || t == BAR || t == MENU || t == PANEL || t == SCROLL || t == TABLE || t == LIST || t == CHAT; }

  // Sizes n for at most `width` pixels.
  void measure(int n, int width) {
    Node& d = nodes[size_t(n)];
    const Theme& t = th(d);
    const int pad = px(t.v[PAD]), gap = px(t.v[GAP]), s = font_of(d);
    d.lines.clear();
    switch (d.type) {
      case TITLE: case NOTE: case TEXT: case CELL: case TOOLTIP: case LINE: {
        d.lines = wrap(d.text, s, std::max(s, width));
        d.w = 0;
        for (const std::string& l : d.lines) d.w = std::max(d.w, text_width(l, s));
        d.h = int(d.lines.size()) * s;
        return;
      }
      case ALERT: case SUBTITLE: {
        d.lines = wrap(d.text, s, std::max(s, width - pad * 2));
        d.w = 0;
        for (const std::string& l : d.lines) d.w = std::max(d.w, text_width(l, s));
        d.w += pad * 2, d.h = int(d.lines.size()) * s + pad;
        return;
      }
      case BUTTON: d.w = std::min(width, text_width(d.label, s) + pad * 2), d.h = s + pad; return;
      case SLOT: d.w = d.h = px(64); d.lines = wrap(d.label, s, std::max(s, d.w - 4)); return;
      case BAR: d.w = std::min(width, px(260)), d.h = s + px(4); return;
      default: break;
    }
    const int inner = framed_node(d) ? pad : 0;
    const int room = std::max(1, width - inner * 2);
    d.w = d.h = 0;
    if (d.type == ROW) {
      for (int k : d.kids) {
        measure(k, room);
        d.w += nodes[size_t(k)].w + (d.w > 0 ? gap : 0), d.h = std::max(d.h, nodes[size_t(k)].h);
      }
      return;
    }
    if (d.type == INVENTORY) {
      const int cols = d.count > 0 ? d.count : 4, cell = px(64);
      int count = 0;
      for (int k : d.kids) {
        measure(k, room);
        if (nodes[size_t(k)].type == SLOT) count += 1;
      }
      const int rows = (count + cols - 1) / cols;
      d.w = cols * cell + (cols - 1) * gap + inner * 2, d.h = rows * cell + std::max(0, rows - 1) * gap + inner * 2;
      int above = 0;
      for (int k : d.kids) {
        if (nodes[size_t(k)].type != SLOT && !overlay(nodes[size_t(k)].type)) above += nodes[size_t(k)].h + gap;
      }
      d.h += above;
      return;
    }
    if (d.type == CHAT) {
      const int rows = d.count > 0 ? d.count : 5;
      std::vector<std::string> all;
      for (int k : d.kids) {
        for (const std::string& l : wrap(nodes[size_t(k)].text, s, room)) all.push_back(l);
      }
      const int over = std::max(0, int(all.size()) - rows);
      const int back = std::min(over, scrolled.count(d.id) ? scrolled.at(d.id) : 0);
      d.from = over - back;
      for (int i = d.from; i < int(all.size()) && i < d.from + rows; i += 1) d.lines.push_back(all[size_t(i)]);
      d.w = std::min(width, px(420)), d.h = rows * s + inner * 2;
      return;
    }
    // A stack: children one under another. A table lines its rows' cells up in columns.
    std::vector<int> cols;
    if (d.type == TABLE) {
      for (int k : d.kids) {
        if (nodes[size_t(k)].type != ROW) continue;
        size_t c = 0;
        for (int cell : nodes[size_t(k)].kids) {
          measure(cell, room);
          int w = nodes[size_t(cell)].w;
          if (nodes[size_t(cell)].type == CELL) w = std::max(w, text_width(nodes[size_t(cell)].label, font_of(nodes[size_t(cell)])));
          if (cols.size() <= c) cols.push_back(0);
          cols[c] = std::max(cols[c], w);
          c += 1;
        }
      }
    }
    int shown = 0;
    const int rows = d.type == SCROLL ? (d.count > 0 ? d.count : 4) : 1 << 30;
    const int off = d.type == SCROLL ? std::max(0, std::min(scrolled.count(d.id) ? scrolled.at(d.id) : 0, std::max(0, int(d.kids.size()) - rows))) : 0;
    d.from = off;
    if (d.type == TABLE && !cols.empty()) d.h += size_of(d, SMALL_SIZE) + gap;  // the header
    int index = 0;
    for (int k : d.kids) {
      Node& c = nodes[size_t(k)];
      if (overlay(c.type)) {
        measure(k, width);
        continue;
      }
      if (d.type == SCROLL && (index < off || index >= off + rows)) {
        index += 1;
        continue;
      }
      index += 1;
      measure(k, room);
      if (d.type == TABLE && c.type == ROW) {
        c.w = 0;
        for (size_t i = 0; i < c.kids.size(); i += 1) c.w += cols[i] + (i > 0 ? gap : 0);
      }
      d.w = std::max(d.w, c.w), d.h += c.h + (shown > 0 ? gap : 0);
      shown += 1;
    }
    d.shown = shown;
    d.w += inner * 2, d.h += inner * 2;
    if (d.type == TABLE) table_cols_[n] = cols;
  }
  std::map<int, std::vector<int>> table_cols_;

  void place(int n, int x, int y) {
    Node& d = nodes[size_t(n)];
    d.x = x, d.y = y, d.placed = true;
    const Theme& t = th(d);
    const int pad = px(t.v[PAD]), gap = px(t.v[GAP]);
    const int inner = framed_node(d) ? pad : 0;
    if (d.type == ROW) {
      int at = x;
      const auto it = table_cols_.find(d.parent);
      for (size_t i = 0; i < d.kids.size(); i += 1) {
        place(d.kids[i], at, y);
        at += (it != table_cols_.end() && i < it->second.size() ? it->second[i] : nodes[size_t(d.kids[i])].w) + gap;
      }
      return;
    }
    if (d.type == INVENTORY) {
      const int cols = d.count > 0 ? d.count : 4, cell = px(64);
      int at = y + inner, k = 0;
      for (int c : d.kids) {
        if (nodes[size_t(c)].type == SLOT || overlay(nodes[size_t(c)].type)) continue;
        place(c, x + inner, at);
        at += nodes[size_t(c)].h + gap;
      }
      for (int c : d.kids) {
        if (nodes[size_t(c)].type != SLOT) continue;
        place(c, x + inner + (k % cols) * (cell + gap), at + (k / cols) * (cell + gap));
        k += 1;
      }
      return;
    }
    int at = y + inner, index = 0;
    if (d.type == TABLE && table_cols_.count(n) && !table_cols_[n].empty()) at += size_of(d, SMALL_SIZE) + gap;
    const int rows = d.type == SCROLL ? (d.count > 0 ? d.count : 4) : 1 << 30;
    for (int k : d.kids) {
      Node& c = nodes[size_t(k)];
      if (overlay(c.type) || d.type == CHAT) continue;
      if (d.type == SCROLL && (index < d.from || index >= d.from + rows)) {
        index += 1;
        continue;
      }
      index += 1;
      if (stretches(c.type) && d.type != HUD && (d.type != SCREEN || inner > 0)) c.w = d.w - inner * 2;
      place(k, x + inner, at);
      at += c.h + gap;
    }
  }

  void place_screen(const Screen& s, int width, int height, int64_t num, int64_t den) {
    num_ = num, den_ = den;
    const int margin = px(16);
    measure(s.root, std::min(width - margin * 2, px(640)));
    Node& r = nodes[size_t(s.root)];
    const int ax = s.anchor % 3, ay = s.anchor / 3;
    const int x = ax == 0 ? margin : ax == 1 ? (width - r.w) / 2 : width - margin - r.w;
    const int y = ay == 0 ? margin : ay == 1 ? (height - r.h) / 2 : height - margin - r.h;
    place(s.root, x, y);
    // Overlays: popups and dialogs over the middle, alerts at the top, subtitles at the bottom, tooltips by their widget.
    int alerts = margin;
    for (size_t i = size_t(s.root); i < nodes.size(); i += 1) {
      if (root_of(int(i)) != s.root) continue;
      Node& o = nodes[i];
      if (!overlay(o.type) || shut.count(o.id) || shut_above(int(i))) continue;
      if (o.type == POPUP) {
        measure(int(i), std::min(width - margin * 2, px(560)));
        place(int(i), (width - o.w) / 2, (height - o.h) / 2);
      } else if (o.type == DIALOG) {
        measure(int(i), std::min(width - margin * 2, px(900)));
        o.w = std::min(width - margin * 2, px(900));
        place(int(i), (width - o.w) / 2, height - margin - o.h);
      } else if (o.type == ALERT) {
        const auto seen = since.find(o.id + "\n" + o.text);
        if (o.text.empty() || (seen != since.end() && ticks - seen->second > 240)) continue;  // an alert shows for 4 seconds
        measure(int(i), std::min(width - margin * 2, px(700)));
        place(int(i), (width - o.w) / 2, alerts);
        alerts += o.h + px(6);
      } else if (o.type == SUBTITLE) {
        if (o.text.empty()) continue;
        measure(int(i), std::min(width - margin * 2, px(900)));
        int bottom = height - margin;
        for (const Node& m : nodes) {
          if (m.type == DIALOG && m.placed) bottom = std::min(bottom, m.y - px(8));
        }
        place(int(i), (width - o.w) / 2, bottom - o.h);
      }
    }
    // A tooltip sits under the widget before it, shown while that's focused or pointed at.
    for (size_t i = size_t(s.root); i < nodes.size(); i += 1) {
      Node& o = nodes[i];
      if (o.type != TOOLTIP || root_of(int(i)) != s.root || o.parent < 0) continue;
      const std::vector<int>& sib = nodes[size_t(o.parent)].kids;
      const auto me = std::find(sib.begin(), sib.end(), int(i));
      const Node* owner = me == sib.begin() ? &nodes[size_t(o.parent)] : &nodes[size_t(*(me - 1))];
      if (owner->id != focus && owner->id != hover) continue;
      measure(int(i), px(360));
      o.w += px(12), o.h += px(8);
      place(int(i), std::max(0, std::min(width - o.w, owner->x)), std::min(height - o.h, owner->y + owner->h + px(4)));
    }
  }

  void paint_screen(Image& img, const Clip& clip, const Screen& s, int64_t num, int64_t den) {
    num_ = num, den_ = den;
    paint(img, clip, s.root);
    for (size_t i = size_t(s.root); i < nodes.size(); i += 1) {
      const Node& o = nodes[i];
      if (o.type == POPUP || o.type == DIALOG) {
        if (!o.placed || root_of(int(i)) != s.root) continue;
        fill_rect(img, clip, clip.x0, clip.y0, clip.x1, clip.y1, 0, colour(th(o).v[SHADE]));
        paint(img, clip, int(i));
      }
    }
    for (size_t i = size_t(s.root); i < nodes.size(); i += 1) {
      const Node& o = nodes[i];
      if ((o.type == ALERT || o.type == SUBTITLE || o.type == TOOLTIP) && o.placed && root_of(int(i)) == s.root) paint(img, clip, int(i));
    }
  }

  void text_lines(Image& img, const Clip& clip, const Node& d, int x, int y, int w, const Rgba& ink, bool centre, size_t limit = std::string::npos) {
    const Theme& t = th(d);
    const int s = font_of(d), weight = weight_of(d);
    const int outline = px(t.v[OUTLINE]), shadow = px(t.v[SHADOW]);
    for (const std::string& line : d.lines) {
      if (limit == 0) break;
      const size_t n = codes_of(line).size();
      const int lx = centre ? x + (w - text_width(line, s)) / 2 : x;
      if (shadow > 0) draw_line(img, clip, lx + shadow, y + shadow, line, s, weight, colour(t.v[SHADE] | 0xff000000), limit);
      if (outline > 0) draw_line(img, clip, lx, y, line, s, weight + int(int64_t(outline) * 768 / s), colour(t.v[SHADE] | 0xff000000), limit);
      draw_line(img, clip, lx, y, line, s, weight, ink, limit);
      y += s;
      limit = limit == std::string::npos ? limit : limit - std::min(limit, n);
    }
  }

  void paint(Image& img, const Clip& clip, int n) {
    const Node& d = nodes[size_t(n)];
    if (!d.placed) return;
    const Theme& t = th(d);
    const int pad = px(t.v[PAD]), r = px(t.v[RADIUS]), border = std::max(d.type == BUTTON ? 1 : 0, px(t.v[BORDER]));
    const bool focused = !d.id.empty() && d.id == focus;
    const Rgba ink = colour(t.v[INK]), dim = colour(t.v[DIM]), accent = colour(t.v[ACCENT]);
    switch (d.type) {
      case TITLE: case TEXT: case CELL: case LINE: text_lines(img, clip, d, d.x, d.y, d.w, ink, d.type == TITLE && nodes[size_t(d.parent)].type != DIALOG); return;
      case NOTE: text_lines(img, clip, d, d.x, d.y, d.w, dim, false); return;
      case TOOLTIP:
        /*KIT:0*/frame(img, clip, d.x, d.y, d.x + d.w, d.y + d.h, r, 1, colour(t.v[RAISED]), accent);
        text_lines(img, clip, d, d.x + px(6), d.y + px(4), d.w, ink, false);
        return;
      case ALERT: case SUBTITLE: {
        const Rgba back = d.type == ALERT ? colour(t.v[SURFACE]) : colour(t.v[SHADE]);
        /*KIT:A*/if (d.type == ALERT) frame(img, clip, d.x, d.y, d.x + d.w, d.y + d.h, r, border, back, colour(t.v[ACCENT]));
        else fill_rect(img, clip, d.x, d.y, d.x + d.w, d.y + d.h, r, back);
        text_lines(img, clip, d, d.x + pad, d.y + pad / 2, d.w - pad * 2, ink, true);
        return;
      }
      case BUTTON: {
        const Rgba fill = focused ? colour(t.v[RAISED]) : colour(t.v[SURFACE]);
        /*KIT:0*/frame(img, clip, d.x, d.y, d.x + d.w, d.y + d.h, r, focused ? std::max(2, border) : border, fill, focused ? accent : colour(t.v[LINE_COLOUR]));
        Node label = d;
        label.lines = {d.label};
        text_lines(img, clip, label, d.x, d.y + pad / 2, d.w, d.enabled ? ink : dim, true);
        return;
      }
      case SLOT: {
        /*KIT:0*/frame(img, clip, d.x, d.y, d.x + d.w, d.y + d.h, r, focused ? std::max(2, border) : border, focused ? colour(t.v[RAISED]) : colour(t.v[SURFACE]), focused ? accent : colour(t.v[LINE_COLOUR]));
        const int s = font_of(d);
        text_lines(img, clip, d, d.x, d.y + (d.h - int(d.lines.size()) * s) / 2, d.w, d.enabled ? ink : dim, true);
        return;
      }
      case BAR: {
        /*KIT:0*/frame(img, clip, d.x, d.y, d.x + d.w, d.y + d.h, r, border, colour(t.v[SURFACE]), colour(t.v[LINE_COLOUR]));
        double share = d.top > 0 ? d.amount / d.top : 0;
        if (!(share > 0)) share = 0;
        if (share > 1) share = 1;
        const int fill = int(std::floor(double(d.w - border * 2) * share));
        const Rgba tone = share <= 0.25 ? colour(t.v[BAD]) : colour(t.v[GOOD]);
        /*KIT:F*/fill_rect(img, clip, d.x + border, d.y + border, d.x + border + fill, d.y + d.h - border, std::max(0, r - border), tone);
        // The label sits on the fill: a shade under it keeps it read on any colour.
        const int lift = std::max(1, px(1));
        draw_line(img, clip, d.x + pad + lift, d.y + px(2) + lift, d.label, font_of(d), weight_of(d), colour(t.v[SHADE] | 0xff000000));
        Node label = d;
        label.lines = {d.label};
        text_lines(img, clip, label, d.x + pad, d.y + px(2), d.w, ink, false);
        return;
      }
      default: break;
    }
    /*KIT:P*/if (framed_node(d) && d.type != ALERT) frame(img, clip, d.x, d.y, d.x + d.w, d.y + d.h, r, border, colour(t.v[SURFACE]), colour(d.type == DIALOG ? t.v[ACCENT] : t.v[LINE_COLOUR]));
    const int inner = framed_node(d) ? pad : 0;
    if (d.type == CHAT) {
      const int s = font_of(d);
      for (size_t i = 0; i < d.lines.size(); i += 1) draw_line(img, clip, d.x + inner, d.y + inner + int(i) * s, d.lines[i], s, 30, ink);
      return;
    }
    if (d.type == TABLE && table_cols_.count(n) && !table_cols_.at(n).empty()) {
      // The header: the first row's cell titles.
      for (int row : d.kids) {
        if (nodes[size_t(row)].type != ROW) continue;
        for (int cell : nodes[size_t(row)].kids) {
          const Node& c = nodes[size_t(cell)];
          if (c.type == CELL && c.placed) draw_line(img, clip, c.x, d.y + inner, c.label, size_of(d, SMALL_SIZE), 30, dim);
        }
        break;
      }
    }
    /*KIT-EXTRA*/Clip inside = clip;
    if (d.type == SCROLL) {
      inside.x0 = std::max(clip.x0, d.x), inside.y0 = std::max(clip.y0, d.y + border), inside.x1 = std::min(clip.x1, d.x + d.w), inside.y1 = std::min(clip.y1, d.y + d.h - border);
      const int total = int(d.kids.size()), rows = d.count > 0 ? d.count : 4;
      if (total > rows) {
        const int track = d.h - inner * 2, knob = std::max(px(8), track * rows / total);
        const int top = d.y + inner + (track - knob) * d.from / std::max(1, total - rows);
        /*KIT:K*/fill_rect(img, clip, d.x + d.w - border - px(5), top, d.x + d.w - border - px(2), top + knob, px(2), accent);
      }
    }
    const int dialog_chars = d.type == DIALOG ? dialog_shown(n) : -1;
    size_t left = dialog_chars < 0 ? std::string::npos : size_t(dialog_chars);
    for (int k : d.kids) {
      const Node& c = nodes[size_t(k)];
      if (overlay(c.type)) continue;
      if (d.type == DIALOG && c.type == TITLE) {
        text_lines(img, clip, c, c.x, c.y, c.w, accent, false);
        continue;
      }
      if (d.type == DIALOG && c.type == TEXT) {
        text_lines(img, inside, c, c.x, c.y, c.w, ink, false, left);
        size_t n2 = 0;
        for (const std::string& l : c.lines) n2 += codes_of(l).size();
        left = left - std::min(left, n2);
        continue;
      }
      paint(img, inside, k);
    }
  }
};

}  // namespace mol_ui
)UI"
