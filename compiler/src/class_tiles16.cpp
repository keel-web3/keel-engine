// The 16-bit tiles class: GBA, Mega Drive and SNES from the one `gbc` cut. Same rules, same replay, same native run as
// the 8-bit class, so a game needs no code of its own here. What changes is the machine side: each sprite is one 16x16
// hardware sprite of 15 colours, lit from the recipe's own normals, and space has two scrolling star layers under the text.
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>

#include "check.hpp"
#include "format.hpp"
#include "lower_c.hpp"
#include "target.hpp"
#include "targets.hpp"
#include "tiles16.hpp"
#include "tools.hpp"

namespace fs = std::filesystem;

namespace molten {

namespace {

using Pixels = std::array<uint8_t, 16 * 16>;  // Palette indexes, 0 clear.
using Palette = std::array<uint16_t, 16>;

struct Sheet {
  std::string name;
  int views = 1;
  std::vector<Pixels> frames;
  Palette palette{};
  int first = 0;  // The sprite its first view is.
  int palette_slot = 0;
};

const int kShades = 5;

// A machine's colour word.
uint16_t colour_of(const std::string& machine, double r, double g, double b) {
  auto clamp = [](double v) { return std::clamp(v, 0.0, 1.0); };
  r = clamp(r), g = clamp(g), b = clamp(b);
  if (machine == "md") {
    auto level = [](double v) { return uint16_t(std::clamp(int(v * 7.0 + 0.5), 0, 7) * 2); };
    return uint16_t(level(r) | (level(g) << 4) | (level(b) << 8));
  }
  auto level = [](double v) { return uint16_t(std::clamp(int(v * 31.0 + 0.5), 0, 31)); };
  return uint16_t(level(r) | (level(g) << 5) | (level(b) << 10));
}

int view_count(const std::string& view) {
  if (view == "four") return 4;
  if (view == "eight") return 8;
  if (view == "sixteen") return 16;
  return 1;
}

// One look from above: which of the three paints, and how lit, from the normals the recipe made.
Pixels top_view(const std::vector<float>& art, int view, int views) {
  const int size = 16, fine = 4, side = size * fine;
  std::vector<int16_t> paint(size_t(side) * size_t(side), -1), level(paint.size(), 0);
  std::vector<int64_t> depth(paint.size(), INT64_MIN);
  size_t count = art.size() / 8;
  double reach = 1;
  for (size_t i = 0; i < count; i += 1) reach = std::max(reach, std::hypot(double(art[i * 8]), double(art[i * 8 + 2])));
  double scale = (double(side) / 2.0 - double(fine)) / reach;
  double turn = 2.0 * M_PI * double(view) / double(views);
  double c = std::cos(turn), s = std::sin(turn);
  for (size_t i = 0; i + 2 < count; i += 3) {
    double sx[3], sy[3], lit[3];
    int64_t h[3];
    for (int k = 0; k < 3; k += 1) {
      const float* f = art.data() + (i + size_t(k)) * 8;
      double x = f[0], y = f[1], z = f[2];
      // Body axes are the flight's: +x right, -z forward. View 0 flies toward +x on screen, as heading 0 does.
      sx[k] = (-z * c - x * s) * scale + double(side) / 2.0;
      sy[k] = (-z * s + x * c) * scale + double(side) / 2.0;
      h[k] = int64_t(y * 4096.0);
      double nx = -f[5] * c - f[3] * s, ny = -f[5] * s + f[3] * c, nz = f[4];
      lit[k] = 0.55 * nz - 0.45 * nx - 0.45 * ny;
    }
    double area = (sx[1] - sx[0]) * (sy[2] - sy[0]) - (sy[1] - sy[0]) * (sx[2] - sx[0]);
    if (area == 0) continue;
    int x0 = std::max(int(std::floor(std::min({sx[0], sx[1], sx[2]}))), 0), x1 = std::min(int(std::ceil(std::max({sx[0], sx[1], sx[2]}))), side - 1);
    int y0 = std::max(int(std::floor(std::min({sy[0], sy[1], sy[2]}))), 0), y1 = std::min(int(std::ceil(std::max({sy[0], sy[1], sy[2]}))), side - 1);
    int code = int(art[i * 8 + 7]);
    int colour = code == 0 ? 0 : code == 1 || code == 4 ? 1 : 2;
    for (int y = y0; y <= y1; y += 1) {
      for (int x = x0; x <= x1; x += 1) {
        double px = x + 0.5, py = y + 0.5;
        double a0 = ((sx[2] - sx[1]) * (py - sy[1]) - (sy[2] - sy[1]) * (px - sx[1])) / area;
        double a1 = ((sx[0] - sx[2]) * (py - sy[2]) - (sy[0] - sy[2]) * (px - sx[2])) / area;
        double a2 = 1.0 - a0 - a1;
        if (a0 < 0 || a1 < 0 || a2 < 0) continue;
        int64_t z = int64_t(a0 * double(h[0]) + a1 * double(h[1]) + a2 * double(h[2]));
        size_t at = size_t(y) * size_t(side) + size_t(x);
        if (z < depth[at]) continue;
        depth[at] = z;
        paint[at] = int16_t(colour);
        double light = a0 * lit[0] + a1 * lit[1] + a2 * lit[2];
        level[at] = int16_t(std::clamp(int((light + 0.25) * double(kShades)), 0, kShades - 1));
      }
    }
  }
  Pixels out{};
  for (int y = 0; y < size; y += 1) {
    for (int x = 0; x < size; x += 1) {
      int tally[3] = {0, 0, 0}, levels = 0, covered = 0;
      for (int j = 0; j < fine; j += 1) {
        for (int i = 0; i < fine; i += 1) {
          size_t at = size_t(y * fine + j) * size_t(side) + size_t(x * fine + i);
          if (paint[at] < 0) continue;
          tally[paint[at]] += 1;
          levels += level[at];
          covered += 1;
        }
      }
      if (covered * 4 < fine * fine) continue;
      int colour = tally[2] >= tally[1] && tally[2] >= tally[0] ? 2 : tally[1] >= tally[0] ? 1 : 0;
      out[size_t(y) * 16 + size_t(x)] = uint8_t(1 + colour * kShades + levels / covered);
    }
  }
  return out;
}

Palette palette_of(const std::string& machine, const std::vector<double>& colours) {
  static const double ramp[kShades] = {0.32, 0.52, 0.72, 0.92, 1.0};
  std::array<double, 9> base = {0.5, 0.5, 0.55, 0.25, 0.25, 0.3, 1, 1, 0.8};
  if (colours.size() >= 9) std::copy_n(colours.begin(), 9, base.begin());
  Palette out{};
  for (size_t paint = 0; paint < 3; paint += 1) {
    for (size_t shade = 0; shade < kShades; shade += 1) {
      double mix = shade == kShades - 1 ? 0.35 : 0;  // The top shade is the highlight.
      auto at = [&](size_t channel) { return base[paint * 3 + channel] * ramp[shade] * (1 - mix) + mix; };
      out[1 + paint * kShades + shade] = colour_of(machine, at(0), at(1), at(2));
    }
  }
  return out;
}

int bake(const std::string& entry, const SpriteFix& fix, const std::string& machine, const Args& a, Sheet& sheet) {
  std::vector<float> art;
  std::vector<double> colours;
  std::string saved = active_target();
  set_active_target("");
  int code = recipe_mesh(entry, fix.recipe, fix.args, a, art, colours);
  set_active_target(saved);
  if (code != 0) return code;
  sheet.name = fix.name;
  sheet.views = view_count(fix.view);
  sheet.palette = palette_of(machine, colours);
  for (int v = 0; v < sheet.views; v += 1) sheet.frames.push_back(top_view(art, v, sheet.views));
  return -1;
}

// --- One tile in each machine's format ---

using Tile = std::array<uint8_t, 8 * 8>;

void pack_tile(const std::string& machine, const Tile& t, std::vector<uint8_t>& out) {
  if (machine == "snes") {
    for (int plane = 0; plane < 4; plane += 2) {
      for (int y = 0; y < 8; y += 1) {
        for (int p = 0; p < 2; p += 1) {
          uint8_t row = 0;
          for (int x = 0; x < 8; x += 1) row = uint8_t(row | (((t[size_t(y) * 8 + size_t(x)] >> (plane + p)) & 1) << (7 - x)));
          out.push_back(row);
        }
      }
    }
    return;
  }
  bool low_first = machine == "gba";
  for (size_t y = 0; y < 8; y += 1) {
    for (size_t x = 0; x < 8; x += 2) {
      uint8_t left = t[y * 8 + x], right = t[y * 8 + x + 1];
      out.push_back(low_first ? uint8_t(left | (right << 4)) : uint8_t((left << 4) | right));
    }
  }
}

Tile quarter(const Pixels& p, int tx, int ty) {
  Tile t{};
  for (int y = 0; y < 8; y += 1) {
    for (int x = 0; x < 8; x += 1) t[size_t(y) * 8 + size_t(x)] = p[size_t(ty * 8 + y) * 16 + size_t(tx * 8 + x)];
  }
  return t;
}

// The hardware's order for a 16x16 sprite. The GBA runs across, the Mega Drive runs down its columns, and the SNES
// reads a 16-tile-wide grid, so there a sprite's halves are a row apart.
int sprite_tile(const std::string& machine, int sprite) {
  if (machine == "snes") return (sprite % 8) * 2 + (sprite / 8) * 32;
  return sprite * 4;
}

std::vector<uint8_t> pack_sprites(const std::string& machine, const std::vector<Pixels>& sprites) {
  std::vector<uint8_t> out;
  if (machine == "snes") {
    int rows = (int(sprites.size()) + 7) / 8;
    out.assign(size_t(rows) * 2 * 16 * 32, 0);
    for (size_t s = 0; s < sprites.size(); s += 1) {
      for (int part = 0; part < 4; part += 1) {
        std::vector<uint8_t> one;
        pack_tile(machine, quarter(sprites[s], part & 1, part >> 1), one);
        int tile = sprite_tile(machine, int(s)) + (part & 1) + (part >> 1) * 16;
        std::copy(one.begin(), one.end(), out.begin() + long(tile) * 32);
      }
    }
    return out;
  }
  for (const Pixels& p : sprites) {
    for (int part = 0; part < 4; part += 1) {
      if (machine == "md") pack_tile(machine, quarter(p, part >> 1, part & 1), out);
      else pack_tile(machine, quarter(p, part & 1, part >> 1), out);
    }
  }
  return out;
}

// --- Space, text and marks. The classic public 5x7 grid. ---

const uint8_t kGlyphs[36 * 5] = {
    0x3E, 0x51, 0x49, 0x45, 0x3E, 0x00, 0x42, 0x7F, 0x40, 0x00, 0x42, 0x61, 0x51, 0x49, 0x46, 0x21, 0x41, 0x45, 0x4B, 0x31, 0x18, 0x14, 0x12, 0x7F, 0x10, 0x27, 0x45, 0x45, 0x45, 0x39, 0x3C, 0x4A, 0x49, 0x49, 0x30, 0x01, 0x71, 0x09, 0x05, 0x03, 0x36, 0x49, 0x49, 0x49, 0x36, 0x06, 0x49, 0x49, 0x29, 0x1E,
    0x7E, 0x11, 0x11, 0x11, 0x7E, 0x7F, 0x49, 0x49, 0x49, 0x36, 0x3E, 0x41, 0x41, 0x41, 0x22, 0x7F, 0x41, 0x41, 0x22, 0x1C, 0x7F, 0x49, 0x49, 0x49, 0x41, 0x7F, 0x09, 0x09, 0x09, 0x01, 0x3E, 0x41, 0x49, 0x49, 0x7A, 0x7F, 0x08, 0x08, 0x08, 0x7F, 0x00, 0x41, 0x7F, 0x41, 0x00, 0x20, 0x40, 0x41, 0x3F, 0x01,
    0x7F, 0x08, 0x14, 0x22, 0x41, 0x7F, 0x40, 0x40, 0x40, 0x40, 0x7F, 0x02, 0x0C, 0x02, 0x7F, 0x7F, 0x04, 0x08, 0x10, 0x7F, 0x3E, 0x41, 0x41, 0x41, 0x3E, 0x7F, 0x09, 0x09, 0x09, 0x06, 0x3E, 0x41, 0x51, 0x21, 0x5E, 0x7F, 0x09, 0x19, 0x29, 0x46, 0x46, 0x49, 0x49, 0x49, 0x31, 0x01, 0x01, 0x7F, 0x01, 0x01,
    0x3F, 0x40, 0x40, 0x40, 0x3F, 0x1F, 0x20, 0x40, 0x20, 0x1F, 0x3F, 0x40, 0x38, 0x40, 0x3F, 0x63, 0x14, 0x08, 0x14, 0x63, 0x07, 0x08, 0x70, 0x08, 0x07, 0x61, 0x51, 0x49, 0x45, 0x43,
};

// The palette every machine's slot 0 holds: space, stars, text, meters, and the spots. On the Mega Drive it's shared by
// the planes and the spots, because that machine has four palettes in all.
enum Ink { kClear = 0, kFar = 1, kNear = 2, kBright = 3, kText = 4, kShadow = 5, kMeter = 6, kMeterDark = 7, kEdge = 8, kBolt = 9, kBoltEdge = 10, kPlume = 11, kPlumeEdge = 12, kWarn = 13, kWarnDim = 14, kHot = 15 };

Palette ink_palette(const std::string& m) {
  Palette p{};
  p[kClear] = colour_of(m, 0.02, 0.02, 0.10);
  p[kFar] = colour_of(m, 0.30, 0.34, 0.50);
  p[kNear] = colour_of(m, 0.62, 0.68, 0.85);
  p[kBright] = colour_of(m, 0.95, 0.95, 1.00);
  p[kText] = colour_of(m, 1.00, 1.00, 1.00);
  p[kShadow] = colour_of(m, 0.08, 0.10, 0.28);
  p[kMeter] = colour_of(m, 0.35, 0.95, 0.40);
  p[kMeterDark] = colour_of(m, 0.12, 0.50, 0.20);
  p[kEdge] = colour_of(m, 0.40, 0.45, 0.60);
  p[kBolt] = colour_of(m, 1.00, 0.95, 0.40);
  p[kBoltEdge] = colour_of(m, 1.00, 0.55, 0.10);
  p[kPlume] = colour_of(m, 0.45, 0.80, 1.00);
  p[kPlumeEdge] = colour_of(m, 0.15, 0.35, 0.90);
  p[kWarn] = colour_of(m, 1.00, 0.25, 0.15);
  p[kWarnDim] = colour_of(m, 0.70, 0.45, 0.10);
  p[kHot] = colour_of(m, 1.00, 1.00, 0.85);
  return p;
}

Tile glyph_tile(int g) {
  Tile t{};
  for (int col = 0; col < 5; col += 1) {
    for (int row = 0; row < 7; row += 1) {
      if ((kGlyphs[g * 5 + col] >> row) & 1) t[size_t(row) * 8 + size_t(col + 1)] = kText;
    }
  }
  // A shadow, so text holds over stars.
  for (int y = 7; y >= 1; y -= 1) {
    for (int x = 7; x >= 1; x -= 1) {
      if (t[size_t(y) * 8 + size_t(x)] == 0 && t[size_t(y - 1) * 8 + size_t(x - 1)] == kText) t[size_t(y) * 8 + size_t(x)] = kShadow;
    }
  }
  return t;
}

std::vector<Tile> ground_tiles() {
  std::vector<Tile> out(size_t(kTileSpot16), Tile{});
  for (int g = 0; g < 36; g += 1) out[size_t(kTileDigit16 + g)] = glyph_tile(g);
  auto dot = [](int x, int y, uint8_t ink) {
    Tile t{};
    t[size_t(y) * 8 + size_t(x)] = ink;
    return t;
  };
  out[kTileStar16] = dot(3, 3, kFar);
  out[kTileStar16 + 1] = dot(1, 6, kNear);
  out[kTileStar16 + 2] = dot(5, 2, kBright);
  out[kTileStar16 + 3] = dot(6, 6, kNear);
  Tile full{}, empty{};
  for (size_t y = 1; y < 7; y += 1) {
    for (size_t x = 0; x < 8; x += 1) {
      full[y * 8 + x] = y < 3 ? kMeter : kMeterDark;
      empty[y * 8 + x] = y == 1 || y == 6 || x == 0 || x == 7 ? kEdge : 0;
    }
  }
  out[kTileFull16] = full;
  out[kTileEmpty16] = empty;
  return out;
}

std::vector<Pixels> spot_sprites() {
  std::vector<Pixels> out(4, Pixels{});
  auto disc = [&](size_t which, double r, uint8_t inner, uint8_t outer) {
    for (int y = 0; y < 16; y += 1) {
      for (int x = 0; x < 16; x += 1) {
        double d = std::hypot(x - 7.5, y - 7.5);
        if (d <= r) out[which][size_t(y) * 16 + size_t(x)] = d <= r - 1.2 ? inner : outer;
      }
    }
  };
  disc(0, 2.8, kBolt, kBoltEdge);
  disc(1, 2.3, kPlume, kPlumeEdge);
  // Two warnings: corners, bright then dim.
  for (int i = 0; i < 3; i += 1) {
    for (int corner = 0; corner < 4; corner += 1) {
      size_t x = size_t((corner & 1) != 0 ? 15 - i : i), y = size_t((corner & 2) != 0 ? 15 - i : i);
      out[2][y * 16 + x] = kWarn;
      out[3][y * 16 + x] = kWarnDim;
    }
  }
  return out;
}

// A star map: the same scatter on each machine, which only differs by where its tiles start.
std::string star_map(uint32_t seed, int first, int base, int every) {
  std::string out;
  for (uint32_t y = 0; y < 32; y += 1) {
    for (uint32_t x = 0; x < 32; x += 1) {
      uint32_t h = (x * 73856093u ^ y * 19349663u ^ seed) * 2654435761u;
      h ^= h >> 15;
      h *= 2654435761u;
      int tile = ((h >> 20) & uint32_t(every - 1)) == 0 ? first + int((h >> 28) & 1) : 0;
      out += std::to_string(base + tile) + ",";
    }
    out += "\n";
  }
  return out;
}

std::string bytes_text(const std::vector<uint8_t>& data) {
  std::string out;
  char buffer[8];
  for (size_t i = 0; i < data.size(); i += 1) {
    std::snprintf(buffer, sizeof(buffer), "%u,", unsigned(data[i]));
    out += buffer;
    if (i % 32 == 31) out += "\n";
  }
  return out.empty() ? "0" : out;
}

struct Counts {
  long long tiles = 0, palettes = 0;
};

std::string sheets_header(const std::string& machine, std::vector<Sheet>& sheets, int ground_base, Counts& counts) {
  std::vector<Palette> palettes = {ink_palette(machine)};
  std::vector<Pixels> sprites = spot_sprites();
  std::string first, views, pal_of;
  for (Sheet& s : sheets) {
    auto hit = std::find(palettes.begin(), palettes.end(), s.palette);
    s.palette_slot = int(hit - palettes.begin());
    if (hit == palettes.end()) palettes.push_back(s.palette);
    s.first = int(sprites.size());
    sprites.insert(sprites.end(), s.frames.begin(), s.frames.end());
    first += std::to_string(s.first) + ",";
    views += std::to_string(s.views) + ",";
    pal_of += std::to_string(s.palette_slot) + ",";
  }
  std::vector<uint8_t> ground, objects = pack_sprites(machine, sprites);
  std::vector<Tile> tiles = ground_tiles();
  for (const Tile& t : tiles) pack_tile(machine, t, ground);
  std::string tile_of;
  for (size_t s = 0; s < sprites.size(); s += 1) tile_of += std::to_string(sprite_tile(machine, int(s))) + ",";
  counts.tiles = (long long)sprites.size() * 4;
  counts.palettes = (long long)palettes.size();
  std::string pal;
  for (const Palette& p : palettes) {
    pal += "{";
    for (uint16_t v : p) pal += std::to_string(v) + ",";
    pal += "},\n";
  }
  std::string out = "// Generated by molten: each `fix ... view:` sheet from the real recipe, and this machine's tiles.\n";
  out += "#define SPRITE_COUNT " + std::to_string(sprites.size()) + "\n#define OBJ_BYTES " + std::to_string(objects.size()) + "\n#define GROUND_TILES " + std::to_string(tiles.size()) + "\n#define PALETTES " + std::to_string(palettes.size()) + "\n";
  out += "static const uint8_t obj_tiles[] = {\n" + bytes_text(objects) + "};\n";
  out += "static const uint8_t ground_tiles[] = {\n" + bytes_text(ground) + "};\n";
  out += "const uint16_t sprite_tile[] = {" + tile_of + "};\n";
  out += "const uint16_t sheet_first[] = {" + (first.empty() ? std::string("0") : first) + "};\n";
  out += "const uint8_t sheet_views[] = {" + (views.empty() ? std::string("1") : views) + "};\n";
  out += "const uint8_t sheet_pal[] = {" + (pal_of.empty() ? std::string("0") : pal_of) + "};\n";
  out += "static const uint16_t palettes[][16] = {\n" + pal + "};\n";
  out += "static const uint16_t far_map[1024] = {\n" + star_map(0xACE1, kTileStar16, ground_base, 16) + "};\n";
  out += "static const uint16_t near_map[1024] = {\n" + star_map(0x3C7B, kTileStar16 + 2, ground_base, 32) + "};\n";
  return out;
}

std::string replay_header(const JsonValue* replay, int frames, int stride) {
  if (replay == nullptr) return "// No replay: the pad plays.\n";
  std::string at, values;
  int count = 0;
  if (const JsonValue* inputs = replay->find("inputs")) {
    for (const JsonValue& j : inputs->items) {
      at += std::to_string(j.num("frame")) + ",";
      values += j.find("value")->text + ",";
      count += 1;
    }
  }
  std::string out = "#define MOLTEN_FRAMES " + std::to_string(frames) + "\n#define MOLTEN_STRIDE " + std::to_string(stride) + "\n#define MOLTEN_INPUTS " + std::to_string(count) + "\n";
  out += "static const uint16_t replay_frames[] = {" + (count == 0 ? std::string("0") : at) + "};\nstatic const uint8_t replay_values[] = {" + (count == 0 ? std::string("0") : values) + "};\n";
  return out;
}

// A checkpoint is the same bytes on every machine: packed, little-endian, in column order. These machines pad their
// rows and the Mega Drive is big-endian, so a row can't be saved as it sits in memory.
std::string checkpoint_of(const LoweredC& c) {
  auto column = [](const CColumn& col) {
    bool plain = col.type == "bytes" || col.type.rfind("[", 0) == 0;
    if (plain) return "    rt_save(r->" + col.name + ", " + std::to_string(col.size) + ");\n";
    return "    rt_put" + std::to_string(col.size * 8) + "(r->" + col.name + ");\n";
  };
  std::string out = "void molten_checkpoint(void) {\n  rt_put32(w_tick);\n";
  for (const CTable& t : c.tables) {
    std::string columns;
    bool blank = t.columns.size() == 1 && t.columns[0].name == "empty";
    for (const CColumn& col : t.columns) columns += column(col);
    if (t.state) {
      out += "  {\n    struct " + t.name + "_row* r = &s_" + t.name + ";\n" + (blank ? "    (void)r;\n    rt_put8(0);\n" : columns) + "  }\n";
    } else {
      out += "  rt_put8(n_" + t.name + ");\n  {\n    uint8_t at;\n    struct " + t.name + "_row* r = t_" + t.name + ";\n    for (at = 0; at < " + std::to_string(t.keep) + "; at += 1, r += 1) {\n" + columns + "    }\n  }\n";
    }
  }
  return out + "}\n";
}

struct Built {
  LoweredC lowered;
  Counts counts;
  Compiled machine;
};

struct Job {
  const TargetProfile& target;
  const Builder& builder;
};

std::string machine_of(const TargetProfile& t) {
  auto hit = t.machine.find("plat");
  return hit == t.machine.end() ? t.id : hit->second;
}

int build_cut(const Job& job, const std::string& entry, const fs::path& dir, Project& project, const std::map<const Decl*, Fitted>& plan, const JsonValue* replay, const Args& a, Built& b) {
  std::error_code ec;
  fs::create_directories(dir, ec);
  const std::string machine = machine_of(job.target);
  project.not_as_compare = machine == "snes";
  b.lowered = lower_c(project, plan);
  if (!b.lowered.problems.empty()) {
    Diagnostics found;
    for (const CProblem& p : b.lowered.problems) found.add(p.code, p.span, p.message);
    return report(all_errors(project, found), a.json, "error", false);
  }
  std::vector<Sheet> sheets(project.sprites.size());
  for (size_t i = 0; i < sheets.size(); i += 1) {
    int code = bake(entry, project.sprites[i], machine, a, sheets[i]);
    if (code != -1) return code;
  }
  std::string seed = replay != nullptr ? std::to_string(replay->num("seed")) : "7";
  int frames = replay != nullptr ? int(replay->num("frames")) : 0;
  if (!a.opt("frames").empty()) frames = std::atoi(a.opt("frames").c_str());
  int stride = std::atoi(a.opt("stride", "8").c_str());
  // The lowering's checkpoint saves rows as they sit in memory; this class's runs on any machine.
  std::string game = b.lowered.text;
  size_t saved = game.find("void molten_checkpoint(void) {");
  if (saved != std::string::npos) game = game.substr(0, saved) + checkpoint_of(b.lowered);
  const Machine16 hw = tiles16_machine(machine);
  std::ofstream(dir / "game.c", std::ios::binary) << "#define MOLTEN_SEED " << seed << "UL\n" << game;
  std::ofstream(dir / "rt.h", std::ios::binary) << kTiles16Header;
  std::ofstream(dir / "rt.c", std::ios::binary) << kTiles16Runtime;
  std::ofstream(dir / "hw.h", std::ios::binary) << hw.header;
  std::ofstream(dir / "hw.c", std::ios::binary) << hw.source;
  if (*hw.assembly != 0) std::ofstream(dir / "hw.asm", std::ios::binary) << hw.assembly;
  std::ofstream(dir / "sheets.h", std::ios::binary) << sheets_header(machine, sheets, hw.ground_base, b.counts);
  std::ofstream(dir / "replay.h", std::ios::binary) << replay_header(replay, frames, stride);
  std::ofstream(dir / "main.c", std::ios::binary) << "#include \"rt.h\"\n#include \"sheets.h\"\n#include \"replay.h\"\n#include \"game.c\"\n#include \"hw.c\"\n#include \"rt.c\"\n";
  JsonValue manifest;
  manifest.set("schema") = json_text("molten-cut@1");
  manifest.set("entry") = json_text(base_name(entry));
  manifest.set("frames") = json_number(frames);
  manifest.set("stride") = json_number(stride);
  manifest.set("costsAt") = json_number(kCostsAt16);
  auto lines = job.target.budgets.find("lines");
  manifest.set("lines") = json_number(lines == job.target.budgets.end() ? 0 : lines->second);
  JsonValue& tables = manifest.set("tables");
  tables.kind = JsonValue::Arr;
  for (const CTable& t : b.lowered.tables) {
    JsonValue v;
    v.set("name") = json_text(t.name);
    v.set("keep") = json_number(t.keep);
    v.set("state").kind = JsonValue::Bool;
    v.set("state").yes = t.state;
    JsonValue& columns = v.set("columns");
    columns.kind = JsonValue::Arr;
    for (const CColumn& c : t.columns) {
      JsonValue col;
      col.set("name") = json_text(c.name);
      col.set("type") = json_text(c.type);
      col.set("size") = json_number(c.size);
      columns.items.push_back(col);
    }
    tables.items.push_back(v);
  }
  JsonValue& sheet_list = manifest.set("sheets");
  sheet_list.kind = JsonValue::Arr;
  for (const Sheet& s : sheets) {
    JsonValue v;
    v.set("name") = json_text(s.name);
    v.set("views") = json_number(s.views);
    v.set("tiles") = json_number((long long)s.views * 4);
    sheet_list.items.push_back(v);
  }
  std::ofstream(dir / "cut.json", std::ios::binary) << write_json(manifest, true) << "\n";
  return job.builder.compile(dir.string(), entry, job.target, nullptr, b.machine, a);
}

bool load_cut(const std::string& entry, const std::string& target, Project& project, const Args& a, int& code) {
  set_active_target(target);
  Diagnostics diags;
  if (load_project({entry}, project, diags)) check_project(project, diags);
  Items items = all_errors(project, diags);
  if (!items.empty()) {
    code = report(items, a.json, "error", false);
    return false;
  }
  if (!project.cut) {
    code = tool_error(Code::MOL0516, entry, "this game has no `target " + target + "` block yet, so nothing of it reaches " + target, a.json);
    return false;
  }
  return true;
}

struct Limit {
  std::string name;
  long long used = 0, budget = 0;
  std::string how;
};

struct Planned {
  std::map<const Decl*, Fitted> plan;
  std::vector<CPiece> pieces;
  std::vector<Limit> limits;
  std::map<const Decl*, long long> bytes;
  std::string tie;
};

long long keeps_of(const LoweredC& c, const std::string& path) {
  std::string kind = path.substr(0, path.find(':'));
  for (const CTable& t : c.tables) {
    if (t.name == kind) return t.keep;
  }
  return 1;
}

// A draw line is one sprite here, whatever it costs a smaller machine.
long long sprites_here(int sprites) { return sprites > 0 ? 1 : 0; }

int plan_fit(const Job& job, const std::string& entry, Project& project, const std::map<std::string, long long>& budget_of, const Args& a, Planned& out) {
  fs::path dir = fs::temp_directory_path() / ("molten-fit16-" + std::to_string(::getpid()));
  std::error_code ec;
  fs::remove_all(dir, ec);
  Built all;
  int code = build_cut(job, entry, dir, project, {}, nullptr, a, all);
  fs::remove_all(dir, ec);
  if (code != -1) return code;
  out.pieces = all.lowered.pieces;
  long long sprites = 0;
  for (const CPiece& p : out.pieces) {
    sprites += keeps_of(all.lowered, p.path) * sprites_here(p.sprites);
    auto hit = all.machine.symbol_bytes.find(p.symbol);
    out.bytes[p.line] = hit == all.machine.symbol_bytes.end() ? 0 : hit->second;
  }
  auto limit = [&](const char* name) { auto at = budget_of.find(name); return at == budget_of.end() ? 0LL : at->second; };
  long long budget = a.opt("budget").empty() ? limit("sprites") : std::strtoll(a.opt("budget").c_str(), nullptr, 10);
  std::vector<CPiece*> queue;
  for (const char* tier : {"detail", "feature"}) {
    std::vector<CPiece*> these;
    for (CPiece& p : out.pieces) {
      if (p.tier == tier) these.push_back(&p);
    }
    std::stable_sort(these.begin(), these.end(), [](const CPiece* x, const CPiece* y) { return x->rank < y->rank; });
    queue.insert(queue.end(), these.begin(), these.end());
  }
  long long used = sprites;
  for (size_t i = 0; i < queue.size() && used > budget; i += 1) {
    CPiece& p = *queue[i];
    long long keep = keeps_of(all.lowered, p.path);
    bool lowered = !p.lowers_to.empty();
    long long saves = keep * (sprites_here(p.sprites) - (lowered ? sprites_here(p.else_sprites) : 0));
    if (saves <= 0) continue;
    if (i + 1 < queue.size() && queue[i + 1]->tier == p.tier && queue[i + 1]->rank == p.rank && used - saves <= budget) out.tie = p.path + " and " + queue[i + 1]->path;
    used -= saves;
    out.plan[p.line] = lowered ? Fitted::Lowered : Fitted::Dropped;
  }
  out.limits = {
      {"rom", all.machine.rom, limit("rom"), "bytes, from the linked build"},
      {"wram", all.machine.ram, limit("ram"), "bytes of data and bss, from the linked build"},
      {"tiles", all.counts.tiles, limit("tiles"), "sprite tiles"},
      {"sprites", used, budget, "hardware sprites, keep times what each row draws"},
      {"palettes", all.counts.palettes, limit("palettes"), "palettes, with the one space and the spots share"},
  };
  return -1;
}

}  // namespace

int run_build_tiles16(const Args& a) {
  const TargetList& list = target_list();
  const TargetProfile* target = list.find(a.target);
  if (target == nullptr) return tool_error(Code::MOL0602, "<command line>", "`" + a.target + "` isn't a build target", a.json);
  int code = target_gate(*target, list, a);
  if (code != -1) return code;
  if (a.plain.size() != 1 || a.out.empty()) return usage("build takes one file and -o DIR", a.json);
  std::string entry = a.plain[0];
  const std::string cut = find_class(target->cls)->cut;
  Job job{*target, *tiles16_builder(target->builder)};
  Project project;
  if (!load_cut(entry, cut, project, a, code)) return code;
  JsonValue replay;
  bool has_replay = !a.opt("replay").empty();
  if (has_replay) {
    if (!parse_json(read_file(a.opt("replay")), replay)) return tool_error(Code::MOL0602, a.opt("replay"), "this replay isn't JSON", a.json);
    if (replay.str("target") != cut) return tool_error(Code::MOL0602, a.opt("replay"), "this replay isn't a replay of the " + cut + " cut", a.json);
    if (const JsonValue* inputs = replay.find("inputs")) {
      for (const JsonValue& j : inputs->items) {
        if (j.str("set") != "input.pad") return tool_error(Code::MOL0602, a.opt("replay"), "a cartridge's replay holds only input.pad", a.json);
      }
    }
  }
  Planned planned;
  code = plan_fit(job, entry, project, target->budgets, a, planned);
  if (code != -1) return code;
  if (!planned.tie.empty()) return tool_error(Code::MOL0513, entry, planned.tie + " tie at the line for " + a.target, a.json);
  for (const Limit& l : planned.limits) {
    if (l.used > l.budget) return tool_error(Code::MOL0517, entry, l.name + " is " + std::to_string(l.used) + " of " + std::to_string(l.budget) + " " + l.how, a.json);
  }
  Built built;
  code = build_cut(job, entry, a.out, project, planned.plan, has_replay ? &replay : nullptr, a, built);
  if (code != -1) return code;
  JsonValue out;
  out.set("ok").kind = JsonValue::Bool;
  out.set("ok").yes = true;
  out.set("rom") = json_text(built.machine.artifact);
  out.set("romBytes") = json_number((long long)fs::file_size(built.machine.artifact));
  out.set("usedBytes") = json_number(built.machine.rom);
  out.set("wram") = json_number(built.machine.ram);
  if (a.json) std::puts(write_json(out).c_str());
  else std::printf("%s: %lld bytes used, %lld of WRAM\n", built.machine.artifact.c_str(), built.machine.rom, built.machine.ram);
  return 0;
}

int run_fit_tiles16(const Args& a) {
  if (!a.bad.empty() || a.plain.empty()) return usage("fit takes an entry .mol, --target and an optional --budget", a.json);
  std::string entry = a.plain[0];
  const TargetList& list = target_list();
  const TargetProfile* target = list.find(a.target);
  if (target == nullptr) return tool_error(Code::MOL0504, "<command line>", "`" + a.target + "` isn't a target", a.json);
  int code = target_gate(*target, list, a);
  if (code != -1) return code;
  Project project;
  const std::string cut = find_class(target->cls)->cut;
  if (!load_cut(entry, cut, project, a, code)) return code;
  Job job{*target, *tiles16_builder(target->builder)};
  Planned planned;
  code = plan_fit(job, entry, project, target->budgets, a, planned);
  if (code != -1) return code;
  if (!planned.tie.empty()) return tool_error(Code::MOL0513, entry, planned.tie + " tie at the line for " + a.target, a.json);
  for (const Limit& l : planned.limits) {
    if (l.used > l.budget) return tool_error(l.name == "sprites" ? Code::MOL0512 : Code::MOL0517, entry, l.name + " is " + std::to_string(l.used) + " of " + std::to_string(l.budget) + " " + l.how, a.json);
  }
  JsonValue out;
  out.set("target") = json_text(a.target);
  out.set("cut") = json_text(cut);
  out.set("unit") = json_text("measured on the build: bytes from " + job.builder.name + "'s link, the rest as named");
  JsonValue& limits = out.set("limits");
  limits.kind = JsonValue::Arr;
  for (const Limit& l : planned.limits) {
    JsonValue v;
    v.set("name") = json_text(l.name);
    v.set("used") = json_number(l.used);
    v.set("budget") = json_number(l.budget);
    v.set("room") = json_number(l.budget - l.used);
    v.set("how") = json_text(l.how);
    limits.items.push_back(v);
  }
  JsonValue cycles;
  const long long lines = target->budgets.count("lines") != 0 ? target->budgets.at("lines") : 0;
  cycles.set("name") = json_text("lines");
  cycles.set("budget") = json_number(lines);
  cycles.set("how") = json_text("scanlines a tick and draw take, the worst of an emulator replay");
  if (!a.opt("measured").empty()) {
    JsonValue measured;
    if (!parse_json(read_file(a.opt("measured")), measured)) return tool_error(Code::MOL0602, a.opt("measured"), "this isn't JSON", a.json);
    cycles.set("used") = json_number(measured.num("mostLines"));
    cycles.set("room") = json_number(lines - measured.num("mostLines"));
  } else {
    cycles.set("used");
    cycles.set("note") = json_text("unmeasured: pass --measured with a replay's report");
  }
  limits.items.push_back(cycles);
  for (const char* state : {"kept", "lowered", "dropped"}) {
    JsonValue& pieces = out.set(state);
    pieces.kind = JsonValue::Arr;
    for (const CPiece& p : planned.pieces) {
      auto hit = planned.plan.find(p.line);
      std::string now = hit == planned.plan.end() ? "kept" : hit->second == Fitted::Lowered ? "lowered" : "dropped";
      if (now != state) continue;
      JsonValue v;
      v.set("path") = json_text(p.path);
      v.set("tier") = json_text(p.tier);
      v.set("rank") = json_number(p.rank);
      v.set("bytes") = json_number(planned.bytes[p.line]);
      v.set("sprites") = json_number(sprites_here(p.sprites));
      if (!p.lowers_to.empty()) v.set("else") = json_text(p.lowers_to);
      pieces.items.push_back(v);
    }
  }
  std::vector<CBetween> sums = lower_c(project, planned.plan).between;
  JsonValue& between = out.set("between");
  between.kind = JsonValue::Arr;
  for (const CBetween& c : sums) {
    JsonValue v;
    v.set("bits") = json_number(c.bits);
    v.set("count") = json_number(c.count);
    between.items.push_back(v);
  }
  if (a.json) {
    std::puts(write_json(out).c_str());
  } else {
    std::printf("in between: %s\n", between_text(sums).c_str());
    for (const JsonValue& l : out.find("limits")->items) std::printf("%-9s %s of %s %s\n", l.str("name").c_str(), l.find("used") != nullptr && l.find("used")->kind == JsonValue::Num ? l.find("used")->text.c_str() : "?", l.find("budget")->text.c_str(), l.str("how").c_str());
    std::printf("kept %zu, lowered %zu, dropped %zu\n", out.find("kept")->items.size(), out.find("lowered")->items.size(), out.find("dropped")->items.size());
  }
  return 0;
}

}  // namespace molten
