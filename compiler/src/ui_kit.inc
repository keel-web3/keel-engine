R"KIT(// mol_kit: the UI kit recipe (M18, `keel/ui:kit`). A theme, a family and a seed give a game's whole UI kit: the frames,
// fills, dividers, icons and cursors its widgets draw with. Whole-number maths only, so the kit is the same bytes
// everywhere: packages/ui/src/kit.ts is its TS twin (test/ui/kit.mjs holds them together), and molten.js paints the
// same pixels. molten compiles this file; tools/ui_kit.mjs writes it into ui_kit.inc, which molten_ui.hpp carries for a
// game with a kit. The vocabulary is packages/ui's: frames.ts's shapes, roles, templates and colours, chrome.ts's
// Bayer dither, icons.ts's masks (pinned below) and their shading.
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

namespace mol_kit {

// The versions of the recipe this code makes. generators.json says which is current and which are kept.
inline constexpr int kVersions[] = {1};
inline bool makes(int version) { return version == 1; }

enum Family : int { CLEAN, SCIFI, FANTASY, PIXEL, FAMILIES };
inline const char* family_name(int f) {
  static const char* const names[] = {"clean", "scifi", "fantasy", "pixel"};
  return f >= 0 && f < FAMILIES ? names[f] : "";
}
inline int family_of(const std::string& s) {
  for (int f = 0; f < FAMILIES; f += 1) {
    if (s == family_name(f)) return f;
  }
  return -1;
}

// frames.ts CORNERS and FILLS, in their order.
enum Corner : int { C_FLAT, C_BEVEL, C_INSET, C_NOTCHED, C_RIVETS, C_GLOW, C_ROUND };
inline const char* corner_name(int c) {
  static const char* const names[] = {"flat", "bevel", "inset", "notched", "rivets", "glow", "round"};
  return names[c];
}
enum Fill : int { SOLID, DITHER, GRADIENT, SCAN };
inline const char* fill_name(int f) {
  static const char* const names[] = {"solid", "dither", "gradient", "scan"};
  return names[f];
}
inline const char* divider_name(int d) {
  static const char* const names[] = {"plain", "notched", "diamond", "dashed"};
  return names[d];
}
// frames.ts ROLE.
enum Role : int { NONE, OUTLINE, BORDER, BORDER_LIGHT, BORDER_DARK, BEVEL_LIGHT, BEVEL_DARK, INNER, FILL, GLOW, SHADOW, RIVET_LIGHT, RIVET_MID, RIVET_DARK, ROLES };
// The theme's keys, as mol_ui's Theme holds them.
enum Key : int { INK, DIM, SURFACE, RAISED, ACCENT, GOOD, BAD, LINE, SHADE, GAP, PAD, RADIUS, BORDER_W, TEXT_SIZE, TITLE_SIZE, SMALL_SIZE, OUTLINE_W, SHADOW_W, KEYS };

// frames.ts FrameShape.
struct Shape {
  int corner = C_FLAT, radius = 0, border = 1, bevel = 0;
  bool inner = false;
  int glow = 0, shadow = 0, rivets = 0;
  bool sunk = false;
  std::array<int, 9> key() const { return {corner, radius, border, bevel, inner ? 1 : 0, glow, shadow, rivets, sunk ? 1 : 0}; }
};

// frames.ts FrameTemplate: roles on a (2k+1) square, corners as they are and the middle row and column stretched.
struct Template {
  Shape shape;
  int margin = 0, k = 0, size = 0, band = 0;
  std::vector<uint8_t> roles;
};

// frames.ts frameTemplate, line for line (its one fraction, the round corner's test, is exact in quarters).
inline Template frame_template(const Shape& shape) {
  Template t;
  t.shape = shape;
  t.margin = std::max(shape.glow, shape.shadow);
  t.band = shape.border + shape.bevel + (shape.inner ? 1 : 0);
  const int corner_r = shape.corner == C_ROUND || shape.corner == C_GLOW || shape.corner == C_NOTCHED ? shape.radius : 1;
  t.k = t.margin + std::max(std::max(t.band + 1, corner_r + 1), shape.rivets ? shape.border + 3 : 0);
  const int size = 2 * t.k + 1, m = t.margin, R = size - 2 * m;
  t.size = size;
  auto inside = [&](int rx, int ry) {
    if (rx < 0 || ry < 0 || rx >= R || ry >= R) return false;
    const int cx = std::min(rx, R - 1 - rx), cy = std::min(ry, R - 1 - ry);
    switch (shape.corner) {
      case C_NOTCHED: return cx + cy >= shape.radius;
      case C_ROUND: case C_GLOW: {
        const int r = shape.radius;
        if (cx >= r || cy >= r) return true;
        const int ex = 2 * (r - cx) - 1, ey = 2 * (r - cy) - 1;  // twice r - c - 0.5
        return ex * ex + ey * ey <= 4 * r * r + 1;                // four times (r * r + 0.35), whole
      }
      case C_BEVEL: case C_RIVETS: return !(cx == 0 && cy == 0);
      default: return true;
    }
  };
  const int N = size * size;
  std::vector<uint8_t> in(size_t(N), 0);
  for (int ty = 0; ty < size; ty += 1) {
    for (int tx = 0; tx < size; tx += 1) in[size_t(ty * size + tx)] = inside(tx - m, ty - m) ? 1 : 0;
  }
  std::vector<int> depth(size_t(N), -1), out(size_t(N), -1), frontier, next;
  for (int i = 0; i < N; i += 1) {
    const int x = i % size, y = i / size;
    if (!in[size_t(i)]) continue;
    if (x == 0 || y == 0 || x == size - 1 || y == size - 1 || !in[size_t(i - 1)] || !in[size_t(i + 1)] || !in[size_t(i - size)] || !in[size_t(i + size)]) depth[size_t(i)] = 0, frontier.push_back(i);
  }
  for (int d = 1; !frontier.empty(); d += 1) {
    next.clear();
    for (int i : frontier) {
      for (int j : {i - 1, i + 1, i - size, i + size}) {
        if (j < 0 || j >= N || !in[size_t(j)] || depth[size_t(j)] >= 0) continue;
        if (std::abs(j % size - i % size) > 1) continue;
        depth[size_t(j)] = d, next.push_back(j);
      }
    }
    frontier.swap(next);
  }
  frontier.clear();
  for (int i = 0; i < N; i += 1) {
    if (in[size_t(i)]) frontier.push_back(i);
  }
  for (int d = 1; d <= m && !frontier.empty(); d += 1) {
    next.clear();
    for (int i : frontier) {
      for (int j : {i - 1, i + 1, i - size, i + size}) {
        if (j < 0 || j >= N || in[size_t(j)] || out[size_t(j)] >= 0) continue;
        if (std::abs(j % size - i % size) > 1) continue;
        out[size_t(j)] = d, next.push_back(j);
      }
    }
    frontier.swap(next);
  }
  t.roles.assign(size_t(N), NONE);
  for (int ty = 0; ty < size; ty += 1) {
    for (int tx = 0; tx < size; tx += 1) {
      const int i = ty * size + tx, rx = tx - m, ry = ty - m;
      if (!in[size_t(i)]) {
        // Shadow first (below-right of the shape), then glow (all round, dithered past its first pixel).
        int role = NONE;
        for (int s = 1; s <= shape.shadow; s += 1) {
          const int sx = tx - s, sy = ty - s;
          if (sx >= 0 && sy >= 0 && in[size_t(sy * size + sx)] && (s == 1 || ((tx + ty) & 1) == 0)) {
            role = SHADOW;
            break;
          }
        }
        const int o = out[size_t(i)];
        if (role == NONE && shape.glow && o >= 1 && o <= shape.glow && (o == 1 || ((tx + ty) & 1) == 0)) role = GLOW;
        t.roles[size_t(i)] = uint8_t(role);
        continue;
      }
      const int d = depth[size_t(i)];
      const int dl = rx, dt = ry, dr = R - 1 - rx, db = R - 1 - ry;
      const bool light_side = std::min(dt, dl) < std::min(db, dr) || (std::min(dt, dl) == std::min(db, dr) && (dt < db ? dt <= dr : dl < db));
      const bool lit = shape.sunk ? !light_side : light_side;
      int role;
      if (d == 0) role = OUTLINE;
      else if (d < shape.border) role = shape.corner == C_BEVEL ? (lit ? BORDER_LIGHT : BORDER_DARK) : BORDER;
      else if (d < shape.border + shape.bevel) role = lit ? BEVEL_LIGHT : BEVEL_DARK;
      else if (shape.inner && d == shape.border + shape.bevel) role = INNER;
      else role = FILL;
      t.roles[size_t(i)] = uint8_t(role);
    }
  }
  // Rivets in the corners, just inside the border.
  if (shape.rivets) {
    const int at = m + shape.border + 1, far = size - 1 - at - 1;
    for (const auto& [cx, cy] : std::array<std::pair<int, int>, 4>{{{at, at}, {far, at}, {at, far}, {far, far}}}) {
      t.roles[size_t(cy * size + cx)] = RIVET_LIGHT, t.roles[size_t(cy * size + cx + 1)] = RIVET_MID;
      t.roles[size_t((cy + 1) * size + cx)] = RIVET_MID, t.roles[size_t((cy + 1) * size + cx + 1)] = RIVET_DARK;
    }
  }
  return t;
}

// frames.ts frameShape: the shape a frame kind takes in a state, from the kit's base frame.
enum Kind : int { K_PANEL, K_BUTTON, K_INSET, K_TOOLTIP, K_BADGE, K_TAB, K_HEADER };
enum State : int { S_NORMAL, S_HOVER, S_PRESS, S_DISABLED, S_ACTIVE, S_PRIMARY };
inline const char* kind_name(int k) {
  static const char* const names[] = {"panel", "button", "inset", "tooltip", "badge", "tab", "header"};
  return names[k];
}
inline const char* state_name(int s) {
  static const char* const names[] = {"normal", "hover", "press", "disabled", "active", "primary"};
  return names[s];
}
inline Shape frame_shape(const Shape& f, int kind, int state) {
  const bool square = f.corner == C_FLAT || f.corner == C_BEVEL || f.corner == C_INSET || f.corner == C_RIVETS;
  Shape base = f;
  base.sunk = f.corner == C_INSET;
  switch (kind) {
    case K_HEADER: base.shadow = 0, base.glow = 0, base.rivets = 0, base.inner = false, base.border = std::max(1, f.border - 1); return base;
    case K_BUTTON: case K_TAB: {
      const bool press = state == S_PRESS;
      base.border = std::max(1, std::min(2, f.border)), base.bevel = 1, base.inner = false, base.rivets = 0;
      base.glow = state == S_HOVER || state == S_ACTIVE ? std::min(1, f.glow) : 0;
      base.shadow = press ? 0 : std::min(1, f.shadow), base.radius = std::min(f.radius, 3);
      base.sunk = press != (f.corner == C_INSET);
      return base;
    }
    case K_INSET:
      base.corner = square ? C_FLAT : f.corner, base.border = 1, base.bevel = 1, base.inner = false, base.glow = 0, base.shadow = 0, base.rivets = 0;
      base.radius = std::min(f.radius, 2), base.sunk = true;
      return base;
    case K_TOOLTIP:
      base.border = std::min(2, f.border), base.bevel = std::min(1, f.bevel), base.rivets = 0, base.glow = std::min(1, f.glow), base.shadow = 1, base.inner = false;
      return base;
    case K_BADGE: {
      Shape b;
      b.corner = square ? C_FLAT : f.corner == C_NOTCHED ? C_NOTCHED : C_ROUND, b.radius = 1, b.border = 1;
      return b;
    }
    default: return base;
  }
}

// --- Colours: 0xAARRGGBB, made from the theme's own colours with whole mixes. ---

inline uint32_t argb(int64_t c) { return uint32_t(c > 0xffffff ? c : (c | 0xff000000)); }
// a toward b by t/256.
inline uint32_t mix(uint32_t a, uint32_t b, int t) {
  uint32_t out = a & 0xff000000u;
  for (int s = 0; s <= 16; s += 8) {
    const int x = int((a >> s) & 255), y = int((b >> s) & 255);
    out |= uint32_t((x * (256 - t) + y * t + 128) >> 8) << s;
  }
  return out;
}
inline constexpr uint32_t kBlack = 0xff000000u, kWhite = 0xffffffffu;
inline bool light_tone(uint32_t c) { return ((int((c >> 16) & 255) * 2 + int((c >> 8) & 255) * 5 + int(c & 255)) >> 3) > 128; }

struct Ramps {
  uint32_t s[6], a[4], good[4], bad[4], ink[4], outline, shade;
  bool light;
};
inline void ramp4(uint32_t c, uint32_t out[4]) { out[0] = mix(c, kBlack, 144), out[1] = mix(c, kBlack, 72), out[2] = c, out[3] = mix(c, kWhite, 96); }
inline Ramps ramps_of(const int64_t* t, int family) {
  Ramps r;
  const uint32_t surface = argb(t[SURFACE]) | 0xff000000u, raised = argb(t[RAISED]) | 0xff000000u, ink = argb(t[INK]) | 0xff000000u;
  r.s[0] = mix(surface, kBlack, 160), r.s[1] = mix(surface, kBlack, 72), r.s[2] = surface, r.s[3] = raised;
  r.s[4] = mix(raised, ink, 64), r.s[5] = mix(raised, ink, 128);
  ramp4(argb(t[ACCENT]) | 0xff000000u, r.a), ramp4(argb(t[GOOD]) | 0xff000000u, r.good), ramp4(argb(t[BAD]) | 0xff000000u, r.bad), ramp4(ink, r.ink);
  r.light = light_tone(surface);
  r.outline = family == SCIFI ? r.a[0] : r.s[0];
  r.shade = argb(t[SHADE]);
  return r;
}

// frames.ts frameColours, as a role table (index: Role), with the fill's kind and level (16ths).
struct Colours {
  uint32_t role[ROLES] = {};
  int fill = SOLID, level = 4;
};
// The pieces a widget draws with.
enum Piece : int { P_PANEL, P_DIALOG, P_BUTTON, P_BUTTON_FOCUS, P_BUTTON_OFF, P_SLOT, P_SLOT_FOCUS, P_BAR_TRACK, P_BAR_FILL, P_BAR_LOW, P_TOOLTIP, P_ALERT, P_KNOB, P_DIVIDER, PIECES };
inline const char* piece_name(int p) {
  static const char* const names[] = {"panel", "dialog", "button", "button.focus", "button.off", "slot", "slot.focus", "bar.track", "bar.fill", "bar.low", "tooltip", "alert", "knob", "divider"};
  return names[p];
}
// Each piece's frame kind and state.
inline int piece_kind(int p) {
  static const int kinds[] = {K_PANEL, K_PANEL, K_BUTTON, K_BUTTON, K_BUTTON, K_INSET, K_INSET, K_INSET, K_HEADER, K_HEADER, K_TOOLTIP, K_TOOLTIP, K_BUTTON, K_HEADER};
  return kinds[p];
}
inline int piece_state(int p) {
  static const int states[] = {S_NORMAL, S_NORMAL, S_NORMAL, S_ACTIVE, S_DISABLED, S_NORMAL, S_ACTIVE, S_NORMAL, S_NORMAL, S_NORMAL, S_NORMAL, S_NORMAL, S_PRIMARY, S_NORMAL};
  return states[p];
}

inline Colours colours_of(const Ramps& p, int fill, int level, int piece) {
  const uint32_t* s = p.s;
  const uint32_t* a = p.a;
  Colours c;
  uint32_t* r = c.role;
  r[OUTLINE] = p.outline, r[BORDER] = s[1], r[BORDER_LIGHT] = s[4], r[BORDER_DARK] = s[1], r[BEVEL_LIGHT] = s[3], r[BEVEL_DARK] = s[1], r[INNER] = s[0];
  r[FILL] = s[2], r[GLOW] = a[2], r[SHADOW] = p.shade, r[RIVET_LIGHT] = s[5], r[RIVET_MID] = s[3], r[RIVET_DARK] = s[0];
  uint32_t alt = s[1];
  c.fill = fill, c.level = level;
  if (p.light) r[BORDER] = s[3], r[BORDER_DARK] = s[1], r[BEVEL_LIGHT] = s[5], r[BEVEL_DARK] = s[3], r[INNER] = s[1], alt = s[3];
  const int kind = piece_kind(piece), state = piece_state(piece);
  auto accent_border = [&](const uint32_t* ramp) { r[BORDER] = ramp[2], r[BORDER_LIGHT] = ramp[3], r[BORDER_DARK] = ramp[1]; };
  if (kind == K_HEADER) r[FILL] = s[3], alt = s[2], c.fill = fill == SCAN ? SCAN : SOLID;
  else if (kind == K_INSET) r[FILL] = p.light ? s[4] : s[0], alt = p.light ? s[3] : s[1], r[BEVEL_LIGHT] = s[3], r[BEVEL_DARK] = s[0], c.fill = SOLID, c.level = 0;
  else if (kind == K_TOOLTIP) r[FILL] = s[1], alt = s[0], r[BORDER] = a[1], c.fill = SOLID;
  else if (kind == K_BUTTON) {
    r[FILL] = s[3], alt = s[2], r[BEVEL_LIGHT] = s[4], r[BEVEL_DARK] = s[1], r[BORDER] = s[1], c.fill = fill == SCAN ? SCAN : fill == GRADIENT ? GRADIENT : SOLID, c.level = 5;
    if (state == S_DISABLED) r[FILL] = s[2], alt = s[1], r[BEVEL_LIGHT] = s[2], r[BEVEL_DARK] = s[1], r[BORDER] = s[1], c.fill = DITHER, c.level = 8;
    else if (state == S_ACTIVE) accent_border(a), r[OUTLINE] = a[0], r[GLOW] = a[2];
    else if (state == S_PRIMARY) r[FILL] = a[1], alt = a[0], r[BEVEL_LIGHT] = a[3], r[BEVEL_DARK] = a[0], r[BORDER] = a[0], r[BORDER_LIGHT] = a[3], r[BORDER_DARK] = a[0];
  }
  // The kit's own pieces beyond frames.ts's kinds.
  if (piece == P_DIALOG || piece == P_ALERT) accent_border(a);
  if (piece == P_SLOT_FOCUS) accent_border(a), r[OUTLINE] = a[0];
  if (piece == P_BAR_FILL || piece == P_BAR_LOW) {
    const uint32_t* g = piece == P_BAR_FILL ? p.good : p.bad;
    r[FILL] = g[2], alt = g[1], r[BORDER] = g[1], r[BEVEL_LIGHT] = g[3], r[BEVEL_DARK] = g[0], r[OUTLINE] = g[0];
  }
  if (piece == P_DIVIDER) r[BORDER] = s[0], r[BORDER_LIGHT] = s[4], r[GLOW] = a[2];
  r[NONE] = alt;  // the fill's other colour rides in role 0's slot, which is never painted
  return c;
}

// --- The random streams: one per decision, from the seed and the decision's name. ---

struct Stream {
  uint32_t s = 0;
  uint32_t next() {
    s += 0x6D2B79F5u;
    uint32_t t = s;
    t = (t ^ (t >> 15)) * (t | 1u);
    t ^= t + (t ^ (t >> 7)) * (t | 61u);
    return t ^ (t >> 14);
  }
  int pick(int n) { return int(next() % uint32_t(n)); }
};
inline Stream stream(uint32_t seed, const std::string& name) {
  uint32_t h = 2166136261u;
  for (const char c : "keel/ui/kit/" + name) h = (h ^ uint8_t(c)) * 16777619u;
  return Stream{h ^ seed};
}
inline uint64_t fnv64(const std::string& text, uint64_t h = 0xcbf29ce484222325ull) {
  for (const char c : text) h = (h ^ uint8_t(c)) * 0x100000001b3ull;
  return h;
}
inline std::string hex64(uint64_t v) {
  char b[17];
  std::snprintf(b, sizeof b, "%016llx", static_cast<unsigned long long>(v));
  return b;
}

// --- The pinned art: icon and cursor masks from packages/ui (kit.ts KIT_ART: icons.ts iconMask in an iconfamily.ts
// family, cursors.ts's pointer and crosshair), each a row of hex digits, high bit first. ---
// <art> written by compiler/tools/ui_kit.mjs; do not edit
inline const char* const kIconNames[] = {"check", "close", "menu", "settings", "pause", "play", "health", "alert", "chat", "timer"};
inline const char* const kIconFamilies[] = {"plain", "crystalline", "arcane"};
inline constexpr int kIcons = 10, kIconSize = 16, kIconVariants = 4, kPointerSize = 12, kPointerVariants = 4, kTargetSize = 15, kTargetVariants = 2;
inline const char kIconArt[] =
    "00000000000600030018003c007860f8c8f01de03fc01f800a8007000000000000000000000600030018003c007860f8"
    "c8f01de03fc01f800a8007000000000000000000000600030018003c007860f8c8f01de03fc01f800a80070000000000"
    "00000000000600030018003c007860f8c8f01de03fc01f800a800700000000000000000008101c383e7c1ff80ff007e0"
    "07e00ff01ff83e7c1c380810000000000000000008101c383e7c1ff80ff007e007e00ff01ff83e7c1c38081000000000"
    "0000000008101c383e7c1ff80ff007e007e00ff01ff83e7c1c380810000000000000000008101c383e7c1ff80ff007e0"
    "07e00ff01ff83e7c1c380810000000000000000000003ffc3ffc000000003ffc3ffc000000003ffc3ffc000000000000"
    "0000000000003ffc3ffc000000003ffc3ffc000000003ffc3ffc0000000000000000000000003ffc3ffc000000003ffc"
    "3ffc000000003ffc3ffc0000000000000000000000003ffc3ffc000000003ffc3ffc000000003ffc3ffc000000000000"
    "008001c019c01ffc1ffc1e787c38f81c381f1c3e1e783ff83ff8039803800100008001c019c01ffc1ffc1e787c38f81c"
    "381f1c3e1e783ff83ff8039803800100008001c019c01ffc1ffc1e787c38f81c381f1c3e1e783ff83ff8039803800100"
    "008001c019c01ffc1ffc1e787c38f81c381f1c3e1e783ff83ff8039803800100000000001e781e781e781e781e781e78"
    "1e781e781e781e781e781e7800000000000000001e781e781e781e781e781e781e781e781e781e781e781e7800000000"
    "000000001e781e781e781e781e781e781e781e781e781e781e781e7800000000000000001e781e781e781e781e781e78"
    "1e781e781e781e781e781e78000000000000000018001c001f001fc01fe01ff81ff81fe01fc01f001c00180000000000"
    "0000000018001c001f001fc01fe01ff81ff81fe01fc01f001c001800000000000000000018001c001f001fc01fe01ff8"
    "1ff81fe01fc01f001c001800000000000000000018001c001f001fc01fe01ff81ff81fe01fc01f001c00180000000000"
    "000000001c383e7c7ffe7ffe7ffe7ffe3ffc1ff80ff007e003c0018000000000000000001c383e7c7ffe7ffe7ffe7ffe"
    "3ffc1ff80ff007e003c00180000000000000000007e007e007e007e03ffc3ffc3ffc3ffc07e007e007e007e000000000"
    "000000001c383e7c7ffe7ffe7ffe7ffe3ffc1ff80ff007e003c0018000000000000001000180018003c0024006600e70"
    "0e701e781ff83e7c3c3c7efe00000000000001000180018003c0024006600e700e701e781ff83e7c3c3c7efe00000000"
    "000001000180018003c0024006600e700e701e781ff83e7c3c3c7efe00000000000001000180018003c0024006600e70"
    "0e701e781ff83e7c3c3c7efe00000000000000003ffc3ffc3ffc3ffc3ffc3ffc3ffc3ffc3ffc0c000800080000000000"
    "000000003ffc3ffc3ffc3ffc3ffc3ffc3ffc3ffc3ffc0c000800080000000000000000003ffc3ffc3ffc3ffc3ffc3ffc"
    "3ffc3ffc3ffc0c000800080000000000000000003ffc3ffc3ffc3ffc3ffc3ffc3ffc3ffc3ffc0c000800080000000000"
    "000003c003c00ff01c38399c318c318c31cc30ec302c381c1c380ff007e00000000003c003c00ff01c38399c318c318c"
    "31cc30ec302c381c1c380ff007e00000000003c003c00ff01c38399c318c318c31cc30ec302c381c1c380ff007e00000"
    "000003c003c00ff01c38399c318c318c31cc30ec302c381c1c380ff007e00000000000000000000c0014003c007830f0"
    "29e01fc01fc00e800200000000000000000000000000000c0014003c007830f029e01fc01fc00e800200000000000000"
    "000000000000000c0014003c007830f029e01fc01fc00e800200000000000000000000000000000c0014003c007830f0"
    "29e01fc01fc00e80020000000000000000000000000008101c380e7007e003c003c007e00e701c380810000000000000"
    "00000000000008101c380e7007e003c003c007e00e701c38081000000000000000000000000008101c380e7007e003c0"
    "03c007e00e701c38081000000000000000000000000008101c380e7007e003c003c007e00e701c380810000000000000"
    "0000000000001ff81ff81ff800001ff81ff800001ff81ff81ff80000000000000000000000001ff81ff81ff800001ff8"
    "1ff800001ff81ff81ff80000000000000000000000001ff81ff81ff800001ff81ff800001ff81ff81ff8000000000000"
    "0000000000001ff81ff81ff800001ff81ff800001ff81ff81ff80000000000000000000001c003f007f80ff80e781c38"
    "1c381e701ff01fe00fc00380000000000000000001c003f007f80ff80e781c381c381e701ff01fe00fc0038000000000"
    "0000000001c003f007f80ff80e781c381c381e701ff01fe00fc00380000000000000000001c003f007f80ff80e781c38"
    "1c381e701ff01fe00fc00380000000000000000000000e700e700e700e700e700e700e700e700e700e70000000000000"
    "0000000000000e700e700e700e700e700e700e700e700e700e700000000000000000000000000e700e700e700e700e70"
    "0e700e700e700e700e700000000000000000000000000e700e700e700e700e700e700e700e700e700e70000000000000"
    "0000000000000c000e000f800fe00ff80ff00fe00f800e000c000000000000000000000000000c000e000f800fe00ff8"
    "0ff00fe00f800e000c000000000000000000000000000c000e000f800fe00ff80ff00fe00f800e000c00000000000000"
    "0000000000000c000e000f800fe00ff80ff00fe00f800e000c000000000000000000000008101c383ffc3ffc3ffc3ffc"
    "1ff80ff007e003c001800000000000000000000008101c383ffc3ffc3ffc3ffc1ff80ff007e003c00180000000000000"
    "00000000000003c003c003c01ff81ff81ff81ff803c003c003c00000000000000000000008101c383ffc3ffc3ffc3ffc"
    "1ff80ff007e003c001800000000000000000000001000180018003c0066006600e700e701f781e783e7c3ffc00000000"
    "0000000001000180018003c0066006600e700e701f781e783e7c3ffc000000000000000001000180018003c006600660"
    "0e700e701f781e783e7c3ffc000000000000000001000180018003c0066006600e700e701f781e783e7c3ffc00000000"
    "0000000000003ffc3ffc3ffc3ffc3ffc3ffc3ffc0e000c0008000000000000000000000000003ffc3ffc3ffc3ffc3ffc"
    "3ffc3ffc0e000c0008000000000000000000000000003ffc3ffc3ffc3ffc3ffc3ffc3ffc0e000c000800000000000000"
    "0000000000003ffc3ffc3ffc3ffc3ffc3ffc3ffc0e000c0008000000000000000000018003c0018007e00fb019981998"
    "19d818f818181c3007e00180000000000000018003c0018007e00fb01998199819d818f818181c3007e0018000000000"
    "0000018003c0018007e00fb01998199819d818f818181c3007e00180000000000000018003c0018007e00fb019981998"
    "19d818f818181c3007e001800000000001800ff01818381c701e40224072d8e3d4c34fc24782720e381c18180ff00180"
    "01800ff01818381c701e40224072d8e3d4c34fc24782720e381c18180ff0018001800ff01818381c701e40224072d8e3"
    "d4c34fc24782720e381c18180ff0018001800ff01818381c701e40224072d8e3d4c34fc24782720e381c18180ff00180"
    "01800ff01818381c742e4e7247e2c3c3c3c347e24e72742e381c18180ff0018001800ff01818381c742e4e7247e2c3c3"
    "c3c347e24e72742e381c18180ff0018001800ff01818381c742e4e7247e2c3c3c3c347e24e72742e381c18180ff00180"
    "01800ff01818381c742e4e7247e2c3c3c3c347e24e72742e381c18180ff0018001800ff01818381c7ffe4ff24002cff3"
    "cff340024ff27ffe381c18180ff0018001800ff01818381c7ffe4ff24002cff3cff340024ff27ffe381c18180ff00180"
    "01800ff01818381c7ffe4ff24002cff3cff340024ff27ffe381c18180ff0018001800ff01818381c7ffe4ff24002cff3"
    "cff340024ff27ffe381c18180ff0018001800ff01818389c77ce47f24e72dc33cc3b4e724fe273ee391c18180ff00180"
    "01800ff01818389c77ce47f24e72dc33cc3b4e724fe273ee391c18180ff0018001800ff01818389c77ce47f24e72dc33"
    "cc3b4e724fe273ee391c18180ff0018001800ff01818389c77ce47f24e72dc33cc3b4e724fe273ee391c18180ff00180"
    "01800ff01818381c766e46624662c663c66346624662766e381c18180ff0018001800ff01818381c766e46624662c663"
    "c66346624662766e381c18180ff0018001800ff01818381c766e46624662c663c66346624662766e381c18180ff00180"
    "01800ff01818381c766e46624662c663c66346624662766e381c18180ff0018001800ff01818381c740e470247c2c7f3"
    "c7e347c24702740e381c18180ff0018001800ff01818381c740e470247c2c7f3c7e347c24702740e381c18180ff00180"
    "01800ff01818381c740e470247c2c7f3c7e347c24702740e381c18180ff0018001800ff01818381c740e470247c2c7f3"
    "c7e347c24702740e381c18180ff0018001800ff01818381c7e7e5ffa5ffadffbcff347e243c2718e381c18180ff00180"
    "01800ff01818381c7e7e5ffa5ffadffbcff347e243c2718e381c18180ff0018001800ff01818381c73ce43c24ff2cff3"
    "cff34ff243c273ce381c18180ff0018001800ff01818381c7e7e5ffa5ffadffbcff347e243c2718e381c18180ff00180"
    "01800ff01818381c718e41824242c243c66346e24e727e7e381c18180ff0018001800ff01818381c718e41824242c243"
    "c66346e24e727e7e381c18180ff0018001800ff01818381c718e41824242c243c66346e24e727e7e381c18180ff00180"
    "01800ff01818381c718e41824242c243c66346e24e727e7e381c18180ff0018001800ff01818381c7ffe4ff24ff2cff3"
    "cff34ff24602740e381c18180ff0018001800ff01818381c7ffe4ff24ff2cff3cff34ff24602740e381c18180ff00180"
    "01800ff01818381c7ffe4ff24ff2cff3cff34ff24602740e381c18180ff0018001800ff01818381c7ffe4ff24ff2cff3"
    "cff34ff24602740e381c18180ff0018001800ff01818399c73ce46624db2c993c8d348524c3276ee3bdc18180ff00180"
    "01800ff01818399c73ce46624db2c993c8d348524c3276ee3bdc18180ff0018001800ff01818399c73ce46624db2c993"
    "c8d348524c3276ee3bdc18180ff0018001800ff01818399c73ce46624db2c993c8d348524c3276ee3bdc18180ff00180";
inline const char kPointerArt[] =
    "800c00e00f00f80fc0ff0f80fc0dc08e0040800c00e00f00f80fc0ff0fe0fc0cc08e0040800c00e00f00f80fc0fe0ff8"
    "ec0ce0870040800c00e00f00f80fc0fe0ff0ef8c60870020";
inline const char kTargetArt[] =
    "000003800fe0193031182008600c793c600c2008311819300fe003800000000003800fe0193031182008600c793c600c"
    "2008311819300fe003800000";
#define MOL_KIT_ART_DIGEST "eb79fa0f7f3dea2c331f05de071729e4c398c8638335f9531e22b4acc8d0cc04"
// </art>

inline int hexv(char c) { return c <= '9' ? c - '0' : c - 'a' + 10; }
// A mask of n x n from its rows of hex digits at `at`.
inline std::vector<uint8_t> mask_of(const char* art, size_t at, int n) {
  const int digits = (n + 3) / 4;
  std::vector<uint8_t> m(size_t(n * n), 0);
  for (int y = 0; y < n; y += 1) {
    for (int x = 0; x < n; x += 1) m[size_t(y * n + x)] = (hexv(art[at + size_t(y * digits + x / 4)]) >> (3 - x % 4)) & 1;
  }
  return m;
}
// icons.ts shadeIcon, solid, as roles: 1 outline, 2 shade, 3 face, 4 light, 5 shine. n + 2 a side.
inline std::vector<uint8_t> shade_roles(const std::vector<uint8_t>& mask, int n) {
  const int S = n + 2;
  std::vector<uint8_t> out(size_t(S * S), 0);
  auto at = [&](int x, int y) { return x >= 0 && y >= 0 && x < n && y < n ? mask[size_t(y * n + x)] : 0; };
  int shine = -1;
  for (int y = -1; y <= n; y += 1) {
    for (int x = -1; x <= n; x += 1) {
      const int o = (y + 1) * S + (x + 1);
      if (!at(x, y)) {
        if (at(x - 1, y) || at(x + 1, y) || at(x, y - 1) || at(x, y + 1)) out[size_t(o)] = 1;
        continue;
      }
      const bool tl = !at(x - 1, y) || !at(x, y - 1), br = !at(x + 1, y) || !at(x, y + 1);
      out[size_t(o)] = tl && br ? 4 : br ? 2 : tl ? 4 : 3;
      if (shine < 0 && tl && !br && at(x + 1, y) && at(x, y + 1)) shine = o;
    }
  }
  if (shine >= 0 && n >= 10) out[size_t(shine)] = 5;
  return out;
}

// --- The kit. ---

enum Tone : int { T_ACCENT, T_GOOD, T_BAD, T_INK };
inline const char* tone_name(int t) {
  static const char* const names[] = {"accent", "good", "bad", "ink"};
  return names[t];
}
inline int icon_tone(int i) {
  static const int tones[] = {T_GOOD, T_BAD, T_INK, T_INK, T_ACCENT, T_ACCENT, T_BAD, T_ACCENT, T_INK, T_ACCENT};
  return tones[i];
}
struct Icon {
  int index = 0, tone = 0, variant = 0, size = 0, hot_x = 0, hot_y = 0;
  std::vector<uint8_t> roles;
};
inline const char* const kCursorNames[] = {"pointer", "target"};

struct Kit {
  int version = 1, family = CLEAN;
  uint32_t seed = 0;
  int64_t theme[19] = {};
  Shape frame;
  int fill = SOLID, level = 4, divider = 0;
  bool pixel = false;
  std::vector<Icon> icons, cursors;
  std::string key, digest;
};

// The key a kit is cached by: the FNV-64 of its inputs.
inline std::string kit_key(int version, int family, uint32_t seed, const int64_t* theme) {
  std::string in = "keel/ui:kit@" + std::to_string(version) + "|" + family_name(family) + "|" + std::to_string(seed) + "|";
  for (int i = 0; i < KEYS; i += 1) in += (i ? "," : "") + std::to_string(theme[i]);
  return hex64(fnv64(in));
}

inline std::string kit_json(const Kit& kit);

// The recipe: version 1. Each choice is drawn from its own stream, so one never shifts another.
inline Kit make_kit(int family, uint32_t seed, int version, const int64_t* theme) {
  Kit k;
  k.version = version, k.family = family, k.seed = seed;
  for (int i = 0; i < 19; i += 1) k.theme[i] = theme[i];
  auto pick = [&](const char* name, const std::vector<int>& from) { return from[size_t(stream(seed, name).pick(int(from.size())))]; };
  static const std::vector<int> corners[] = {{C_ROUND, C_ROUND, C_FLAT}, {C_NOTCHED, C_GLOW, C_BEVEL}, {C_RIVETS, C_ROUND, C_BEVEL}, {C_FLAT, C_BEVEL, C_INSET, C_NOTCHED}};
  Shape& f = k.frame;
  f.corner = pick("corner", corners[family]);
  k.pixel = family == PIXEL;
  const int radius = int(std::min<int64_t>(24, std::max<int64_t>(0, theme[RADIUS]))), border = int(std::min<int64_t>(6, std::max<int64_t>(1, theme[BORDER_W])));
  f.radius = k.pixel ? std::min(4, radius / 2) : f.corner == C_NOTCHED ? std::max(2, radius / 2 + 1) : radius;
  f.border = k.pixel ? 1 : border;
  switch (family) {
    case CLEAN:
      f.bevel = 0, f.inner = false, f.glow = 0, f.shadow = pick("shadow", {0, 1});
      k.fill = pick("fill", {SOLID, GRADIENT}), k.divider = 0;
      break;
    case SCIFI:
      f.bevel = pick("bevel", {0, 1}), f.inner = pick("inner", {1, 0}) != 0, f.glow = pick("glow", {1, 2}), f.shadow = 0;
      k.fill = pick("fill", {SCAN, GRADIENT, SOLID}), k.divider = 1;
      break;
    case FANTASY:
      f.bevel = pick("bevel", {1, 2}), f.inner = true, f.glow = 0, f.shadow = pick("shadow", {1, 2});
      f.rivets = f.corner == C_RIVETS ? pick("rivets", {6, 8}) : 0;
      k.fill = pick("fill", {DITHER, GRADIENT}), k.divider = 2;
      break;
    default:
      f.bevel = pick("bevel", {0, 1}), f.inner = pick("inner", {0, 1}) != 0, f.glow = 0, f.shadow = pick("shadow", {0, 1});
      k.fill = pick("fill", {SOLID, DITHER}), k.divider = 3;
      break;
  }
  k.level = k.fill == DITHER ? pick("level", {3, 4, 5}) : 4;
  const int icon_family = family == SCIFI ? 1 : family == FANTASY ? 2 : 0;
  for (int i = 0; i < kIcons; i += 1) {
    Icon ic;
    ic.index = i, ic.tone = icon_tone(i), ic.variant = stream(seed, std::string("icon/") + kIconNames[i]).pick(kIconVariants), ic.size = kIconSize + 2;
    const size_t at = size_t((icon_family * kIcons + i) * kIconVariants + ic.variant) * size_t(kIconSize * ((kIconSize + 3) / 4));
    ic.roles = shade_roles(mask_of(kIconArt, at, kIconSize), kIconSize);
    k.icons.push_back(std::move(ic));
  }
  {
    Icon p;
    p.index = 0, p.tone = T_INK, p.variant = stream(seed, "cursor/pointer").pick(kPointerVariants), p.size = kPointerSize + 2, p.hot_x = 1, p.hot_y = 1;
    p.roles = shade_roles(mask_of(kPointerArt, size_t(p.variant) * size_t(kPointerSize * ((kPointerSize + 3) / 4)), kPointerSize), kPointerSize);
    k.cursors.push_back(std::move(p));
    Icon t;
    const int c = (kTargetSize - 1) / 2;
    t.index = 1, t.tone = T_ACCENT, t.variant = stream(seed, "cursor/target").pick(kTargetVariants), t.size = kTargetSize + 2, t.hot_x = c + 1, t.hot_y = c + 1;
    t.roles = shade_roles(mask_of(kTargetArt, size_t(t.variant) * size_t(kTargetSize * ((kTargetSize + 3) / 4)), kTargetSize), kTargetSize);
    k.cursors.push_back(std::move(t));
  }
  k.key = kit_key(version, family, seed, theme);
  const std::string text = kit_json(k);
  k.digest = hex64(fnv64(text.substr(0, text.rfind(",\"digest\""))));
  return k;
}

// --- keel-ui-kit@1: what the kit is, in a fixed key order, so the C++ and TS recipes write the same bytes. ---

inline std::string colour_text(uint32_t c) {
  char b[12];
  std::snprintf(b, sizeof b, "#%06x%02x", c & 0xffffffu, c >> 24);
  return b;
}
inline std::string shape_json(const Shape& s, bool sunk) {
  std::string out = std::string("{\"corner\":\"") + corner_name(s.corner) + "\",\"radius\":" + std::to_string(s.radius) + ",\"border\":" + std::to_string(s.border) +
                    ",\"bevel\":" + std::to_string(s.bevel) + ",\"inner\":" + (s.inner ? "true" : "false") + ",\"glow\":" + std::to_string(s.glow) +
                    ",\"shadow\":" + std::to_string(s.shadow) + ",\"rivets\":" + std::to_string(s.rivets);
  if (sunk) out += std::string(",\"sunk\":") + (s.sunk ? "true" : "false");
  return out + "}";
}
inline std::string roles_text(const std::vector<uint8_t>& roles) {
  std::string out;
  for (uint8_t r : roles) out += char('0' + r);
  return out;
}
inline Shape piece_shape(const Kit& k, int piece) { return frame_shape(k.frame, piece_kind(piece), piece_state(piece)); }
inline std::string kit_json(const Kit& k) {
  std::string out = "{\"schema\":\"keel-ui-kit@1\",\"recipe\":\"keel/ui:kit\",\"version\":" + std::to_string(k.version) + ",\"family\":\"" + family_name(k.family) +
                    "\",\"seed\":" + std::to_string(k.seed) + ",\"key\":\"" + k.key + "\",\"theme\":[";
  for (int i = 0; i < KEYS; i += 1) out += (i ? "," : "") + std::to_string(k.theme[i]);
  out += "],\"frame\":" + shape_json(k.frame, false) + ",\"fill\":{\"kind\":\"" + fill_name(k.fill) + "\",\"level\":" + std::to_string(k.level) + "},\"divider\":\"" +
         divider_name(k.divider) + "\",\"pixel\":" + (k.pixel ? "true" : "false") + ",\"pieces\":[";
  const Ramps ramps = ramps_of(k.theme, k.family);
  for (int p = 0; p < PIECES; p += 1) {
    const Colours c = colours_of(ramps, k.fill, k.level, p);
    out += std::string(p ? "," : "") + "{\"name\":\"" + piece_name(p) + "\",\"kind\":\"" + (p == P_DIVIDER ? "divider" : "frame") + "\"";
    if (p != P_DIVIDER) {
      const Shape s = piece_shape(k, p);
      out += std::string(",\"of\":\"") + kind_name(piece_kind(p)) + "\",\"state\":\"" + state_name(piece_state(p)) + "\",\"shape\":" + shape_json(s, true);
      const Template t = frame_template(s);
      out += ",\"size\":" + std::to_string(t.size) + ",\"template\":\"" + hex64(fnv64(std::string(t.roles.begin(), t.roles.end()))) + "\"";
      out += std::string(",\"fill\":\"") + fill_name(c.fill) + "\",\"level\":" + std::to_string(c.level);
    } else {
      out += std::string(",\"style\":\"") + divider_name(k.divider) + "\"";
    }
    out += ",\"colours\":[";
    for (int r = 0; r < ROLES; r += 1) out += std::string(r ? "," : "") + "\"" + colour_text(c.role[r]) + "\"";
    out += "]}";
  }
  for (const Icon& ic : k.icons) {
    out += std::string(",{\"name\":\"icon.") + kIconNames[ic.index] + "\",\"kind\":\"icon\",\"tone\":\"" + tone_name(ic.tone) + "\",\"variant\":" + std::to_string(ic.variant) +
           ",\"size\":" + std::to_string(ic.size) + ",\"roles\":\"" + roles_text(ic.roles) + "\"}";
  }
  for (const Icon& ic : k.cursors) {
    out += std::string(",{\"name\":\"cursor.") + kCursorNames[ic.index] + "\",\"kind\":\"cursor\",\"tone\":\"" + tone_name(ic.tone) + "\",\"variant\":" + std::to_string(ic.variant) +
           ",\"size\":" + std::to_string(ic.size) + ",\"hot\":[" + std::to_string(ic.hot_x) + "," + std::to_string(ic.hot_y) + "],\"roles\":\"" + roles_text(ic.roles) + "\"}";
  }
  return out + "],\"digest\":\"" + k.digest + "\"}";
}

// The kit as whole numbers, for molten.js (which paints it but doesn't make it): what kit_from reads back.
inline std::vector<int64_t> kit_ints(const Kit& k) {
  std::vector<int64_t> v = {1, k.version, k.family, int64_t(k.seed), k.pixel ? 1 : 0, k.fill, k.level, k.divider};
  for (int x : k.frame.key()) v.push_back(x);
  for (const std::vector<Icon>* list : {&k.icons, &k.cursors}) {
    v.push_back(int64_t(list->size()));
    for (const Icon& ic : *list) {
      v.insert(v.end(), {ic.index, ic.tone, ic.size, ic.hot_x, ic.hot_y});
      for (uint8_t r : ic.roles) v.push_back(r);
    }
  }
  return v;
}

// --- Painting, into premultiplied RGBA (mol_ui's Image), at full coverage: mol_ui::put's sum with k = 16. ---

struct Box {
  int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
};
inline void put(uint8_t* px, int W, const Box& clip, int x, int y, uint32_t c) {
  if (x < clip.x0 || y < clip.y0 || x >= clip.x1 || y >= clip.y1) return;
  const int a = int(c >> 24);
  if (a == 0) return;
  uint8_t* p = px + (size_t(y) * size_t(W) + size_t(x)) * 4;
  const int keep = 255 - a;
  p[0] = uint8_t((int((c >> 16) & 255) * a + p[0] * keep + 127) / 255);
  p[1] = uint8_t((int((c >> 8) & 255) * a + p[1] * keep + 127) / 255);
  p[2] = uint8_t((int(c & 255) * a + p[2] * keep + 127) / 255);
  p[3] = uint8_t((255 * a + p[3] * keep + 127) / 255);
}
inline constexpr int kBayer[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};

// A shape scaled to the picture: every width times the layer's scale (num / den), at least one where it was any.
inline Shape scaled(const Shape& s, int64_t num, int64_t den) {
  auto sc = [&](int v) { return v <= 0 ? 0 : std::max(1, int(int64_t(v) * num / den)); };
  Shape o = s;
  o.radius = sc(s.radius), o.border = sc(s.border), o.bevel = sc(s.bevel), o.glow = sc(s.glow), o.shadow = sc(s.shadow);
  o.rivets = s.rivets ? std::max(4, sc(s.rivets)) : 0;
  return o;
}
// A pixel kit's cell, and the pattern's unit for the others: whole pixels a layer unit (two for a pixel kit), rounded.
inline int unit_of(int64_t num, int64_t den, int per) { return std::max(1, int((num * per * 2 + den) / (den * 2))); }

// frames.ts drawFrame over (x, y, w, h), its template's cells `cell` pixels a side: corners as they are, the middle row
// and column stretched; glow and shadow reach margin cells beyond. `u` is the fill pattern's unit, in pixels.
inline void draw_frame(uint8_t* px, int W, const Box& clip, int x, int y, int w, int h, const Template& t, int cell, const Colours& c, int u) {
  if (w <= 0 || h <= 0) return;
  const int m = t.margin * cell, k = t.k, size = t.size;
  const int X0 = x - m, Y0 = y - m, WW = w + 2 * m, HH = h + 2 * m;
  const int x0 = std::max(X0, clip.x0), y0 = std::max(Y0, clip.y0), x1 = std::min(X0 + WW, clip.x1), y1 = std::min(Y0 + HH, clip.y1);
  const int kx = std::min(k * cell, WW >> 1), ky = std::min(k * cell, HH >> 1);
  const int fill = c.fill, level = c.level;
  for (int py = y0; py < y1; py += 1) {
    const int ry = py - Y0;
    const int ty = ry < ky ? ry / cell : ry >= HH - ky ? size - 1 - (HH - 1 - ry) / cell : k;
    const int cy = py / u;
    const int grade = fill == GRADIENT ? (py - y) * 14 / std::max(1, h - 1) : 0;
    for (int pxx = x0; pxx < x1; pxx += 1) {
      const int rx = pxx - X0;
      const int tx = rx < kx ? rx / cell : rx >= WW - kx ? size - 1 - (WW - 1 - rx) / cell : k;
      const int role = t.roles[size_t(ty * size + tx)];
      if (role == NONE) continue;
      if (role != FILL) {
        put(px, W, clip, pxx, py, c.role[role]);
        continue;
      }
      const int cx = pxx / u;
      bool alt = false;
      if (fill == SCAN) alt = (cy & 1) != 0;
      else if (fill == DITHER) alt = kBayer[(cy & 3) * 4 + (cx & 3)] < level;
      else if (fill == GRADIENT) alt = kBayer[(cy & 3) * 4 + (cx & 3)] < grade;
      put(px, W, clip, pxx, py, alt ? c.role[NONE] : c.role[FILL]);
    }
  }
  // Rivets along the long edges, between the corners, in cells.
  if (t.shape.rivets) {
    const int at = t.shape.border + 1, step = t.shape.rivets, wc = w / cell, hc = h / cell, inner = k - t.margin;
    auto rivet = [&](int rx, int ry) {
      const uint32_t cols[4] = {c.role[RIVET_LIGHT], c.role[RIVET_MID], c.role[RIVET_MID], c.role[RIVET_DARK]};
      for (int i = 0; i < 4; i += 1) {
        for (int yy = 0; yy < cell; yy += 1) {
          for (int xx = 0; xx < cell; xx += 1) put(px, W, clip, x + (rx + (i & 1)) * cell + xx, y + (ry + (i >> 1)) * cell + yy, cols[i]);
        }
      }
    };
    for (int rx = inner + step; rx * 2 < (wc - inner) * 2 - step; rx += step) rivet(rx, at), rivet(rx, hc - at - 2);
    for (int ry = inner + step; ry * 2 < (hc - inner) * 2 - step; ry += step) rivet(at, ry), rivet(wc - at - 2, ry);
  }
}

// A divider across (x, y) w wide, in cells of `cell` pixels: a dark line over a light one, and the family's mark.
inline void draw_divider(uint8_t* px, int W, const Box& clip, int x, int y, int w, int cell, int style, const Colours& c) {
  auto block = [&](int bx, int by, int bw, int bh, uint32_t col) {
    for (int yy = by; yy < by + bh; yy += 1) {
      for (int xx = bx; xx < bx + bw; xx += 1) put(px, W, clip, xx, yy, col);
    }
  };
  const int wc = w / cell;
  for (int i = 0; i < wc; i += 1) {
    if (style == 3 && (i / 2) % 2 == 1) continue;  // dashed
    block(x + i * cell, y, cell, cell, c.role[BORDER]);
    block(x + i * cell, y + cell, cell, cell, c.role[BORDER_LIGHT]);
  }
  if (style == 1 && wc >= 8) {  // notched: a tick of the accent at each end
    block(x, y - cell, cell * 3, cell, c.role[GLOW]), block(x + (wc - 3) * cell, y - cell, cell * 3, cell, c.role[GLOW]);
  }
  if (style == 2 && wc >= 8) {  // a diamond at the middle
    const int mid = wc / 2;
    for (int r = 0; r < 3; r += 1) block(x + (mid - (2 - r)) * cell, y + (r - 1) * cell, (5 - 2 * (2 - r)) * cell, cell, c.role[GLOW]);
    block(x + (mid - 1) * cell, y + 2 * cell, cell * 3, cell, c.role[GLOW]);
  }
}

// An icon or cursor at (x, y), `cell` pixels a role cell, in its tone's ramp.
inline uint32_t icon_colour(const Ramps& p, int tone, int role) {
  const uint32_t* r = tone == T_GOOD ? p.good : tone == T_BAD ? p.bad : tone == T_INK ? p.ink : p.a;
  switch (role) {
    case 1: return p.s[0];
    case 2: return r[1];
    case 3: return r[2];
    case 4: return r[3];
    case 5: return mix(r[3], kWhite, 128);
    default: return 0;
  }
}
inline void draw_icon(uint8_t* px, int W, const Box& clip, int x, int y, const Icon& ic, int cell, const Ramps& p) {
  for (int ty = 0; ty < ic.size; ty += 1) {
    for (int tx = 0; tx < ic.size; tx += 1) {
      const int role = ic.roles[size_t(ty * ic.size + tx)];
      if (role == 0) continue;
      const uint32_t col = icon_colour(p, ic.tone, role);
      for (int yy = 0; yy < cell; yy += 1) {
        for (int xx = 0; xx < cell; xx += 1) put(px, W, clip, x + tx * cell + xx, y + ty * cell + yy, col);
      }
    }
  }
}

// Templates made once per shape and size.
struct Templates {
  std::map<std::array<int, 9>, Template> made;
  const Template& of(const Shape& s) {
    auto it = made.find(s.key());
    if (it == made.end()) it = made.emplace(s.key(), frame_template(s)).first;
    return it->second;
  }
};

// One piece drawn over a rect, as the layer draws it at scale num / den, with the colours of `theme`.
inline void draw_piece(uint8_t* px, int W, const Box& clip, const Kit& k, Templates& made, int piece, int x, int y, int w, int h, const int64_t* theme, int64_t num, int64_t den) {
  const Ramps ramps = ramps_of(theme, k.family);
  const Colours c = colours_of(ramps, k.fill, k.level, piece);
  const int cell = k.pixel ? unit_of(num, den, 2) : 1, u = k.pixel ? cell : unit_of(num, den, 1);
  if (piece == P_DIVIDER) {
    draw_divider(px, W, clip, x, y, w, k.pixel ? cell : unit_of(num, den, 1), k.divider, c);
    return;
  }
  const Shape s = piece_shape(k, piece);
  draw_frame(px, W, clip, x, y, w, h, made.of(k.pixel ? s : scaled(s, num, den)), cell, c, u);
}

}  // namespace mol_kit
)KIT"
